/*
 * render.c
 *
 * Copyright (c) 1995-1997, John Kilburg <john@cs.unlv.edu>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 */


#include <X11/IntrinsicP.h>
#include <X11/StringDefs.h>
#include "BowP.h"

struct BowRenderP {
	MemPool            mp;	/* memory pool */
	BowRenderHooks rh;		/* renderer hooks */
	BowRenderHooks orh;		/* override renderer hooks */
	void *rc;				/* renderer context */
	void *orc;				/* override renderer context */
	BowContext     wc;
	BowGUI         wd;
	BowSink        wp;
	BowRenderActionProc rap;	/* kludge */
	void *rapc;					/* kludge context */
};

/*
 * RenderDestroy
 */
void RenderDestroy(BowRender wn) {
	if (wn->rh.destroy != NULL)
		CMethod(wn->rh.destroy)(wn->rc);
	MPDestroy(wn->mp);
}

/*
 * RenderAdd
 */
void RenderAdd(BowRender wn) {
	if (wn->rh.add != NULL)
		CMethod(wn->rh.add)(wn->rc);
}

/*
 * RenderEnd
 */
void RenderEnd(BowRender wn) {
	if (wn->rh.end != NULL)
		CMethod(wn->rh.end)(wn->rc);
}

/*
 * RenderQuery
 */
char *RenderQuery(BowRender wn, char *key) {
	if (wn && wn->rh.query != NULL) {
		return(CMethodBytePtr(wn->rh.query)(wn->rc, key));
	}
	return(NULL);
}

/*
 * RenderSearch
 */
int RenderSearch(BowRender wn, char *key, int mode) {
	if (wn->rh.search != NULL) {
		return(CMethodInt(wn->rh.search)(wn->rc, key, mode));
	}
	return(-1);
}

/*
 * RenderCancel
 */
void RenderCancel(BowRender wn) {
	if (wn->rh.cancel != NULL) {
		CMethodVoid(wn->rh.cancel)(wn->rc);
	}
}

/*
 * RenderCreate
 */
BowRender RenderCreate(BowContext wc, BowGUI wd, BowSink wp, BowRenderHooks *rh, BowRenderHooks *orh,
	void *orc, void *state, BowRenderActionProc rap, void *rapc) {
	BowRender wn;
	MemPool mp;

	myassert(rh->init != NULL, "Callback is NULL.");
	myassert(rh->add != NULL, "Callback is NULL.");
	myassert(rh->end != NULL, "Callback is NULL.");
	myassert(rh->destroy != NULL, "Callback is NULL.");
	myassert(rh->expose != NULL, "Callback is NULL.");
	myassert(rh->cancel != NULL, "Callback is NULL.");

	mp = MPCreate();
	wn = (BowRender)MPCGet(mp, sizeof(struct BowRenderP));
	wn->mp = mp;
	wn->wc = wc;
	wn->wd = wd;
	wn->wp = wp;
	wn->orc = orc;

	wn->rap = rap;
	wn->rapc = rapc;

	memcpy(&(wn->rh), rh, sizeof(BowRenderHooks));
	if (orh != NULL) memcpy(&(wn->orh), orh, sizeof(BowRenderHooks));

	if ((wn->rc =
		CMethodVoidPtr(rh->init)(wn, rh->class_context, state)) == NULL) {
		MPDestroy(wn->mp);
		return(NULL);
	}

	GUIAddRender(wd, wn);

	return(wn);
}

void *RenderGetState(BowRender wn) {
	if (wn->rh.getstate != NULL) {
		return(CMethodVoidPtr(wn->rh.getstate)(wn->rc));
	}
	return(NULL);
}

void RenderAction(BowRender wn, BowRequest *wr, char *action) {
	if (wn->rap == NULL) {
		if (strcmp("download", action) == 0) DownloadOpen(wn->wc->cres, wr);
		else if (strcmp("external", action) == 0) ViewOpen(wn->wc->cres, wr);
		else fprintf(stderr, "Action cannot be taken.  Bug.\n");
	} else {
		CMethod(wn->rap)(wn->rapc, wn, wr, action);
	}
}

BowGUI RenderToGUI(BowRender wn) {
	return(wn->wd);
}

BowSink RenderToSink(BowRender wn) {
	return(wn->wp);
}

BowContext RenderToContext(BowRender wn) {
	return(wn->wc);
}

void RenderSendMessage(BowRender wn, char *message) {
	HeadPrintMessage(wn->wc, message);
}

void RenderExpose(BowRender wn, int x, int y, unsigned int width, unsigned int height) {
	if (wn->rh.expose != NULL) {
		CMethodBool(wn->rh.expose)(wn->rc, x, y, width, height);
	}
}

void RenderSelect(BowRender wn, int x, int y, char *action) {
	if (wn->orc != NULL && wn->orh.select != NULL) {
		CMethodBool(wn->orh.select)(wn->orc, x, y, action);
	} else if (wn->rh.select != NULL) {
		CMethodBool(wn->rh.select)(wn->rc, x, y, action);
	}
}

void RenderMotion(BowRender wn, int x, int y) {
	if (wn->orc != NULL && wn->orh.motion != NULL) {
		CMethodBool(wn->orh.motion)(wn->orc, x, y);
	}
	if (wn->rh.motion != NULL) {
		CMethodBool(wn->rh.motion)(wn->rc, x, y);
	}
}

char *RenderGetTextRange(BowRender wn, int x1, int y1, int x2, int y2, bool select_all) {
	if (wn != NULL && wn->rh.get_text_range != NULL) {
		return (wn->rh.get_text_range)(wn->rc, x1, y1, x2, y2, select_all);
	}
	return NULL;
}

void RenderPasteText(BowRender wn, const char *text) {
	if (wn != NULL && wn->rh.paste_text != NULL) {
		(wn->rh.paste_text)(wn->rc, text);
	}
}


/*
 * RenderToResources
 */
BowResources RenderToResources(BowRender wn) {
	return(wn->wc->cres);
}
