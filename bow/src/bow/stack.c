/*
 * stack.c
 */

#include <stdio.h>
#include <string.h>

#include <X11/IntrinsicP.h>
#include <X11/StringDefs.h>

#include "common.h"
#include "javascriptP.h"

typedef enum {
	StackNewAction,
	StackBackAction,
	StackForwardAction,
	StackReloadAction,
	StackReplaceAction,
	StackRedrawAction,
	StackHomeAction
} StackOpAction;

typedef struct {
	char *url;
	void *state; /*
		  * this is the state of the renderer (mostly meant for
		  * scrollbar position) to be used when the document is
		  * redisplayed.
		  */
} URLInfo;

struct BowStackP {
	MemPool            mp, tmp;
	BowGUI         wd;
	BowContext     wc;
	BowStack       parent;

	StackOpAction      action;
	BowRender      wn;
	BowSink        wp;
	BowSink        pending;

	BowRenderActionProc rap;
	void *rapc;

	BowRenderHooks *rh;

	bool               toplevel;

	/* Back & Forward history stacks (head of backhist is current page) */
	GList              backhist;
	GList              forwhist;
};

static void StackGUIResize(BowGUI, void *, unsigned int, unsigned int);
static bool StackPop(BowStack);
static void StackOp(BowStack, BowRequest *,	StackOpAction);
int StackSinkInit(BowSink, void *);
static void StackSinkAdd(void *);
static void StackSinkEnd(void *);
static void StackSinkMessage(void *, char *);
static void StackRenderAction(void *, BowRender, BowRequest *, char *);

/* Helper: decode percent-encoded characters in javascript: URLs */
static char *decode_js_uri(MemPool mp, const char *src) {
	size_t len = strlen(src);
	char *out = (char *)MPCGet(mp, len + 1);
	size_t i = 0, j = 0;

	while (i < len) {
		if (src[i] == '%' && i + 2 < len &&
			isxdigit((unsigned char)src[i + 1]) &&
			isxdigit((unsigned char)src[i + 2])) {
			char hex[3];
			hex[0] = src[i + 1];
			hex[1] = src[i + 2];
			hex[2] = '\0';
			out[j++] = (char)strtol(hex, NULL, 16);
			i += 3;
		} else {
			out[j++] = src[i++];
		}
	}
	out[j] = '\0';
	return out;
}

static bool StackPop(BowStack cs) {
	void *muck;

	if ((muck = GListPop(cs->backhist)) != NULL) {
		GListAddHead(cs->forwhist, muck);
		return(true);
	}

	return(false);
}

static void StackSinkMessage(void *closure, char *message) {
	BowStack cs = (BowStack)closure;

	HeadPrintMessage(cs->wc, message);
}

static void StackSyncNavUI(BowStack cs, bool loading) {
	if (!cs || !cs->toplevel || !cs->wc)
		return;
	HeadUpdateNavState(cs->wc, loading, StackCanBack(cs), StackCanForward(cs));
}

bool StackCanBack(BowStack cs) {
	if (!cs || !cs->backhist)
		return false;
	void *head = GListGetHead(cs->backhist);
	return (head != NULL && GListGetNext(cs->backhist) != NULL);
}

bool StackCanForward(BowStack cs) {
	if (!cs || !cs->forwhist)
		return false;
	return (GListGetHead(cs->forwhist) != NULL);
}

static void StackClearForward(BowStack cs) {
	URLInfo *u;
	if (!cs || !cs->forwhist)
		return;
	while ((u = (URLInfo *)GListPop(cs->forwhist)) != NULL) {
		if (u->url) {
			free(u->url);
			u->url = NULL;
		}
	}
}

static void StackSinkEnd(void *closure) {
	BowStack cs = (BowStack)closure;

	RenderEnd(cs->wn);
	StackSyncNavUI(cs, false);
}

static void StackSinkAdd(void *closure) {
	BowStack cs = (BowStack)closure;

	RenderAdd(cs->wn);
}

