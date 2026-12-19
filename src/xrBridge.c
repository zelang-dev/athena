#include "athenaP.h"

struct _ats_xrfont {
	XRenderFont *xf;
};

typedef struct {
	XtShadowType shadow_type;
	int shadow_width;
	uint32_t light_color;
	uint32_t dark_color;
	uint32_t solid_color;
	double corner_radius;
} xr_frame_state;

static xr_frame_state *xr_frame_get_state(ats_wnd frame);
static inline void unpack_rgba(uint32_t rgba, uint8_t *r, uint8_t *g, uint8_t *b, uint8_t *a) {
	*r = (rgba >> 24) & 0xFF;
	*g = (rgba >> 16) & 0xFF;
	*b = (rgba >> 8) & 0xFF;
	*a = rgba & 0xFF;
}

ats_wnd ats_xrcanvas_set(ats_wnd on, int width, int height, _platform_cb expose_cb, void *data) {
	Widget w = XtVaCreateManagedWidget("xrcanvas", xrCanvasWidgetClass, on,
		XtNwidth, width,
		XtNheight, height,
		XtNborderWidth, 0,
		NULL);
	if (expose_cb)
		XtAddCallback(w, XtNexposeCallback, expose_cb, data);
	return w;
}

ats_xrfont ats_xrfont_load(ats_wnd on, const char *bdf_path) {
	if (!on || !bdf_path) return NULL;
	XRenderFont *xf = XrLoadBDFFont(XtDisplayOfObject(on), bdf_path);
	if (!xf) return NULL;
	ats_xrfont f = calloc(1, sizeof(struct _ats_xrfont));
	if (!f) {
		XrFreeFont(xf);
		return NULL;
	}
	f->xf = xf;
	return f;
}

void ats_xrfont_set(ats_wnd canvas, ats_xrfont font) {
	XRenderDrawContext *ctx = XRenderCanvasGetContext(canvas);
	if (ctx)
		XrSetFont(ctx, font ? font->xf : NULL);
}

void ats_xrfont_free(ats_xrfont font) {
	if (!font) return;
	if (font->xf) XrFreeFont(font->xf);
	free(font);
}

void ats_xr_clear(ats_wnd canvas, int x, int y, int w, int h) {
	XRenderDrawContext *ctx = XRenderCanvasGetContext(canvas);
	if (ctx && w > 0 && h > 0)
		XrClear(ctx, x, y, (unsigned int)w, (unsigned int)h);
}

void ats_xr_rect(ats_wnd canvas, int x, int y, int w, int h, uint32_t rgba, bool fill) {
	XRenderDrawContext *ctx = XRenderCanvasGetContext(canvas);
	if (!ctx || w <= 0 || h <= 0) return;
	uint8_t r, g, b, a;
	unpack_rgba(rgba, &r, &g, &b, &a);
	XrSetColorRGBA(ctx, r, g, b, a);
	if (fill) XrFillRect(ctx, x, y, (unsigned int)w, (unsigned int)h);
	else      XrDrawRect(ctx, x, y, (unsigned int)w, (unsigned int)h, 1);
}

void ats_xr_roundrect(ats_wnd canvas, double x, double y, double w, double h, double radius, uint32_t rgba, bool fill) {
	XRenderDrawContext *ctx = XRenderCanvasGetContext(canvas);
	if (!ctx || w <= 0 || h <= 0) return;
	uint8_t r, g, b, a;
	unpack_rgba(rgba, &r, &g, &b, &a);
	XrSetColorRGBA(ctx, r, g, b, a);
	if (fill) XrFillRoundedRect(ctx, x, y, w, h, radius);
	else      XrDrawRoundedRect(ctx, x, y, w, h, radius, 1.0);
}

void ats_xr_text(ats_wnd canvas, int x, int y, const char *text, uint32_t rgba) {
	XRenderDrawContext *ctx = XRenderCanvasGetContext(canvas);
	if (!ctx || !text) return;
	uint8_t r, g, b, a;
	unpack_rgba(rgba, &r, &g, &b, &a);
	XrSetColorRGBA(ctx, r, g, b, a);
	XrDrawText(ctx, x, y, text, (int)strlen(text));
}
/* =========================================================================
 * Phase 2: xrCanvas Sliders, Spinners, Animator & Tab Container
 * ========================================================================= */

typedef struct {
	bool vertical;
	double value;      /* 0.0 .. 1.0 */
	bool dragging;
	_platform_cb cb;
	void *cb_data;
} xr_slider_state;

typedef struct {
	int min;
	int max;
	int step;
	int value;
	int pressed_btn;   /* 0 = none, 1 = up, -1 = down */
	_platform_cb cb;
	void *cb_data;
} xr_spinner_state;

typedef struct {
	MwAniObject *cast;
	char *gradient;
	int frame;
	bool playing;
	XtIntervalId timer;
	Widget canvas;
} xr_animator_state;

#define MAX_XR_TABS 32

typedef struct {
	Widget root_grid;
	Widget tab_bar;
	Widget page_area;
	Widget buttons[MAX_XR_TABS];
	Widget pages[MAX_XR_TABS];
	char *titles[MAX_XR_TABS];
	int count;
	int active_idx;
	_platform_cb select_cb;
	void *select_data;
	bool is_tabbing_only; /* true for ats_tabwindow_set (strip without managed pages) */
} xr_tabs_state;

static void xr_free_state_cb(Widget w, XtPointer client, XtPointer call) {
	(void)w; (void)call;
	free(client);
}

/* --- Horizontal & Vertical Sliders --- */

static void xr_slider_expose(Widget w, XtPointer client, XtPointer call) {
	xr_slider_state *st = (xr_slider_state *)client;
	(void)call;
	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	if (width <= 0 || height <= 0) return;

	ats_xr_clear(w, 0, 0, width, height);

	if (!st->vertical) {
		int pad = 8;
		int track_w = (int)width - pad * 2;
		int track_y = (int)height / 2 - 2;
		if (track_w < 4) track_w = 4;

		/* Track & active fill */
		ats_xr_roundrect(w, pad, track_y, track_w, 4, 2.0, 0xCBD5E1FF, true);
		int fill_w = (int)(track_w * st->value);
		if (fill_w > 0)
			ats_xr_roundrect(w, pad, track_y, fill_w, 4, 2.0, 0x3B82F6FF, true);

		/* Thumb */
		int thumb_x = pad + fill_w - 6;
		int thumb_y = (int)height / 2 - 7;
		ats_xr_roundrect(w, thumb_x, thumb_y, 12, 14, 4.0, 0x1E293BFF, true);
	} else {
		int pad = 8;
		int track_h = (int)height - pad * 2;
		int track_x = (int)width / 2 - 2;
		if (track_h < 4) track_h = 4;

		ats_xr_roundrect(w, track_x, pad, 4, track_h, 2.0, 0xCBD5E1FF, true);
		int fill_h = (int)(track_h * st->value);
		if (fill_h > 0)
			ats_xr_roundrect(w, track_x, pad + (track_h - fill_h), 4, fill_h, 2.0, 0x3B82F6FF, true);

		int thumb_x = (int)width / 2 - 7;
		int thumb_y = pad + (track_h - fill_h) - 6;
		ats_xr_roundrect(w, thumb_x, thumb_y, 14, 12, 4.0, 0x1E293BFF, true);
	}
}

static void xr_slider_update_pos(Widget w, xr_slider_state *st, int x, int y) {
	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);

	double v = 0.0;
	int pad = 8;
	if (!st->vertical) {
		int span = (int)width - pad * 2;
		v = (span > 0) ? (double)(x - pad) / (double)span : 0.0;
	} else {
		int span = (int)height - pad * 2;
		v = (span > 0) ? 1.0 - ((double)(y - pad) / (double)span) : 0.0;
	}
	if (v < 0.0) v = 0.0;
	if (v > 1.0) v = 1.0;

	if (v != st->value) {
		st->value = v;
		XRenderCanvasRedraw(w);
		if (st->cb)
			st->cb(w, st->cb_data, (XtPointer)(intptr_t)(st->value * 100.0));
	}
}

static void xr_slider_input(Widget w, XtPointer client, XtPointer call) {
	xr_slider_state *st = (xr_slider_state *)client;
	XRenderCanvasCallbackStruct *cbs = (XRenderCanvasCallbackStruct *)call;
	XEvent *ev = cbs ? cbs->event : NULL;
	if (!ev) return;

	if (ev->type == ButtonPress && ev->xbutton.button == Button1) {
		st->dragging = true;
		xr_slider_update_pos(w, st, ev->xbutton.x, ev->xbutton.y);
	} else if (ev->type == MotionNotify && st->dragging) {
		xr_slider_update_pos(w, st, ev->xmotion.x, ev->xmotion.y);
	} else if (ev->type == ButtonRelease && ev->xbutton.button == Button1) {
		st->dragging = false;
	}
}

ats_wnd xr_create_slider(ats_wnd on, int width, int height, bool vertical, _platform_cb cb, void *data) {
	xr_slider_state *st = calloc(1, sizeof(xr_slider_state));
	if (!st) return NULL;
	st->vertical = vertical;
	st->value = 0.5;
	st->cb = cb;
	st->cb_data = data;

	Widget w = XtVaCreateManagedWidget(vertical ? "VSlider" : "Slider",
		xrCanvasWidgetClass, on,
		XtNwidth, width,
		XtNheight, height,
		XtNborderWidth, 0,
		NULL);

	XtAddCallback(w, XtNexposeCallback, xr_slider_expose, st);
	XtAddCallback(w, XtNinputCallback, xr_slider_input, st);
	XtAddCallback(w, XtNdestroyCallback, xr_free_state_cb, st);
	return w;
}

/* --- Spinner --- */

static void xr_spinner_expose(Widget w, XtPointer client, XtPointer call) {
	xr_spinner_state *st = (xr_spinner_state *)client;
	(void)call;
	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	if (width <= 0 || height <= 0) return;

	int btn_w = 18;
	int half_h = (int)height / 2;
	int box_w = (int)width - btn_w;

	ats_xr_clear(w, 0, 0, width, height);

	/* Value box */
	ats_xr_roundrect(w, 0, 0, box_w, height, 3.0, 0xFFFFFFFF, true);
	ats_xr_roundrect(w, 0, 0, box_w, height, 3.0, 0x94A3B8FF, false);

	char buf[32];
	snprintf(buf, sizeof(buf), "%d", st->value);
	ats_xr_text(w, 6, half_h + 4, buf, 0x0F172AFF);

	/* Up button */
	ats_xr_rect(w, box_w, 0, btn_w, half_h,
		st->pressed_btn == 1 ? 0xCBD5E1FF : 0xE2E8F0FF, true);
	ats_xr_rect(w, box_w, 0, btn_w, half_h, 0x94A3B8FF, false);
	ats_xr_text(w, box_w + 5, half_h - 2, "+", 0x0F172AFF);

	/* Down button */
	ats_xr_rect(w, box_w, half_h, btn_w, (int)height - half_h,
		st->pressed_btn == -1 ? 0xCBD5E1FF : 0xE2E8F0FF, true);
	ats_xr_rect(w, box_w, half_h, btn_w, (int)height - half_h, 0x94A3B8FF, false);
	ats_xr_text(w, box_w + 6, (int)height - 3, "-", 0x0F172AFF);
}

static void xr_spinner_step(Widget w, xr_spinner_state *st, int dir) {
	int next = st->value + dir * st->step;
	if (next < st->min) next = st->min;
	if (next > st->max) next = st->max;
	if (next != st->value) {
		st->value = next;
		if (st->cb)
			st->cb(w, st->cb_data, (XtPointer)(intptr_t)st->value);
	}
	XRenderCanvasRedraw(w);
}

static void xr_spinner_input(Widget w, XtPointer client, XtPointer call) {
	xr_spinner_state *st = (xr_spinner_state *)client;
	XRenderCanvasCallbackStruct *cbs = (XRenderCanvasCallbackStruct *)call;
	XEvent *ev = cbs ? cbs->event : NULL;
	if (!ev) return;

	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	int btn_x = (int)width - 18;
	int half_h = (int)height / 2;

	if (ev->type == ButtonPress) {
		if (ev->xbutton.button == Button4) {
			xr_spinner_step(w, st, 1);
		} else if (ev->xbutton.button == Button5) {
			xr_spinner_step(w, st, -1);
		} else if (ev->xbutton.button == Button1 && ev->xbutton.x >= btn_x) {
			st->pressed_btn = (ev->xbutton.y < half_h) ? 1 : -1;
			xr_spinner_step(w, st, st->pressed_btn);
		}
	} else if (ev->type == ButtonRelease && st->pressed_btn != 0) {
		st->pressed_btn = 0;
		XRenderCanvasRedraw(w);
	} else if (ev->type == KeyPress) {
		KeySym ks = XLookupKeysym(&ev->xkey, 0);
		if (ks == XK_Up) xr_spinner_step(w, st, 1);
		else if (ks == XK_Down) xr_spinner_step(w, st, -1);
	}
}

ats_wnd xr_create_spinner(ats_wnd on, int min, int max, int step,
	int initial_value, _platform_cb handler, void *data) {
	xr_spinner_state *st = calloc(1, sizeof(xr_spinner_state));
	if (!st) return NULL;
	if (min > max) {
		int tmp = min;
		min = max;
		max = tmp;
	}
	if (initial_value < min) initial_value = min;
	if (initial_value > max) initial_value = max;

	st->min = min;
	st->max = max;
	st->step = step ? step : 1;
	st->value = initial_value;
	st->cb = handler;
	st->cb_data = data;

	Widget w = XtVaCreateManagedWidget("Spinner",
		xrCanvasWidgetClass, on,
		XtNwidth, 90,
		XtNheight, 24,
		XtNborderWidth, 0,
		NULL);

	XtAddCallback(w, XtNexposeCallback, xr_spinner_expose, st);
	XtAddCallback(w, XtNinputCallback, xr_spinner_input, st);
	XtAddCallback(w, XtNdestroyCallback, xr_free_state_cb, st);
	return w;
}

/* --- Animator --- */

static void xr_animator_tick(XtPointer client, XtIntervalId *id) {
	xr_animator_state *st = (xr_animator_state *)client;
	(void)id;
	if (!st || !st->playing || !st->canvas) return;
	st->frame = (st->frame + 1) % 100;
	XRenderCanvasRedraw(st->canvas);
	st->timer = XtAppAddTimeOut(XtWidgetToApplicationContext(st->canvas),
		33, xr_animator_tick, st);
}

