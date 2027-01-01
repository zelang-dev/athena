/*
 * inline.c
 *
 * libhtml5 - HTML->X renderer
 */

#ifndef _GNU_SOURCE
#	define _GNU_SOURCE
#endif

#include <stdio.h>


#include "html.h"
#include "../bow/javascriptP.h"

struct HTMLInlineP {
	HTMLInfo li;

	BowGUI wd;
	BowSink wp;
	BowRender wn;
	HTMLInlineInfo ii;

	bool setupcalled;

	HTMLBox box;

	unsigned int width, height, border;
	unsigned int vspace, hspace;
	HTMLAttribID align;
	char *mapurl;
	bool ismap;
	HTMLEnv env;
	bool delayed;

	BowRenderHooks orh;
	void *rc;
};

typedef struct {
	HTMLInfo     li;
	HTMLBox      box;
	unsigned int width;
	unsigned int height;
	Pixmap       pixmap;
	Picture      picture;
	GC           gc;
} HTMLCanvasData;

/* track active canvas box so 2D context can draw at 60fps */
static HTMLCanvasData *g_active_canvas = NULL;

static int ImgInit(BowSink, void *);
static void ImgAdd(void *);
static void ImgEnd(void *);
static void ImgMessage(void *, char *);

static void DestroyInline(HTMLInfo, HTMLBox);
static bool InlineSelectCallback(void *, int, int, char *);
static bool InlineMotionCallback(void *, int, int);

void InlineResizeCallback(BowGUI, void *, unsigned int, unsigned int);

static void InlineContinue(HTMLInline);

static void SetupInline(HTMLInfo, HTMLBox);
static void AddInline(HTMLInline);

static void HandleInlineReload(HTMLInfo, BowRequest *);

static void InlineContinue(HTMLInline isp){
	if (isp->delayed) {
		isp->delayed = false;
		HTMLContinueLayout(isp->li);
	}
	return;
}

static void SetupInline(HTMLInfo li, HTMLBox box) {
	HTMLInline isp = (HTMLInline)box->closure;

	isp->setupcalled = true;
	if (isp->wd != NULL) {
		GUIMap(isp->wd, box->x + isp->hspace, box->y + isp->vspace);
	}
}

static void DestroyInline(HTMLInfo li, HTMLBox box) {
	HTMLInline isp = (HTMLInline)box->closure;

	if (isp->wn != NULL) {
		RenderDestroy(isp->wn);
		isp->wn = NULL;
	}
	if (isp->wp != NULL) {
		SinkSetHooks(isp->wp, NULL, NULL);
		isp->wp = NULL;
	}
	if (isp->wd != NULL) {
		GUIDestroy(isp->wd);
		isp->wd = NULL;
	}
}

static void AddInline(HTMLInline isp) {
	HTMLBox box;

	isp->box = box = HTMLCreateBox(isp->li, isp->env);

	if (isp->align == ATTRIB_MIDDLE) box->baseline = isp->height / 2;
	else if (isp->align == ATTRIB_TOP) box->baseline = 0;
	else if (isp->align == ATTRIB_LEFT) HTMLSetB(box, BOX_FLOAT_LEFT);
	else if (isp->align == ATTRIB_RIGHT) HTMLSetB(box, BOX_FLOAT_RIGHT);
	else box->baseline = isp->height;

	box->setup = SetupInline;
	box->destroy = DestroyInline;
	box->width = isp->width + isp->hspace * 2;
	box->height = isp->height + isp->vspace * 2;
	box->closure = isp;

	HTMLEnvAddBox(isp->li, isp->env, box);
}

void InlineResizeCallback(BowGUI wd, void *closure, unsigned int width, unsigned int height) {
	HTMLInline isp = (HTMLInline)closure;

	if (isp->box == NULL) {
		isp->width = width;
		isp->height = height;
		if (isp->li && isp->li->delayed > 0) {
			AddInline(isp);
			InlineContinue(isp);
		} else {
			isp->delayed = false;
			if (isp->li && !isp->li->is_repainting) {
				HTMLScheduleRepaintFromDOM(isp->li);
			}
		}
	}
}

static bool InlineSelectCallback(void *closure, int x, int y, char *action) {
	HTMLInline isp = (HTMLInline)closure;
	HTMLAnchor a;
	GList list;
	char *url;

	myassert(isp->box != NULL, "MouseCallback: box == NULL");

	if (isp->mapurl != NULL) {
		if ((url = HTMLFindMapURL(isp->li, isp->mapurl, x, y)) != NULL) {
			HTMLLoadURL(isp->li, NULL, url, action);
			return(true);
		}
	}

	list = isp->li->alist;
	for (a = (HTMLAnchor)GListGetHead(list); a != NULL;
		a = (HTMLAnchor)GListGetNext(list)) {
		if (a->box == isp->box) {
			HTMLLoadAnchor(isp->li, a, x, y, action, isp->ismap);
			return(true);
		}
	}

	return(true);
}

