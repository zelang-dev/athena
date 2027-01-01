/*
 * module.c
 *
 * libhtml5 - HTML->X renderer
 */
#include <stdio.h>

#include <sys/types.h>
#include <sys/stat.h>

#include <X11/Intrinsic.h>

#include "html.h"
#include "../bow/BowP.h"
#include "../bow/javascriptP.h"
#include "bow_engine.h"

#define REPAINT_COALESCE_MS 16

static bool InAnchor(int, int, HTMLBox);
static void HTMLAdd(void *);
static void HTMLEnd(void *);
static bool HTMLExpose(void *, int, int,
	unsigned int, unsigned int);
static bool HTMLMotion(void *, int, int);
static bool HTMLMouse(void *, int, int, char *);
static byte *HTMLQuery(void *, char *);
static int HTMLSearch(void *, char *, int);
static void HTMLDestroy(void *);
static void HTMLCancel(void *);
static void *HTMLInit(BowRender, void *, void *);
static void *HTMLGetState(void *);
static void HTMLClassDestroy(void *);
int InitModule_HTML(BowResources);
static void DeselectTimeOut(BowTimeOut, void *);
static void RepaintTimerCB(XtPointer, XtIntervalId *);
static void ClearRepaintTimer(HTMLInfo);

static void ClearRepaintTimer(HTMLInfo li) {
	if (!li)
		return;
	if (li->repaint_tid != 0) {
		XtRemoveTimeOut(li->repaint_tid);
		li->repaint_tid = 0;
	}
	li->repaint_pending = false;
}

static void RepaintTimerCB(XtPointer closure, XtIntervalId *id) {
	HTMLInfo li = (HTMLInfo)closure;

	(void)id;
	if (!li)
		return;

	li->repaint_tid = 0;
	if (!li->repaint_pending || li->cancel) {
		li->repaint_pending = false;
		return;
	}

	li->repaint_pending = false;
	HTMLRepaintFromDOM(li);
}

void HTMLScheduleRepaintFromDOM(HTMLInfo li) {
	if (!li || li->cres == NULL || li->cancel)
		return;

	if (li->is_repainting) {
		li->repaint_pending = true;
		return;
	}

	li->repaint_pending = true;
	if (li->repaint_tid == 0 && li->cres->appcon != NULL) {
		li->repaint_tid = XtAppAddTimeOut(
			li->cres->appcon,
			REPAINT_COALESCE_MS,
			RepaintTimerCB,
			(XtPointer)li
		);
	} else if (li->cres->appcon != NULL) {
		li->repaint_pending = false;
		HTMLRepaintFromDOM(li);
	}
}

static void DeselectTimeOut(BowTimeOut wt, void *closure) {
	HTMLAnchor a;
	HTMLInfo li = (HTMLInfo)closure;

	for (a = (HTMLAnchor)GListGetHead(li->alist); a != NULL;
		a = (HTMLAnchor)GListGetNext(li->alist)) {
		if (a && a->p && li->sa && a->p == li->sa->p) {
			HTMLClearB(a->box, BOX_SELECT);
			HTMLRenderBox(li, NULL, a->box);
		}
	}
}

static void HTMLAdd(void *closure) {
	HTMLInfo li = (HTMLInfo)closure;
	byte *data;
	size_t len;
	MIMEHeader mh;

	if (li->cancel) return;

	SinkGetData(li->wp, &data, &len, &mh);

	/*
	 * Partial chunks: bow_engine_add transparently forwards to MLAddData.
	 * The HTML5 pipeline is deferred until the final chunk in HTMLEnd.
	 */
	bow_engine_add(li->hs, (char *)data, len);
}