static void xr_animator_expose(Widget w, XtPointer client, XtPointer call) {
	xr_animator_state *st = (xr_animator_state *)client;
	(void)call;
	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	if (width <= 0 || height <= 0) return;

	if (st->gradient && *st->gradient) {
		ats_xr_gradient_fill(w, 0, 0, (int)width, (int)height, st->gradient);
	} else {
		ats_xr_rect(w, 0, 0, width, height, 0x98FB98FF, true);
	}
	MwAniObject *obj;
	double t = (double)st->frame / 100.0;
	for (obj = st->cast; obj != NULL; obj = obj->next) {
		if (!obj->script) continue;
		int x = obj->script->x;
		int y = obj->script->y;
		int ow = obj->script->width;
		int oh = obj->script->height;

		if (obj->script->next) {
			x += (int)((obj->script->next->x - x) * t);
			y += (int)((obj->script->next->y - y) * t);
			ow += (int)((obj->script->next->width - ow) * t);
			oh += (int)((obj->script->next->height - oh) * t);
		}

		if (obj->type == MW_ANI_RECTANGLE) {
			ats_xr_rect(w, x, y, ow > 0 ? ow : 20, oh > 0 ? oh : 20, 0x1D4ED8FF, true);
		} else if (obj->type == MW_ANI_STRING && obj->string) {
			ats_xr_text(w, x, y, obj->string, 0x0F172AFF);
		}
	}
}

static void xr_animator_input(Widget w, XtPointer client, XtPointer call) {
	xr_animator_state *st = (xr_animator_state *)client;
	XRenderCanvasCallbackStruct *cbs = (XRenderCanvasCallbackStruct *)call;
	XEvent *ev = cbs ? cbs->event : NULL;
	if (!ev || ev->type != KeyPress) return;

	KeySym ks = XLookupKeysym(&ev->xkey, 0);
	if (ks == XK_c || ks == XK_C) {
		if (!st->playing) {
			st->playing = true;
			st->timer = XtAppAddTimeOut(XtWidgetToApplicationContext(w),
				33, xr_animator_tick, st);
		}
	} else if (ks == XK_s || ks == XK_S) {
		st->playing = false;
	} else if (ks == XK_p || ks == XK_P) {
		st->playing = false;
		st->frame = (st->frame + 99) % 100;
		XRenderCanvasRedraw(w);
	} else if (ks == XK_n || ks == XK_N) {
		st->playing = false;
		st->frame = (st->frame + 1) % 100;
		XRenderCanvasRedraw(w);
	}
}

static void xr_animator_destroy(Widget w, XtPointer client, XtPointer call) {
	xr_animator_state *st = (xr_animator_state *)client;
	(void)w; (void)call;
	if (st) {
		st->playing = false;
		if (st->timer) XtRemoveTimeOut(st->timer);
		free(st->gradient);
		free(st);
	}
}
ats_wnd xr_create_animator(ats_wnd on, MwAniObject *cast, const char *gradient) {
	xr_animator_state *st = calloc(1, sizeof(xr_animator_state));
	if (!st) return NULL;
	st->cast = cast;
	st->gradient = gradient ? strdup(gradient) : NULL;
	Widget w = XtVaCreateManagedWidget("Animator",
		xrCanvasWidgetClass, on,
		XtNwidth, 320,
		XtNheight, 260,
		XtNborderWidth, 0,
		NULL);
	st->canvas = w;
	XtAddCallback(w, XtNexposeCallback, xr_animator_expose, st);
	XtAddCallback(w, XtNinputCallback, xr_animator_input, st);
	XtAddCallback(w, XtNdestroyCallback, xr_animator_destroy, st);
	return w;
}

/* --- Tabs & Tabbing (Multi-Row Wrapping + Managed Stacked Pages) --- */

static void xr_tabs_destroy(Widget w, XtPointer client, XtPointer call) {
	xr_tabs_state *st = (xr_tabs_state *)client;
	(void)w; (void)call;
	int i;
	if (!st) return;
	for (i = 0; i < st->count; i++)
		free(st->titles[i]);
	free(st);
}

static xr_tabs_state *xr_tabs_get_state(Widget w) {
	if (!w) return NULL;
	XtCallbackList cbs = NULL;
	XtVaGetValues(w, XtNdestroyCallback, &cbs, NULL);
	if (!cbs) return NULL;
	int i;
	for (i = 0; cbs[i].callback != NULL; i++) {
		if (cbs[i].callback == xr_tabs_destroy && cbs[i].closure)
			return (xr_tabs_state *)cbs[i].closure;
	}
	return NULL;
}

static void xr_tabs_relayout_bar(xr_tabs_state *st) {
	if (!st || !st->tab_bar || st->count <= 0)
		return;

	Dimension avail_w = 0, total_h = 0;
	if (st->root_grid)
		XtVaGetValues(st->root_grid, XtNwidth, &avail_w, XtNheight, &total_h, NULL);
	if (avail_w == 0)
		XtVaGetValues(st->tab_bar, XtNwidth, &avail_w, NULL);
	if (avail_w == 0) {
		Widget top = st->root_grid ? st->root_grid : st->tab_bar;
		while (top && XtParent(top))
			top = XtParent(top);
		if (top)
			XtVaGetValues(top, XtNwidth, &avail_w, XtNheight, &total_h, NULL);
	}
	if (avail_w < 120)
		avail_w = 640;

	int row_h = 25;
	int hspace = 2;
	int vspace = 2;
	int row_of[MAX_XR_TABS] = {0};
	int x_of[MAX_XR_TABS] = {0};
	int w_of[MAX_XR_TABS] = {0};
	int cur_x = 2;
	int rows = 1;
	int i;

	/* 1. Compute natural row wrapping */
	for (i = 0; i < st->count; i++) {
		if (!st->buttons[i]) continue;
		Dimension bw = 0;
		XtVaGetValues(st->buttons[i], XtNwidth, &bw, NULL);
		if (bw == 0) bw = 64;

		if (cur_x > 2 && cur_x + (int)bw + hspace > (int)avail_w) {
			rows++;
			cur_x = 2;
		}
		row_of[i] = rows - 1;
		x_of[i] = cur_x;
		w_of[i] = (int)bw;
		cur_x += (int)bw + hspace;
	}

	/* 2. Shuffle active tab's row to the bottom (front) row */
	int active_row = (st->active_idx >= 0 && st->active_idx < st->count) ? row_of[st->active_idx] : (rows - 1);
	int bar_h = rows * row_h + (rows > 1 ? (rows - 1) * vspace : 0) + 2;

	XtVaSetValues(st->tab_bar, XtNwidth, avail_w, XtNheight, (Dimension)bar_h, NULL);

	for (i = 0; i < st->count; i++) {
		if (!st->buttons[i]) continue;
		int visual_row = row_of[i];
		if (rows > 1 && active_row != rows - 1) {
			if (row_of[i] == active_row)
				visual_row = rows - 1;
			else if (row_of[i] > active_row)
				visual_row = row_of[i] - 1;
		}

		bool is_active = (i == st->active_idx);
		int y_pos = 2 + visual_row * (row_h + vspace) + (is_active ? 0 : 3);
		int h_btn = is_active ? row_h : (row_h - 3);

		if (XtIsRealized(st->buttons[i])) {
			XtConfigureWidget(st->buttons[i], (Position)x_of[i], (Position)y_pos,
				(Dimension)w_of[i], (Dimension)h_btn, 0);
			if (is_active)
				XRaiseWindow(XtDisplay(st->buttons[i]), XtWindow(st->buttons[i]));
		} else {
			XtVaSetValues(st->buttons[i], XtNx, x_of[i], XtNy, y_pos,
				XtNwidth, w_of[i], XtNheight, h_btn, NULL);
		}
	}

	if (st->root_grid && !st->is_tabbing_only) {
		char ylayout[32];
		snprintf(ylayout, sizeof(ylayout), "%d 100%%", bar_h);
		XtVaSetValues(st->root_grid, XtNyLayout, ylayout, NULL);

		Dimension page_w = 0, page_h = 0;
		if (st->page_area)
			XtVaGetValues(st->page_area, XtNwidth, &page_w, XtNheight, &page_h, NULL);
		if (page_w == 0) page_w = avail_w;
		if (page_h == 0 && (int)total_h > bar_h) page_h = (Dimension)((int)total_h - bar_h);

		for (i = 0; i < st->count; i++) {
			if (!st->pages[i] || page_w == 0 || page_h == 0) continue;
			if (XtIsSubclass(st->pages[i], compositeWidgetClass)) {
				XtVaSetValues(st->pages[i], XtNwidth, page_w, XtNheight, page_h, NULL);
			}
		}
	}
}

static void xr_tabs_resize_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_tabs_state *st = (xr_tabs_state *)client;
	(void)w; (void)cont;
	if (!st || !ev) return;
	if (ev->type == ConfigureNotify || ev->type == MapNotify)
		xr_tabs_relayout_bar(st);
}

static Widget xr_find_focusable_child(Widget w) {
	if (!w) return NULL;
	if (XtIsSubclass(w, textfieldWidgetClass) || XtIsSubclass(w, asciiTextWidgetClass))
		return w;
	if (XtIsComposite(w)) {
		WidgetList children = NULL;
		Cardinal num = 0, i;
		XtVaGetValues(w, XtNchildren, &children, XtNnumChildren, &num, NULL);
		for (i = 0; i < num; i++) {
			Widget found = xr_find_focusable_child(children[i]);
			if (found) return found;
		}
	}
	return NULL;
}

static void xr_tabs_select(xr_tabs_state *st, int idx) {
	if (!st || idx < 0 || idx >= st->count) return;
	st->active_idx = idx;
	int i;

	for (i = 0; i < st->count; i++) {
		bool active = (i == idx);
		if (st->buttons[i]) {
			xr_tabs_relayout_bar(st);
			XRenderCanvasRedraw(st->buttons[i]);
		}

		if (!st->is_tabbing_only && st->pages[i]) {
			XtSetMappedWhenManaged(st->pages[i], active ? True : False);
			if (XtIsRealized(st->pages[i])) {
				if (active) {
					XtMapWidget(st->pages[i]);
					XRaiseWindow(XtDisplay(st->pages[i]), XtWindow(st->pages[i]));
					Widget focus_w = xr_find_focusable_child(st->pages[i]);
					if (focus_w) {
						XtSetKeyboardFocus(st->root_grid, focus_w);
						if (XtIsRealized(focus_w))
							XSetInputFocus(XtDisplay(focus_w), XtWindow(focus_w), RevertToParent, CurrentTime);
					} else {
						XtSetKeyboardFocus(st->root_grid, None);
					}
				} else {
					XtUnmapWidget(st->pages[i]);
				}
			}
		}
	}

	if (st->select_cb)
		st->select_cb(st->tab_bar, st->select_data, (XtPointer)(intptr_t)idx);
}

static void xr_tab_btn_cb(Widget w, XtPointer client, XtPointer call) {
	xr_tabs_state *st = (xr_tabs_state *)client;
	(void)call;
	int i;

	if (!st) return;
	for (i = 0; i < st->count; i++) {
		if (st->buttons[i] == w) {
			xr_tabs_select(st, i);
			break;
		}
	}
}

static void xr_tab_btn_expose(Widget w, XtPointer client, XtPointer call) {
	xr_tabs_state *st = (xr_tabs_state *)client;
	(void)call;
	if (!st) return;

	int i, idx = -1;
	for (i = 0; i < st->count; i++) {
		if (st->buttons[i] == w) {
			idx = i;
			break;
		}
	}
	if (idx < 0) return;

	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	if (width <= 2 || height <= 2) return;

	XRenderDrawContext *ctx = XRenderCanvasGetContext(w);
	if (!ctx) return;

	bool active = (idx == st->active_idx);
	const char *title = st->titles[idx] ? st->titles[idx] : "";

	/* 1. White outer background so corner notches match tabBar */
	XrSetColorRGBA(ctx, 255, 255, 255, 255);
	XrClear(ctx, 0, 0, width, height);

	/* 2. Tab body fill with 2px top-left & top-right corner notch */
	if (active)
		XrSetColorRGBA(ctx, 255, 255, 255, 255);
	else
		XrSetColorRGBA(ctx, 226, 232, 240, 255);
	XrFillRect(ctx, 2, 0, (unsigned)(width - 4), 1);
	XrFillRect(ctx, 1, 1, (unsigned)(width - 2), 1);
	XrFillRect(ctx, 0, 2, width, (unsigned)(height - 2));

	/* 3. Top, side & rounded corner border; bottom border only on inactive tabs */
	if (active)
		XrSetColorRGBA(ctx, 100, 116, 139, 255);
	else
		XrSetColorRGBA(ctx, 148, 163, 184, 255);
	XrFillRect(ctx, 2, 0, (unsigned)(width - 4), 1);
	XrFillRect(ctx, 1, 1, 1, 1);
	XrFillRect(ctx, (int)width - 2, 1, 1, 1);
	XrFillRect(ctx, 0, 2, 1, (unsigned)(height - 2));
	XrFillRect(ctx, (int)width - 1, 2, 1, (unsigned)(height - 2));
	if (!active)
		XrFillRect(ctx, 0, (int)height - 1, width, 1);

	/* 4. Center label horizontally and vertically */
	if (*title) {
		if (!ctx->font)
			ctx->font = &((XRenderCanvasWidget)w)->canvas.builtin_font;
		int tw = XrTextWidth(ctx, title, (int)strlen(title));
		int tx = ((int)width - tw) / 2;
		if (tx < 4) tx = 4;
		int ty = ((int)height + ctx->font->ascent - ctx->font->descent) / 2;
		XrSetColorRGBA(ctx, 15, 23, 42, 255);
		XrDrawText(ctx, tx, ty, title, (int)strlen(title));
	}
}