void StackOpen(BowStack cs, BowRequest *wr) {
	StackOp(cs, wr, StackNewAction);
}

void StackHome(BowStack cs) {
	URLInfo *u;

	if (GListGetTail(cs->backhist) == GListGetHead(cs->backhist)) return;
	if ((u = (URLInfo *)GListGetTail(cs->backhist)) == NULL) return;
	StackOp(cs, RequestCreate(cs->wc->cres, u->url, NULL), StackHomeAction);
}

void StackBack(BowStack cs) {
	URLInfo *u;

	if (GListGetHead(cs->backhist) == NULL) return;
	if ((u = (URLInfo *)GListGetNext(cs->backhist)) == NULL) return;
	StackOp(cs, RequestCreate(cs->wc->cres, u->url, NULL), StackBackAction);
}

void StackForward(BowStack cs) {
	URLInfo *u;

	if ((u = (URLInfo *)GListGetHead(cs->forwhist)) == NULL) return;
	StackOp(cs, RequestCreate(cs->wc->cres, u->url, NULL), StackForwardAction);
}

void StackReload(BowStack cs) {
	URLInfo *u;
	BowRequest *wr;

	if ((u = (URLInfo *)GListGetHead(cs->backhist)) == NULL) return;
	wr = RequestCreate(cs->wc->cres, u->url, NULL);
	RequestReload(wr, true);
	StackOp(cs, wr, StackReloadAction);
}

void StackRedraw(BowStack cs) {
	URLInfo *u;

	if ((u = (URLInfo *)GListGetHead(cs->backhist)) == NULL) return;

	/* Preserve live QuickJS DOM state across window resizes */
	if (cs->wc != NULL && cs->wc->cres != NULL &&
		cs->wc->cres->active_html != NULL &&
		cs->wc->cres->qjs != NULL &&
		cs->wc->cres->qjs->dom_root != NULL) {
		HTMLInfo html = (HTMLInfo)cs->wc->cres->active_html;
		if (!html->is_repainting)
			HTMLScheduleRepaintFromDOM(html);
		return;
	}

	StackOp(cs, RequestCreate(cs->wc->cres, u->url, NULL), StackReplaceAction);
}

void StackCancel(BowStack cs) {
	if (cs->wp != NULL) SinkCancel(cs->wp);
	if (cs->pending != NULL) SinkCancel(cs->pending);
	if (cs->wn != NULL) RenderCancel(cs->wn);
	StackSyncNavUI(cs, false);
}

static void BowDispatchDOMClick(BowResources cres, HtmlDom_t *node) {
	const char *code;
	char *script;

	if (!cres || !node || !qjs_is_running(cres))
		return;

	/* 1. Run inline onclick="..." attribute if present */
	code = dom_get_attr(node, "onclick");
	if (code != NULL && *code != '\0') {
		/* Execute with `this` bound or in global scope */
		bow_reEval_js(cres, code);
	}

	/* 2. Run JS property/listener if attached to node->js_onclick */
	if (JS_IsFunction(cres->qjs->ctx, node->js_onclick)) {
		JSValue this_obj = JS_IsUndefined(node->js_object)
			? JS_GetGlobalObject(cres->qjs->ctx)
			: JS_DupValue(cres->qjs->ctx, node->js_object);
		JSValue ret = JS_Call(cres->qjs->ctx, node->js_onclick, this_obj, 0, NULL);
		JS_FreeValue(cres->qjs->ctx, ret);
		JS_FreeValue(cres->qjs->ctx, this_obj);

		if (cres->active_html != NULL && !((HTMLInfo)cres->active_html)->is_repainting)
			HTMLScheduleRepaintFromDOM((HTMLInfo)cres->active_html);
	}
}

static void BowDispatchDOMLoad(BowResources cres) {
	const char *onload_script =
		"(function() {"
		"  if (typeof window.onload === 'function') window.onload();"
		"  if (document.body) {"
		"    var code = document.body.getAttribute('onload');"
		"    if (code) (new Function(code)).call(document.body);"
		"  }"
		"})();";

	if (!cres || !qjs_is_running(cres))
		return;

	bow_reEval_js(cres, onload_script);
}

