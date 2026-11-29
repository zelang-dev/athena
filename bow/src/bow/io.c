/*
 * io.c
 */

#include <stdio.h>
#include <time.h>
#include <errno.h>
#ifdef __QNX__
#include <ioctl.h>
#include <unix.h> /* for O_NDELAY/O_NONBLOCK, gethostname() */
#define FNDELAY O_NDELAY
#else
#ifdef __EMX__
#define FNDELAY O_NDELAY
#endif
#endif
#if (defined(SYSV) || defined(SVR4)) && (defined(sun) || defined(hpux) || defined(_nec_ews_svr4))
#include <sys/file.h>
#endif
#ifndef __USE_MISC
#	define __USE_MISC 1
#endif
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/param.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>

#include <features.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

#include <X11/IntrinsicP.h>


#include "BowP.h"

#include "BowStream.h"

struct BowStreamP {
	bool destroyed;
	MemPool mp;
	BowResources cres;
	int s;
	int as;
	unsigned long addr;
	int port;
	bool bound;
	bool accepted;
	bool is_secure;
	/* is TLS handshake done? */
	bool is_done;
	XtInputId tls_id;
	struct tls *tls;

	/* read callback */
	BowStreamCallback rdfunc;
	void *rdclosure;
	byte *rdb;
	size_t rdlen;
	XtInputId rdid;

	/* write callback */
	BowStreamCallback wrfunc;
	void *wrclosure;
	byte *wrb;
	size_t wrmax;
	size_t wri;
	XtInputId wrid;
};

static void WriteStreamHandler(XtPointer, int *, XtInputId *);
static void ReadStreamHandler(XtPointer, int *, XtInputId *);

// Re-register XtAppAddInput with new mask
static void update_input_mask(BowStream ps, XtPointer mask, XtInputCallbackProc func, bool is_read);

// Switch XtAppAddInput mask dynamically
static void switch_io_mask(BowStream ps, XtPointer new_mask);
static void tls_io_read_cb(XtPointer cldata, int *source, XtInputId *id);
static void tls_io_write_cb(XtPointer cldata, int *source, XtInputId *id);
static XtPointer current_mask;

static void tls_io_read(BowStream ps, XtInputId *id, struct tls *_ctx, void *_buf, size_t _buflen) {
	ssize_t rlen = tls_read(_ctx, _buf, _buflen);
	if (rlen > 0) {
		webview_debug("%s\n", _buf);
		XtRemoveInput(ps->rdid);
		ps->rdid = 0;
		CMethod(ps->rdfunc)(ps, rlen, ps->rdclosure);
	} else if (rlen == TLS_WANT_POLLIN) {
	//	update_input_mask(ps, (XtPointer)XtInputReadMask, tls_io_read_cb, true);
	} else if (rlen == TLS_WANT_POLLOUT) {
	//	update_input_mask(ps, (XtPointer)XtInputWriteMask, tls_io_read_cb, true);
	} else if (rlen == 0
		|| (rlen == -1 && ERR_get_error() == TLS_EOF)) {
		XtRemoveInput(ps->rdid);
		ps->rdid = 0;
		CMethod(ps->rdfunc)(ps, 0, ps->rdclosure);
	} else {
		fprintf(stderr, "`tls_read` error: %s\n", tls_error(ps->tls));
		if (ps->rdid)
			XtRemoveInput(ps->rdid);

		ps->rdid = 0;
		CMethod(ps->rdfunc)(ps, rlen, ps->rdclosure);
	}
}

static void tls_io_read_cb(XtPointer cldata, int *source, XtInputId *id) {
	BowStream ps = (BowStream)cldata;
	if (!ps->is_done) {
		int ret = tls_handshake(ps->tls);
		if (ret == 0) {
			ps->is_done = true;
			tls_io_read(ps, id, ps->tls, ps->rdb, ps->rdlen);
		} else if (ret == TLS_WANT_POLLIN) {
		//	update_input_mask(ps, (XtPointer)XtInputReadMask, tls_io_read_cb, true);
		} else if (ret == TLS_WANT_POLLOUT) {
		//	update_input_mask(ps, (XtPointer)XtInputWriteMask, tls_io_read_cb, true);
		} else {
			fprintf(stderr, "`tls_io_read_cb` handshake error: %s\n", tls_error(ps->tls));
			XtRemoveInput(ps->rdid);
			ps->rdid = 0;
			CMethod(ps->rdfunc)(ps, ret, ps->rdclosure);
		}
	} else {
		tls_io_read(ps, id, ps->tls, ps->rdb, ps->rdlen);
	}
}