static Widget xr_tabs_add_button(xr_tabs_state *st, const char *title, int slot) {
	if (!st || st->count >= MAX_XR_TABS) return NULL;
	int idx = (slot >= 0 && slot < st->count) ? slot : st->count;
	int btn_w = (int)(strlen(title ? title : "") * 7) + 16;
	if (btn_w < 50) btn_w = 50;

	Widget btn = XtVaCreateManagedWidget("tabButton",
		xrCanvasWidgetClass, st->tab_bar,
		XtNbackground, xr_alloc_color(st->tab_bar, "#FFFFFF"),
		XtNwidth, btn_w,
		XtNheight, 25,
		XtNborderWidth, 0,
		XtNhighlightThickness, 0,
		NULL);
	XtAddCallback(btn, XtNexposeCallback, xr_tab_btn_expose, st);
	XtAddCallback(btn, XtNcallback, xr_tab_btn_cb, st);

	st->buttons[idx] = btn;
	st->titles[idx] = strdup(title ? title : "");
	if (idx == st->count)
		st->count++;

	xr_tabs_relayout_bar(st);
	return btn;
}

ats_wnd xr_create_tabs(Widget parent, int row) {
	xr_tabs_state *st = calloc(1, sizeof(xr_tabs_state));
	if (!st) return NULL;
	Pixel white = xr_alloc_color(parent, "#FFFFFF");

	st->root_grid = XtVaCreateManagedWidget("tabs",
		rudegridWidgetClass, parent,
		XtNyLayout, "29 100%",
		XtNxLayout, "100%",
		XtNbackground, white,
		XtNgridy, row,
		XtNborderWidth, 0,
		NULL);
	st->tab_bar = XtVaCreateManagedWidget("tabBar",
		formWidgetClass, st->root_grid,
		XtNgridy, 0,
		XtNhSpace, 2,
		XtNvSpace, 2,
		XtNborderWidth, 0,
		XtNdefaultDistance, 0,
		XtNbackground, white,
		NULL);
	st->page_area = XtVaCreateManagedWidget("tabPages",
		formWidgetClass, st->root_grid,
		XtNgridy, 1,
		XtNborderWidth, 0,
		XtNdefaultDistance, 0,
		XtNbackground, white,
		NULL);

	XtAddEventHandler(st->root_grid, StructureNotifyMask, False, xr_tabs_resize_eh, st);
	XtAddEventHandler(st->page_area, StructureNotifyMask, False, xr_tabs_resize_eh, st);
	XtAddCallback(st->page_area, XtNdestroyCallback, xr_tabs_destroy, st);
	return st->page_area;
}

void xr_tabs_register_page(ats_wnd tabs_container, char *title, Widget page) {
	xr_tabs_state *st = xr_tabs_get_state(tabs_container);
	if (!st || st->page_area != tabs_container || st->count >= MAX_XR_TABS)
		return;
	int idx = st->count;

	/* Automatically stack Frames tab contents vertically without modifying athena_ui.c */
	if (title && strcmp(title, "Frames") == 0 && XtIsSubclass(page, boxWidgetClass))
		XtVaSetValues(page, XtNorientation, XtorientVertical, NULL);

	XtVaSetValues(page,
		XtNleft, XawChainLeft,
		XtNright, XawChainRight,
		XtNtop, XawChainTop,
		XtNbottom, XawChainBottom,
		XtNresizable, True,
		XtNmappedWhenManaged, (idx == 0 ? True : False),
		NULL);
	st->pages[idx] = page;
	xr_tabs_add_button(st, title, idx);
}

ats_wnd xr_create_tabstrip(ats_wnd on, _platform_cb select_cb, void *data) {
	xr_tabs_state *st = calloc(1, sizeof(xr_tabs_state));
	if (!st) return NULL;
	st->is_tabbing_only = true;
	st->select_cb = select_cb;
	st->select_data = data;
	st->tab_bar = XtVaCreateManagedWidget("tabbing",
		formWidgetClass, on,
		XtNgridy, 1,
		XtNhSpace, 2,
		XtNvSpace, 2,
		XtNborderWidth, 0,
		XtNdefaultDistance, 0,
		XtNbackground, xr_alloc_color(on, "#FFFFFF"),
		NULL);
	XtAddEventHandler(st->tab_bar, StructureNotifyMask, False, xr_tabs_resize_eh, st);
	XtAddCallback(st->tab_bar, XtNdestroyCallback, xr_tabs_destroy, st);
	return st->tab_bar;
}

void xr_tabstrip_insert(ats_wnd tabbar, char *title, int slot) {
	xr_tabs_state *st = xr_tabs_get_state(tabbar);
	if (!st || st->tab_bar != tabbar)
		return;
	(void)slot;
	xr_tabs_add_button(st, title, st->count);
	if (st->count == 1)
		xr_tabs_select(st, 0);
}

char *xr_tabstrip_pos_to_text(ats_wnd tabbar, int pos) {
	xr_tabs_state *st = xr_tabs_get_state(tabbar);
	if (!st || st->tab_bar != tabbar || pos < 0 || pos >= st->count)
		return "";
	return st->titles[pos];
}

/* =========================================================================
 * Phase 3: Frames, Combo Boxes, Tooltips & Ruler
 * ========================================================================= */

/* --- Frame Border Renderer (xrCanvas + inner Form container) --- */

static void xr_frame_draw_to_window(Widget w, xr_frame_state *st) {
	if (!w || !st || !XtIsRealized(w)) return;
	Display *dpy = XtDisplay(w);
	Window win = XtWindow(w);
	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	if (width <= 0 || height <= 0 || st->shadow_type == Blank) return;

	XWindowAttributes xwa;
	XGetWindowAttributes(dpy, win, &xwa);
	XRenderPictFormat *fmt = XRenderFindVisualFormat(dpy, xwa.visual);
	if (!fmt) return;

	XRenderPictureAttributes pa = {0};
	Picture dst = XRenderCreatePicture(dpy, win, fmt, 0, &pa);
	if (!dst) return;

	int i, sw = st->shadow_width > 0 ? st->shadow_width : 1;
	uint8_t r, g, b, a;
	XRenderColor light, dark, solid;

	unpack_rgba(st->light_color, &r, &g, &b, &a);
	light = (XRenderColor) {r * 257, g * 257, b * 257, a * 257};
	unpack_rgba(st->dark_color, &r, &g, &b, &a);
	dark = (XRenderColor) {r * 257, g * 257, b * 257, a * 257};
	unpack_rgba(st->solid_color, &r, &g, &b, &a);
	solid = (XRenderColor) {r * 257, g * 257, b * 257, a * 257};

	switch (st->shadow_type) {
		case Blank:
			break;
		case Solid:
			for (i = 0; i < sw; i++) {
				XRenderFillRectangle(dpy, PictOpSrc, dst, &solid, i, i, (unsigned)(width - i * 2), 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &solid, i, (int)height - 1 - i, (unsigned)(width - i * 2), 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &solid, i, i, 1, (unsigned)(height - i * 2));
				XRenderFillRectangle(dpy, PictOpSrc, dst, &solid, (int)width - 1 - i, i, 1, (unsigned)(height - i * 2));
			}
			break;
		case Raised:
		case Plateau:
			for (i = 0; i < sw; i++) {
				XRenderFillRectangle(dpy, PictOpSrc, dst, &light, i, i, (unsigned)(width - i * 2), 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &light, i, i, 1, (unsigned)(height - i * 2));
				XRenderFillRectangle(dpy, PictOpSrc, dst, &dark, i, (int)height - 1 - i, (unsigned)(width - i * 2), 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &dark, (int)width - 1 - i, i, 1, (unsigned)(height - i * 2));
			}
			break;
		case Lowered:
		case Trough:
			for (i = 0; i < sw; i++) {
				XRenderFillRectangle(dpy, PictOpSrc, dst, &dark, i, i, (unsigned)(width - i * 2), 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &dark, i, i, 1, (unsigned)(height - i * 2));
				XRenderFillRectangle(dpy, PictOpSrc, dst, &light, i, (int)height - 1 - i, (unsigned)(width - i * 2), 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &light, (int)width - 1 - i, i, 1, (unsigned)(height - i * 2));
			}
			break;
		case Ridge:
		case Groove: {
				XRenderColor c1 = (st->shadow_type == Ridge) ? light : dark;
				XRenderColor c2 = (st->shadow_type == Ridge) ? dark : light;
				XRenderFillRectangle(dpy, PictOpSrc, dst, &c1, 0, 0, width, 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &c1, 0, 0, 1, height);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &c2, 0, (int)height - 1, width, 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &c2, (int)width - 1, 0, 1, height);
				if (width > 2 && height > 2) {
					XRenderFillRectangle(dpy, PictOpSrc, dst, &c2, 1, 1, (unsigned)(width - 2), 1);
					XRenderFillRectangle(dpy, PictOpSrc, dst, &c2, 1, 1, 1, (unsigned)(height - 2));
					XRenderFillRectangle(dpy, PictOpSrc, dst, &c1, 1, (int)height - 2, (unsigned)(width - 2), 1);
					XRenderFillRectangle(dpy, PictOpSrc, dst, &c1, (int)width - 2, 1, 1, (unsigned)(height - 2));
				}
				break;
			}
	}

	XRenderFreePicture(dpy, dst);
}

static void xr_frame_event(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_frame_state *st = (xr_frame_state *)client;
	(void)cont;
	if (!st || !ev) return;
	if (ev->type == Expose || ev->type == ConfigureNotify)
		xr_frame_draw_to_window(w, st);
}

void xr_frame_set_radius(ats_wnd frame, double corner_radius) {
	xr_frame_state *st = xr_frame_get_state(frame);
	if (!st) return;
	st->corner_radius = corner_radius < 0.0 ? 0.0 : corner_radius;
	xr_frame_draw_to_window(frame, st);
}

void xr_frame_set_style(ats_wnd frame, XtShadowType shadow_type, int shadow_width) {
	xr_frame_state *st = xr_frame_get_state(frame);
	if (!st) return;
	int clamped = shadow_width < 0 ? 0 : shadow_width;
	st->shadow_type = shadow_type;
	st->shadow_width = clamped;
	int pad = (shadow_type == Blank) ? 0 : (clamped + 2);
	XtVaSetValues(frame, XtNdefaultDistance, pad, NULL);
	if (XtIsRealized(frame)) {
		XClearArea(XtDisplay(frame), XtWindow(frame), 0, 0, 0, 0, True);
	}
}

ats_wnd xr_create_frame(ats_wnd on, XtShadowType shadow_type, int shadow_width) {
	xr_frame_state *st = calloc(1, sizeof(xr_frame_state));
	if (!st) return NULL;

	st->light_color = 0xFFFFFFCC;
	st->dark_color = 0x475569FF;
	st->solid_color = 0x1E293BFF;
	st->shadow_type = shadow_type;
	st->shadow_width = shadow_width > 0 ? shadow_width : 1;
	int pad = (shadow_type == Blank) ? 1 : (st->shadow_width + 2);
	Widget frame = XtVaCreateManagedWidget("frame",
		formWidgetClass, on,
		XtNwidth, 16,
		XtNheight, 16,
		XtNborderWidth, 0,
		XtNdefaultDistance, pad,
		XtNresizable, True,
		NULL);

	XtAddEventHandler(frame, ExposureMask | StructureNotifyMask, False, xr_frame_event, st);
	XtAddCallback(frame, XtNdestroyCallback, xr_free_state_cb, st);
	return frame;
}

static xr_frame_state *xr_frame_get_state(ats_wnd frame) {
	if (!frame)
		return NULL;

	XtCallbackList cbs = NULL;
	XtVaGetValues(frame, XtNdestroyCallback, &cbs, NULL);
	if (!cbs)
		return NULL;

	int i;
	for (i = 0; cbs[i].callback != NULL; i++) {
		if (cbs[i].callback == xr_free_state_cb && cbs[i].closure)
			return (xr_frame_state *)cbs[i].closure;
	}
	return NULL;
}

void xr_frame_set_shadow(ats_wnd frame, XtShadowType shadow_type) {
	xr_frame_state *st = xr_frame_get_state(frame);
	if (st)
		xr_frame_set_style(frame, shadow_type, st->shadow_width);
}

void xr_frame_set_width(ats_wnd frame, int shadow_width) {
	xr_frame_state *st = xr_frame_get_state(frame);
	if (st)
		xr_frame_set_style(frame, st->shadow_type, shadow_width);
}

/* --- 3. ComboBox (TextField + Drop Button + OverrideShell List) --- */

typedef struct {
	Widget container;
	Widget field;
	Widget drop_btn;
	Widget popup;
	Widget list;
	char **items;
	int count;
	bool open;
	_platform_cb handler;
	void *cb_data;
} xr_combo_state;

static void xr_combo_list_select(Widget w, XtPointer client, XtPointer call) {
	xr_combo_state *st = (xr_combo_state *)client;
	XawListReturnStruct *ret = (XawListReturnStruct *)call;
	(void)w;
	if (!st || !ret) return;

	XtPopdown(st->popup);
	st->open = false;
	if (ret->string) {
		XtVaSetValues(st->field, XtNstring, ret->string, NULL);
		if (st->handler)
			st->handler(st->container, st->cb_data, (XtPointer)ret->string);
	}
}

static void xr_combo_toggle_popup(Widget w, XtPointer client, XtPointer call) {
	xr_combo_state *st = (xr_combo_state *)client;
	(void)w; (void)call;
	if (!st || st->count <= 0) return;

	if (st->open) {
		XtPopdown(st->popup);
		st->open = false;
		return;
	}

	Window child;
	int rx = 0, ry = 0;
	Dimension cw = 0, ch = 0;
	XtVaGetValues(st->container, XtNwidth, &cw, XtNheight, &ch, NULL);
	XTranslateCoordinates(XtDisplay(st->container), XtWindow(st->container),
		DefaultRootWindow(XtDisplay(st->container)), 0, (int)ch, &rx, &ry, &child);

	XtVaSetValues(st->popup, XtNx, rx, XtNy, ry, XtNwidth, cw > 80 ? cw : 120, NULL);
	XtPopup(st->popup, XtGrabNonexclusive);
	st->open = true;
}