static void HTMLEnd(void *closure) {
	HTMLInfo li = (HTMLInfo)closure;
	byte *data;
	size_t len;
	MIMEHeader mh;

	if (li->cancel)
		return;

	SinkGetData(li->wp, &data, &len, &mh);

	/* mark this HTMLInfo as active before running engine */
	li->cres->active_html = (void *)li;
	qjs_canvas_set(li->dpy, li->win, 0, li->widget, li->gc, li->cres->ats->width, li->cres->ats->height);

	/*
	 * Final chunk: bow_engine_end detects the document type and routes:
	 *   HTML5 / scripted → html_parse + JS + dom_serialize → MLEndData
	 *   Legacy HTML 3.2  → MLEndData directly (unchanged behaviour)
	 */
	bow_engine_end(li->hs, li->cres, (char *)data, len);
}

static bool HTMLExpose(void *closure, int x, int y, unsigned int width, unsigned int height) {
	HTMLInfo li = (HTMLInfo)closure;
	Region r;
	XRectangle rec;

	r = XCreateRegion();
	rec.x = (short)x;
	rec.y = (short)y;
	rec.width = (unsigned short)width;
	rec.height = (unsigned short)height;
	XUnionRectWithRegion(&rec, r, r);

	HTMLRenderBox(li, r, li->firstbox);

	XDestroyRegion(r);

	return(true);
}

/*
 * InAnchor
 */
static bool InAnchor(int x, int y, HTMLBox box) {
	if (x > box->x &&
		x < box->x + box->width &&
		y > box->y &&
		y < box->y + box->height) {
		return(true);
	}

	return(false);
}

static bool HTMLMouse(void *closure, int x, int y, char *action) {
	HTMLInfo li = (HTMLInfo)closure;
	HTMLAnchor a;
	GList list;

	list = li->alist;
	for (a = (HTMLAnchor)GListGetHead(list); a != NULL;
		a = (HTMLAnchor)GListGetNext(list)) {
		if (InAnchor(x, y, a->box)) {
			if (a->p != NULL) {
				li->sa = a;
				for (a = (HTMLAnchor)GListGetHead(list); a != NULL;
					a = (HTMLAnchor)GListGetNext(list)) {
					if (a->p == li->sa->p) {
						HTMLSetB(a->box, BOX_SELECT);
						HTMLRenderBox(li, NULL, a->box);
					}
				}
				XFlush(li->dpy);
				HTMLLoadAnchor(li, li->sa, x, y, action, false);

				if (li->sto != NULL) TimeOutDestroy(li->sto);
				li->sto = TimeOutCreate(li->cres, li->selectTimeOut,
					DeselectTimeOut, li);
			}
			break;
		}
	}

	return(true);
}

static bool HTMLMotion(void *closure, int x, int y) {
	HTMLInfo li = (HTMLInfo)closure;
	HTMLAnchor a;
	GList list;

	list = li->alist;
	for (a = (HTMLAnchor)GListGetHead(list); a != NULL;
		a = (HTMLAnchor)GListGetNext(list)) {
		if (InAnchor(x, y, a->box)) break;
	}

	if (a != li->over) {
		li->over = a;
		if (a == NULL || a->p == NULL) {
			RenderSendMessage(li->wn, "");
		} else {
			HTMLPrintAnchor(li, a, x, y, false);
		}
	}

	return(true);
}

static byte *HTMLQuery(void *closure, char *key) {
	HTMLInfo li = (HTMLInfo)closure;

	if (strcmp(key, "title") == 0) {
		if (li->title != NULL) return(li->title);
	}
	return(NULL);
}

static const char *HTMLStrCaseStr(const char *haystack, const char *needle) {
	size_t nlen;
	if (!haystack || !needle || !*needle)
		return NULL;
	nlen = strlen(needle);
	for (; *haystack; haystack++) {
		if (tolower((unsigned char)*haystack) == tolower((unsigned char)*needle)) {
			if (strncasecmp(haystack, needle, nlen) == 0)
				return haystack;
		}
	}
	return NULL;
}