static bool InlineMotionCallback(void *closure, int x, int y) {
	HTMLInline isp = (HTMLInline)closure;
	HTMLAnchor a;
	GList list;
	char *url;

	myassert(isp->box != NULL, "MotionCallback: box == NULL");

	if (isp->mapurl != NULL) {
		if ((url = HTMLFindMapURL(isp->li, isp->mapurl, x, y)) != NULL) {
			HTMLPrintURL(isp->li, url);
			return(true);
		}
	}

	isp->li->over = NULL;
	list = isp->li->alist;
	for (a = (HTMLAnchor)GListGetHead(list); a != NULL;
		a = (HTMLAnchor)GListGetNext(list)) {
		if (a->box == isp->box) {
			HTMLPrintAnchor(isp->li, a, x, y, isp->ismap);
			isp->li->over = a;
			return(true);
		}
	}

	return(true);
}

static void ImgMessage(void *closure, char *message) {
	HTMLInline isp = (HTMLInline)closure;

	if (isp->li->wn != NULL) RenderSendMessage(isp->li->wn, message);
}

static void ImgEnd(void *closure) {
	HTMLInline isp = (HTMLInline)closure;
	RenderEnd(isp->wn);
}

static void ImgAdd(void *closure) {
	HTMLInline isp = (HTMLInline)closure;
	RenderAdd(isp->wn);
}

static int ImgInit(BowSink wp, void *closure) {
	HTMLInline isp = (HTMLInline)closure;
	BowRenderHooks *rh;
	char *ctype;

	ctype = SinkGetInfo(wp, "content-type");
	if ((rh = RenderGetHooks(SinkToResources(wp), ctype)) == NULL) {
		SinkCancel(wp);
		InlineContinue(isp);
		return(-1);
	}

	isp->wd = GUICreate(isp->li->wc, isp->li->wd, InlineResizeCallback, isp);
	if (isp->width > 0 && isp->height > 0) {
		GUISetInitialDimensions(isp->wd, isp->width, isp->height);
	}
	if (isp->setupcalled) {
		GUIMap(isp->wd, isp->box->x + isp->hspace, isp->box->y + isp->vspace);
	}

	isp->wn = RenderCreate(isp->li->wc, isp->wd, isp->wp,
		rh, &(isp->orh), isp->rc, NULL,
		NULL, NULL);
	if (isp->wn == NULL) {
		SinkCancel(wp);
		return(-1);
	}

	return(0);
}

HTMLBox HTMLInlineToBox(HTMLInline is) {
	return(is->box);
}

HTMLInfo HTMLInlineToInfo(HTMLInline is) {
	return(is->li);
}

void HTMLInlineDestroy(HTMLInline is) {
}

/*
 * Normalize protocol-relative URLs ("https://wikimedia.org...") using li->burl's scheme.
 */
static char *normalize_inline_url(HTMLInfo li, char *url) {
	if (!url)
		return NULL;

	while (*url == ' ' || *url == '\t' || *url == '\r' || *url == '\n')
		url++;

	if (url[0] == '/' && url[1] == '/') {
		const char *scheme = "https:";
		size_t slen = 6;
		if (li && li->burl) {
			const char *colon = strstr(li->burl, "://");
			if (colon != NULL) {
				slen = (size_t)(colon - li->burl) + 1; /* include ':' */
				scheme = li->burl;
			}
		}
		size_t ulen = strlen(url);
		char *full = (char *)MPCGet(li->mp, slen + ulen + 1);
		memcpy(full, scheme, slen);
		memcpy(full + slen, url, ulen + 1);
		return full;
	}

	return url;
}

/*
 * Resolve image URL from src, data-src, or first entry of srcset.
 */
static char *extract_img_url(HTMLInfo li, MLElement p) {
	char *url = MLFindAttribute(p, "src");
	if (!url || !*url)
		url = MLFindAttribute(p, "data-src");

	if ((!url || !*url)) {
		char *srcset = MLFindAttribute(p, "srcset");
		if (srcset && *srcset) {
			while (*srcset == ' ' || *srcset == '\t' || *srcset == '\r' || *srcset == '\n')
				srcset++;
			size_t len = strcspn(srcset, " \t\r\n,");
			if (len > 0) {
				char *first = (char *)MPCGet(li->mp, len + 1);
				memcpy(first, srcset, len);
				first[len] = '\0';
				url = first;
			}
		}
	}

	return normalize_inline_url(li, url);
}