void StackAction(BowStack cs, BowRequest *wr, char *action) {
	MemPool mp;
	char *rstr;
	char *rname;
	size_t len;
	bool newhead;

	if (wr == NULL) return;

	/* 1. Intercept synthetic DOM events (<a href="bow-event:click?node=0x...">) */
	if (wr->scheme != NULL && strcmp(wr->scheme, "bow-event") == 0) {
		void *ptr = NULL;
		if (wr->url != NULL &&
		    strncmp(wr->url, "bow-event:click?node=", 21) == 0 &&
		    sscanf(wr->url + 21, "%p", &ptr) == 1 && ptr != NULL) {
			BowDispatchDOMClick(cs->wc->cres, (HtmlDom_t *)ptr);
		}
		RequestDestroy(wr);
		return;
	}

	/* 2. Intercept javascript: pseudo-URLs (<a href="javascript:...">) */
	if (wr->scheme != NULL && strcmp(wr->scheme, "javascript") == 0) {
		if (wr->url != NULL && strncasecmp(wr->url, "javascript:", 11) == 0) {
			MemPool jmp = MPCreate();
			char *code = decode_js_uri(jmp, wr->url + 11);
			if (code != NULL && *code != '\0') {
				bow_reEval_js(cs->wc->cres, code);
			}
			MPDestroy(jmp);
		}

		RequestDestroy(wr);
		return;
	}

	if (strcmp("open", action) == 0) {
		mp = MPCreate();
		len = strlen(wr->scheme) + strlen(".newhead");
		rname = (char *)MPGet(mp, len + 1);
		strncpy(rname, wr->scheme, len);
		strncat(rname, ".newhead", len);
		rname[len] = '\0';
		if ((rstr = ResourceGetBool(cs->wc->cres, rname, &newhead)) == NULL ||
			!newhead) {
			StackOpen(cs, wr);
		} else {
			HeadCreate(cs->wc->cres, wr, NULL);
		}
		MPDestroy(mp);
	} else if (strcmp("download", action) == 0) DownloadOpen(cs->wc->cres, wr);
	else if (strcmp("external", action) == 0) ViewOpen(cs->wc->cres, wr);
	else fprintf(stderr, "Action cannot be taken.  Bug.\n");
}

static void StackRenderAction(void *closure, BowRender wn, BowRequest *wr, char *action) {
	StackAction((BowStack)closure, wr, action);
}

static void StackGUIResize(BowGUI wd, void *closure, unsigned int  width, unsigned int  height) {
	StackRedraw((BowStack)closure);
}