static void xr_checkradio_expose(Widget w, XtPointer client, XtPointer call) {
	bool is_radio = (bool)(intptr_t)client;
	(void)call;
	Dimension width = 0, height = 0;
	String label = NULL;
	Boolean state = False;
	Pixel bg = 0;

	XtVaGetValues(w,
		XtNwidth, &width,
		XtNheight, &height,
		XtNlabel, &label,
		XtNstate, &state,
		XtNbackground, &bg,
		NULL);

	if (width <= 0 || height <= 0) return;

	XRenderDrawContext *ctx = XRenderCanvasGetContext(w);
	if (!ctx) return;

	/* Inherit parent's exact background pixel (no button box or border) */
	XrSetColorPixel(ctx, w->core.colormap, bg, 255);
	XrClear(ctx, 0, 0, width, height);

	int ind_sz = 13;
	int ind_x = 4;
	int ind_y = ((int)height - ind_sz) / 2;

	if (is_radio) {
		double r = ind_sz * 0.5;
		XrSetColorRGBA(ctx, 255, 255, 255, 255);
		XrFillRoundedRect(ctx, ind_x, ind_y, ind_sz, ind_sz, r);
		XrSetColorRGBA(ctx, 71, 85, 105, 255);
		XrDrawRoundedRect(ctx, ind_x, ind_y, ind_sz, ind_sz, r, 1.2);
		if (state) {
			XrSetColorRGBA(ctx, 37, 99, 235, 255);
			XrFillRoundedRect(ctx, ind_x + 3.5, ind_y + 3.5,
				ind_sz - 7.0, ind_sz - 7.0, (ind_sz - 7.0) * 0.5);
		}
	} else {
		XrSetColorRGBA(ctx, 255, 255, 255, 255);
		XrFillRect(ctx, ind_x, ind_y, ind_sz, ind_sz);
		XrSetColorRGBA(ctx, 71, 85, 105, 255);
		XrDrawRect(ctx, ind_x, ind_y, ind_sz, ind_sz, 1);
		if (state) {
			XrSetColorRGBA(ctx, 37, 99, 235, 255);
			XrDrawLine(ctx, ind_x + 2.5, ind_y + 6.5, ind_x + 5.5, ind_y + 10.0, 1.8);
			XrDrawLine(ctx, ind_x + 5.5, ind_y + 10.0, ind_x + 10.5, ind_y + 3.0, 1.8);
		}
	}

	if (label && *label && ctx->font) {
		int ty = ((int)height + ctx->font->ascent - ctx->font->descent) / 2;
		XColor xc = {.pixel = bg & 0x00FFFFFFUL};
		XQueryColor(ctx->dpy, w->core.colormap, &xc);
		int luma = (xc.red >> 8) * 3 + (xc.green >> 8) * 6 + (xc.blue >> 8);
		if (luma < 1280)
			XrSetColorRGBA(ctx, 255, 255, 255, 255);
		else
			XrSetColorRGBA(ctx, 15, 23, 42, 255);
		XrDrawText(ctx, ind_x + ind_sz + 7, ty, label, (int)strlen(label));
	}
}

ats_wnd xr_create_checkradio(ats_wnd on, const char *label, Widget radio_leader, bool is_radio) {
	Pixel parent_bg = 0;
	XtVaGetValues(on, XtNbackground, &parent_bg, NULL);
	int w = (int)(strlen(label ? label : "") * 8) + 28;
	if (w < 60) w = 60;

	Widget cr = XtVaCreateManagedWidget(is_radio ? "radio" : "check",
		xrCanvasWidgetClass, on,
		XtNlabel, label ? label : "",
		XtNwidth, w,
		XtNheight, 22,
		XtNbackground, parent_bg,
		XtNborderWidth, 0,
		XtNhighlightThickness, 0,
		XtNtoggleMode, is_radio ? False : True,
		XtNradioGroup, is_radio ? radio_leader : NULL,
		NULL);

	XtAddCallback(cr, XtNexposeCallback, xr_checkradio_expose, (XtPointer)(intptr_t)is_radio);
	return cr;
}

ats_wnd xr_create_combo(ats_wnd on, char **data, int datasize,
	_platform_cb handler, void *cb_data) {
	xr_combo_state *st = calloc(1, sizeof(xr_combo_state));
	if (!st) return NULL;
	st->items = data;
	st->count = datasize;
	st->handler = handler;
	st->cb_data = cb_data;

	st->container = XtVaCreateManagedWidget("combo", formWidgetClass, on,
		XtNwidth, 122,
		XtNheight, 24,
		XtNborderWidth, 1,
		XtNdefaultDistance, 0,
		NULL);

	st->field = XtVaCreateManagedWidget("comboField", textfieldWidgetClass, st->container,
		XtNwidth, 100,
		XtNheight, 22,
		XtNborderWidth, 0,
		XtNbackground, 0xFFFFFF,
		XtNstring, ((data && datasize > 0 && data[0]) ? data[0] : ""),
		XtNleft, XawChainLeft,
		XtNright, XawChainRight,
		NULL);

	st->drop_btn = XtVaCreateManagedWidget("comboBtn", xrCanvasWidgetClass, st->container,
		XtNlabel, "v",
		XtNwidth, 20,
		XtNheight, 22,
		XtNcornerRadius, 0,
		XtNfromHoriz, st->field,
		XtNleft, XawChainRight,
		XtNright, XawChainRight,
		NULL);

	XtAddCallback(st->drop_btn, XtNcallback, xr_combo_toggle_popup, st);
	XtAddCallback(st->container, XtNdestroyCallback, xr_free_state_cb, st);

	if (data && datasize > 0) {
		st->popup = XtVaCreatePopupShell("comboPopup", overrideShellWidgetClass,
			st->container, XtNborderWidth, 1, NULL);
		Widget vp = XtVaCreateManagedWidget("comboVP", viewportWidgetClass, st->popup,
			XtNallowVert, True, XtNheight, datasize > 8 ? 160 : datasize * 20 + 6,
			XtNborderWidth, 0, NULL);
		st->list = XtVaCreateManagedWidget("comboList", listWidgetClass, vp,
			XtNlist, data,
			XtNnumberStrings, datasize,
			XtNdefaultColumns, 1,
			XtNforceColumns, True,
			NULL);
		XtAddCallback(st->list, XtNcallback, xr_combo_list_select, st);
	}

	return st->container;
}

void xr_combo_set_text(ats_wnd combo, const char *text) {
	if (!combo || !text) return;
	Widget field = XtNameToWidget(combo, "comboField");
	if (field)
		XtVaSetValues(field, XtNstring, text, NULL);
}

/* =========================================================================
 * Phase 3: XRender Tooltip & Shadow Frame Replacements
 * ========================================================================= */

typedef struct {
	Widget shell;
	Widget canvas;
	char *active_tip;
	XtIntervalId delay_id;
	int pending_x;
	int pending_y;
} xr_tooltip_mgr;

typedef struct {
	xr_tooltip_mgr *mgr;
	char *tip;
} xr_tooltip_binding;

static void xr_tooltip_expose(Widget w, XtPointer client, XtPointer call) {
	xr_tooltip_mgr *mgr = (xr_tooltip_mgr *)client;
	(void)call;
	if (!mgr || !mgr->active_tip) return;

	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	if (width <= 0 || height <= 0) return;

	ats_xr_roundrect(w, 0, 0, width, height, 4.0, 0xFEF9C3FF, true);
	ats_xr_roundrect(w, 0, 0, width - 1, height - 1, 4.0, 0x854D0EFF, false);
	ats_xr_text(w, 8, (int)height / 2 + 4, mgr->active_tip, 0x1E293BFF);
}

static void xr_tooltip_show_timer(XtPointer client, XtIntervalId *id) {
	xr_tooltip_mgr *mgr = (xr_tooltip_mgr *)client;
	(void)id;
	if (!mgr || !mgr->active_tip) return;

	mgr->delay_id = 0;
	int w = (int)(strlen(mgr->active_tip) * 7) + 18;
	int h = 24;
	if (w < 48) w = 48;

	XtVaSetValues(mgr->shell, XtNx, mgr->pending_x, XtNy, mgr->pending_y,
		XtNwidth, w, XtNheight, h, NULL);
	XtVaSetValues(mgr->canvas, XtNwidth, w, XtNheight, h, NULL);
	XtPopup(mgr->shell, XtGrabNone);
	XRenderCanvasRedraw(mgr->canvas);
}

static void xr_tooltip_hide(xr_tooltip_mgr *mgr) {
	if (!mgr) return;
	if (mgr->delay_id) {
		XtRemoveTimeOut(mgr->delay_id);
		mgr->delay_id = 0;
	}
	XtPopdown(mgr->shell);
}

static void xr_tooltip_event(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_tooltip_binding *b = (xr_tooltip_binding *)client;
	(void)cont;
	if (!b || !b->mgr || !b->tip) return;

	if (ev->type == EnterNotify) {
		xr_tooltip_hide(b->mgr);
		free(b->mgr->active_tip);
		b->mgr->active_tip = strdup(b->tip);
		b->mgr->pending_x = ev->xcrossing.x_root + 12;
		b->mgr->pending_y = ev->xcrossing.y_root + 18;
		b->mgr->delay_id = XtAppAddTimeOut(XtWidgetToApplicationContext(w),
			450, xr_tooltip_show_timer, b->mgr);
	} else if (ev->type == LeaveNotify || ev->type == ButtonPress) {
		xr_tooltip_hide(b->mgr);
	}
}

static void xr_tooltip_binding_destroy(Widget w, XtPointer client, XtPointer call) {
	xr_tooltip_binding *b = (xr_tooltip_binding *)client;
	(void)w; (void)call;
	if (b) {
		free(b->tip);
		free(b);
	}
}

static void xr_tooltip_mgr_destroy(Widget w, XtPointer client, XtPointer call) {
	xr_tooltip_mgr *mgr = (xr_tooltip_mgr *)client;
	(void)w; (void)call;
	if (!mgr) return;
	if (mgr->delay_id) XtRemoveTimeOut(mgr->delay_id);
	free(mgr->active_tip);
	free(mgr);
}

ats_wnd xr_tooltip_create(Widget parent) {
	xr_tooltip_mgr *mgr = calloc(1, sizeof(xr_tooltip_mgr));
	if (!mgr) return NULL;

	mgr->shell = XtVaCreatePopupShell("tooltip",
		overrideShellWidgetClass, parent,
		XtNborderWidth, 0,
		XtNsaveUnder, True,
		NULL);

	mgr->canvas = XtVaCreateManagedWidget("tooltipCanvas",
		xrCanvasWidgetClass, mgr->shell,
		XtNwidth, 80,
		XtNheight, 24,
		XtNborderWidth, 0,
		NULL);

	XtAddCallback(mgr->canvas, XtNexposeCallback, xr_tooltip_expose, mgr);
	XtAddCallback(mgr->shell, XtNdestroyCallback, xr_tooltip_mgr_destroy, mgr);
	return mgr->shell;
}

void xr_tooltip_add(Widget tooltip_shell, Widget target, const char *tip) {
	if (!tooltip_shell || !target || !tip) return;
	Widget canvas = XtNameToWidget(tooltip_shell, "tooltipCanvas");
	if (!canvas) return;

	/* Retrieve manager pointer attached via client_data or store on shell */
	xr_tooltip_mgr *mgr = NULL;
	XtCallbackList cbs = NULL;
	XtVaGetValues(tooltip_shell, XtNdestroyCallback, &cbs, NULL);
	if (cbs) mgr = (xr_tooltip_mgr *)cbs[0].closure;
	if (!mgr) return;

	xr_tooltip_binding *b = calloc(1, sizeof(xr_tooltip_binding));
	if (!b) return;
	b->mgr = mgr;
	b->tip = strdup(tip);

	XtAddEventHandler(target, EnterWindowMask | LeaveWindowMask | ButtonPressMask,
		False, xr_tooltip_event, b);
	XtAddCallback(target, XtNdestroyCallback, xr_tooltip_binding_destroy, b);
}

/* --- 4. Ruler (xrCanvas Graduated Tick Marks) --- */

static void xr_ruler_expose(Widget w, XtPointer client, XtPointer call) {
	(void)client; (void)call;
	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	if (width <= 0 || height <= 0) return;

	ats_xr_rect(w, 0, 0, width, height, 0xF8FAFCFF, true);
	ats_xr_rect(w, 0, 0, width, height, 0xCBD5E1FF, false);

	char num[16];
	int x;
	for (x = 0; x < (int)width; x += 10) {
		int tick_h = (x % 100 == 0) ? 14 : ((x % 50 == 0) ? 10 : 5);
		ats_xr_rect(w, x, 0, 1, tick_h, 0x334155FF, true);
		if (x % 100 == 0 && x > 0) {
			snprintf(num, sizeof(num), "%d", x);
			ats_xr_text(w, x + 2, 22, num, 0x0F172AFF);
		}
	}
}

ats_wnd xr_create_ruler(ats_wnd on, int width, int height) {
	Widget w = XtVaCreateManagedWidget("Ruler", xrCanvasWidgetClass, on,
		XtNwidth, width,
		XtNheight, height,
		XtNborderWidth, 0,
		NULL);
	XtAddCallback(w, XtNexposeCallback, xr_ruler_expose, NULL);
	return w;
}

#define MAX_GRAD_STOPS 16

typedef struct {
	int grad_w;
	int grad_h;
	int colours;
	double angle_deg;
	int z_mode;
	int num_stops;
	XRenderColor stops[MAX_GRAD_STOPS];
	XFixed offsets[MAX_GRAD_STOPS];
} xr_gradient_spec;

static bool xr_parse_gradient(Display *dpy, const char *spec, xr_gradient_spec *out) {
	if (!dpy || !spec || !*spec || !out)
		return false;

	memset(out, 0, sizeof(*out));
	char *copy = strdup(spec);
	if (!copy)
		return false;

	char *saveptr = NULL;
	char *tok = strtok_r(copy, " \t\r\n", &saveptr);
	int i, idx = 0;
	Colormap cmap = DefaultColormap(dpy, DefaultScreen(dpy));

	while (tok && out->num_stops < MAX_GRAD_STOPS) {
		if (idx == 0) out->grad_w = atoi(tok);
		else if (idx == 1) out->grad_h = atoi(tok);
		else if (idx == 2) out->colours = atoi(tok);
		else if (idx == 3) out->angle_deg = atof(tok);
		else if (idx == 4) out->z_mode = atoi(tok);
		else {
			XColor exact, screen_def;
			if (XAllocNamedColor(dpy, cmap, tok, &screen_def, &exact)) {
				out->stops[out->num_stops].red = exact.red;
				out->stops[out->num_stops].green = exact.green;
				out->stops[out->num_stops].blue = exact.blue;
				out->stops[out->num_stops].alpha = 0xFFFF;
				out->num_stops++;
			}
		}
		idx++;
		tok = strtok_r(NULL, " \t\r\n", &saveptr);
	}

	free(copy);
	if (out->num_stops < 2)
		return false;

	for (i = 0; i < out->num_stops; i++) {
		double t = (double)i / (double)(out->num_stops - 1);
		out->offsets[i] = XDoubleToFixed(t);
	}
	return true;
}