HTMLInline HTMLCreateInline(HTMLInfo li, HTMLEnv env, char *url,
	HTMLInlineInfo *ii, BowRenderHooks *orh, void *rc) {
	BowSinkHooks hooks;
	HTMLInline isp;
	BowRequest *wr;
	int width, height, vspace, hspace, border;

	url = normalize_inline_url(li, url);
	if (!url || (wr = RequestCreate(li->cres, url, li->burl)) == NULL) {
		return(NULL);
	}

	if (li->reload) HandleInlineReload(li, wr);

	/* Select only image content that we can deal with directly */
	if (RequestAddRegexContent(li->cres, wr, "image/*") <= 0) {
		RequestDestroy(wr);
		return(NULL);
	}

	isp = (HTMLInline)MPCGet(li->mp, sizeof(struct HTMLInlineP));
	memcpy(&(isp->ii), ii, sizeof(HTMLInlineInfo));
	isp->li = li;
	isp->env = env;
	if (orh == NULL) {
		memset(&(isp->orh), 0, sizeof(isp->orh));
		isp->orh.select = InlineSelectCallback;
		isp->orh.motion = InlineMotionCallback;
		isp->rc = isp;
	} else {
		memcpy(&(isp->orh), orh, sizeof(BowRenderHooks));
		isp->rc = rc;
	}

	if ((width = MLAttributeToInt(ii->p, "width")) < 0) isp->width = 0;
	else isp->width = width;
	if ((height = MLAttributeToInt(ii->p, "height")) < 0) isp->height = 0;
	else isp->height = height;
	if ((vspace = MLAttributeToInt(ii->p, "vspace")) < 0) isp->vspace = 0;
	else isp->vspace = vspace;
	if ((hspace = MLAttributeToInt(ii->p, "hspace")) < 0) isp->hspace = 0;
	else isp->hspace = hspace;
	if ((border = MLAttributeToInt(ii->p, "border")) < 0) isp->border = 0;
	else isp->border = border;
	isp->align = HTMLAttributeToID(ii->p, "align");
	isp->ismap = MLFindAttribute(ii->p, "ismap") != NULL ? true : false;
	{
		char *usemap = MLFindAttribute(ii->p, "usemap");
		isp->mapurl = usemap ? MPStrDup(li->mp, usemap) : NULL;
	}
	isp->ii.p = NULL;

	if (isp->width == 0 || isp->height == 0) {
		isp->delayed = true;
		HTMLDelayLayout(li);
	} else AddInline(isp);

	memset(&hooks, 0, sizeof(hooks));
	hooks.init = ImgInit;
	hooks.add = ImgAdd;
	hooks.end = ImgEnd;
	hooks.message = ImgMessage;

	if ((isp->wp = SinkCreate(li->cres, wr)) == NULL) {
		InlineContinue(isp);
	} else {
		SinkSetHooks(isp->wp, &hooks, isp);
		GListAddHead(li->sinks, isp->wp);
	}

	return(isp);
}

void HTMLImg(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *url;
	HTMLInlineInfo ii;

	if ((url = extract_img_url(li, p)) == NULL) return;

	memset(&ii, 0, sizeof(HTMLInlineInfo));
	ii.p = p;

	HTMLCreateInline(li, env, url, &ii, NULL, NULL);
}

HTMLInsertStatus HTMLImgInsert(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *url;
	BowRequest *wr;
	BowSink wp;

	if ((url = extract_img_url(li, p)) == NULL) return(HTMLInsertOK);

	if ((wr = RequestCreate(li->cres, url, li->burl)) == NULL) {
		return(HTMLInsertOK);
	}

	if (li->reload) HandleInlineReload(li, wr);

	/* Select only image content that we can deal with directly */
	if (RequestAddRegexContent(li->cres, wr, "image/*") <= 0) {
		RequestDestroy(wr);
		return(HTMLInsertOK);
	}

	if ((wp = SinkCreate(li->cres, wr)) != NULL) {
		SinkSetHooks(wp, NULL, NULL);
		GListAddHead(li->sinks, wp);
	}

	return(HTMLInsertOK);
}

static void HandleInlineReload(HTMLInfo li, BowRequest *wr) {
	char *xurl;

	for (xurl = (char *)GListGetHead(li->loads); xurl != NULL;
		xurl = (char *)GListGetNext(li->loads)) {
		if (strlen(wr->url) == strlen(xurl) && strcmp(wr->url, xurl) == 0) {
			break;
		}
	}
	if (xurl == NULL) {
		RequestReload(wr, true);
		GListAddHead(li->loads, MPStrDup(li->mp, wr->url));
	}

	return;
}

static Pixmap g_saved_canvas_pixmap = None;
static unsigned int g_saved_canvas_w = 0;
static unsigned int g_saved_canvas_h = 0;

static void DestroyCanvas(HTMLInfo li, HTMLBox box) {
	HTMLCanvasData *cd = (HTMLCanvasData *)box->closure;

	if (cd == NULL)
		return;

	if (g_active_canvas == cd)
		g_active_canvas = NULL;

	if (cd->gc != NULL) {
		XFreeGC(li->dpy, cd->gc);
		cd->gc = NULL;
	}

	if (cd->pixmap != None) {
		if (li->is_repainting) {
			if (g_saved_canvas_pixmap != None)
				XFreePixmap(li->dpy, g_saved_canvas_pixmap);
			g_saved_canvas_pixmap = cd->pixmap;
			g_saved_canvas_w = cd->width;
			g_saved_canvas_h = cd->height;
		} else {
			XFreePixmap(li->dpy, cd->pixmap);
		}
		cd->pixmap = None;
	}

	if (cd->picture != None) {
		XRenderFreePicture(li->dpy, cd->picture);
		cd->picture = None;
	}
}

static void RenderCanvas(HTMLInfo li, HTMLBox box, Region r) {
	HTMLCanvasData *cd = (HTMLCanvasData *)box->closure;
	int screen;

	(void)r;
	if (cd == NULL || li->dpy == NULL || li->win == None)
		return;

	if (cd->pixmap != None) {
		XCopyArea(li->dpy, cd->pixmap, li->win, li->gc,
			0, 0, cd->width, cd->height, box->x, box->y);
	}

	/* Draw 1px border so the canvas box is visible */
	screen = DefaultScreen(li->dpy);
	XSetForeground(li->dpy, li->gc, BlackPixel(li->dpy, screen));
	if (cd->width > 1 && cd->height > 1) {
		XDrawRectangle(li->dpy, li->win, li->gc,
			box->x, box->y, cd->width - 1, cd->height - 1);
	}
	XSetForeground(li->dpy, li->gc, li->fg);
}