int StackSinkInit(BowSink wp, void *closure) {
	BowStack cs = (BowStack)closure;
	URLInfo *u, *cur;
	void *newstate = NULL, *curstate = NULL;
	char *url;
	char *ctype;
	BowRenderHooks *rh;
	BowRequest *wr = NULL;

	myassert(wp == cs->pending, "Data init is not the same as data pending.");

	url = SinkGetInfo(wp, "x-url");
	ctype = SinkGetInfo(wp, "content-type");

	if (cs->rh != NULL) rh = cs->rh;
	else {
		if ((rh = RenderGetHooks(cs->wc->cres, ctype)) == NULL) {
			if ((wr = RequestCreate(cs->wc->cres, url, NULL)) == NULL) {
				HeadPrintMessage(cs->wc, "Invalid URL.");
			} else ViewOpen(cs->wc->cres, wr);
			SinkDestroy(wp);
			cs->pending = NULL;
			StackSyncNavUI(cs, false);
			return(-1);
		}
	}

	if (cs->wn != NULL) {
		curstate = RenderGetState(cs->wn);
		GUIReset(cs->wd);
		RenderDestroy(cs->wn);
		cs->wn = NULL;
	}

	if (cs->wp != NULL) SinkDestroy(cs->wp);
	cs->wp = cs->pending;
	cs->pending = NULL;

	if (cs->action == StackBackAction) {
		cur = (URLInfo *)GListPop(cs->backhist);
		if (cur != NULL) {
			cur->state = curstate;
			GListAddHead(cs->forwhist, cur);
		}
		u = (URLInfo *)GListGetHead(cs->backhist);
		if (u != NULL) {
			newstate = u->state;
			free(u->url);
			u->url = strdup(url ? url : "");
		} else {
			u = (URLInfo *)MPCGet(cs->mp, sizeof(URLInfo));
			u->url = strdup(url ? url : "");
			GListAddHead(cs->backhist, u);
		}
	} else if (cs->action == StackForwardAction) {
		if ((cur = (URLInfo *)GListGetHead(cs->backhist)) != NULL)
			cur->state = curstate;

		u = (URLInfo *)GListPop(cs->forwhist);
		if (u != NULL) {
			newstate = u->state;
			free(u->url);
			u->url = strdup(url ? url : "");
		} else {
			u = (URLInfo *)MPCGet(cs->mp, sizeof(URLInfo));
			u->url = strdup(url ? url : "");
		}
		GListAddHead(cs->backhist, u);
	} else if (cs->action == StackReloadAction ||
		cs->action == StackReplaceAction) {
		u = (URLInfo *)GListGetHead(cs->backhist);
		if (u != NULL) {
			newstate = u->state;
			free(u->url);
			u->url = strdup(url ? url : "");
		} else {
			u = (URLInfo *)MPCGet(cs->mp, sizeof(URLInfo));
			u->url = strdup(url ? url : "");
			GListAddHead(cs->backhist, u);
		}
	} else if (cs->action == StackHomeAction) {
		StackClearForward(cs);
		u = (URLInfo *)GListGetTail(cs->backhist);
		if (u != NULL)
			newstate = u->state;
		while ((cur = (URLInfo *)GListPop(cs->backhist)) != NULL) {
			free(cur->url);
			cur->url = NULL;
		}
		u = (URLInfo *)MPCGet(cs->mp, sizeof(URLInfo));
		u->url = strdup(url ? url : "");
		u->state = newstate;
		GListAddHead(cs->backhist, u);
	} else {
		/* StackNewAction: save scroll state on current entry & clear forward stack */
		if ((cur = (URLInfo *)GListGetHead(cs->backhist)) != NULL)
			cur->state = curstate;
		StackClearForward(cs);

		u = (URLInfo *)MPCGet(cs->mp, sizeof(URLInfo));
		u->url = strdup(url ? url : "");
		u->state = NULL;
		GListAddHead(cs->backhist, u);
	}

	if ((cs->wn = RenderCreate(cs->wc, cs->wd,
		cs->wp, rh, NULL, NULL, u->state,
		cs->rap, cs->rapc)) == NULL) {
		DownloadOpen(cs->wc->cres, wr);
		SinkDestroy(wp);
		StackSyncNavUI(cs, false);
		return(-1);
	}

	if (cs->toplevel && cs->wc && cs->wc->hover_url) {
		free(cs->wc->hover_url);
		cs->wc->hover_url = NULL;
	}

	if (cs->toplevel) HeadPrintURL(cs->wc, url);
	StackSyncNavUI(cs, true);

	return(0);
}

char *StackGetCurrentURL(BowStack cs) {
	URLInfo *u;

	if ((u = (URLInfo *)GListGetHead(cs->backhist)) == NULL) return(NULL);
	return(u->url);
}