void ats_xr_gradient_fill(ats_wnd canvas, int x, int y, int w, int h, const char *grad_spec) {
	if (!canvas || w <= 0 || h <= 0)
		return;

	XRenderDrawContext *ctx = XRenderCanvasGetContext(canvas);
	if (!ctx || !ctx->dpy || ctx->target == None)
		return;

	Display *dpy = ctx->dpy;
	xr_gradient_spec gs;
	if (!xr_parse_gradient(dpy, grad_spec, &gs)) {
		ats_xr_rect(canvas, x, y, w, h, 0x98FB98FF, true);
		return;
	}

	double rad = gs.angle_deg * (M_PI / 180.0);
	double cx = w * 0.5;
	double cy = h * 0.5;
	double dx = sin(rad) * cx;
	double dy = cos(rad) * cy;

	XLinearGradient linear;
	linear.p1.x = XDoubleToFixed(cx - dx);
	linear.p1.y = XDoubleToFixed(cy - dy);
	linear.p2.x = XDoubleToFixed(cx + dx);
	linear.p2.y = XDoubleToFixed(cy + dy);

	Picture grad_pic = XRenderCreateLinearGradient(dpy, &linear, gs.offsets, gs.stops, gs.num_stops);
	if (!grad_pic) {
		ats_xr_rect(canvas, x, y, w, h, 0x98FB98FF, true);
		return;
	}

	XRenderComposite(dpy, PictOpSrc, grad_pic, None, ctx->target,
		0, 0, 0, 0, x, y, (unsigned int)w, (unsigned int)h);
	XRenderFreePicture(dpy, grad_pic);
}

/* --- 5. Richtext (Editable AsciiText with White Surface) --- */

ats_wnd xr_create_richtext(ats_wnd on, int width, int height) {
	Widget w = XtVaCreateManagedWidget("Richtext", asciiTextWidgetClass, on,
		XtNeditType, XawtextEdit,
		XtNtype, XawAsciiString,
		XtNwrap, XawtextWrapWord,
		XtNwidth, width,
		XtNheight, height,
		XtNborderWidth, 0,
		XtNbackground, 0xFFFFFF,
		NULL);
	ats_clipboard_bind(w);
	return w;
}

/* =========================================================================
 * XRender Menu Bar Buttons + Xaw95 SimpleMenu Popups
 * ========================================================================= */

ats_wnd xr_create_menubar(ats_wnd parent) {
	XawSimpleMenuAddGlobalActions(XtWidgetToApplicationContext(parent));
	return XtVaCreateManagedWidget("menubox",
		boxWidgetClass, parent,
		XtNborder, 0,
		XtNborderWidth, 0,
		XtNheight, 26,
		XtNbackground, xr_alloc_color(parent, "#FFFFFF"),
		XtNhSpace, 0,
		XtNvSpace, 0,
		NULL);
}

ats_wnd xr_create_menubutton(ats_wnd menubar, const char *label, const char *menu_name, Widget *out_shell) {
	Pixel white = xr_alloc_color(menubar, "#FFFFFF");
	Widget btn = XtVaCreateManagedWidget("menubutton",
		menuButtonWidgetClass, menubar,
		XtNlabel, label ? label : "",
		XtNmenuName, menu_name,
		XtNheight, 22,
		XtNinternalWidth, 4,
		XtNborderWidth, 0,
		XtNshadowWidth, 0,
		XtNhighlightThickness, 0,
		XtNborderColor, white,
		XtNbackground, white,
		NULL);

	Widget shell = XtVaCreatePopupShell(menu_name,
		simpleMenuWidgetClass, btn,
		XtNborderWidth, 0,
		NULL);

	if (out_shell)
		*out_shell = shell;
	return btn;
}

/* =========================================================================
 * XRender Pixmap / Image Widget (replaces mwImageWidgetClass & MwLoadPixmap)
 * ========================================================================= */

typedef struct {
	Pixmap pm;
	Pixmap mask;
	unsigned int width;
	unsigned int height;
	GC gc;
} xr_pixmap_state;

static void xr_pixmap_expose(Widget w, XtPointer client, XtPointer call) {
	xr_pixmap_state *st = (xr_pixmap_state *)client;
	(void)call;
	if (!st || st->pm == None || !XtIsRealized(w))
		return;

	Display *dpy = XtDisplay(w);
	Window win = XtWindow(w);
	if (!st->gc) {
		st->gc = XCreateGC(dpy, win, 0, NULL);
		if (st->mask != None) {
			XSetClipMask(dpy, st->gc, st->mask);
			XSetClipOrigin(dpy, st->gc, 0, 0);
		}
	}

	XCopyArea(dpy, st->pm, win, st->gc, 0, 0, st->width, st->height, 0, 0);
}

static void xr_pixmap_destroy(Widget w, XtPointer client, XtPointer call) {
	xr_pixmap_state *st = (xr_pixmap_state *)client;
	(void)call;
	if (!st) return;

	Display *dpy = XtDisplayOfObject(w);
	if (dpy) {
		if (st->gc) XFreeGC(dpy, st->gc);
		if (st->pm != None) XFreePixmap(dpy, st->pm);
		if (st->mask != None) XFreePixmap(dpy, st->mask);
	}
	free(st);
}

ats_wnd xr_create_pixmap_widget(ats_wnd on, const char *name, Pixmap pm, Pixmap mask) {
	if (!on || pm == None)
		return NULL;

	Display *dpy = XtDisplayOfObject(on);
	Window root = None;
	int x = 0, y = 0;
	unsigned int width = 0, height = 0, border = 0, depth = 0;

	if (!XGetGeometry(dpy, pm, &root, &x, &y, &width, &height, &border, &depth)
		|| width == 0 || height == 0) {
		XFreePixmap(dpy, pm);
		if (mask != None) XFreePixmap(dpy, mask);
		return NULL;
	}

	xr_pixmap_state *st = calloc(1, sizeof(xr_pixmap_state));
	if (!st) {
		XFreePixmap(dpy, pm);
		if (mask != None) XFreePixmap(dpy, mask);
		return NULL;
	}
	st->pm = pm;
	st->mask = mask;
	st->width = width;
	st->height = height;

	Widget w = XtVaCreateManagedWidget(name ? name : "Image",
		xrCanvasWidgetClass, on,
		XtNwidth, (Dimension)width,
		XtNheight, (Dimension)height,
		XtNborderWidth, 0,
		XtNdoubleBuffer, False,
		NULL);

	XtAddCallback(w, XtNexposeCallback, xr_pixmap_expose, st);
	XtAddCallback(w, XtNdestroyCallback, xr_pixmap_destroy, st);
	return w;
}

Pixel xr_alloc_color(Widget w, const char *name) {
	if (!w || !name || !*name)
		return 0;

	Display *dpy = XtDisplayOfObject(w);
	if (!dpy)
		return 0;

	int screen = DefaultScreen(dpy);
	Colormap cmap = DefaultColormap(dpy, screen);
	XColor exact, screen_def;

	if (XAllocNamedColor(dpy, cmap, name, &screen_def, &exact))
		return screen_def.pixel;

	if (XParseColor(dpy, cmap, name, &exact) && XAllocColor(dpy, cmap, &exact))
		return exact.pixel;

	return BlackPixel(dpy, screen);
}
#include <X11/cursorfont.h>

/* =========================================================================
 * Phase 4: Native X11 XDND & OffiX Drop Target + XDND Drag Source
 * ========================================================================= */

#define XDND_PROTO_VERSION 5
#define MAX_XDND_SRC_MIMES 16
#define XDND_DRAG_THRESHOLD 5
#define DND_PREVIEW_OFFSET_X 14
#define DND_PREVIEW_OFFSET_Y 14

#ifndef DndNotDnd
#define DndNotDnd 0
#define DndUnknown 128
#define DndEND 129
#endif

/* =========================================================================
 * 4A. Drop Target (Replaces MwApplicationShell)
 * ========================================================================= */

typedef struct {
	Widget shell;
	Widget target;
	int num_slots;
	_platform_cb drag_cb;
	_platform_cb drop_cb;
	Atom *drop_types;
	Atom xdnd_type;
	int dnd_type;
	Position dropx;
	Position dropy;
	unsigned char *drop_data;
	unsigned long drop_size;
	bool initialized;

	Atom dnd_protocol;
	Atom dnd_selection;

	Atom xdnd_version;
	Atom xdnd_aware;
	Atom xdnd_selection;
	Atom xdnd_enter;
	Atom xdnd_leave;
	Atom xdnd_position;
	Atom xdnd_drop;
	Atom xdnd_finished;
	Atom xdnd_status;
	Atom xdnd_action_copy;
	Atom xdnd_type_list;

	/* Active Drag State */
	Atom best_type;
	Atom last_xdnd_type;
	int last_dnd_type;
	int drop_x;
	int drop_y;
} xr_dnd_state;

static xr_dnd_state *active_dnd_state = NULL;

static void xr_dnd_destroy(Widget w, XtPointer client, XtPointer call) {
	xr_dnd_state *st = (xr_dnd_state *)client;
	(void)w; (void)call;
	if (!st) return;
	if (active_dnd_state == st)
		active_dnd_state = NULL;
	free(st->drop_types);
	free(st->drop_data);
	free(st);
}

static xr_dnd_state *xr_dnd_get_state(Widget w) {
	if (!w) return NULL;
	XtCallbackList cbs = NULL;
	XtVaGetValues(w, XtNdestroyCallback, &cbs, NULL);
	if (cbs) {
		int i;
		for (i = 0; cbs[i].callback != NULL; i++) {
			if (cbs[i].callback == xr_dnd_destroy && cbs[i].closure)
				return (xr_dnd_state *)cbs[i].closure;
		}
	}
	return (active_dnd_state && active_dnd_state->shell == w) ? active_dnd_state : NULL;
}

static void xr_dnd_ensure_atoms(xr_dnd_state *st) {
	if (!st || st->initialized || !XtIsRealized(st->shell))
		return;

	Display *dpy = XtDisplay(st->shell);
	st->dnd_protocol = XInternAtom(dpy, "_DND_PROTOCOL", False);
	st->dnd_selection = XInternAtom(dpy, "_DND_SELECTION", False);

	st->xdnd_version = XDND_PROTO_VERSION;
	st->xdnd_aware = XInternAtom(dpy, "XdndAware", False);
	st->xdnd_selection = XInternAtom(dpy, "XdndSelection", False);
	st->xdnd_enter = XInternAtom(dpy, "XdndEnter", False);
	st->xdnd_leave = XInternAtom(dpy, "XdndLeave", False);
	st->xdnd_position = XInternAtom(dpy, "XdndPosition", False);
	st->xdnd_drop = XInternAtom(dpy, "XdndDrop", False);
	st->xdnd_finished = XInternAtom(dpy, "XdndFinished", False);
	st->xdnd_status = XInternAtom(dpy, "XdndStatus", False);
	st->xdnd_action_copy = XInternAtom(dpy, "XdndActionCopy", False);
	st->xdnd_type_list = XInternAtom(dpy, "XdndTypeList", False);

	XChangeProperty(dpy, XtWindow(st->shell), st->xdnd_aware,
		XA_ATOM, 32, PropModeReplace,
		(unsigned char *)&st->xdnd_version, 1);

	st->initialized = true;
}

static void xr_dnd_offix_handle(xr_dnd_state *st, XEvent *event) {
	Display *dpy = XtDisplay(st->shell);
	Window root = DefaultRootWindow(dpy);
	Atom actual_type;
	int actual_format;
	unsigned long size = 0, remaining = 0;
	unsigned char *data = NULL;

	int type = (int)event->xclient.data.l[0];
	st->dnd_type = (type >= DndEND) ? DndUnknown : type;

	if (XGetWindowProperty(dpy, root, st->dnd_selection,
		0L, 1000000L, False, AnyPropertyType,
		&actual_type, &actual_format, &size, &remaining, &data) == Success && data) {
		free(st->drop_data);
		st->drop_data = malloc(size + 1);
		if (st->drop_data) {
			memcpy(st->drop_data, data, size);
			st->drop_data[size] = '\0';
			st->drop_size = size;
		}
		XFree(data);
	}

	if (st->drop_cb)
		st->drop_cb(st->shell, NULL, (XtPointer)(intptr_t)DndDrop);
}

static void xr_dnd_xdnd_enter(xr_dnd_state *st, XEvent *event) {
	Display *dpy = XtDisplay(st->shell);
	Atom *dt = st->drop_types;
	int i, j;

	st->best_type = None;
	if (!dt) return;

	if ((event->xclient.data.l[1] & 0x1L) == 0) {
		for (i = 0; i < 3; i++) {
			Atom a = (Atom)event->xclient.data.l[2 + i];
			if (a == None) continue;
			for (j = 0; dt[j] != None; j++) {
				if (a == dt[j]) {
					st->best_type = a;
					return;
				}
			}
		}
	} else {
		Atom type, *typelist;
		int format;
		unsigned long count = 0, remaining = 0;
		unsigned char *data = NULL;
		Window source = (Window)event->xclient.data.l[0];

		if (XGetWindowProperty(dpy, source, st->xdnd_type_list,
			0, 0x8000000L, False, XA_ATOM,
			&type, &format, &count, &remaining, &data) == Success && data) {
			if (type == XA_ATOM && format == 32) {
				typelist = (Atom *)data;
				for (i = 0; i < (int)count; i++) {
					for (j = 0; dt[j] != None; j++) {
						if (typelist[i] == dt[j]) {
							st->best_type = typelist[i];
							XFree(data);
							return;
						}
					}
				}
			}
			XFree(data);
		}
	}
}