static void HTMLClearSearchHighlight(HTMLInfo li) {
	HTMLBox b;
	if (!li || !li->textboxes)
		return;
	for (b = (HTMLBox)GListGetHead(li->textboxes); b != NULL;
		b = (HTMLBox)GListGetNext(li->textboxes)) {
		if (HTMLTestB(b, BOX_SELECT)) {
			HTMLClearB(b, BOX_SELECT);
			HTMLRenderBox(li, NULL, b);
		}
	}
}

/*
 * HTMLSearch
 *
 * mode: 0 = next match (or first match if key changed), 1 = previous match, -1 = clear highlight
 * Returns: 1-based match index on hit, 0 if not found, -1 on invalid input.
 */
static int HTMLSearch(void *closure, char *key, int mode) {
	HTMLInfo li = (HTMLInfo)closure;
	HTMLBox matches[512];
	HTMLBox b;
	int total = 0;

	if (!li)
		return -1;

	HTMLClearSearchHighlight(li);

	if (mode < 0 || key == NULL || key[0] == '\0' || li->textboxes == NULL) {
		free(li->search_key);
		li->search_key = NULL;
		li->search_index = -1;
		if (li->dpy && li->win != None)
			XClearArea(li->dpy, li->win, 0, 0, 0, 0, True);
		return 0;
	}

	for (b = (HTMLBox)GListGetHead(li->textboxes); b != NULL;
		b = (HTMLBox)GListGetNext(li->textboxes)) {
		const char *txt = HTMLGetBoxText(b);
		if (txt != NULL && HTMLStrCaseStr(txt, key) != NULL) {
			if (total < 512)
				matches[total] = b;
			total++;
		}
	}

	if (total == 0) {
		free(li->search_key);
		li->search_key = strdup(key);
		li->search_index = -1;
		if (li->dpy && li->win != None)
			XClearArea(li->dpy, li->win, 0, 0, 0, 0, True);
		return 0;
	}

	int capped = (total > 512) ? 512 : total;
	bool same_key = (li->search_key != NULL && strcasecmp(li->search_key, key) == 0);

	if (!same_key) {
		free(li->search_key);
		li->search_key = strdup(key);
		li->search_index = (mode == 1) ? (capped - 1) : 0;
	} else if (mode == 1) {
		li->search_index = (li->search_index <= 0) ? (capped - 1) : (li->search_index - 1);
	} else {
		li->search_index = (li->search_index + 1) % capped;
	}

	HTMLBox target = matches[li->search_index];
	HTMLSetB(target, BOX_SELECT);
	HTMLRenderBox(li, NULL, target);

	/* Scroll viewport so the matched text box is visible with context margin */
	unsigned int view_w = 0, view_h = 0;
	int cur_x = 0, cur_y = 0;
	GUIGetDimensions(li->wd, &view_w, &view_h);
	GUIGetScrollPosition(li->wd, &cur_x, &cur_y);

	int scroll_x = cur_x;
	int scroll_y = target->y - ((view_h > 80) ? (int)(view_h / 3) : 20);
	if (scroll_y < 0)
		scroll_y = 0;
	if (target->x < cur_x || target->x + (int)target->width > cur_x + (int)view_w) {
		scroll_x = target->x - 20;
		if (scroll_x < 0)
			scroll_x = 0;
	}

	GUISetScrollPosition(li->wd, scroll_x, scroll_y);
	if (li->dpy && li->win != None)
		XClearArea(li->dpy, li->win, 0, 0, 0, 0, True);

	return li->search_index + 1;
}

/*
 * HTMLCancel
 */
static void HTMLCancel(void *closure) {
	HTMLInfo li = (HTMLInfo)closure;
	BowSink wp;

	myassert(li != NULL, "HTMLInfo is NULL!");

	for (wp = (BowSink)GListGetHead(li->sinks); wp != NULL;
		wp = (BowSink)GListGetNext(li->sinks)) {
		SinkCancel(wp);
	}

	li->cancel = true;
	ClearRepaintTimer(li);

	if (li->wt != NULL) {
		TaskRemove(li->cres, li->wt);
		li->wt = NULL;
	}
}