static void StackOp(BowStack cs, BowRequest *wr, StackOpAction action) {
	BowSinkHooks hooks;

	if (wr == NULL) {
		HeadPrintMessage(cs->wc, "Invalid URL");
		return;
	}

	StackCancel(cs);
	if (cs->pending != NULL) {
		SinkDestroy(cs->pending);
		cs->pending = NULL;
	}

	cs->action = action;

	memset(&hooks, 0, sizeof(hooks));
	hooks.init = StackSinkInit;
	hooks.add = StackSinkAdd;
	hooks.end = StackSinkEnd;
	hooks.message = StackSinkMessage;

	/* First, pick all of the contents we can deal with directly */
	RequestAddRegexContent(cs->wc->cres, wr, "*/*");
	/* Add whatever we can get onto the end */
	RequestAddContent(wr, "*/*");

	if (wr->url != NULL && cs->wc->cres->logfp != NULL) {
		fprintf(cs->wc->cres->logfp, "%s\n", wr->url);
	}

	cs->pending = SinkCreate(cs->wc->cres, wr);
	if (cs->pending != NULL) {
		SinkSetHooks(cs->pending, &hooks, cs);
		StackSyncNavUI(cs, true);
	}
}

BowStack StackCreateToplevel(BowContext wc, Widget widget) {
	BowStack cs;
	MemPool mp;

	mp = MPCreate();
	cs = (BowStack)MPCGet(mp, sizeof(struct BowStackP));
	cs->wc = wc;
	cs->mp = mp;
	cs->tmp = MPCreate();
	cs->backhist = GListCreateX(mp);
	cs->forwhist = GListCreateX(mp);
	cs->rap = StackRenderAction;
	cs->rapc = cs;

	GListAddHead(wc->cres->stacks, cs);

	cs->wd = GUICreateToplevel(wc, widget, StackGUIResize, cs);

	cs->toplevel = true;

	return(cs);
}

BowStack StackCreate(BowStack parent, int x, int y, unsigned int width,
	unsigned int height, BowRenderActionProc rap, void *rapc) {
	BowStack cs;
	MemPool mp;

	mp = MPCreate();
	cs = (BowStack)MPCGet(mp, sizeof(struct BowStackP));
	cs->parent = parent;
	cs->wc = parent->wc;
	cs->mp = mp;
	cs->tmp = MPCreate();
	cs->backhist = GListCreateX(mp);
	cs->forwhist = GListCreateX(mp);
	cs->rap = StackRenderAction;
	cs->rapc = cs;
	GListAddHead(parent->wc->cres->stacks, cs);

	cs->wd = GUICreate(parent->wc, parent->wd, StackGUIResize, cs);
	GUISetInitialDimensions(cs->wd, width, height);
	GUIMap(cs->wd, x, y);

	return(cs);
}

BowRender StackToRender(BowStack cs) {
	return(cs->wn);
}


BowGUI StackToGUI(BowStack cs) {
	return(cs->wd);
}

void StackSetRender(BowStack cs, BowRenderHooks *rh) {
	cs->rh = rh;
}

void StackDestroy(BowStack cs) {
	URLInfo *u;
	if (cs->backhist) {
		while ((u = (URLInfo *)GListPop(cs->backhist)) != NULL)
			free(u->url);
	}
	if (cs->forwhist) {
		while ((u = (URLInfo *)GListPop(cs->forwhist)) != NULL)
			free(u->url);
	}
	if (cs->pending != NULL) SinkDestroy(cs->pending);
	if (cs->wp != NULL) SinkDestroy(cs->wp);
	if (cs->wn != NULL) RenderDestroy(cs->wn);
	if (cs->wd != NULL) GUIDestroy(cs->wd);
	if (cs->tmp != NULL) MPDestroy(cs->tmp);
	GListRemoveItem(cs->wc->cres->stacks, cs);
	MPDestroy(cs->mp);
}

BowStack StackFromGUI(BowContext wc, BowGUI wd) {
	BowStack cs;

	for (cs = (BowStack)GListGetHead(wc->cres->stacks); cs != NULL;
		cs = (BowStack)GListGetNext(wc->cres->stacks)) {
		if (cs->wd == wd) return(cs);
	}

	return(NULL);
}

BowStack StackGetParent(BowStack cs) {
	return(cs->parent);
}