static void xr_dnd_xdnd_position(xr_dnd_state *st, XEvent *event) {
	Display *dpy = XtDisplay(st->shell);
	XEvent reply;
	int x = (int)(event->xclient.data.l[2] >> 16);
	int y = (int)(event->xclient.data.l[2] & 0xFFFFL);
	Window source = (Window)event->xclient.data.l[0];
	DropPosition where = {x, y};

	st->dropx = (Position)x;
	st->dropy = (Position)y;

	memset(&reply, 0, sizeof(reply));
	reply.xany.type = ClientMessage;
	reply.xany.display = dpy;
	reply.xclient.window = source;
	reply.xclient.message_type = st->xdnd_status;
	reply.xclient.format = 32;
	reply.xclient.data.l[0] = (long)XtWindow(st->shell);
	reply.xclient.data.l[1] = (st->best_type != None) ? (0x1L | 0x2L) : 0L;
	reply.xclient.data.l[2] = (x << 16) | (y & 0xFFFFL);
	reply.xclient.data.l[3] = 0;
	reply.xclient.data.l[4] = (long)st->xdnd_action_copy;
	XSendEvent(dpy, source, False, 0, &reply);

	if (st->drag_cb)
		st->drag_cb(st->shell, NULL, (XtPointer) & where);
}

static void xr_dnd_xdnd_selection_cb(Widget w, XtPointer client_data,
	Atom *selection, Atom *type, XtPointer value,
	unsigned long *length, int *format) {
	xr_dnd_state *st = (xr_dnd_state *)client_data;
	(void)selection; (void)format;
	if (!st || (!value && *length == 0))
		return;

	free(st->drop_data);
	st->drop_data = malloc(*length + 1);
	if (st->drop_data) {
		memcpy(st->drop_data, value, *length);
		st->drop_data[*length] = '\0';
		st->drop_size = *length;
	}
	st->xdnd_type = *type;
	XtFree((char *)value);

	if (st->drop_cb)
		st->drop_cb(w, NULL, (XtPointer)(intptr_t)XdndDrop);
}

static void xr_dnd_xdnd_drop(xr_dnd_state *st, XEvent *event) {
	Display *dpy = XtDisplay(st->shell);
	Window source = (Window)event->xclient.data.l[0];
	Time ts = (Time)event->xclient.data.l[2];
	XEvent reply;

	if (st->best_type != None) {
		XtGetSelectionValue(st->shell, st->xdnd_selection, st->best_type,
			xr_dnd_xdnd_selection_cb, (XtPointer)st, ts);
	}

	memset(&reply, 0, sizeof(reply));
	reply.xany.type = ClientMessage;
	reply.xany.display = dpy;
	reply.xclient.window = source;
	reply.xclient.message_type = st->xdnd_finished;
	reply.xclient.format = 32;
	reply.xclient.data.l[0] = (long)XtWindow(st->shell);
	reply.xclient.data.l[1] = (st->best_type != None) ? 1L : 0L;
	reply.xclient.data.l[2] = (long)st->xdnd_action_copy;
	XSendEvent(dpy, source, False, 0, &reply);
}

static void xr_dnd_offix_drop(xr_dnd_state *st, XEvent *ev) {
	Display *dpy = XtDisplay(st->target);
	Window root = DefaultRootWindow(dpy);
	Atom actual_type = None;
	int actual_format = 0;
	unsigned long size = 0, remaining = 0;
	unsigned char *data = NULL;

	st->last_dnd_type = (int)ev->xclient.data.l[0];
	if (XGetWindowProperty(dpy, root, st->dnd_selection,
		0L, 1000000L, False, AnyPropertyType,
		&actual_type, &actual_format, &size, &remaining, &data) == Success && data) {
		free(st->drop_data);
		st->drop_size = size;
		st->drop_data = malloc(size + 1);
		if (st->drop_data) {
			memcpy(st->drop_data, data, size);
			st->drop_data[size] = '\0';
		}
		XFree(data);
	}

	if (st->drop_cb)
		st->drop_cb(st->target, NULL, (XtPointer)(intptr_t)DndDrop);
}

static void xr_dnd_init_atoms(xr_dnd_state *st) {
	if (!st || st->initialized || !XtIsRealized(st->target))
		return;

	Display *dpy = XtDisplay(st->target);
	Window win = XtWindow(st->target);

	st->xdnd_aware = XInternAtom(dpy, "XdndAware", False);
	st->xdnd_selection = XInternAtom(dpy, "XdndSelection", False);
	st->xdnd_enter = XInternAtom(dpy, "XdndEnter", False);
	st->xdnd_leave = XInternAtom(dpy, "XdndLeave", False);
	st->xdnd_position = XInternAtom(dpy, "XdndPosition", False);
	st->xdnd_drop = XInternAtom(dpy, "XdndDrop", False);
	st->xdnd_finished = XInternAtom(dpy, "XdndFinished", False);
	st->xdnd_status = XInternAtom(dpy, "XdndStatus", False);
	st->xdnd_action_copy = XInternAtom(dpy, "XdndActionCopy", False);
	st->xdnd_type_list = XInternAtom(dpy, "XdndTypeList", False);
	st->dnd_protocol = XInternAtom(dpy, "_DND_PROTOCOL", False);
	st->dnd_selection = XInternAtom(dpy, "_DND_SELECTION", False);

	Atom version = 5;
	XChangeProperty(dpy, win, st->xdnd_aware, XA_ATOM, 32,
		PropModeReplace, (unsigned char *)&version, 1);
	st->initialized = true;
}

static void xr_dnd_event_handler(Widget w, XtPointer client_data, XEvent *ev, Boolean *cont) {
	xr_dnd_state *st = (xr_dnd_state *)client_data;
	(void)w; (void)cont;
	if (!st || !ev) return;

	if (ev->type == MapNotify || ev->type == ReparentNotify) {
		xr_dnd_init_atoms(st);
		return;
	}
	if (ev->type != ClientMessage)
		return;

	xr_dnd_init_atoms(st);
	Atom msg = ev->xclient.message_type;
	if (msg == st->dnd_protocol) {
		xr_dnd_offix_drop(st, ev);
	} else if (msg == st->xdnd_enter) {
		xr_dnd_xdnd_enter(st, ev);
	} else if (msg == st->xdnd_position) {
		xr_dnd_xdnd_position(st, ev);
	} else if (msg == st->xdnd_leave) {
		st->best_type = None;
	} else if (msg == st->xdnd_drop) {
		xr_dnd_xdnd_drop(st, ev);
	}
}

void xr_dragdrop_set(Widget top, const char *mime, int slot, _platform_cb dropfunc, _platform_cb dragfunc) {
	if (!top || slot < 0 || slot >= MAX_DRAGDROPS || !mime)
		return;

	xr_dnd_state *st = xr_dnd_get_state(top);
	if (!st) {
		st = calloc(1, sizeof(xr_dnd_state));
		if (!st) return;
		st->target = top;
		st->num_slots = MAX_DRAGDROPS;
		st->drop_types = calloc(MAX_DRAGDROPS, sizeof(Atom));
		if (!st->drop_types) {
			free(st);
			return;
		}
		XtAddCallback(top, XtNdestroyCallback, xr_dnd_destroy, st);
		/* NoEventMask + nonmaskable=True catches ClientMessage; StructureNotifyMask catches realize/map */
		XtAddEventHandler(top, StructureNotifyMask, True, xr_dnd_event_handler, st);
	}

	st->drop_types[slot] = XInternAtom(XtDisplay(top), mime, False);
	st->drop_cb = dropfunc;
	st->drag_cb = dragfunc;
	if (XtIsRealized(top))
		xr_dnd_init_atoms(st);
}

void xr_dragdrop_update(Widget top, const char *mime, int slot) {
	if (!top || slot < 0 || slot >= MAX_DRAGDROPS || !mime)
		return;

	xr_dnd_state *st = xr_dnd_get_state(top);
	if (!st || !st->drop_types)
		return;

	st->drop_types[slot] = XInternAtom(XtDisplay(top), mime, False);
}

/* Helper to read dropped payload without Mowitz XtNdndType/XtNxdndType/XtNdropData resources */
void xr_dragdrop_get_data(Widget top, int *dnd_type, Atom *xdnd_type, char **data, unsigned long *size) {
	xr_dnd_state *st = xr_dnd_get_state(top);
	if (dnd_type)  *dnd_type = st ? st->last_dnd_type : 0;
	if (xdnd_type) *xdnd_type = st ? st->last_xdnd_type : None;
	if (data)      *data = st ? st->drop_data : NULL;
	if (size)      *size = st ? st->drop_size : 0;
}

void xr_dragdrop_register(Widget shell, Atom *drop_types, _platform_cb drop_cb, _platform_cb drag_cb) {
	if (!shell) return;
	xr_dnd_state *st = xr_dnd_get_state(shell);
	if (!st) {
		st = calloc(1, sizeof(xr_dnd_state));
		if (!st) return;
		st->shell = shell;
		active_dnd_state = st;
		XtAddEventHandler(shell, NoEventMask, True, xr_dnd_event_handler, st);
		XtAddCallback(shell, XtNdestroyCallback, xr_dnd_destroy, st);
	}

	if (drop_cb) st->drop_cb = drop_cb;
	if (drag_cb) st->drag_cb = drag_cb;

	if (drop_types) {
		int i;
		for (i = 0; drop_types[i] != None; i++);
		Atom *copy = malloc((i + 1) * sizeof(Atom));
		if (copy) {
			memcpy(copy, drop_types, (i + 1) * sizeof(Atom));
			free(st->drop_types);
			st->drop_types = copy;
		}
	}

	xr_dnd_ensure_atoms(st);
}

void ats_dragdrop_get(ats_wnd w, int *dnd_type, Atom *xdnd_type, char **data, unsigned long *size) {
	xr_dnd_state *st = xr_dnd_get_state(w);
	if (!st) {
		if (dnd_type) *dnd_type = DndNotDnd;
		if (xdnd_type) *xdnd_type = None;
		if (data) *data = NULL;
		if (size) *size = 0;
		return;
	}
	if (dnd_type)  *dnd_type = st->dnd_type;
	if (xdnd_type) *xdnd_type = st->xdnd_type;
	if (data)      *data = (char *)st->drop_data;
	if (size)      *size = st->drop_size;
}

/* =========================================================================
 * 4B. Native X11 XDND v5 Drag-Source (Outgoing Drags, Zero Xft)
 * ========================================================================= */

typedef struct {
	Widget source_widget;
	Display *dpy;
	Window source_win;
	Window current_target;
	Window current_proxy;
	int target_version;
	bool target_accepts;
	bool want_position;
	int suppress_x1, suppress_y1, suppress_x2, suppress_y2;

	Atom mimes[MAX_XDND_SRC_MIMES];
	char *mime_names[MAX_XDND_SRC_MIMES];
	int num_mimes;

	unsigned char *payload;
	unsigned long payload_len;
	_platform_drag_data_cb data_cb;
	void *cb_data;

	/* Atoms */
	Atom xdnd_aware;
	Atom xdnd_proxy;
	Atom xdnd_selection;
	Atom xdnd_enter;
	Atom xdnd_position;
	Atom xdnd_status;
	Atom xdnd_leave;
	Atom xdnd_drop;
	Atom xdnd_finished;
	Atom xdnd_action_copy;
	Atom xdnd_type_list;
	Atom targets_atom;

	/* Drag Preview Window (XRender + Core X11 Font) */
	Window preview_win;
	Picture preview_pic;
	Picture preview_icon_pic;
	Picture preview_mask_pic;
	GC preview_gc;
	XFontStruct *preview_font;
	int preview_w;
	int preview_h;
	int icon_w;
	int icon_h;
	char *preview_label;
	Cursor cursor_accept;
	Cursor cursor_reject;
	XtIntervalId cleanup_timer;
	bool active;
} xr_dnd_source_state;

typedef struct {
	Widget w;
	char *mime_names[MAX_XDND_SRC_MIMES];
	int num_mimes;
	_platform_drag_data_cb data_cb;
	void *cb_data;
	char *preview_label;
	Pixmap preview_icon;
	Pixmap preview_mask;
	int preview_icon_w;
	int preview_icon_h;
	bool pressed;
	int press_x;
	int press_y;
} xr_dnd_widget_binding;

static xr_dnd_source_state *active_src = NULL;
static void xr_dnd_src_cleanup(xr_dnd_source_state *src);
static void xr_dnd_src_finished_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont);
static void xr_dnd_src_widget_destroy_cb(Widget w, XtPointer client, XtPointer call) {
	xr_dnd_source_state *src = (xr_dnd_source_state *)client;
	(void)w; (void)call;
	if (!src) return;
	src->source_widget = NULL;
	src->active = false;
	xr_dnd_src_cleanup(src);
}

/* --- Preview Window Helpers (XRender + Core X11 Font) --- */
static void xr_dnd_preview_draw(xr_dnd_source_state *src) {
	if (!src || src->preview_win == None || src->preview_pic == None)
		return;
	Display *dpy = src->dpy;
	int w = src->preview_w;
	int h = src->preview_h;
	XRenderColor bg = src->target_accepts
		? (XRenderColor) { 0xE800, 0xF200, 0xFF00, 0xF000 }
	: (XRenderColor) { 0xF400, 0xF400, 0xF600, 0xE800 };
	XRenderColor border = src->target_accepts
		? (XRenderColor) { 0x2B00, 0x6C00, 0xB000, 0xFF00 }
	: (XRenderColor) { 0x8800, 0x8800, 0x9000, 0xFF00 };
	XRenderFillRectangle(dpy, PictOpSrc, src->preview_pic, &bg, 0, 0, (unsigned)w, (unsigned)h);
	/* 1px border */
	XRenderFillRectangle(dpy, PictOpSrc, src->preview_pic, &border, 0, 0, (unsigned)w, 1);
	XRenderFillRectangle(dpy, PictOpSrc, src->preview_pic, &border, 0, h - 1, (unsigned)w, 1);
	XRenderFillRectangle(dpy, PictOpSrc, src->preview_pic, &border, 0, 0, 1, (unsigned)h);
	XRenderFillRectangle(dpy, PictOpSrc, src->preview_pic, &border, w - 1, 0, 1, (unsigned)h);
	int content_x = 8;
	if (src->preview_icon_pic != None && src->icon_w > 0 && src->icon_h > 0) {
		int iy = (h - src->icon_h) / 2;
		XRenderComposite(dpy,
			src->preview_mask_pic != None ? PictOpOver : PictOpSrc,
			src->preview_icon_pic,
			src->preview_mask_pic,
			src->preview_pic,
			0, 0, 0, 0,
			content_x, iy,
			(unsigned)src->icon_w, (unsigned)src->icon_h);
		content_x += src->icon_w + 8;
	}
	if (src->preview_gc && src->preview_font && src->preview_label && *src->preview_label) {
		int baseline = (h + src->preview_font->ascent - src->preview_font->descent) / 2;
		XDrawString(dpy, src->preview_win, src->preview_gc,
			content_x, baseline,
			src->preview_label, (int)strlen(src->preview_label));
	}
}