static void tls_io_write(BowStream ps, XtInputId *id, struct tls *_ctx, void *_buf, size_t _buflen) {
	webview_debug("%s\n", _buf);
	ssize_t wlen = tls_write(_ctx, _buf, _buflen);
	if (wlen > 0) {
		ps->wri += wlen;
		if (ps->wri == ps->wrmax) {
			XtRemoveInput(ps->wrid);
			ps->wrid = 0;
			CMethod(ps->wrfunc)(ps, 0, ps->wrclosure);
		}
	} else if (wlen == TLS_WANT_POLLIN) {
	//	update_input_mask(ps, (XtPointer)XtInputReadMask, tls_io_write_cb, false);
	} else if (wlen == TLS_WANT_POLLOUT) {
	//	update_input_mask(ps, (XtPointer)XtInputWriteMask, tls_io_write_cb, false);
	} else if (wlen < 0) {
		fprintf(stderr, "`tls_write` error: %s\n", tls_error(ps->tls));
		if (ps->wrid)
			XtRemoveInput(ps->wrid);

		ps->wrid = 0;
		CMethod(ps->wrfunc)(ps, -1, ps->wrclosure);
	} else if (wlen == 0) {
		XtRemoveInput(ps->wrid);
		ps->wrid = 0;
		CMethod(ps->wrfunc)(ps, 0, ps->wrclosure);
	}
}

static void tls_io_write_cb(XtPointer cldata, int *netfd, XtInputId *xid) {
	BowStream ps = (BowStream)cldata;
	if (!ps->is_done) {
		int ret = tls_handshake(ps->tls);
		if (ret == 0) {
			ps->is_done = true;
			tls_io_write(ps, xid, ps->tls, ps->wrb + ps->wri, ps->wrmax - ps->wri);
		} else if (ret == TLS_WANT_POLLIN) {
			//update_input_mask(ps, (XtPointer)XtInputReadMask, tls_io_write_cb, false);
		} else if (ret == TLS_WANT_POLLOUT) {
			//update_input_mask(ps, (XtPointer)XtInputWriteMask, tls_io_write_cb, false);
		} else {
			fprintf(stderr, "`tls_io_write_cb` handshake error: %s\n", tls_error(ps->tls));
			XtRemoveInput(ps->wrid);
			ps->wrid = 0;
			CMethod(ps->wrfunc)(ps, -1, ps->wrclosure);
		}
	} else {
		tls_io_write(ps, xid, ps->tls, ps->wrb + ps->wri, ps->wrmax - ps->wri);
	}
}

static void update_input_mask(BowStream ps, XtPointer mask, XtInputCallbackProc func, bool is_read) {
	if (is_read && ps->rdid)
		XtRemoveInput(ps->rdid);
	else if (!is_read && ps->wrid)
		XtRemoveInput(ps->wrid);

	XtInputId id = XtAppAddInput(ps->cres->appcon, ps->s, mask, func, ps);
	if (is_read)
		ps->rdid = id;
	else
		ps->wrid = id;
}

/*
static void switch_io_mask(BowStream ps, XtPointer new_mask) {
	if (new_mask != current_mask) {
		if (ps->tls_id)
			XtRemoveInput(ps->tls_id);

		ps->tls_id = XtAppAddInput(ps->cres->appcon, ps->s, new_mask, tls_io_callback, NULL);
		current_mask = new_mask;
	}
}*/

/*
 * WriteStreamHandler
 */
static void WriteStreamHandler(XtPointer cldata, int *netfd, XtInputId *xid) {
	BowStream ps = (BowStream)cldata;
	ssize_t wlen;
	int s;

	if (ps->bound) s = ps->as;
	else s = ps->s;

	wlen = write(s, ps->wrb + ps->wri, ps->wrmax - ps->wri);
	if (wlen < 0) {
		if (errno != EWOULDBLOCK) {
			XtRemoveInput(ps->wrid);
			ps->wrid = 0;
			CMethod(ps->wrfunc)(ps, -1, ps->wrclosure);
		}
	} else {
		ps->wri += wlen;
		if (ps->wri == ps->wrmax) {
			XtRemoveInput(ps->wrid);
			ps->wrid = 0;
			CMethod(ps->wrfunc)(ps, 0, ps->wrclosure);
		}
	}
}