static bool canvas_is_centered_block(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *style = MLFindAttribute(p, "style");
	char *id = MLFindAttribute(p, "id");

	/* Check inline style */
	if (style) {
		if (strstr(style, "auto") != NULL &&
			(strstr(style, "margin") != NULL)) {
			return true;
		}
	}

	/* Check CSS rules for #canvas or canvas */
	if (li->css != NULL) {
		char *disp = CSSFindProperty(li->css, li->selectors, "display");
		char *ml = CSSFindProperty(li->css, li->selectors, "margin-left");
		char *mr = CSSFindProperty(li->css, li->selectors, "margin-right");
		char *m = CSSFindProperty(li->css, li->selectors, "margin");

		bool is_block = (disp && strcasecmp(disp, "block") == 0);
		bool auto_margin =
			(ml && strcasecmp(ml, "auto") == 0 && mr && strcasecmp(mr, "auto") == 0) ||
			(m && strstr(m, "auto") != NULL);

		if (is_block && auto_margin)
			return true;
	}

	/* Fallback: #canvas in style.css uses display: block; margin: 0 auto */
	if (id && strcmp(id, "canvas") == 0 && li->css != NULL) {
		return true;
	}

	return false;
}

void HTMLCanvas(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLCanvasData *cd;
	HTMLBox box;
	int w, h;
	int screen;

	w = MLAttributeToInt(p, "width");
	if (w <= 0) w = 300; /* HTML5 default width */

	h = MLAttributeToInt(p, "height");
	if (h <= 0) h = 150; /* HTML5 default height */

	cd = (HTMLCanvasData *)MPCGet(li->mp, sizeof(HTMLCanvasData));
	cd->li = li;
	cd->width = (unsigned int)w;
	cd->height = (unsigned int)h;
	g_active_canvas = cd;

	screen = DefaultScreen(li->dpy);
	cd->pixmap = XCreatePixmap(li->dpy, li->win,
		cd->width, cd->height,
		DefaultDepth(li->dpy, screen));
	cd->gc = XCreateGC(li->dpy, cd->pixmap, 0, NULL);
	{
		XWindowAttributes xwa;
		XGetWindowAttributes(li->dpy, li->win, &xwa);
		XRenderPictFormat *fmt = XRenderFindVisualFormat(li->dpy, xwa.visual);
		if (fmt) {
			XRenderPictureAttributes pa;
			pa.poly_edge = PolyEdgeSmooth;
			pa.poly_mode = PolyModeImprecise;
			cd->picture = XRenderCreatePicture(li->dpy, cd->pixmap, fmt,
				CPPolyEdge | CPPolyMode, &pa);
		}
	}

	if (li->is_repainting && g_saved_canvas_pixmap != None &&
		g_saved_canvas_w == cd->width && g_saved_canvas_h == cd->height) {
		XCopyArea(li->dpy, g_saved_canvas_pixmap, cd->pixmap, cd->gc,
			0, 0, cd->width, cd->height, 0, 0);
		XFreePixmap(li->dpy, g_saved_canvas_pixmap);
		g_saved_canvas_pixmap = None;
	} else {
		if (g_saved_canvas_pixmap != None) {
			XFreePixmap(li->dpy, g_saved_canvas_pixmap);
			g_saved_canvas_pixmap = None;
		}
		XSetForeground(li->dpy, cd->gc, WhitePixel(li->dpy, screen));
		XFillRectangle(li->dpy, cd->pixmap, cd->gc, 0, 0, cd->width, cd->height);
		qjs_canvas_consume_prelayout(li->dpy, cd->pixmap, cd->gc, cd->width, cd->height);
	}

	bool centered = canvas_is_centered_block(li, env, p);

	box = HTMLCreateBox(li, env);
	cd->box = box;
	box->width = cd->width;
	box->height = cd->height;
	box->baseline = cd->height;
	box->render = RenderCanvas;
	box->destroy = DestroyCanvas;
	box->closure = cd;
	if (centered) {
		HTMLAddLineBreak(li, env);
		env->ff = FLOW_CENTER_JUSTIFY;
	}

	HTMLEnvAddBox(li, env, box);
	if (centered) {
		HTMLAddLineBreak(li, env);
	}

	qjs_canvas_set(li->dpy, li->win, cd->pixmap, li->widget, cd->gc, cd->width, cd->height);
}