static void xr_dnd_preview_create(xr_dnd_source_state *src, int root_x, int root_y,
	const xr_drag_preview_t *preview, const char *fallback_label) {
	Display *dpy = src->dpy;
	int scr = DefaultScreen(dpy);
	Window root = RootWindow(dpy, scr);
	Visual *vis = DefaultVisual(dpy, scr);
	bool has_icon = (preview && preview->icon != None &&
		preview->icon_width > 0 && preview->icon_height > 0);
	const char *text = NULL;
	if (preview && preview->label) {
		text = preview->label;
	} else if (!has_icon) {
		text = (fallback_label && *fallback_label)
			? fallback_label
			: (src->num_mimes > 0 ? src->mime_names[0] : "Drag");
	}
	if (text && text) {
		src->preview_label = strdup(text);
		src->preview_font = XLoadQueryFont(dpy, helvetica);
		if (!src->preview_font)
			src->preview_font = XLoadQueryFont(dpy, times);
	}
	int text_w = 0;
	if (src->preview_font && src->preview_label)
		text_w = XTextWidth(src->preview_font, src->preview_label, (int)strlen(src->preview_label));
	src->icon_w = has_icon ? preview->icon_width : 0;
	src->icon_h = has_icon ? preview->icon_height : 0;
	int w = 16;
	if (has_icon) w += src->icon_w;
	if (has_icon && text_w > 0) w += 8;
	if (text_w > 0) w += text_w;
	if (w < 32) w = 32;
	if (w > 360) w = 360;
	int h = 26;
	if (has_icon && src->icon_h + 10 > h)
		h = src->icon_h + 10;
	src->preview_w = w;
	src->preview_h = h;
	XSetWindowAttributes swa;
	memset(&swa, 0, sizeof(swa));
	swa.override_redirect = True;
	swa.save_under = True;
	swa.background_pixel = WhitePixel(dpy, scr);
	swa.border_pixel = BlackPixel(dpy, scr);
	src->preview_win = XCreateWindow(dpy, root,
		root_x + DND_PREVIEW_OFFSET_X, root_y + DND_PREVIEW_OFFSET_Y,
		(unsigned)src->preview_w, (unsigned)src->preview_h, 0,
		CopyFromParent, InputOutput, vis,
		CWOverrideRedirect | CWSaveUnder | CWBackPixel | CWBorderPixel, &swa);
	XRenderPictFormat *fmt = XRenderFindVisualFormat(dpy, vis);
	if (fmt) {
		src->preview_pic = XRenderCreatePicture(dpy, src->preview_win, fmt, 0, NULL);
		if (has_icon) {
			src->preview_icon_pic = XRenderCreatePicture(dpy, preview->icon, fmt, 0, NULL);
			if (preview->icon_mask != None) {
				XRenderPictFormat *mask_fmt = XRenderFindStandardFormat(dpy, PictStandardA1);
				if (mask_fmt)
					src->preview_mask_pic = XRenderCreatePicture(dpy, preview->icon_mask, mask_fmt, 0, NULL);
			}
		}
	}
	XGCValues gcv;
	memset(&gcv, 0, sizeof(gcv));
	gcv.foreground = BlackPixel(dpy, scr);
	if (src->preview_font) {
		gcv.font = src->preview_font->fid;
		src->preview_gc = XCreateGC(dpy, src->preview_win, GCForeground | GCFont, &gcv);
	} else {
		src->preview_gc = XCreateGC(dpy, src->preview_win, GCForeground, &gcv);
	}
	XMapRaised(dpy, src->preview_win);
	xr_dnd_preview_draw(src);
}

static void xr_dnd_preview_move(xr_dnd_source_state *src, int root_x, int root_y) {
	if (!src || src->preview_win == None)
		return;
	XMoveWindow(src->dpy, src->preview_win,
		root_x + DND_PREVIEW_OFFSET_X, root_y + DND_PREVIEW_OFFSET_Y);
}

static void xr_dnd_preview_destroy(xr_dnd_source_state *src) {
	if (!src || !src->dpy) return;
	Display *dpy = src->dpy;
	if (src->preview_gc) {
		XFreeGC(dpy, src->preview_gc);
		src->preview_gc = NULL;
	}
	if (src->preview_font) {
		XFreeFont(dpy, src->preview_font);
		src->preview_font = NULL;
	}
	if (src->preview_mask_pic != None) {
		XRenderFreePicture(dpy, src->preview_mask_pic);
		src->preview_mask_pic = None;
	}
	if (src->preview_icon_pic != None) {
		XRenderFreePicture(dpy, src->preview_icon_pic);
		src->preview_icon_pic = None;
	}
	if (src->preview_pic != None) {
		XRenderFreePicture(dpy, src->preview_pic);
		src->preview_pic = None;
	}
	if (src->preview_win != None) {
		XDestroyWindow(dpy, src->preview_win);
		src->preview_win = None;
	}
	free(src->preview_label);
	src->preview_label = NULL;
}

/* --- Cleanup, Timeout & XDND Protocol Helpers --- */
static void xr_dnd_src_cleanup(xr_dnd_source_state *src) {
	int i;
	if (!src) return;
	if (active_src == src)
		active_src = NULL;
	if (src->cleanup_timer) {
		XtRemoveTimeOut(src->cleanup_timer);
		src->cleanup_timer = 0;
	}
	xr_dnd_preview_destroy(src);
	if (src->source_widget) {
		Widget w = src->source_widget;
		src->source_widget = NULL;
		XtRemoveCallback(w, XtNdestroyCallback, xr_dnd_src_widget_destroy_cb, src);
		XtRemoveEventHandler(w, NoEventMask, True, xr_dnd_src_finished_eh, src);
		if (src->xdnd_selection != None)
			XtDisownSelection(w, src->xdnd_selection, CurrentTime);
	}
	if (src->dpy) {
		if (src->cursor_accept != None) XFreeCursor(src->dpy, src->cursor_accept);
		if (src->cursor_reject != None) XFreeCursor(src->dpy, src->cursor_reject);
	}
	for (i = 0; i < src->num_mimes; i++)
		free(src->mime_names[i]);
	free(src->payload);
	free(src);
}

static void xr_dnd_src_timeout_cb(XtPointer client, XtIntervalId *id) {
	xr_dnd_source_state *src = (xr_dnd_source_state *)client;
	(void)id;
	if (!src) return;
	src->cleanup_timer = 0;
	xr_dnd_src_cleanup(src);
}

static void xr_dnd_src_finished_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_dnd_source_state *src = (xr_dnd_source_state *)client;
	(void)w; (void)cont;
	if (!src || !ev || ev->type != ClientMessage)
		return;
	if (ev->xclient.message_type == src->xdnd_finished &&
		(Window)ev->xclient.data.l[0] == src->current_target) {
		xr_dnd_src_cleanup(src);
	}
}

static Window xr_dnd_find_target(Display *dpy, Window root, int root_x, int root_y,
	Atom xdnd_aware, Atom xdnd_proxy, Window *out_proxy, int *out_version) {
	Window cur = root;
	Window child = None;
	int dst_x = root_x, dst_y = root_y;
	Window found_aware = None;
	int found_ver = 0;
	while (cur != None) {
		Atom type = None;
		int format = 0;
		unsigned long count = 0, rem = 0;
		unsigned char *data = NULL;
		if (XGetWindowProperty(dpy, cur, xdnd_aware, 0, 1, False, AnyPropertyType,
			&type, &format, &count, &rem, &data) == Success && data) {
			if (count >= 1 && format == 32) {
				found_aware = cur;
				found_ver = (int)(*(Atom *)data);
			}
			XFree(data);
			if (found_aware != None)
				break;
		}
		if (!XTranslateCoordinates(dpy, root, cur, root_x, root_y, &dst_x, &dst_y, &child) || child == None)
			break;
		cur = child;
	}
	if (found_aware == None) {
		*out_proxy = None;
		*out_version = 0;
		return None;
	}
	Window proxy = found_aware;
	Atom type = None;
	int format = 0;
	unsigned long count = 0, rem = 0;
	unsigned char *data = NULL;
	if (XGetWindowProperty(dpy, found_aware, xdnd_proxy, 0, 1, False, XA_WINDOW,
		&type, &format, &count, &rem, &data) == Success && data) {
		if (type == XA_WINDOW && format == 32 && count >= 1) {
			Window candidate = *(Window *)data;
			unsigned char *pdata = NULL;
			unsigned long pcount = 0;
			if (candidate != None &&
				XGetWindowProperty(dpy, candidate, xdnd_proxy, 0, 1, False, XA_WINDOW,
					&type, &format, &pcount, &rem, &pdata) == Success && pdata) {
				if (pcount >= 1 && *(Window *)pdata == candidate)
					proxy = candidate;
				XFree(pdata);
			}
		}
		XFree(data);
	}
	*out_proxy = proxy;
	*out_version = found_ver > 5 ? 5 : found_ver;
	return found_aware;
}

static void xr_dnd_src_send_enter(xr_dnd_source_state *src) {
	if (!src || src->current_target == None) return;
	XEvent ev;
	memset(&ev, 0, sizeof(ev));
	ev.xany.type = ClientMessage;
	ev.xany.display = src->dpy;
	ev.xclient.window = src->current_target;
	ev.xclient.message_type = src->xdnd_enter;
	ev.xclient.format = 32;
	ev.xclient.data.l[0] = (long)src->source_win;
	ev.xclient.data.l[1] = ((long)src->target_version << 24) | ((src->num_mimes > 3) ? 1L : 0L);
	ev.xclient.data.l[2] = (src->num_mimes > 0) ? (long)src->mimes[0] : None;
	ev.xclient.data.l[3] = (src->num_mimes > 1) ? (long)src->mimes[1] : None;
	ev.xclient.data.l[4] = (src->num_mimes > 2) ? (long)src->mimes[2] : None;
	XSendEvent(src->dpy, src->current_proxy, False, NoEventMask, &ev);
}

static void xr_dnd_src_send_leave(xr_dnd_source_state *src) {
	if (!src || src->current_target == None) return;
	XEvent ev;
	memset(&ev, 0, sizeof(ev));
	ev.xany.type = ClientMessage;
	ev.xany.display = src->dpy;
	ev.xclient.window = src->current_target;
	ev.xclient.message_type = src->xdnd_leave;
	ev.xclient.format = 32;
	ev.xclient.data.l[0] = (long)src->source_win;
	XSendEvent(src->dpy, src->current_proxy, False, NoEventMask, &ev);
	src->current_target = None;
	src->current_proxy = None;
	src->target_accepts = false;
	src->want_position = true;
}

static void xr_dnd_src_send_position(xr_dnd_source_state *src, int root_x, int root_y, Time ts) {
	if (!src || src->current_target == None) return;
	XEvent ev;
	memset(&ev, 0, sizeof(ev));
	ev.xany.type = ClientMessage;
	ev.xany.display = src->dpy;
	ev.xclient.window = src->current_target;
	ev.xclient.message_type = src->xdnd_position;
	ev.xclient.format = 32;
	ev.xclient.data.l[0] = (long)src->source_win;
	ev.xclient.data.l[2] = ((long)root_x << 16) | ((long)root_y & 0xFFFFL);
	ev.xclient.data.l[3] = (long)ts;
	ev.xclient.data.l[4] = (long)src->xdnd_action_copy;
	XSendEvent(src->dpy, src->current_proxy, False, NoEventMask, &ev);
}

static void xr_dnd_src_send_drop(xr_dnd_source_state *src, Time ts) {
	if (!src || src->current_target == None) return;
	XEvent ev;
	memset(&ev, 0, sizeof(ev));
	ev.xany.type = ClientMessage;
	ev.xany.display = src->dpy;
	ev.xclient.window = src->current_target;
	ev.xclient.message_type = src->xdnd_drop;
	ev.xclient.format = 32;
	ev.xclient.data.l[0] = (long)src->source_win;
	ev.xclient.data.l[2] = (long)ts;
	XSendEvent(src->dpy, src->current_proxy, False, NoEventMask, &ev);
}

static Boolean xr_dnd_src_convert_proc(Widget w, Atom *selection, Atom *target,
	Atom *type_return, XtPointer *value_return, unsigned long *length_return, int *format_return) {
	(void)w; (void)selection;
	xr_dnd_source_state *src = active_src;
	if (!src) return False;
	if (*target == src->targets_atom) {
		Atom *targets = (Atom *)XtMalloc((Cardinal)(src->num_mimes * sizeof(Atom)));
		if (!targets) return False;
		memcpy(targets, src->mimes, (size_t)src->num_mimes * sizeof(Atom));
		*type_return = XA_ATOM;
		*value_return = (XtPointer)targets;
		*length_return = (unsigned long)src->num_mimes;
		*format_return = 32;
		return True;
	}
	int i, matched = -1;
	for (i = 0; i < src->num_mimes; i++) {
		if (src->mimes[i] == *target) {
			matched = i;
			break;
		}
	}
	if (matched < 0) return False;
	const unsigned char *bytes = src->payload;
	unsigned long len = src->payload_len;
	if (src->data_cb) {
		const char *dyn = src->data_cb(src->source_widget, src->cb_data, src->mime_names[matched], &len);
		if (dyn) bytes = (const unsigned char *)dyn;
	}
	char *buf = XtMalloc((Cardinal)(len + 1));
	if (!buf) return False;
	if (bytes && len > 0)
		memcpy(buf, bytes, len);
	buf[len] = '\0';
	*type_return = *target;
	*value_return = (XtPointer)buf;
	*length_return = len;
	*format_return = 8;
	return True;
}

static void xr_dnd_src_lose_proc(Widget w, Atom *selection) {
	(void)w; (void)selection;
	if (active_src && !active_src->active)
		xr_dnd_src_cleanup(active_src);
}