/*
 * ReadStreamHandler
 */
static void ReadStreamHandler(XtPointer cldata, int *netfd, XtInputId *xid) {
	BowStream ps = (BowStream)cldata;
	ssize_t rlen;
	struct sockaddr addr;
	int s;
	int namlen;

	if (ps->bound) {
		if (!ps->accepted) {
			namlen = sizeof(addr);
			if ((ps->as = accept(ps->s, &addr, &namlen)) < 0) {
				XtRemoveInput(ps->rdid);
				ps->rdid = 0;
				CMethod(ps->rdfunc)(ps, -1, ps->rdclosure);
			}
			ps->accepted = true;
		}
		s = ps->as;
	} else s = ps->s;

	rlen = read(s, ps->rdb, ps->rdlen);
	if (rlen < 0) {
		if (errno != EWOULDBLOCK) {
			XtRemoveInput(ps->rdid);
			ps->rdid = 0;
			CMethod(ps->rdfunc)(ps, rlen, ps->rdclosure);
		}
	} else {
		XtRemoveInput(ps->rdid);
		ps->rdid = 0;
		CMethod(ps->rdfunc)(ps, rlen, ps->rdclosure);
	}
}

/*
 * StreamRead
 */
void StreamRead(BowStream ps, byte *b, size_t blen, BowStreamCallback func, void *closure) {
	int s;

	myassert(!ps->destroyed, "BowStream destroyed");

	if (ps->bound && ps->accepted) s = ps->as;
	else s = ps->s;

	ps->rdb = b;
	ps->rdlen = blen;
	ps->rdfunc = func;
	ps->rdclosure = closure;
	if (ps->is_secure) {
		ps->rdid = XtAppAddInput(ps->cres->appcon, s,
			(XtPointer)XtInputReadMask, tls_io_read_cb, (XtPointer)ps);
	} else {
		ps->rdid = XtAppAddInput(ps->cres->appcon, s,
			(XtPointer)XtInputReadMask, ReadStreamHandler, (XtPointer)ps);
	}
}

/*
 * StreamWrite
 */
void StreamWrite(BowStream ps, byte *b, size_t blen, BowStreamCallback func, void *closure) {
	myassert(!ps->destroyed, "BowStream destroyed.");

	ps->wrb = b;
	ps->wri = 0;
	ps->wrmax = blen;
	ps->wrfunc = func;
	ps->wrclosure = closure;
	if (ps->is_secure) {
		ps->wrid = XtAppAddInput(ps->cres->appcon, ps->s,
			(XtPointer)XtInputWriteMask, tls_io_write_cb, (XtPointer)ps);
	} else {
		ps->wrid = XtAppAddInput(ps->cres->appcon, ps->s,
			(XtPointer)XtInputWriteMask, WriteStreamHandler, (XtPointer)ps);
	}
}

/*
 * StreamCreateINet
 */
BowStream StreamCreateINet(BowResources cres, char *host, int port) {
	BowStream ps;
	int s;
	int rval;
	struct sockaddr_in addr;
	struct hostent *hp;
	MemPool mp;

	if (host == NULL) return(NULL);

	memset(&addr, 0, sizeof(addr));

	/* fix by Jim Rees so that numeric addresses are dealt with */
	if ((addr.sin_addr.s_addr = inet_addr(host)) == -1) {
		if ((hp = (struct hostent *)gethostbyname(host)) == NULL) {
			return(NULL);
		}
		memcpy(&(addr.sin_addr), hp->h_addr, hp->h_length);
	}

	addr.sin_family = AF_INET;
	addr.sin_port = htons((unsigned short)port);

	s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (s < 0) return(NULL);

#ifdef __QNX__
	ioctl(s, FNDELAY, 0);
#else
	fcntl(s, F_SETFL, FNDELAY);
#endif

	if ((rval = connect(s, (struct sockaddr *)&addr, sizeof(addr))) != 0) {
		if (errno != EINPROGRESS) {
			close(s);
			return(NULL);
		}
	}

	mp = MPCreate();
	ps = (BowStream)MPCGet(mp, sizeof(struct BowStreamP));
	ps->mp = mp;
	ps->cres = cres;
	ps->s = s;

	return((BowStream)ps);
}