void HTMLCanvasResize(int w, int h) {
	HTMLCanvasData *cd = g_active_canvas;
	HTMLInfo li;
	int screen;

	if (cd == NULL || cd->li == NULL || w <= 0 || h <= 0)
		return;

	if ((int)cd->width == w && (int)cd->height == h)
		return;

	li = cd->li;
	screen = DefaultScreen(li->dpy);

	if (cd->picture != None) {
		XRenderFreePicture(li->dpy, cd->picture);
		cd->picture = None;
	}

	if (cd->pixmap != None)
		XFreePixmap(li->dpy, cd->pixmap);

	cd->width = (unsigned int)w;
	cd->height = (unsigned int)h;
	cd->pixmap = XCreatePixmap(li->dpy, li->win, cd->width, cd->height,
		DefaultDepth(li->dpy, screen));
	{
		XWindowAttributes xwa;
		XGetWindowAttributes(li->dpy, li->win, &xwa);
		XRenderPictFormat *fmt = XRenderFindVisualFormat(li->dpy, xwa.visual);
		if (fmt) {
			XRenderPictureAttributes pa;
			pa.poly_edge = PolyEdgeSmooth;
			pa.poly_mode = PolyModeImprecise;
			cd->picture = XRenderCreatePicture(li->dpy, cd->pixmap, fmt,
				CPPolyEdge | CPPolyMode, &pa);
		}
	}
	XSetForeground(li->dpy, cd->gc, WhitePixel(li->dpy, screen));
	XFillRectangle(li->dpy, cd->pixmap, cd->gc, 0, 0, cd->width, cd->height);

	if (cd->box != NULL) {
		cd->box->width = cd->width;
		cd->box->height = cd->height;
		cd->box->baseline = cd->height;
	}

	if (li->cres && li->cres->qjs && li->cres->qjs->canvas) {
		li->cres->qjs->canvas->buffer = cd->pixmap;
		li->cres->qjs->canvas->canvas_w = w;
		li->cres->qjs->canvas->canvas_h = h;
	}

	/* Clear old window pixels (including old 300x150 box position) before re-layout */
	if (!li->is_repainting) {
		if (li->dpy != NULL && li->win != None) {
			XClearWindow(li->dpy, li->win);
		}
		HTMLScheduleRepaintFromDOM(li);
	}
}

void HTMLCanvasFillPolygon(XPoint *pts, int npts, const char *color_str) {
	HTMLCanvasData *cd = g_active_canvas;
	unsigned long pixel;

	if (cd == NULL || cd->pixmap == None || npts < 3)
		return;

	if (cd->picture != None && npts <= 256) {
		Display *dpy = cd->li->dpy;
		XColor xc;
		uint16_t alpha = 0xFFFF;
		if (color_str && strncasecmp(color_str, "rgba(", 5) == 0) {
			int r = 0, g = 0, b = 0;
			double a = 1.0;
			if (sscanf(color_str + 5, "%d , %d , %d , %lf", &r, &g, &b, &a) == 4) {
				if (a < 0.0) a = 0.0;
				if (a > 1.0) a = 1.0;
				alpha = (uint16_t)(a * 65535.0);
				xc.red = (uint16_t)((r * 257 * alpha) / 65535);
				xc.green = (uint16_t)((g * 257 * alpha) / 65535);
				xc.blue = (uint16_t)((b * 257 * alpha) / 65535);
			}
		} else {
			if (color_str && GUIGetNamedColor(cd->li->wd, (char *)color_str, &pixel) == 0)
				xc.pixel = pixel;
			else
				xc.pixel = cd->li->fg;
			XQueryColor(dpy, DefaultColormap(dpy, DefaultScreen(dpy)), &xc);
		}
		XRenderColor col = {xc.red, xc.green, xc.blue, alpha};
		Picture brush = CreateSolidBrush(dpy, cd->pixmap, &col);
		XRenderPictFormat *a8 = XRenderFindStandardFormat(dpy, PictStandardA8);
		if (brush != None && a8) {
			XPointDouble dpts[256];
			int i;
			for (i = 0; i < npts; i++) {
				dpts[i].x = (double)pts[i].x;
				dpts[i].y = (double)pts[i].y;
			}
			XRenderCompositeDoublePoly(dpy, PictOpOver, brush, cd->picture,
				a8, 0, 0, 0, 0, dpts, npts, WindingRule);
			XRenderFreePicture(dpy, brush);
			return;
		}
		if (brush != None) XRenderFreePicture(dpy, brush);
	}

	if (color_str && GUIGetNamedColor(cd->li->wd, (char *)color_str, &pixel) == 0)
		XSetForeground(cd->li->dpy, cd->gc, pixel);
	else
		XSetForeground(cd->li->dpy, cd->gc, cd->li->fg);

	XFillPolygon(cd->li->dpy, cd->pixmap, cd->gc, pts, npts, Complex, CoordModeOrigin);
}

void HTMLCanvasClearRect(int x, int y, int w, int h) {
	HTMLCanvasData *cd = g_active_canvas;
	int screen;

	if (cd == NULL || cd->pixmap == None)
		return;
	screen = DefaultScreen(cd->li->dpy);
	XSetForeground(cd->li->dpy, cd->gc, WhitePixel(cd->li->dpy, screen));
	XFillRectangle(cd->li->dpy, cd->pixmap, cd->gc, x, y, w, h);
}

void HTMLCanvasStrokeSegments(XSegment *segs, int nsegs, const char *color_str) {
	HTMLCanvasData *cd = g_active_canvas;
	unsigned long pixel;

	if (cd == NULL || cd->pixmap == None || nsegs <= 0)
		return;

	if (color_str && GUIGetNamedColor(cd->li->wd, (char *)color_str, &pixel) == 0)
		XSetForeground(cd->li->dpy, cd->gc, pixel);
	else
		XSetForeground(cd->li->dpy, cd->gc, cd->li->fg);

	XDrawSegments(cd->li->dpy, cd->pixmap, cd->gc, segs, nsegs);
}