static void HTMLDestroy(void *closure) {
	HTMLInfo li = (HTMLInfo)closure;
	BowSink wp;

	li->cancel = true;
	ClearRepaintTimer(li);

  /* clear active_html if pointing*/
	if (li->cres != NULL && li->cres->active_html == li)
		li->cres->active_html = NULL;

	GListRemoveItem(li->lc->contexts, li);
	HTMLDestroyBox(li, li->firstbox);

	while ((wp = (BowSink)GListPop(li->sinks)) != NULL) {
		SinkDestroy(wp);
	}

	HTMLDestroyFrameSets(li);

	if (li->wt != NULL) TaskRemove(li->cres, li->wt);
	if (li->sto != NULL) TimeOutDestroy(li->sto);
	if (li->hs != NULL) MLDestroy(li->hs);

	free(li->search_key);
	li->search_key = NULL;

	if (li->xr_pic != None && li->dpy != NULL) {
		XRenderFreePicture(li->dpy, li->xr_pic);
		li->xr_pic = None;
		li->xr_pic_win = None;
	}

	MPDestroy(li->mp);
}

/*
 * HTMLInit
 */
static void *HTMLInit(BowRender wn, void *closure, void *state) {
	HTMLInfo li;
	HTMLClass lc = (HTMLClass)closure;
	MemPool mp;
	char *url;
	BowSink wp;
	BowGUI wd;

	wp = RenderToSink(wn);
	wd = RenderToGUI(wn);

	url = SinkGetInfo(wp, "x-url");

	mp = MPCreate();
	li = (HTMLInfo)MPCGet(mp, sizeof(struct HTMLInfoP));
	li->mp = mp;
	li->wc = RenderToContext(wn);
	li->cres = RenderToResources(wn);
	li->cres->active_html = NULL;
	li->ps = (HTMLState)state;
	li->url = url;
	li->burl = url;
	li->wd = wd;
	li->wp = wp;
	li->wn = wn;
	li->widget = GUIToWidget(li->wd);
	li->hs = MLInit(HTMLHandler, li);
	li->lc = lc;
	li->css = lc->css;
	li->envstack = GListCreateX(mp);
	li->selectors = GListCreateX(mp);
	li->oldselectors = GListCreateX(mp);
	li->endstack = GListCreateX(mp);
	li->alist = GListCreateX(mp);
	li->maps = GListCreateX(mp);
	li->sinks = GListCreateX(mp);
	li->loads = GListCreateX(mp);
	li->framesets = GListCreateX(mp);

	if (SinkWasReloaded(wp)) li->reload = true;
	else li->reload = false;

	ResourceGetInt(li->cres, "html.leftMargin", &(li->lmargin));
	if (li->lmargin <= 0) li->lmargin = 20;

	ResourceGetInt(li->cres, "html.rightMargin", &(li->rmargin));
	if (li->rmargin <= 0) li->rmargin = 20;

	ResourceGetInt(li->cres, "html.bottomMargin", &(li->bmargin));
	if (li->bmargin <= 0) li->bmargin = 20;

	ResourceGetInt(li->cres, "html.topMargin", &(li->tmargin));
	if (li->tmargin <= 0) li->tmargin = 20;

	ResourceGetBool(li->cres, "html.printHTMLErrors", &(li->printHTMLErrors));

	li->textLineSpace = -1;
	ResourceGetInt(li->cres, "html.textLineSpace", &(li->textLineSpace));
	if (li->textLineSpace < 0) li->textLineSpace = 3;

	li->tableCellInfinity = 0;
	ResourceGetUInt(li->cres,
		"html.tableCellInfinity", &(li->tableCellInfinity));

	ResourceGetUInt(li->cres, "html.inlineTimeOut", &(li->inlineTimeOut));
	if (li->inlineTimeOut < 5) li->inlineTimeOut = 5000;

	ResourceGetUInt(li->cres, "html.selectTimeOut", &(li->selectTimeOut));
	if (li->selectTimeOut < 1000) li->selectTimeOut = 1000;

	ResourceGetBool(li->cres, "html.flowDebug", &(li->flowDebug));

	ResourceGetBool(li->cres, "html.constraintDebug", &(li->constraintDebug));

	ResourceGetBool(li->cres, "html.printTags", &(li->printTags));

	/*
	 * Graphics setup
	 */
	li->dpy = GUIToDisplay(li->wd);
	li->win = GUIToWindow(li->wd);
	li->gc = DefaultGC(li->dpy, DefaultScreen(li->dpy));

	GUIGetNamedColor(wd, "blue", &(li->anchor_color));
	GUIGetNamedColor(wd, "red", &(li->anchor_select_color));
	GUIGetNamedColor(wd, "black", &(li->fg));

	XSetForeground(li->dpy, li->gc, li->fg);

	HTMLSetupFonts(li);

	GUISetScrollBar(wd, true);

	if (GUIGetDimensions(wd, &(li->maxwidth), &(li->maxheight)) == -1) {
	  /* Dimensions of display not set so we'll set them. */
		li->maxwidth = 200;
		li->maxheight = 200;
		GUISetDimensions(wd, li->maxwidth, li->maxheight);
		/* Now grab the internal dimensions again */
		if (GUIGetDimensions(wd, &(li->maxwidth), &(li->maxheight)) == -1) {
			return(NULL);
		}
	}

	GListAddHead(lc->contexts, li);

	HTMLStart(li);

	return(li);
}