static void xr_dnd_src_finish_drag(xr_dnd_source_state *src, bool accepted, Time ts) {
	Display *dpy = src->dpy;
	XUngrabPointer(dpy, ts);
	XUngrabKeyboard(dpy, ts);
	xr_dnd_preview_destroy(src);
	src->active = false;
	if (accepted && src->current_target != None && src->source_widget) {
		XtAppContext app = XtWidgetToApplicationContext(src->source_widget);
		XtAddEventHandler(src->source_widget, NoEventMask, True, xr_dnd_src_finished_eh, src);
		xr_dnd_src_send_drop(src, ts);
		XFlush(dpy);
		/* Fallback: free state and release XdndSelection after 2s if XdndFinished never arrives */
		src->cleanup_timer = XtAppAddTimeOut(app, 2000, xr_dnd_src_timeout_cb, src);
	} else {
		if (src->current_target != None)
			xr_dnd_src_send_leave(src);
		xr_dnd_src_cleanup(src);
	}
}

static bool xr_drag_begin_internal(Widget w, const char **mimes, int num_mimes,
	const void *payload, unsigned long payload_len,
	_platform_drag_data_cb data_cb, void *client_data,
	const xr_drag_preview_t *preview, Time event_time) {
	if (!w || !mimes || num_mimes <= 0 || !XtIsRealized(w))
		return false;
	if (active_src)
		xr_dnd_src_cleanup(active_src);
	xr_dnd_source_state *src = calloc(1, sizeof(xr_dnd_source_state));
	if (!src) return false;
	Display *dpy = XtDisplay(w);
	src->source_widget = w;
	src->dpy = dpy;
	src->source_win = XtWindow(w);
	src->want_position = true;
	src->active = true;
	src->data_cb = data_cb;
	src->cb_data = client_data;
	XtAddCallback(w, XtNdestroyCallback, xr_dnd_src_widget_destroy_cb, src);
	src->xdnd_aware = XInternAtom(dpy, "XdndAware", False);
	src->xdnd_proxy = XInternAtom(dpy, "XdndProxy", False);
	src->xdnd_selection = XInternAtom(dpy, "XdndSelection", False);
	src->xdnd_enter = XInternAtom(dpy, "XdndEnter", False);
	src->xdnd_position = XInternAtom(dpy, "XdndPosition", False);
	src->xdnd_status = XInternAtom(dpy, "XdndStatus", False);
	src->xdnd_leave = XInternAtom(dpy, "XdndLeave", False);
	src->xdnd_drop = XInternAtom(dpy, "XdndDrop", False);
	src->xdnd_finished = XInternAtom(dpy, "XdndFinished", False);
	src->xdnd_action_copy = XInternAtom(dpy, "XdndActionCopy", False);
	src->xdnd_type_list = XInternAtom(dpy, "XdndTypeList", False);
	src->targets_atom = XInternAtom(dpy, "TARGETS", False);
	int count = num_mimes > MAX_XDND_SRC_MIMES ? MAX_XDND_SRC_MIMES : num_mimes;
	int i;
	for (i = 0; i < count; i++) {
		src->mimes[i] = XInternAtom(dpy, mimes[i], False);
		src->mime_names[i] = strdup(mimes[i]);
	}
	src->num_mimes = count;
	if (payload && payload_len > 0) {
		src->payload = malloc(payload_len + 1);
		if (src->payload) {
			memcpy(src->payload, payload, payload_len);
			src->payload[payload_len] = '\0';
			src->payload_len = payload_len;
		}
	}
	XChangeProperty(dpy, src->source_win, src->xdnd_type_list, XA_ATOM, 32,
		PropModeReplace, (unsigned char *)src->mimes, src->num_mimes);
	if (!XtOwnSelection(w, src->xdnd_selection, event_time,
		xr_dnd_src_convert_proc, xr_dnd_src_lose_proc, NULL)) {
		xr_dnd_src_cleanup(src);
		return false;
	}
	src->cursor_accept = XCreateFontCursor(dpy, XC_plus);
	src->cursor_reject = XCreateFontCursor(dpy, XC_X_cursor);
	if (XGrabPointer(dpy, DefaultRootWindow(dpy), False,
		ButtonMotionMask | ButtonReleaseMask,
		GrabModeAsync, GrabModeAsync, None,
		src->cursor_reject, event_time) != GrabSuccess) {
		xr_dnd_src_cleanup(src);
		return false;
	}
	XGrabKeyboard(dpy, DefaultRootWindow(dpy), False, GrabModeAsync, GrabModeAsync, event_time);
	Window q_root, q_child;
	int q_rx = 0, q_ry = 0, q_wx = 0, q_wy = 0;
	unsigned int q_mask = 0;
	XQueryPointer(dpy, DefaultRootWindow(dpy), &q_root, &q_child, &q_rx, &q_ry, &q_wx, &q_wy, &q_mask);
	String w_label = NULL;
	if (XtIsSubclass(w, labelWidgetClass))
		XtVaGetValues(w, XtNlabel, &w_label, NULL);
	xr_dnd_preview_create(src, q_rx, q_ry, preview, w_label);
	active_src = src;
	XtAppContext app = XtWidgetToApplicationContext(w);
	while (src->active && active_src == src) {
		XEvent ev;
		XtAppNextEvent(app, &ev);
		if (ev.type == MotionNotify) {
			int rx = ev.xmotion.x_root;
			int ry = ev.xmotion.y_root;
			Window proxy = None;
			int ver = 0;
			xr_dnd_preview_move(src, rx, ry);
			Window target = xr_dnd_find_target(dpy, DefaultRootWindow(dpy), rx, ry,
				src->xdnd_aware, src->xdnd_proxy, &proxy, &ver);
			if (target != src->current_target) {
				if (src->current_target != None)
					xr_dnd_src_send_leave(src);
				src->current_target = target;
				src->current_proxy = proxy;
				src->target_version = ver;
				if (src->target_accepts) {
					src->target_accepts = false;
					xr_dnd_preview_draw(src);
				}
				src->want_position = true;
				XChangeActivePointerGrab(dpy, ButtonMotionMask | ButtonReleaseMask,
					src->cursor_reject, ev.xmotion.time);
				if (target != None) {
					xr_dnd_src_send_enter(src);
					xr_dnd_src_send_position(src, rx, ry, ev.xmotion.time);
				}
			} else if (target != None) {
				bool in_suppress = !src->want_position &&
					rx >= src->suppress_x1 && rx < src->suppress_x2 &&
					ry >= src->suppress_y1 && ry < src->suppress_y2;
				if (!in_suppress)
					xr_dnd_src_send_position(src, rx, ry, ev.xmotion.time);
			}
		} else if (ev.type == ClientMessage && ev.xclient.message_type == src->xdnd_status) {
			if ((Window)ev.xclient.data.l[0] == src->current_target) {
				bool prev_accepts = src->target_accepts;
				src->target_accepts = (ev.xclient.data.l[1] & 0x1L) != 0;
				src->want_position = (ev.xclient.data.l[1] & 0x2L) != 0;
				int sx = (int)(ev.xclient.data.l[2] >> 16);
				int sy = (int)(ev.xclient.data.l[2] & 0xFFFFL);
				int sw = (int)(ev.xclient.data.l[3] >> 16);
				int sh = (int)(ev.xclient.data.l[3] & 0xFFFFL);
				src->suppress_x1 = sx;
				src->suppress_y1 = sy;
				src->suppress_x2 = sx + sw;
				src->suppress_y2 = sy + sh;
				if (prev_accepts != src->target_accepts)
					xr_dnd_preview_draw(src);
				XChangeActivePointerGrab(dpy, ButtonMotionMask | ButtonReleaseMask,
					src->target_accepts ? src->cursor_accept : src->cursor_reject, CurrentTime);
			}
		} else if (ev.type == Expose && ev.xexpose.window == src->preview_win) {
			if (ev.xexpose.count == 0)
				xr_dnd_preview_draw(src);
		} else if (ev.type == ButtonRelease) {
			bool accepted = src->target_accepts && (src->current_target != None);
			xr_dnd_src_finish_drag(src, accepted, ev.xbutton.time);
			return accepted;
		} else if (ev.type == KeyPress && XLookupKeysym(&ev.xkey, 0) == XK_Escape) {
			xr_dnd_src_finish_drag(src, false, ev.xkey.time);
			return false;
		} else {
			XtDispatchEvent(&ev);
		}
	}
	return false;
}

bool xr_drag_begin(Widget w, const char **mimes, int num_mimes,
	const void *payload, unsigned long payload_len,
	const xr_drag_preview_t *preview, Time event_time) {
	return xr_drag_begin_internal(w, mimes, num_mimes, payload, payload_len,
		NULL, NULL, preview, event_time);
}

static void xr_dnd_widget_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_dnd_widget_binding *b = (xr_dnd_widget_binding *)client;
	(void)cont;
	if (!b || !ev) return;
	if (ev->type == ButtonPress && ev->xbutton.button == Button1) {
		b->pressed = true;
		b->press_x = ev->xbutton.x;
		b->press_y = ev->xbutton.y;
	} else if (ev->type == MotionNotify && b->pressed) {
		int dx = ev->xmotion.x - b->press_x;
		int dy = ev->xmotion.y - b->press_y;
		if (dx * dx + dy * dy >= XDND_DRAG_THRESHOLD * XDND_DRAG_THRESHOLD) {
			b->pressed = false;
			const char *mimes[MAX_XDND_SRC_MIMES];
			int i;
			for (i = 0; i < b->num_mimes; i++)
				mimes[i] = b->mime_names[i];
			xr_drag_preview_t pv = {
			.label = b->preview_label,
			.icon = b->preview_icon,
			.icon_mask = b->preview_mask,
			.icon_width = b->preview_icon_w,
			.icon_height = b->preview_icon_h
			};
			const xr_drag_preview_t *pv_ptr =
				(b->preview_label || b->preview_icon != None) ? &pv : NULL;
			xr_drag_begin_internal(w, mimes, b->num_mimes, NULL, 0,
				b->data_cb, b->cb_data, pv_ptr, ev->xmotion.time);
		}
	} else if (ev->type == ButtonRelease) {
		b->pressed = false;
	}
}

static void xr_dnd_widget_destroy(Widget w, XtPointer client, XtPointer call) {
	xr_dnd_widget_binding *b = (xr_dnd_widget_binding *)client;
	(void)w; (void)call;
	int i;
	if (!b) return;
	for (i = 0; i < b->num_mimes; i++)
		free(b->mime_names[i]);
	free(b->preview_label);
	free(b);
}

static xr_dnd_widget_binding *xr_dnd_find_widget_binding(Widget w) {
	if (!w) return NULL;
	XtCallbackList cbs = NULL;
	XtVaGetValues(w, XtNdestroyCallback, &cbs, NULL);
	if (cbs) {
		int i;
		for (i = 0; cbs[i].callback != NULL; i++) {
			if (cbs[i].callback == xr_dnd_widget_destroy && cbs[i].closure)
				return (xr_dnd_widget_binding *)cbs[i].closure;
		}
	}
	return NULL;
}

void xr_drag_source_set(Widget w, const char **mimes, int num_mimes,
	_platform_drag_data_cb data_cb, void *client_data,
	const xr_drag_preview_t *preview) {
	if (!w || !mimes || num_mimes <= 0)
		return;

	xr_drag_source_clear(w);

	xr_dnd_widget_binding *b = calloc(1, sizeof(xr_dnd_widget_binding));
	if (!b) return;
	b->w = w;
	b->data_cb = data_cb;
	b->cb_data = client_data;
	if (preview) {
		if (preview->label) b->preview_label = strdup(preview->label);
		b->preview_icon = preview->icon;
		b->preview_mask = preview->icon_mask;
		b->preview_icon_w = preview->icon_width;
		b->preview_icon_h = preview->icon_height;
	}
	int count = num_mimes > MAX_XDND_SRC_MIMES ? MAX_XDND_SRC_MIMES : num_mimes;
	int i;
	for (i = 0; i < count; i++)
		b->mime_names[i] = strdup(mimes[i]);
	b->num_mimes = count;
	XtAddEventHandler(w, ButtonPressMask | Button1MotionMask | ButtonReleaseMask,
		False, xr_dnd_widget_eh, b);
	XtAddCallback(w, XtNdestroyCallback, xr_dnd_widget_destroy, b);
}

void xr_drag_source_update_preview(Widget w, const xr_drag_preview_t *preview) {
	xr_dnd_widget_binding *b = xr_dnd_find_widget_binding(w);
	if (!b) return;
	free(b->preview_label);
	b->preview_label = NULL;
	if (preview) {
		if (preview->label)
			b->preview_label = strdup(preview->label);
		b->preview_icon = preview->icon;
		b->preview_mask = preview->icon_mask;
		b->preview_icon_w = preview->icon_width;
		b->preview_icon_h = preview->icon_height;
	} else {
		b->preview_icon = None;
		b->preview_mask = None;
		b->preview_icon_w = 0;
		b->preview_icon_h = 0;
	}
	if (active_src && active_src->active && active_src->source_widget == w &&
		active_src->preview_win != None) {
		Window q_root, q_child;
		int rx = 0, ry = 0, wx = 0, wy = 0;
		unsigned int mask = 0;
		XQueryPointer(active_src->dpy, DefaultRootWindow(active_src->dpy),
			&q_root, &q_child, &rx, &ry, &wx, &wy, &mask);
		String w_label = NULL;
		if (XtIsSubclass(w, labelWidgetClass))
			XtVaGetValues(w, XtNlabel, &w_label, NULL);
		xr_dnd_preview_destroy(active_src);
		xr_dnd_preview_create(active_src, rx, ry, preview, w_label);
	}
}

void xr_drag_source_clear(Widget w) {
	xr_dnd_widget_binding *b = xr_dnd_find_widget_binding(w);
	if (!b) return;

	/* If this widget is currently mid-drag or waiting on XdndFinished, abort/clean up */
	if (active_src && active_src->source_widget == w) {
		if (active_src->active) {
			xr_dnd_src_finish_drag(active_src, false, CurrentTime);
		} else {
			xr_dnd_src_cleanup(active_src);
		}
	}

	XtRemoveEventHandler(w, ButtonPressMask | Button1MotionMask | ButtonReleaseMask,
		False, xr_dnd_widget_eh, b);
	XtRemoveCallback(w, XtNdestroyCallback, xr_dnd_widget_destroy, b);

	xr_dnd_widget_destroy(w, b, NULL);
}