void HTMLCanvasFlush(void) {
	HTMLCanvasData *cd = g_active_canvas;
	int screen;

	if (cd == NULL || cd->pixmap == None || cd->box == NULL)
		return;

	/* Fast blit directly to window without re-parsing HTML */
	XCopyArea(cd->li->dpy, cd->pixmap, cd->li->win, cd->li->gc,
		0, 0, cd->width, cd->height, cd->box->x, cd->box->y);

	/* Keep 1px border visible across animation frames */
	screen = DefaultScreen(cd->li->dpy);
	XSetForeground(cd->li->dpy, cd->li->gc, BlackPixel(cd->li->dpy, screen));
	if (cd->width > 1 && cd->height > 1) {
		XDrawRectangle(cd->li->dpy, cd->li->win, cd->li->gc,
			cd->box->x, cd->box->y, cd->width - 1, cd->height - 1);
	}
	XSetForeground(cd->li->dpy, cd->li->gc, cd->li->fg);

	XFlush(cd->li->dpy);
}

void HTMLCanvasGetBounds(int *x, int *y, int *w, int *h) {
	if (g_active_canvas && g_active_canvas->box) {
		if (x) *x = g_active_canvas->box->x;
		if (y) *y = g_active_canvas->box->y;
		if (w) *w = (int)g_active_canvas->width;
		if (h) *h = (int)g_active_canvas->height;
	} else {
		if (x) *x = 0;
		if (y) *y = 0;
		if (w) *w = 300;
		if (h) *h = 150;
	}
}

void HTMLCanvasIgnoreData(HTMLInfo li, HTMLEnv env, MLElement p) {
	(void)li;
	(void)env;
	(void)p;
	/* HTML5: ignore fallback content inside <canvas> when canvas is supported */
}

typedef struct {
	Pixmap       pixmap;
	Picture      src_pic;
	Picture      dst_pic;
	unsigned int width;
	unsigned int height;
} HTMLSVGData;

static void DestroyInlineSVG(HTMLInfo li, HTMLBox box) {
	HTMLSVGData *sd = (HTMLSVGData *)box->closure;
	if (sd && li && li->dpy) {
		if (sd->src_pic != None) {
			XRenderFreePicture(li->dpy, sd->src_pic);
			sd->src_pic = None;
		}
		if (sd->dst_pic != None) {
			XRenderFreePicture(li->dpy, sd->dst_pic);
			sd->dst_pic = None;
		}
		if (sd->pixmap != None) {
			XFreePixmap(li->dpy, sd->pixmap);
			sd->pixmap = None;
		}
	}
}

static void RenderInlineSVG(HTMLInfo li, HTMLBox box, Region r) {
	HTMLSVGData *sd = (HTMLSVGData *)box->closure;
	(void)r;
	if (!sd || sd->src_pic == None || !li || !li->dpy || li->win == None)
		return;

	if (sd->dst_pic == None) {
		XWindowAttributes xwa;
		XGetWindowAttributes(li->dpy, li->win, &xwa);
		XRenderPictFormat *wfmt = XRenderFindVisualFormat(li->dpy, xwa.visual);
		if (wfmt)
			sd->dst_pic = XRenderCreatePicture(li->dpy, li->win, wfmt, 0, NULL);
	}
	if (sd->dst_pic != None) {
		XRenderComposite(li->dpy, PictOpOver, sd->src_pic, None, sd->dst_pic,
			0, 0, 0, 0, box->x, box->y, sd->width, sd->height);
	}
}

void HTMLSvgData(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *text = NULL;
	size_t len = 0;
	int w = 0, h = 0;
	unsigned char *rgba;

	MLGetText(p, &text, &len);
	if (!text || len == 0)
		return;

	char *buf = calloc(1, len + 1);
	memcpy(buf, text, len);
	rgba = memory_nsvg((unsigned char *)buf, (int)len, &w, &h);
	free(buf);
	if (!rgba || w <= 0 || h <= 0) {
		free(rgba);
		return;
	}

	XRenderPictFormat *argb_fmt = XRenderFindStandardFormat(li->dpy, PictStandardARGB32);
	if (!argb_fmt) {
		free(rgba);
		return;
	}

	size_t npixels = (size_t)w * (size_t)h;
	uint32_t *premul = (uint32_t *)malloc(npixels * sizeof(uint32_t));
	if (!premul) {
		free(rgba);
		return;
	}

	size_t i;
	for (i = 0; i < npixels; i++) {
		uint32_t r = rgba[i * 4 + 0];
		uint32_t g = rgba[i * 4 + 1];
		uint32_t b = rgba[i * 4 + 2];
		uint32_t a = rgba[i * 4 + 3];
		if (a == 0) premul[i] = 0;
		else if (a == 255) premul[i] = (0xFFU << 24) | (r << 16) | (g << 8) | b;
		else premul[i] = (a << 24) | (((r * a + 127U) / 255U) << 16) |
			(((g * a + 127U) / 255U) << 8) | ((b * a + 127U) / 255U);
	}
	free(rgba);

	int screen = DefaultScreen(li->dpy);
	XVisualInfo vinfo;
	Visual *vis = DefaultVisual(li->dpy, screen);
	if (XMatchVisualInfo(li->dpy, screen, 32, TrueColor, &vinfo))
		vis = vinfo.visual;

	Pixmap pm = XCreatePixmap(li->dpy, RootWindow(li->dpy, screen), (unsigned int)w, (unsigned int)h, 32);
	XImage *xi = XCreateImage(li->dpy, vis, 32, ZPixmap, 0,
		(char *)premul, (unsigned int)w, (unsigned int)h, 32, 0);
	if (!xi) {
		free(premul);
		XFreePixmap(li->dpy, pm);
		return;
	}

	GC gc = XCreateGC(li->dpy, pm, 0, NULL);
	XPutImage(li->dpy, pm, gc, xi, 0, 0, 0, 0, (unsigned int)w, (unsigned int)h);
	XFreeGC(li->dpy, gc);
	XDestroyImage(xi);

	HTMLSVGData *sd = (HTMLSVGData *)MPCGet(li->mp, sizeof(HTMLSVGData));
	sd->pixmap = pm;
	sd->src_pic = XRenderCreatePicture(li->dpy, pm, argb_fmt, 0, NULL);
	sd->dst_pic = None;
	sd->width = (unsigned int)w;
	sd->height = (unsigned int)h;

	HTMLBox box = HTMLCreateBox(li, env);
	box->width = sd->width;
	box->height = sd->height;
	box->baseline = sd->height;
	box->render = RenderInlineSVG;
	box->destroy = DestroyInlineSVG;
	box->closure = sd;

	HTMLEnvAddBox(li, env, box);
}