/*
 * HTMLClassDestroy
 */
static void HTMLClassDestroy(void *closure) {
	HTMLClass lc = (HTMLClass)closure;

	HTMLFreeFonts(lc);
	MPDestroy(lc->mp);
}

/*
 * HTMLGetState
 */
void *HTMLGetState(void *closure) {
	HTMLInfo li = (HTMLInfo)closure;
	HTMLState ps;

	if ((ps = (HTMLState)GListPop(li->lc->oldstates)) == NULL) {
		ps = (HTMLState)MPCGet(li->lc->mp, sizeof(struct HTMLStateP));
	}

	GUIGetScrollPosition(li->wd, &(ps->x), &(ps->y));

	return(ps);
}

int InitModule_HTML(BowResources cres) {
	BowRenderHooks rh;
	HTMLClass lc;
	MemPool mp;
	FILE *fp;
	char *cssfile;
	char *b;
	struct stat st;
	size_t rval, blen;

	mp = MPCreate();
	lc = (HTMLClass)MPCGet(mp, sizeof(struct HTMLClassP));
	lc->mp = mp;
	lc->oldstates = GListCreateX(mp);
	lc->contexts = GListCreateX(mp);

	/*
	 * Snarf up the default style sheet.
	 */
	if ((cssfile = ResourceGetFilename(cres, mp, "html.cssFile")) != NULL) {
		if (stat(cssfile, &st) == 0 && st.st_size > 0 && (fp = fopen(cssfile, "r")) != NULL) {
			b = (char *)malloc((size_t)st.st_size + 1);
			if (b != NULL) {
				blen = 0;
				while (blen < (size_t)st.st_size &&
					(rval = fread(b + blen, 1, (size_t)st.st_size - blen, fp)) > 0) {
					blen += rval;
				}
				b[blen] = '\0';
				if (blen == (size_t)st.st_size) {
					lc->css = CSSParseBuffer(NULL, b, blen, NULL, NULL);
				}
				free(b);
			}
			fclose(fp);
		}
	}

	memset(&rh, 0, sizeof(rh));
	rh.class_context = lc;
	rh.class_destroy = HTMLClassDestroy;
	rh.content = "text/html";
	rh.init = HTMLInit;
	rh.add = HTMLAdd;
	rh.end = HTMLEnd;
	rh.search = HTMLSearch;
	rh.destroy = HTMLDestroy;
	rh.getstate = HTMLGetState;
	rh.query = HTMLQuery;
	rh.cancel = HTMLCancel;
	rh.expose = HTMLExpose;
	rh.select = HTMLMouse;
	rh.motion = HTMLMotion;
	RenderAddHooks(cres, &rh);

	if (!qjs_is_running(cres))
		qjs_init(cres);

	return(0);
}