/*
 * StreamCreateINet2
 */
BowStream StreamCreateINet2(BowResources cres) {
	MemPool mp;
	BowStream ps;
	int s;
	struct sockaddr_in addr;
	struct sockaddr_in xaddr;
	struct hostent *hp;
	int namlen;
	char host[BUFSIZ];

	s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (s < 0) return(NULL);

	addr.sin_addr.s_addr = INADDR_ANY;
	addr.sin_family = AF_INET;
	addr.sin_port = 0;

	if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		close(s);
		return(NULL);
	}

	if (listen(s, 1) < 0) {
		close(s);
		return(NULL);
	}

	if (gethostname(host, sizeof(host) - 1) == 0) {
	  /* fix by Jim Rees so that numeric addresses are dealt with */
		if ((xaddr.sin_addr.s_addr = inet_addr(host)) == -1) {
			if ((hp = (struct hostent *)gethostbyname(host)) == NULL) {
				close(s);
				return(NULL);
			}
			memcpy(&(xaddr.sin_addr), hp->h_addr, hp->h_length);
		}
	} else {
		close(s);
		return(NULL);
	}

	namlen = sizeof(addr);
	if (getsockname(s, (struct sockaddr *)&addr, &namlen) < 0) {
		close(s);
		return(NULL);
	}

#ifdef __QNX__
	ioctl(s, FNDELAY, 0);
#else
	fcntl(s, F_SETFL, FNDELAY);
#endif

	mp = MPCreate();
	ps = (BowStream)MPCGet(mp, sizeof(struct BowStreamP));
	ps->mp = mp;
	ps->cres = cres;
	ps->s = s;
	ps->port = (int)addr.sin_port;
	ps->addr = xaddr.sin_addr.s_addr;
	ps->bound = true;

	return((BowStream)ps);
}

/*
 * StreamDestroy
 */
void StreamDestroy(BowStream ps) {
	myassert(!ps->destroyed, "BowStream destroyed");

	ps->destroyed = true;
	if (ps->rdid != 0) XtRemoveInput(ps->rdid);
	if (ps->wrid != 0) XtRemoveInput(ps->wrid);
	if (ps->is_secure)
		tls_close(ps->tls);
	else
		close(ps->s);
	MPDestroy(ps->mp);
}

/*
 * StreamGetINetPort
 */
int StreamGetINetPort(BowStream ps) {
	return(ps->port);
}

/*
 * StreamGetINetAddr
 */
unsigned long StreamGetINetAddr(BowStream ps) {
	return(ps->addr);
}

/*
 * StreamCreate
 */
BowStream StreamCreate(BowResources cres, int fd) {
	MemPool mp;
	BowStream ps;

	fcntl(fd, F_SETFL, FNDELAY);

	mp = MPCreate();
	ps = (BowStream)MPCGet(mp, sizeof(struct BowStreamP));
	ps->mp = mp;
	ps->cres = cres;
	ps->s = fd;

	return((BowStream)ps);
}

/*
 * StreamCreateTLS
 */
BowStream StreamCreateTLS(BowResources cres, char *host) {
	BowStream ps = NULL;

	int rval = tls_connect_socket(cres->tls, cres->tls_fd, host);
	if (rval == TLS_WANT_POLLIN || rval == TLS_WANT_POLLOUT || !rval) {
		MemPool mp = MPCreate();
		ps = (BowStream)MPCGet(mp, sizeof(struct BowStreamP));
		ps->mp = mp;
		ps->cres = cres;
		ps->s = cres->tls_fd;
		ps->is_secure = true;
		ps->is_done = rval == 0;
		ps->tls = cres->tls;
	} else if (rval < 0) {
		fprintf(stderr, "`tls_connect_socket` failed: %s\n", tls_error(cres->tls));
	}

	return((BowStream)ps);
}