typedef struct {
	HTMLInfo     li;
	HTMLBox      box;
	ats_t        video_ui;
	char *src;
	unsigned int width;
	unsigned int height;
	bool         has_explicit_w;
	bool         has_explicit_h;
	bool         autoplay;
	bool         loop;
	bool         muted;
	bool         controls;
	bool         initialized;
} HTMLVideoData;

/* Preserves active playback across HTMLRepaintFromDOM cycles */
static HTMLVideoData *g_saved_video = NULL;
static HTMLVideoData *g_current_video = NULL;

static void SetupVideoBox(HTMLInfo li, HTMLBox box) {
	HTMLVideoData *vd = (HTMLVideoData *)box->closure;
	if (!vd || !vd->video_ui.av.media_area)
		return;

	Widget w = vd->video_ui.av.media_area;
	if (!XtIsRealized(w))
		XtRealizeWidget(w);

	XtMoveWidget(w, (Position)box->x, (Position)box->y);
	XtResizeWidget(w, (Dimension)vd->width, (Dimension)vd->height, 0);
	XtMapWidget(w);

	vd->video_ui.av.win = XtWindow(w);
	if (!vd->video_ui.av.gc && vd->video_ui.av.win) {
		vd->video_ui.av.gc = XCreateGC(vd->video_ui.av.display, vd->video_ui.av.win, 0, NULL);
	}
}

static void DestroyVideoBox(HTMLInfo li, HTMLBox box) {
	HTMLVideoData *vd = (HTMLVideoData *)box->closure;
	if (!vd)
		return;

	if (g_current_video == vd)
		g_current_video = NULL;

	/* During DOM repaint, detach live playback so it survives into HTMLVideoBegin */
	if (li && li->is_repainting && vd->initialized) {
		if (g_saved_video != NULL) {
			ats_video_shutdown(&g_saved_video->video_ui.av);
			if (g_saved_video->video_ui.av.media_area)
				XtDestroyWidget(g_saved_video->video_ui.av.media_area);
			free(g_saved_video->src);
			free(g_saved_video);
		}
		g_saved_video = vd;
		return;
	}

	ats_video_shutdown(&vd->video_ui.av);
	if (vd->video_ui.av.media_area) {
		XtDestroyWidget(vd->video_ui.av.media_area);
		vd->video_ui.av.media_area = NULL;
	}
	free(vd->src);
	free(vd);
}

void HTMLVideoSource(HTMLInfo li, HTMLEnv env, MLElement p) {
	(void)env;
	if (!g_current_video || g_current_video->src != NULL)
		return;

	char *src = MLFindAttribute(p, "src");
	if (src && *src) {
		char *norm = normalize_inline_url(li, src);
		if (norm)
			g_current_video->src = strdup(norm);
	}
}

void HTMLVideoFillData(HTMLInfo li, HTMLEnv env, MLElement p) {
	(void)li; (void)env; (void)p;
	/* Ignore fallback text inside <video>...</video> when video is supported */
}

void HTMLVideoBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLVideoData *vd = NULL;
	int w = MLAttributeToInt(p, "width");
	int h = MLAttributeToInt(p, "height");
	char *raw_src = MLFindAttribute(p, "src");
	char *norm_src = raw_src ? normalize_inline_url(li, raw_src) : NULL;

	/* Reuse live video instance if we are inside HTMLRepaintFromDOM */
	if (li->is_repainting && g_saved_video != NULL) {
		vd = g_saved_video;
		g_saved_video = NULL;
		vd->li = li;
		if (w > 0) { vd->width = (unsigned int)w; vd->has_explicit_w = true; }
		if (h > 0) { vd->height = (unsigned int)h; vd->has_explicit_h = true; }
	} else {
		if (g_saved_video != NULL) {
			ats_video_shutdown(&g_saved_video->video_ui.av);
			if (g_saved_video->video_ui.av.media_area)
				XtDestroyWidget(g_saved_video->video_ui.av.media_area);
			free(g_saved_video->src);
			free(g_saved_video);
			g_saved_video = NULL;
		}

		vd = (HTMLVideoData *)calloc(1, sizeof(HTMLVideoData));
		vd->li = li;
		vd->has_explicit_w = (w > 0);
		vd->has_explicit_h = (h > 0);
		vd->width = (w > 0) ? (unsigned int)w : 300;
		vd->height = (h > 0) ? (unsigned int)h : 150;
		vd->autoplay = (MLFindAttribute(p, "autoplay") != NULL);
		vd->loop = (MLFindAttribute(p, "loop") != NULL);
		vd->muted = (MLFindAttribute(p, "muted") != NULL);
		vd->controls = (MLFindAttribute(p, "controls") != NULL);
		if (norm_src && *norm_src)
			vd->src = strdup(norm_src);
	}

	g_current_video = vd;
	env->closure = vd;
}

void HTMLVideoEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLVideoData *vd = (HTMLVideoData *)env->closure;
	g_current_video = NULL;

	if (!vd)
		return;

	/* Initialize FFmpeg + ALSA + Athena child widget if not already running */
	if (!vd->initialized && vd->src && *vd->src && li->widget) {
		ats_video_opts opts = {0};
		opts.width = vd->has_explicit_w ? (int)vd->width : 0;
		opts.height = vd->has_explicit_h ? (int)vd->height : 0;
		opts.autoplay = vd->autoplay;
		opts.loop = vd->loop;
		opts.muted = vd->muted;
		opts.controls = vd->controls;
		opts.embedded_in_dom = true;

		if (ats_webvideo_set(&vd->video_ui, li->widget, vd->src, &opts)) {
			vd->initialized = true;
			if (!vd->has_explicit_w && vd->video_ui.av.canvas_w > 0)
				vd->width = (unsigned int)vd->video_ui.av.canvas_w;
			if (!vd->has_explicit_h && vd->video_ui.av.canvas_h > 0)
				vd->height = (unsigned int)vd->video_ui.av.canvas_h;
		}
	}

	HTMLBox box = HTMLCreateBox(li, env);
	vd->box = box;
	box->width = vd->width;
	box->height = vd->height;
	box->baseline = vd->height;
	box->setup = SetupVideoBox;
	box->destroy = DestroyVideoBox;
	box->closure = vd;

	HTMLEnvAddBox(li, env, box);
	dom_tagged(p, box, "id");
}

ats_video_info *HTMLVideoGetInfo(HTMLBox box) {
	if (box && box->closure) {
		HTMLVideoData *vd = (HTMLVideoData *)box->closure;
		if (vd)
			return &vd->video_ui.av;
	}

	return NULL;
}

void HTMLVideoSetCallbacks(HTMLBox box, void *userdata,
	_html5_cb on_meta, _html5_cb on_time, _html5_cb on_play,
	_html5_cb on_pause, _html5_cb on_ended, _html5_cb on_vol) {
	if (box && box->closure) {
		HTMLVideoData *vd = (HTMLVideoData *)box->closure;
		if (vd) {
			vd->video_ui.av.user_data = userdata;
			vd->video_ui.av.on_loadedmetadata = on_meta;
			vd->video_ui.av.on_timeupdate = on_time;
			vd->video_ui.av.on_play = on_play;
			vd->video_ui.av.on_pause = on_pause;
			vd->video_ui.av.on_ended = on_ended;
			vd->video_ui.av.on_volumechange = on_vol;
			dom_tagged(vd->li->topenv->anchor, box, "id");
		}
	}
}

void HTMLVideoReloadSrc(HTMLInfo li, HTMLBox box, const char *new_src) {
	HTMLVideoData *vd = (HTMLVideoData *)box->closure;
	bool is_empty = vd == NULL;
	if (g_saved_video != NULL) {
		ats_video_shutdown(&g_saved_video->video_ui.av);
		if (g_saved_video->video_ui.av.media_area)
			XtDestroyWidget(g_saved_video->video_ui.av.media_area);
		free(g_saved_video->src);
		free(g_saved_video);
		g_saved_video = NULL;
	}

	if (is_empty)
		vd = (HTMLVideoData *)calloc(1, sizeof(HTMLVideoData));

	MLElement p = li->topenv->anchor;
	vd->li = li;
	if (is_empty) {
		vd->has_explicit_w = false;
		vd->has_explicit_h = false;
		vd->width = 300;
		vd->height = 150;
		vd->box = box;
	}

	vd->src = strdup(new_src);
	vd->autoplay = (MLFindAttribute(p, "autoplay") != NULL);
	vd->loop = (MLFindAttribute(p, "loop") != NULL);
	vd->muted = (MLFindAttribute(p, "muted") != NULL);
	vd->controls = (MLFindAttribute(p, "controls") != NULL);
	if (!vd->initialized && vd->src && *vd->src && li->widget) {
		ats_video_opts opts = {0};
		opts.width = vd->has_explicit_w ? (int)vd->width : 0;
		opts.height = vd->has_explicit_h ? (int)vd->height : 0;
		opts.autoplay = vd->autoplay;
		opts.loop = vd->loop;
		opts.muted = vd->muted;
		opts.controls = vd->controls;
		opts.embedded_in_dom = true;
		if (ats_webvideo_set(&vd->video_ui, li->widget, vd->src, &opts)) {
			vd->initialized = true;
			if (!vd->has_explicit_w && vd->video_ui.av.canvas_w > 0)
				vd->width = (unsigned int)vd->video_ui.av.canvas_w;
			if (!vd->has_explicit_h && vd->video_ui.av.canvas_h > 0)
				vd->height = (unsigned int)vd->video_ui.av.canvas_h;
			g_saved_video = vd;
		}
	}

	box->closure = vd;
}