void HTMLSetFinalPosition(HTMLInfo li) {
	char *cp;

	if (!li)
		return;

	if (li->ps != NULL) {
		GUISetScrollPosition(li->wd, li->ps->x, li->ps->y);
		GListAddHead(li->lc->oldstates, li->ps);
		li->ps = NULL;
	} else if (li->url != NULL) {
		for (cp = li->url; *cp != '\0'; cp++) {
			if (*cp == '#') {
				HTMLFindName(li, cp + 1);
				return;
			}
		}
	}
}

void HTMLRepaintFromDOM(HTMLInfo li) {
	bool rerun_pending = false;

	if (!li || li->cres == NULL || li->cancel)
		return;

	char *snapshot = bow_engine_get_dom_snapshot(li->cres);
	if (!snapshot)
		return;

	ClearRepaintTimer(li);

	/* Preserve current scroll position across repaint */
	if (li->ps == NULL) {
		if ((li->ps = (HTMLState)GListPop(li->lc->oldstates)) == NULL)
			li->ps = (HTMLState)MPCGet(li->lc->mp, sizeof(struct HTMLStateP));
		GUIGetScrollPosition(li->wd, &(li->ps->x), &(li->ps->y));
	}

	li->is_repainting = true;

	/* Tear down old boxes and ML scanner */
	if (li->sto != NULL) {
		TimeOutDestroy(li->sto);
		li->sto = NULL;
	}

	if (li->firstbox != NULL) {
		HTMLDestroyBox(li, li->firstbox);
		li->firstbox = NULL;
	}
	if (li->hs != NULL) {
		MLDestroy(li->hs);
		li->hs = NULL;
	}

	/* Reset layout stacks and re-initialize ML with exact signature from HTMLInit */
	li->topenv = NULL;
	li->delayed = 0;
	li->sa = NULL;
	li->over = NULL;
	if (li->envstack != NULL)     GListDestroy(li->envstack);
	if (li->endstack != NULL)     GListDestroy(li->endstack);
	if (li->alist != NULL)        GListDestroy(li->alist);
	if (li->selectors != NULL)    GListDestroy(li->selectors);
	if (li->oldselectors != NULL) GListDestroy(li->oldselectors);
	li->envstack = GListCreateX(li->mp);
	li->endstack = GListCreateX(li->mp);
	li->alist = GListCreateX(li->mp);
	li->selectors = GListCreateX(li->mp);
	li->oldselectors = GListCreateX(li->mp);

	li->hs = MLInit(HTMLHandler, li);
	HTMLStart(li);

	if (li->cres->qjs && li->cres->qjs->dom_root)
		dom_clear_layout_refs(li->cres->qjs->dom_root);

	/* Feed the full serialized DOM buffer directly into MLEndData */
	MLEndData(li->hs, snapshot, strlen(snapshot));

	free(snapshot);

	/* Restore scroll position and trigger X11 Expose repaint before clearing flag */
	HTMLSetFinalPosition(li);
	if (li->dpy != NULL && li->win != None) {
		XClearArea(li->dpy, li->win, 0, 0, 0, 0, True);
		XFlush(li->dpy);
	}

	rerun_pending = li->repaint_pending && !li->cancel;
	li->is_repainting = false;

	if (rerun_pending) {
		HTMLScheduleRepaintFromDOM(li);
	}
}
