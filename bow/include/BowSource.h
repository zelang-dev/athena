/*
 * BowSource.h
 */
#ifndef __BOWSOURCE_H__
#define __BOWSOURCE_H__ 1

#include "mime.h"
#include "url.h"

typedef struct BowSourceP *BowSource;
typedef struct BowSinkP *BowSink;
typedef struct BowRequestP BowRequest;

typedef struct {
	void *closure;
	int (*init)(BowSink, void *);  /* returns 0 for success */
	void (*add)(void *);
	void (*end)(void *);
	void (*message)(void *, char *);
} BowSinkHooks;

typedef struct {
	char *name;
	void *class_closure;
	void *(*init)(BowSource, BowRequest *, void *);
	void (*stop)(void *);
	void (*destroy)(void *);
	void (*class_destroy)(void *);
	void (*getdata)(void *, byte **, size_t *, MIMEHeader *);
	char *(*resolve_url)(MemPool, char *, char *);
} BowSourceHooks;

struct BowRequestP {
	MemPool mp;                /* */
	char *url;                 /* Absolute URL not-parsed */
	URLParts *up;              /* Absolute URL parsed */
	URLParts *pup;             /* Absolute proxy URL parsed */
	void *input_data;          /* input data */
	size_t input_len;          /* input data len */
	char *input_type;          /* input data MIME content-type */
	char *input_method;        /* input method GET/POST */
	bool reload;               /* don't use cache? */
	bool is_secure;            /* is TLS connection? */
	GList contents;            /* acceptable contents, NULL = '*' */
	BowSourceHooks hooks;  /* */

	char *scheme;              /* convenience */
	char *parent_url;          /* parent/base url saved from RequestCreate */
};

/*
 * Source
 *
 *  Functions called by the source implementation.
 */
void SourceInit(BowSource, bool);
void SourceAdd(BowSource);
void SourceEnd(BowSource);
void SourceStop(BowSource, char *);
void SourceSendMessage(BowSource, char *);
BowResources SourceToResources(BowSource);

int SourceAddHooks(BowResources cres, BowSourceHooks *shooks);

/*
 * Sink
 *
 * Functions called by the sink creator.
 */
BowSink SinkCreate(BowResources, BowRequest *);
void SinkSetHooks(BowSink, BowSinkHooks *, void *);
void SinkDestroy(BowSink);
void SinkCancel(BowSink);
void SinkGetData(BowSink, byte **, size_t *, MIMEHeader *);
char *SinkGetInfo(BowSink, char *);
BowResources SinkToResources(BowSink);
bool SinkWasReloaded(BowSink);

/*
 * request.c
 */
BowRequest *RequestCreate(BowResources, char *, char *);
int RequestAddRegexContent(BowResources, BowRequest *, char *);
void RequestAddContent(BowRequest *, char *);
void RequestDestroy(BowRequest *);
void RequestReload(BowRequest *, bool);
bool RequestCompareURL(BowRequest *, BowRequest *);
bool RequestCompareAccept(BowRequest *, BowRequest *);
bool RequestMatchContent(MemPool, char *, char *);
bool RequestMatchContent2(BowRequest *, char *);

char *BowExt2Content(BowResources, char *);

#endif
