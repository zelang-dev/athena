#include "athenaP.h"
#include <X11/cursorfont.h>
#include <X11/keysym.h>

static void xr_draw_focus_ring(Widget w) {
	if (!(XRenderCanvasGetStateFlags(w) & XRENDER_STATE_FOCUSED))
		return;
	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	if (width > 2 && height > 2)
		ats_xr_roundrect(w, 0.5, 0.5, (double)width - 1.0, (double)height - 1.0, 3.0, 0x3884F4E6, false);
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
static bool xr_parse_gradient(Display *dpy, const char *spec, xr_gradient_spec *out);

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

static XRenderFont *xr_global_font = NULL;

XRenderFont *ats_xrfont_default(void) {
	return xr_global_font;
}

void ats_xrfont_set_default(ats_xrfont font) {
	xr_global_font = font ? font->xf : NULL;
}

static const char *xr_map_bdf_name(const char *font_spec) {
	if (!font_spec || !*font_spec) return "tahoma-9.bdf";
	if (strstr(font_spec, ".bdf"))
		return font_spec;
	if (strstr(font_spec, "tahoma")) {
		if (strstr(font_spec, "16") || strstr(font_spec, "18") || strstr(font_spec, "24"))
			return "tahoma-16.bdf";
		return "tahoma-9.bdf";
	}

	if (strstr(font_spec, "logisoso")) return "logisoso46.bdf";
	if (strstr(font_spec, "helvetica") || strstr(font_spec, "helv")) {
		if (strstr(font_spec, "bold") && strstr(font_spec, "-o-")) return "helvBO10.bdf";
		if (strstr(font_spec, "bold")) return "helvB10.bdf";
		if (strstr(font_spec, "-o-")) return "helvO10.bdf";
		if (strstr(font_spec, "-10-")) return "helvR10.bdf";
		if (strstr(font_spec, "-12-")) return "helvR12.bdf";
		return "tahoma-9.bdf";
	}
	if (strstr(font_spec, "times") || strstr(font_spec, "tim")) {
		if (strstr(font_spec, "bold") && strstr(font_spec, "24")) return "timBI24.bdf";
		if (strstr(font_spec, "24")) return "timR24.bdf";
		if (strstr(font_spec, "bold")) return "timB08.bdf";
		if (strstr(font_spec, "-o-") || strstr(font_spec, "-i-")) return "timI08.bdf";
		return "timR08.bdf";
	}
	if (strstr(font_spec, "lucida")) return "tahoma-9.bdf";
	return "tahoma-9.bdf";
}

ats_xrfont ats_xrfont_load_named(ats_wnd on, const char *font_spec) {
	if (!on) return NULL;
	const char *bdf = xr_map_bdf_name(font_spec);
	char path[1024];
	const char *dirs[] = {
		ATHENA_DATA,
		"../share",
		"./share",
		NULL
	};
	int i;
	for (i = 0; dirs[i] != NULL; i++) {
		if (!dirs[i] || !*dirs[i]) continue;
		if (strstr(bdf, ".bdf") && strchr(bdf, '/'))
			snprintf(path, sizeof(path), "%s", bdf);
		else
			snprintf(path, sizeof(path), "%s/fonts/%s", dirs[i], bdf);
		ats_xrfont xf = ats_xrfont_load(on, path);
		if (xf)
			return xf;
	}
	return NULL;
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
	MwAniObject *cast;
	char *gradient;
	int frame;
	bool playing;
	XtIntervalId timer;
	Widget canvas;
} xr_animator_state;

#define XR_TAB_MIN_W 50
#define XR_TAB_MAX_W 200
#define MAX_XR_TABS 32

typedef struct {
	Widget root_grid;
	Widget tab_bar;
	Widget page_area;
	Widget buttons[MAX_XR_TABS];
	Widget pages[MAX_XR_TABS];
	char *titles[MAX_XR_TABS];
	Time last_click_time;
	int last_click_idx;
	Boolean rename_open;
	Widget rename_popup;
	Widget rename_field;
	int rename_idx;
	int count;
	int active_idx;
	int scroll_x;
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

	XRenderDrawContext *ctx = XRenderCanvasGetContext(w);
	if (ctx && XtParent(w)) {
		Pixel pbg = 0;
		XtVaGetValues(XtParent(w), XtNbackground, &pbg, NULL);
		XrSetColorPixel(ctx, w->core.colormap, pbg, 255);
		XrClear(ctx, 0, 0, width, height);
	}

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

	xr_draw_focus_ring(w);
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
	if (!st || !ev) return;

	if (ev->type == ButtonPress) {
		if (ev->xbutton.button == Button4 || ev->xbutton.button == Button5) {
			double delta = (ev->xbutton.button == Button4) ? 0.05 : -0.05;
			double v = st->value + delta;
			if (v < 0.0) v = 0.0;
			if (v > 1.0) v = 1.0;
			if (v != st->value) {
				st->value = v;
				XRenderCanvasRedraw(w);
				if (st->cb)
					st->cb(w, st->cb_data, (XtPointer)(intptr_t)(st->value * 100.0));
			}
			return;
		}
		if (ev->xbutton.button == Button1) {
			st->dragging = true;
			xr_slider_update_pos(w, st, ev->xbutton.x, ev->xbutton.y);
		}
	} else if (ev->type == KeyPress) {
		KeySym ks = XLookupKeysym(&ev->xkey, 0);
		double delta = 0.0;
		if (ks == XK_Right || ks == XK_KP_Right || ks == XK_Up || ks == XK_KP_Up)
			delta = 0.05;
		else if (ks == XK_Left || ks == XK_KP_Left || ks == XK_Down || ks == XK_KP_Down)
			delta = -0.05;
		if (delta != 0.0) {
			double v = st->value + delta;
			if (v < 0.0) v = 0.0;
			if (v > 1.0) v = 1.0;
			if (v != st->value) {
				st->value = v;
				XRenderCanvasRedraw(w);
				if (st->cb)
					st->cb(w, st->cb_data, (XtPointer)(intptr_t)(st->value * 100.0));
			}
		}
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

	int w_px = width > 0 ? width : (vertical ? 30 : 120);
	int h_px = height > 0 ? height : (vertical ? 120 : 30);

	/* Swap dimensions if caller passed length-first (e.g., ats_vslider_set(on, 100, 30)) */
	if (vertical && w_px > h_px) {
		int tmp = w_px;
		w_px = h_px;
		h_px = tmp;
	} else if (!vertical && h_px > w_px) {
		int tmp = w_px;
		w_px = h_px;
		h_px = tmp;
	}

	Widget w = XtVaCreateManagedWidget(vertical ? "VSlider" : "Slider",
		xrCanvasWidgetClass, on,
		XtNwidth, w_px,
		XtNheight, h_px,
		XtNborderWidth, 0,
		NULL);

	XtAddCallback(w, XtNexposeCallback, xr_slider_expose, st);
	XtAddCallback(w, XtNinputCallback, xr_slider_input, st);
	XtAddCallback(w, XtNdestroyCallback, xr_free_state_cb, st);
	return w;
}

/* --- Spinner (Form + Editable TextField + Step Buttons) --- */

typedef struct {
	Widget container;
	Widget field;
	Widget btn_box;
	int min;
	int max;
	int step;
	int value;
	int pressed_btn;   /* 0 = none, 1 = up, -1 = down */
	_platform_cb cb;
	void *cb_data;
} xr_spinner_state;

static void xr_spinner_sync_field(xr_spinner_state *st) {
	if (!st || !st->field) return;
	char buf[32];
	snprintf(buf, sizeof(buf), "%d", st->value);
	XtVaSetValues(st->field, XtNstring, buf, NULL);
}

static void xr_spinner_commit_text(xr_spinner_state *st, bool notify) {
	if (!st || !st->field) return;
	String str = TextFieldGetString(st->field);
	int parsed = st->value;
	if (str && *str) {
		char *endp = NULL;
		long v = strtol(str, &endp, 10);
		if (endp != str)
			parsed = (int)v;
	}
	XtFree(str);

	if (parsed < st->min) parsed = st->min;
	if (parsed > st->max) parsed = st->max;

	bool changed = (parsed != st->value);
	st->value = parsed;
	xr_spinner_sync_field(st);
	if ((changed || notify) && st->cb)
		st->cb(st->container, st->cb_data, (XtPointer)(intptr_t)st->value);
}

static void xr_spinner_field_activate(Widget w, XtPointer client, XtPointer call) {
	xr_spinner_state *st = (xr_spinner_state *)client;
	(void)w; (void)call;
	xr_spinner_commit_text(st, true);
}

static void xr_spinner_step(xr_spinner_state *st, int dir) {
	if (!st) return;
	xr_spinner_commit_text(st, false);
	int next = st->value + dir * st->step;
	if (next < st->min) next = st->min;
	if (next > st->max) next = st->max;
	if (next != st->value) {
		st->value = next;
		xr_spinner_sync_field(st);
		if (st->cb)
			st->cb(st->container, st->cb_data, (XtPointer)(intptr_t)st->value);
	}
	if (st->btn_box)
		XRenderCanvasRedraw(st->btn_box);
}

static void xr_spinner_btns_expose(Widget w, XtPointer client, XtPointer call) {
	xr_spinner_state *st = (xr_spinner_state *)client;
	(void)call;
	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	if (width <= 0 || height <= 0) return;

	int half_h = (int)height / 2;
	ats_xr_clear(w, 0, 0, width, height);

	/* Up button */
	ats_xr_rect(w, 0, 0, (int)width, half_h,
		st->pressed_btn == 1 ? 0xCBD5E1FF : 0xE2E8F0FF, true);
	ats_xr_rect(w, 0, 0, (int)width, half_h, 0x94A3B8FF, false);
	ats_xr_text(w, 5, half_h - 2, "+", 0x0F172AFF);

	/* Down button */
	ats_xr_rect(w, 0, half_h, (int)width, (int)height - half_h,
		st->pressed_btn == -1 ? 0xCBD5E1FF : 0xE2E8F0FF, true);
	ats_xr_rect(w, 0, half_h, (int)width, (int)height - half_h, 0x94A3B8FF, false);
	ats_xr_text(w, 6, (int)height - 3, "-", 0x0F172AFF);
	xr_draw_focus_ring(w);
}

static void xr_spinner_btns_input(Widget w, XtPointer client, XtPointer call) {
	xr_spinner_state *st = (xr_spinner_state *)client;
	XRenderCanvasCallbackStruct *cbs = (XRenderCanvasCallbackStruct *)call;
	XEvent *ev = cbs ? cbs->event : NULL;
	if (!st || !ev) return;

	Dimension height = 0;
	XtVaGetValues(w, XtNheight, &height, NULL);
	int half_h = (int)height / 2;

	if (ev->type == ButtonPress) {
		if (ev->xbutton.button == Button4) {
			xr_spinner_step(st, 1);
		} else if (ev->xbutton.button == Button5) {
			xr_spinner_step(st, -1);
		} else if (ev->xbutton.button == Button1) {
			st->pressed_btn = (ev->xbutton.y < half_h) ? 1 : -1;
			xr_spinner_step(st, st->pressed_btn);
		}
	} else if (ev->type == ButtonRelease && st->pressed_btn != 0) {
		st->pressed_btn = 0;
		XRenderCanvasRedraw(w);
	} else if (ev->type == KeyPress) {
		KeySym ks = XLookupKeysym(&ev->xkey, 0);
		if (ks == XK_Up || ks == XK_KP_Up) {
			xr_spinner_step(st, 1);
		} else if (ks == XK_Down || ks == XK_KP_Down) {
			xr_spinner_step(st, -1);
		} else if (ks == XK_Return || ks == XK_KP_Enter) {
			xr_spinner_commit_text(st, true);
		}
	}
}

static void xr_spinner_key_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_spinner_state *st = (xr_spinner_state *)client;
	(void)cont;
	if (!st || !ev) return;

	if (ev->type == KeyPress) {
		KeySym ks = XLookupKeysym(&ev->xkey, 0);
		if (ks == XK_Up || ks == XK_KP_Up) {
			xr_spinner_step(st, 1);
			if (cont) *cont = False;
			return;
		} else if (ks == XK_Down || ks == XK_KP_Down) {
			xr_spinner_step(st, -1);
			if (cont) *cont = False;
			return;
		}

		/* Allow Ctrl shortcuts (copy, paste, cut, select-all) */
		if (ev->xkey.state & ControlMask)
			return;

		char buf[16];
		KeySym sym = NoSymbol;
		int len = XLookupString(&ev->xkey, buf, (int)sizeof(buf) - 1, &sym, NULL);
		if (len > 0) {
			unsigned char ch = (unsigned char)buf[0];
			/* Ignore control characters (Backspace=0x08, Tab=0x09, Return=0x0D, Esc=0x1B, Del=0x7F) */
			if (ch >= 0x20 && ch != 0x7F) {
				bool allow = (ch >= '0' && ch <= '9');
				if (!allow && ch == '-' && st->min < 0) {
					XawTextPosition pos = TextFieldGetInsertionPosition(w);
					String cur = TextFieldGetString(w);
					if (pos == 0 && (!cur || cur[0] != '-'))
						allow = true;
					XtFree(cur);
				}
				if (!allow && cont)
					*cont = False;
			}
		}
	} else if (ev->type == ButtonPress) {
		if (ev->xbutton.button == Button4) {
			xr_spinner_step(st, 1);
			if (cont) *cont = False;
		} else if (ev->xbutton.button == Button5) {
			xr_spinner_step(st, -1);
			if (cont) *cont = False;
		}
	} else if (ev->type == FocusOut) {
		xr_spinner_commit_text(st, false);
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

	char buf[32];
	snprintf(buf, sizeof(buf), "%d", st->value);

	st->container = XtVaCreateManagedWidget("Spinner", formWidgetClass, on,
		XtNwidth, 92,
		XtNheight, 24,
		XtNborderWidth, 1,
		XtNdefaultDistance, 0,
		NULL);

	st->field = XtVaCreateManagedWidget("spinnerField", textfieldWidgetClass, st->container,
		XtNwidth, 72,
		XtNheight, 22,
		XtNborderWidth, 0,
		XtNbackground, 0xFFFFFF,
		XtNeditable, True,
		XtNallowSelection, True,
		XtNdisplayCaret, False,
		XtNstring, buf,
		XtNleft, XawChainLeft,
		XtNright, XawChainRight,
		NULL);
	TextFieldAutoFocus(st->field);
	ats_clipboard_bind(st->field);
	XawFocusInstall(st->field, False);

	st->btn_box = XtVaCreateManagedWidget("spinnerBtns", xrCanvasWidgetClass, st->container,
		XtNwidth, 18,
		XtNheight, 22,
		XtNborderWidth, 0,
		XtNfromHoriz, st->field,
		XtNleft, XawChainRight,
		XtNright, XawChainRight,
		NULL);

	XtAddCallback(st->field, XtNactivateCallback, xr_spinner_field_activate, st);
	XtAddEventHandler(st->field, KeyPressMask | ButtonPressMask | FocusChangeMask,
		False, xr_spinner_key_eh, st);
	XtAddCallback(st->btn_box, XtNexposeCallback, xr_spinner_btns_expose, st);
	XtAddCallback(st->btn_box, XtNinputCallback, xr_spinner_btns_input, st);
	XtAddCallback(st->container, XtNdestroyCallback, xr_free_state_cb, st);
	return st->container;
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

	/* Pick high-contrast foreground colors based on gradient luminance */
	uint32_t fg_text = 0xFFFFFFFF; /* Crisp white text over Blue -> Red */
	uint32_t fg_shape = 0xFEF08AFF; /* Warm light-yellow outline for high contrast */
	xr_gradient_spec gs;
	int i;
	if (st->gradient && xr_parse_gradient(XtDisplay(w), st->gradient, &gs)) {
		uint32_t avg_luma = 0;
		for (i = 0; i < gs.num_stops; i++) {
			uint32_t r = gs.stops[i].red >> 8;
			uint32_t g = gs.stops[i].green >> 8;
			uint32_t b = gs.stops[i].blue >> 8;
			avg_luma += (r * 3 + g * 6 + b);
		}
		avg_luma /= (uint32_t)gs.num_stops;
		if (avg_luma >= 1280) {
			fg_text = 0x0F172AFF;
			fg_shape = 0x1E293BFF;
		}
	}

	XRenderDrawContext *ctx = XRenderCanvasGetContext(w);
	MwAniObject *obj;
	double t = (double)st->frame / 100.0;
	for (obj = st->cast; obj != NULL; obj = obj->next) {
		if (!obj->script || !obj->script->visible) continue;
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
			int rw = ow > 0 ? ow : 20;
			int rh = oh > 0 ? oh : 20;
			/* Subtle dark drop-shadow + crisp 2px outline */
			ats_xr_rect(w, x + 1, y + 1, rw, rh, 0x00000088, false);
			if (ctx) {
				uint8_t r, g, b, a;
				unpack_rgba(fg_shape, &r, &g, &b, &a);
				XrSetColorRGBA(ctx, r, g, b, a);
				XrDrawRect(ctx, x, y, (unsigned int)rw, (unsigned int)rh, 2);
			}
		} else if (obj->type == MW_ANI_LINE && ctx) {
			uint8_t r, g, b, a;
			unpack_rgba(fg_shape, &r, &g, &b, &a);
			XrSetColorRGBA(ctx, r, g, b, a);
			XrDrawLine(ctx, x, y, x + ow, y + oh, 2.0);
		} else if (obj->type == MW_ANI_ARC && ctx) {
			uint8_t r, g, b, a;
			unpack_rgba(fg_shape, &r, &g, &b, &a);
			XrSetColorRGBA(ctx, r, g, b, a);
			double rad = (ow > 0 ? ow : 20) * 0.5;
			XrDrawRoundedRect(ctx, x, y, ow > 0 ? ow : 20, oh > 0 ? oh : 20, rad, 2.0);
		} else if (obj->type == MW_ANI_STRING && obj->string) {
			/* 1px drop-shadow behind text so labels remain legible across any gradient band */
			ats_xr_text(w, x + 1, y + 1, obj->string, 0x000000AA);
			ats_xr_text(w, x, y, obj->string, fg_text);
		}
	}
}

static void xr_animator_input(Widget w, XtPointer client, XtPointer call) {
	xr_animator_state *st = (xr_animator_state *)client;
	XRenderCanvasCallbackStruct *cbs = (XRenderCanvasCallbackStruct *)call;
	XEvent *ev = cbs ? cbs->event : NULL;
	if (!st || !ev) return;

	if (ev->type == ButtonPress) {
		Widget shell = w;
		while (shell && !XtIsShell(shell))
			shell = XtParent(shell);
		if (shell)
			XtSetKeyboardFocus(shell, w);
		if (XtIsRealized(w))
			XSetInputFocus(XtDisplay(w), XtWindow(w), RevertToParent, CurrentTime);

		if (ev->xbutton.button == Button2 ||
			(ev->xbutton.button == Button1 && (ev->xbutton.state & ShiftMask))) {
			/* Toggle continuous play / stop */
			if (st->playing) {
				st->playing = false;
				if (st->timer) {
					XtRemoveTimeOut(st->timer);
					st->timer = 0;
				}
			} else {
				st->playing = true;
				st->timer = XtAppAddTimeOut(XtWidgetToApplicationContext(w),
					33, xr_animator_tick, st);
			}
		} else if (ev->xbutton.button == Button1) {
			/* If playing, stop; otherwise advance a single frame */
			if (st->playing) {
				st->playing = false;
				if (st->timer) {
					XtRemoveTimeOut(st->timer);
					st->timer = 0;
				}
			} else {
				st->frame = (st->frame + 1) % 100;
				XRenderCanvasRedraw(w);
			}
		} else if (ev->xbutton.button == Button3) {
			/* Stop and step backward one frame */
			st->playing = false;
			if (st->timer) {
				XtRemoveTimeOut(st->timer);
				st->timer = 0;
			}
			st->frame = (st->frame + 99) % 100;
			XRenderCanvasRedraw(w);
		}
		return;
	}

	if (ev->type != KeyPress) return;

	KeySym ks = XLookupKeysym(&ev->xkey, 0);
	if (ks == XK_c || ks == XK_C) {
		if (!st->playing) {
			st->playing = true;
			st->timer = XtAppAddTimeOut(XtWidgetToApplicationContext(w),
				33, xr_animator_tick, st);
		}
	} else if (ks == XK_s || ks == XK_S) {
		st->playing = false;
		if (st->timer) {
			XtRemoveTimeOut(st->timer);
			st->timer = 0;
		}
	} else if (ks == XK_p || ks == XK_P) {
		st->playing = false;
		if (st->timer) {
			XtRemoveTimeOut(st->timer);
			st->timer = 0;
		}
		st->frame = (st->frame + 99) % 100;
		XRenderCanvasRedraw(w);
	} else if (ks == XK_n || ks == XK_N) {
		st->playing = false;
		if (st->timer) {
			XtRemoveTimeOut(st->timer);
			st->timer = 0;
		}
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
static void xr_tabs_select(xr_tabs_state *st, int idx);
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

static int xr_tab_calc_width(Widget btn, const char *title) {
	int len = title ? (int)strlen(title) : 0;
	int text_w = len * 8;

	if (btn && len > 0) {
		XRenderDrawContext *ctx = XRenderCanvasGetContext(btn);
		if (ctx) {
			XRenderFont *df = ats_xrfont_default();
			if (df)
				ctx->font = df;
			else if (!ctx->font)
				ctx->font = &((XRenderCanvasWidget)btn)->canvas.builtin_font;

			if (ctx->font)
				text_w = XrTextWidth(ctx, title, len);
		}
	}

	int w = text_w + 16;
	if (w < XR_TAB_MIN_W) w = XR_TAB_MIN_W;
	if (w > XR_TAB_MAX_W) w = XR_TAB_MAX_W;
	return w;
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

	int row_h = 24;
	int hspace = 1;
	int row_of[MAX_XR_TABS] = {0};
	int x_of[MAX_XR_TABS] = {0};
	int w_of[MAX_XR_TABS] = {0};
	int cur_x = 2;
	int rows = 1;
	int i, r;

	/* 1. Compute natural row wrapping */
	for (i = 0; i < st->count; i++) {
		if (!st->buttons[i]) continue;
		int bw = xr_tab_calc_width(st->buttons[i], st->titles[i]);

		if (cur_x > 2 && cur_x + bw + hspace > (int)avail_w) {
			rows++;
			cur_x = 2;
		}
		row_of[i] = rows - 1;
		x_of[i] = cur_x;
		w_of[i] = bw;
		cur_x += bw + hspace;
	}

	/* 2. Shuffle active tab's row to the front (bottom) row and stack rows with 0px gap */
	int active_row = (st->active_idx >= 0 && st->active_idx < st->count) ? row_of[st->active_idx] : (rows - 1);
	int overlap = (rows > 1) ? 2 : 0;
	int step_y = row_h - overlap;
	int bar_h = row_h + (rows - 1) * step_y;
	int vis_row_of[MAX_XR_TABS] = {0};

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
		vis_row_of[i] = visual_row;

		bool is_active = (i == st->active_idx);
		int y_pos = visual_row * step_y + (is_active ? 0 : 2);
		int h_btn = is_active ? row_h : (row_h - 2);

		if (XtIsRealized(st->buttons[i])) {
			XtConfigureWidget(st->buttons[i], (Position)x_of[i], (Position)y_pos,
				(Dimension)w_of[i], (Dimension)h_btn, 0);
		} else {
			XtVaSetValues(st->buttons[i], XtNx, x_of[i], XtNy, y_pos,
				XtNwidth, w_of[i], XtNheight, h_btn, NULL);
		}
	}

	/* 3. Raise rows back-to-front so lower rows overlap upper rows cleanly, active tab on top */
	for (r = 0; r < rows; r++) {
		for (i = 0; i < st->count; i++) {
			if (st->buttons[i] && XtIsRealized(st->buttons[i]) &&
				vis_row_of[i] == r && i != st->active_idx) {
				XRaiseWindow(XtDisplay(st->buttons[i]), XtWindow(st->buttons[i]));
			}
		}
	}
	if (st->active_idx >= 0 && st->active_idx < st->count &&
		st->buttons[st->active_idx] && XtIsRealized(st->buttons[st->active_idx])) {
		XRaiseWindow(XtDisplay(st->buttons[st->active_idx]), XtWindow(st->buttons[st->active_idx]));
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
			XtVaSetValues(st->pages[i], XtNwidth, page_w, XtNheight, page_h, NULL);
		}
	}
}

static void xr_tabs_ensure_visible(xr_tabs_state *st, int idx) {
	if (!st || idx < 0 || idx >= st->count || !st->buttons[idx] || !st->tab_bar) return;
	Dimension bar_w = 0;
	XtVaGetValues(st->tab_bar, XtNwidth, &bar_w, NULL);
	if (bar_w == 0) return;

	int i, tab_x = 4;
	for (i = 0; i < idx; i++) {
		if (!st->buttons[i]) continue;
		Dimension bw = 0;
		XtVaGetValues(st->buttons[i], XtNwidth, &bw, NULL);
		tab_x += (int)bw + 2;
	}
	Dimension cur_w = 0;
	XtVaGetValues(st->buttons[idx], XtNwidth, &cur_w, NULL);

	if (tab_x < st->scroll_x + 4)
		st->scroll_x = tab_x - 4;
	else if (tab_x + (int)cur_w > st->scroll_x + (int)bar_w - 4)
		st->scroll_x = tab_x + (int)cur_w - (int)bar_w + 4;

	xr_tabs_relayout_bar(st);
}

static void xr_tabs_wheel_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_tabs_state *st = (xr_tabs_state *)client;
	(void)w;
	if (!st || !ev || ev->type != ButtonPress || st->count <= 1) return;

	if (ev->xbutton.button == Button4 || ev->xbutton.button == Button5) {
		int dir = (ev->xbutton.button == Button4) ? -1 : 1;
		int next = st->active_idx + dir;
		if (next < 0) next = 0;
		if (next >= st->count) next = st->count - 1;
		if (next != st->active_idx)
			xr_tabs_select(st, next);
		if (cont) *cont = False;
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
	if (XtIsSubclass(w, textfieldWidgetClass) ||
		XtIsSubclass(w, asciiTextWidgetClass) ||
		XtIsSubclass(w, richtextWidgetClass))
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
	xr_tabs_relayout_bar(st);

	int i;
	for (i = 0; i < st->count; i++) {
		bool active = (i == idx);
		if (st->buttons[i])
			XRenderCanvasRedraw(st->buttons[i]);

		if (!st->is_tabbing_only && st->pages[i]) {
			XtSetMappedWhenManaged(st->pages[i], active ? True : False);
			if (XtIsRealized(st->pages[i])) {
				if (active) {
					XtMapWidget(st->pages[i]);
					XRaiseWindow(XtDisplay(st->pages[i]), XtWindow(st->pages[i]));
					if (XtIsSubclass(st->pages[i], xrCanvasWidgetClass))
						XRenderCanvasRedraw(st->pages[i]);
					Widget focus_w = xr_find_focusable_child(st->pages[i]);
					if (!focus_w && XtIsSubclass(st->pages[i], xrCanvasWidgetClass))
						focus_w = st->pages[i];
					Widget top = st->root_grid;
					while (top && !XtIsShell(top))
						top = XtParent(top);
					bool tab_has_focus = (st->buttons[idx] &&
						(XRenderCanvasGetStateFlags(st->buttons[idx]) & XRENDER_STATE_FOCUSED));
					if (!tab_has_focus) {
						Time tm = CurrentTime;
						if (focus_w && XtCallAcceptFocus(focus_w, &tm)) {
							/* AcceptFocus set XtSetKeyboardFocus + XSetInputFocus + widget caret */
						} else if (top) {
							XtSetKeyboardFocus(top, None);
						}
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

static void xr_tab_rename_commit(Widget w, XtPointer client, XtPointer call);
static void xr_tab_close_rename(xr_tabs_state *st) {
	if (!st || !st->rename_popup || !st->rename_open) return;
	st->rename_open = False;
	XtUngrabPointer(st->rename_popup, CurrentTime);
	XtPopdown(st->rename_popup);
}

static void xr_tab_rename_focus_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_tabs_state *st = (xr_tabs_state *)client;
	(void)cont;
	if (!st || !st->rename_open || ev->type != FocusOut) return;
	if (ev->xfocus.mode == NotifyGrab || ev->xfocus.mode == NotifyUngrab) return;

	xr_tab_rename_commit(w, st, NULL);
}

static void xr_tab_rename_btn_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_tabs_state *st = (xr_tabs_state *)client;
	(void)cont;
	if (!st || !st->rename_popup || ev->type != ButtonPress) return;

	Dimension pw = 0, ph = 0;
	XtVaGetValues(w, XtNwidth, &pw, XtNheight, &ph, NULL);

	/* Commit the rename when clicking outside the popup shell bounds */
	if (ev->xbutton.window != XtWindow(st->rename_field) &&
		(ev->xbutton.x < 0 || ev->xbutton.y < 0 ||
			ev->xbutton.x >= (int)pw || ev->xbutton.y >= (int)ph)) {
		xr_tab_rename_commit(st->rename_field, st, NULL);
	}
}

static void xr_tab_rename_commit(Widget w, XtPointer client, XtPointer call) {
	xr_tabs_state *st = (xr_tabs_state *)client;
	(void)call;
	if (!st || !st->rename_popup) return;

	String val = TextFieldGetString(w);
	if (val && *val && st->rename_idx >= 0 && st->rename_idx < st->count) {
		free(st->titles[st->rename_idx]);
		st->titles[st->rename_idx] = strdup(val);
		int btn_w = xr_tab_calc_width(st->buttons[st->rename_idx], val);
		XtVaSetValues(st->buttons[st->rename_idx], XtNwidth, (Dimension)btn_w, NULL);
		xr_tabs_relayout_bar(st);
		XRenderCanvasRedraw(st->buttons[st->rename_idx]);
		if (st->select_cb)
			st->select_cb(st->tab_bar, st->select_data, (XtPointer)(intptr_t)st->rename_idx);
	}
	XtFree(val);
	xr_tab_close_rename(st);
}

static void xr_tab_rename_key_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_tabs_state *st = (xr_tabs_state *)client;
	(void)w; (void)cont;
	if (st && st->rename_popup && ev->type == KeyPress && XLookupKeysym(&ev->xkey, 0) == XK_Escape) {
		xr_tab_close_rename(st);
	}
}

static void xr_tab_open_rename(xr_tabs_state *st, int idx) {
	if (!st || idx < 0 || idx >= st->count || !st->buttons[idx]) return;
	if (!st->rename_popup) {
		st->rename_popup = XtVaCreatePopupShell("tabRenamePopup",
			overrideShellWidgetClass, st->tab_bar,
			XtNborderWidth, 1,
			NULL);
		st->rename_field = XtVaCreateManagedWidget("tabRenameField",
			textfieldWidgetClass, st->rename_popup,
			XtNwidth, 120,
			XtNheight, 22,
			XtNborderWidth, 0,
			XtNbackground, 0xFFFFFF,
			NULL);
		XtAddCallback(st->rename_field, XtNactivateCallback, xr_tab_rename_commit, st);
		XtAddEventHandler(st->rename_field, KeyPressMask, False, xr_tab_rename_key_eh, st);
		XtAddEventHandler(st->rename_field, FocusChangeMask, False, xr_tab_rename_focus_eh, st);
		XtAddEventHandler(st->rename_popup, ButtonPressMask, False, xr_tab_rename_btn_eh, st);
	}

	st->rename_idx = idx;
	st->rename_open = True;
	Window child;
	int rx = 0, ry = 0;
	Dimension bw = 0, bh = 0;
	XtVaGetValues(st->buttons[idx], XtNwidth, &bw, XtNheight, &bh, NULL);
	XTranslateCoordinates(XtDisplay(st->buttons[idx]), XtWindow(st->buttons[idx]),
		DefaultRootWindow(XtDisplay(st->buttons[idx])), 0, 0, &rx, &ry, &child);

	XtVaSetValues(st->rename_popup, XtNx, rx, XtNy, ry, XtNwidth, bw > 90 ? bw : 90, XtNheight, bh, NULL);
	XtVaSetValues(st->rename_field, XtNstring, st->titles[idx] ? st->titles[idx] : "",
		XtNwidth, bw > 90 ? bw : 90, XtNheight, bh, NULL);
	XtPopup(st->rename_popup, XtGrabExclusive);
	XtGrabPointer(st->rename_popup, True, ButtonPressMask, GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
	XtSetKeyboardFocus(st->rename_popup, st->rename_field);
	XSetInputFocus(XtDisplay(st->rename_field), XtWindow(st->rename_field), RevertToParent, CurrentTime);
}

static void xr_tab_btn_cb(Widget w, XtPointer client, XtPointer call) {
	xr_tabs_state *st = (xr_tabs_state *)client;
	XRenderCanvasCallbackStruct *cbs = (XRenderCanvasCallbackStruct *)call;
	Time ev_time = (cbs && cbs->event && cbs->event->type == ButtonRelease)
		? cbs->event->xbutton.time : CurrentTime;
	int i;

	if (!st) return;
	for (i = 0; i < st->count; i++) {
		if (st->buttons[i] == w) {
			bool dbl = (st->is_tabbing_only && st->last_click_idx == i
				&& ev_time != CurrentTime && st->last_click_time != CurrentTime
				&& (ev_time - st->last_click_time) < 400);
			st->last_click_idx = i;
			st->last_click_time = ev_time;
			xr_tabs_select(st, i);
			if (dbl)
				xr_tab_open_rename(st, i);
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

	/* 4. Center label horizontally and vertically, truncating with "..." if needed */
	if (*title) {
		XRenderFont *df = ats_xrfont_default();
		if (df)
			ctx->font = df;
		else if (!ctx->font)
			ctx->font = &((XRenderCanvasWidget)w)->canvas.builtin_font;

		char disp_buf[256];
		const char *label = title;
		int len = (int)strlen(title);
		int max_w = (int)width - 10;
		int tw = XrTextWidth(ctx, label, len);

		if (tw > max_w && max_w > 0) {
			int keep = len;
			if (keep > (int)sizeof(disp_buf) - 4)
				keep = (int)sizeof(disp_buf) - 4;
			while (keep > 0) {
				memcpy(disp_buf, title, (size_t)keep);
				memcpy(disp_buf + keep, "...", 4);
				tw = XrTextWidth(ctx, disp_buf, keep + 3);
				if (tw <= max_w)
					break;
				keep--;
			}
			if (keep == 0) {
				memcpy(disp_buf, "...", 4);
				tw = XrTextWidth(ctx, disp_buf, 3);
			}
			label = disp_buf;
			len = (int)strlen(label);
		}

		int tx = ((int)width - tw) / 2;
		if (tx < 4) tx = 4;
		int ty = ((int)height + ctx->font->ascent - ctx->font->descent) / 2;
		XrSetColorRGBA(ctx, 15, 23, 42, 255);
		XrDrawText(ctx, tx, ty, label, len);
	}

	xr_draw_focus_ring(w);
}

static void xr_tab_btn_key_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_tabs_state *st = (xr_tabs_state *)client;
	if (!st || !ev || ev->type != KeyPress) return;

	KeySym ks = XLookupKeysym(&ev->xkey, 0);
	int i, idx = -1;
	for (i = 0; i < st->count; i++) {
		if (st->buttons[i] == w) { idx = i; break; }
	}
	if (idx < 0) return;

	if (ks == XK_Right || ks == XK_KP_Right || ks == XK_Left || ks == XK_KP_Left) {
		int dir = (ks == XK_Right || ks == XK_KP_Right) ? 1 : -1;
		int next = (idx + dir + st->count) % st->count;
		xr_tabs_select(st, next);
		if (st->buttons[next] && XtIsRealized(st->buttons[next])) {
			Time tm = ev->xkey.time;
			XtCallAcceptFocus(st->buttons[next], &tm);
		}
		if (cont) *cont = False;
	} else if (ks == XK_Tab && !(ev->xkey.state & ShiftMask)) {
		if (!st->is_tabbing_only && st->active_idx >= 0 && st->active_idx < st->count) {
			Time tm = ev->xkey.time;
			Widget page = st->pages[st->active_idx];
			if (page) {
				if (XtIsComposite(page))
					XawFocusNext(page, tm);
				else
					XawFocusNext(w, tm);
				if (cont) *cont = False;
			}
		}
	}
}

static Widget xr_tabs_add_button(xr_tabs_state *st, const char *title, int slot) {
	if (!st || st->count >= MAX_XR_TABS) return NULL;
	int idx = (slot >= 0 && slot < st->count) ? slot : st->count;
	int btn_w = xr_tab_calc_width(NULL, title);

	Widget btn = XtVaCreateManagedWidget("tabButton",
		xrCanvasWidgetClass, st->tab_bar,
		XtNbackground, xr_alloc_color(st->tab_bar, "#FFFFFF"),
		XtNwidth, btn_w,
		XtNheight, 25,
		XtNborderWidth, 0,
		XtNhighlightThickness, 0,
		XtNresizable, True,
		NULL);

	int exact_w = xr_tab_calc_width(btn, title);
	if (exact_w != btn_w)
		XtVaSetValues(btn, XtNwidth, (Dimension)exact_w, NULL);

	XtAddCallback(btn, XtNexposeCallback, xr_tab_btn_expose, st);
	XtAddCallback(btn, XtNcallback, xr_tab_btn_cb, st);
	XtAddEventHandler(btn, ButtonPressMask, False, xr_tabs_wheel_eh, st);
	XtAddEventHandler(btn, KeyPressMask, False, xr_tab_btn_key_eh, st);

	st->buttons[idx] = btn;
	st->titles[idx] = strdup(title ? title : "");
	if (idx == st->count)
		st->count++;

	xr_tabs_relayout_bar(st);
	return btn;
}

static void xr_tab_bar_expose(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	(void)client; (void)cont;
	if (!ev || ev->type != Expose || !XtIsRealized(w)) return;
	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	if (width > 0 && height > 0) {
		Display *dpy = XtDisplay(w);
		Window win = XtWindow(w);
		XSetForeground(dpy, DefaultGCOfScreen(XtScreen(w)), xr_alloc_color(w, "#94A3B8"));
		XDrawLine(dpy, win, DefaultGCOfScreen(XtScreen(w)), 0, (int)height - 1, (int)width - 1, (int)height - 1);
	}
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
	XtAddEventHandler(st->tab_bar, ButtonPressMask, False, xr_tabs_wheel_eh, st);
	XtAddEventHandler(st->tab_bar, ExposureMask, False, xr_tab_bar_expose, st);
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
	XtAddEventHandler(st->tab_bar, ButtonPressMask, False, xr_tabs_wheel_eh, st);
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

	/* Derive bevel colors from the frame's background pixel so colored frames tint their border */
	XColor bg_xc = {.pixel = w->core.background_pixel & 0x00FFFFFFUL};
	XQueryColor(dpy, w->core.colormap, &bg_xc);
	uint32_t lr = bg_xc.red + (0xFFFF - bg_xc.red) / 2;
	uint32_t lg = bg_xc.green + (0xFFFF - bg_xc.green) / 2;
	uint32_t lb = bg_xc.blue + (0xFFFF - bg_xc.blue) / 2;
	XRenderColor light = {(uint16_t)lr, (uint16_t)lg, (uint16_t)lb, 0xFFFF};
	XRenderColor dark = {(uint16_t)(bg_xc.red / 2), (uint16_t)(bg_xc.green / 2), (uint16_t)(bg_xc.blue / 2), 0xFFFF};
	XRenderColor solid = {(uint16_t)(bg_xc.red / 3), (uint16_t)(bg_xc.green / 3), (uint16_t)(bg_xc.blue / 3), 0xFFFF};
	XRenderColor flat = {bg_xc.red, bg_xc.green, bg_xc.blue, 0xFFFF};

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
			for (i = 0; i < sw; i++) {
				XRenderFillRectangle(dpy, PictOpSrc, dst, &light, i, i, (unsigned)(width - i * 2), 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &light, i, i, 1, (unsigned)(height - i * 2));
				XRenderFillRectangle(dpy, PictOpSrc, dst, &dark, i, (int)height - 1 - i, (unsigned)(width - i * 2), 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &dark, (int)width - 1 - i, i, 1, (unsigned)(height - i * 2));
			}
			break;
		case Lowered:
			for (i = 0; i < sw; i++) {
				XRenderFillRectangle(dpy, PictOpSrc, dst, &dark, i, i, (unsigned)(width - i * 2), 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &dark, i, i, 1, (unsigned)(height - i * 2));
				XRenderFillRectangle(dpy, PictOpSrc, dst, &light, i, (int)height - 1 - i, (unsigned)(width - i * 2), 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &light, (int)width - 1 - i, i, 1, (unsigned)(height - i * 2));
			}
			break;
		case Plateau:
		case Trough: {
				/* Ridge/Groove with a flat top/bottom strip between the outer and inner bevels */
				XRenderColor c1 = (st->shadow_type == Plateau) ? light : dark;
				XRenderColor c2 = (st->shadow_type == Plateau) ? dark : light;
				/* Outer bevel (inset 0) */
				XRenderFillRectangle(dpy, PictOpSrc, dst, &c1, 0, 0, width, 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &c1, 0, 0, 1, height);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &c2, 0, (int)height - 1, width, 1);
				XRenderFillRectangle(dpy, PictOpSrc, dst, &c2, (int)width - 1, 0, 1, height);
				/* Flat top / bottom middle band (inset 1) */
				if (width > 2 && height > 2) {
					XRenderFillRectangle(dpy, PictOpSrc, dst, &flat, 1, 1, (unsigned)(width - 2), 1);
					XRenderFillRectangle(dpy, PictOpSrc, dst, &flat, 1, (int)height - 2, (unsigned)(width - 2), 1);
					XRenderFillRectangle(dpy, PictOpSrc, dst, &flat, 1, 1, 1, (unsigned)(height - 2));
					XRenderFillRectangle(dpy, PictOpSrc, dst, &flat, (int)width - 2, 1, 1, (unsigned)(height - 2));
				}
				/* Inner bevel (inset 2) */
				if (width > 4 && height > 4) {
					XRenderFillRectangle(dpy, PictOpSrc, dst, &c2, 2, 2, (unsigned)(width - 4), 1);
					XRenderFillRectangle(dpy, PictOpSrc, dst, &c2, 2, 2, 1, (unsigned)(height - 4));
					XRenderFillRectangle(dpy, PictOpSrc, dst, &c1, 2, (int)height - 3, (unsigned)(width - 4), 1);
					XRenderFillRectangle(dpy, PictOpSrc, dst, &c1, (int)width - 3, 2, 1, (unsigned)(height - 4));
				}
				break;
			}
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
	int pad = clamped + 2;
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
	int pad = st->shadow_width + 2;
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

/* --- 3. ComboBox (Editable TextField + Drop Button + Dismissible OverrideShell List) --- */

typedef struct {
	Widget container;
	Widget field;
	Widget drop_btn;
	Widget popup;
	Widget list;
	char **items;
	int count;
	int highlight_idx;
	bool open;
	_platform_cb handler;
	void *cb_data;
} xr_combo_state;

static void xr_combo_focus_field(xr_combo_state *st) {
	if (!st || !st->field) return;
	Widget shell = st->field;
	while (shell && !XtIsShell(shell))
		shell = XtParent(shell);
	if (shell)
		XtSetKeyboardFocus(shell, st->field);
	if (XtIsRealized(st->field))
		XSetInputFocus(XtDisplay(st->field), XtWindow(st->field), RevertToParent, CurrentTime);
}

static void xr_combo_close_popup(xr_combo_state *st) {
	if (!st || !st->popup || !st->open) return;
	st->open = false;
	XtUngrabKeyboard(st->popup, CurrentTime);
	XtUngrabPointer(st->popup, CurrentTime);
	XtPopdown(st->popup);
	xr_combo_focus_field(st);
}

static void xr_combo_highlight_index(xr_combo_state *st, int idx) {
	if (!st || !st->list || st->count <= 0) return;
	if (idx < 0) idx = 0;
	if (idx >= st->count) idx = st->count - 1;
	st->highlight_idx = idx;
	XawListHighlight(st->list, idx);

	/* Keep highlighted row visible inside the Viewport */
	Widget vp = XtParent(st->list);
	if (vp && XtIsSubclass(vp, viewportWidgetClass)) {
		Dimension list_h = 0, vp_h = 0;
		XtVaGetValues(st->list, XtNheight, &list_h, NULL);
		XtVaGetValues(vp, XtNheight, &vp_h, NULL);
		if (list_h > vp_h && st->count > 0) {
			int item_h = (int)list_h / st->count;
			int target_y = idx * item_h - ((int)vp_h - item_h) / 2;
			if (target_y < 0) target_y = 0;
			if (target_y > (int)list_h - (int)vp_h) target_y = (int)list_h - (int)vp_h;
			XawViewportSetCoordinates(vp, 0, (Position)target_y);
		}
	}
}

static void xr_combo_list_select(Widget w, XtPointer client, XtPointer call) {
	xr_combo_state *st = (xr_combo_state *)client;
	XawListReturnStruct *ret = (XawListReturnStruct *)call;
	(void)w;
	if (!st || !ret) return;

	if (ret->list_index >= 0 && ret->list_index < st->count)
		st->highlight_idx = ret->list_index;

	xr_combo_close_popup(st);
	if (ret->string) {
		XtVaSetValues(st->field, XtNstring, ret->string, NULL);
		if (st->handler)
			st->handler(st->container, st->cb_data, (XtPointer)ret->string);
	}
}

static void xr_combo_wheel_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_combo_state *st = (xr_combo_state *)client;
	(void)w;
	if (!st || !ev || ev->type != ButtonPress) return;
	if (ev->xbutton.button != Button4 && ev->xbutton.button != Button5) return;

	if (st->list && st->count > 0) {
		int step = (ev->xbutton.button == Button4) ? -1 : 1;
		int next = st->highlight_idx + step;
		if (next < 0) next = 0;
		if (next >= st->count) next = st->count - 1;
		xr_combo_highlight_index(st, next);
	}
	if (cont) *cont = False;
}

static void xr_combo_popup_btn_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_combo_state *st = (xr_combo_state *)client;
	if (!st || !st->open || ev->type != ButtonPress) return;

	/* Mouse wheel scrolling inside open Combo popup (Button4 = Up, Button5 = Down) */
	if (ev->xbutton.button == Button4 || ev->xbutton.button == Button5) {
		if (st->list && st->count > 0) {
			int step = (ev->xbutton.button == Button4) ? -1 : 1;
			int next = st->highlight_idx + step;
			if (next < 0) next = 0;
			if (next >= st->count) next = st->count - 1;
			xr_combo_highlight_index(st, next);
		}
		if (cont) *cont = False;
		return;
	}

	/* Check if click happened outside the popup window */
	int rx = ev->xbutton.x_root;
	int ry = ev->xbutton.y_root;
	Window child;
	int px = 0, py = 0;
	Dimension pw = 0, ph = 0;
	XtVaGetValues(w, XtNwidth, &pw, XtNheight, &ph, NULL);
	XTranslateCoordinates(XtDisplay(w), XtWindow(w),
		DefaultRootWindow(XtDisplay(w)), 0, 0, &px, &py, &child);

	if (rx < px || ry < py || rx >= px + (int)pw || ry >= py + (int)ph) {
		xr_combo_close_popup(st);
		if (cont) *cont = False;
	}
}

static bool xr_combo_handle_nav_key(xr_combo_state *st, KeySym ks) {
	if (!st || !st->open || !st->list || st->count <= 0) return false;

	if (ks == XK_Down || ks == XK_KP_Down) {
		int next = (st->highlight_idx < 0) ? 0 : (st->highlight_idx + 1) % st->count;
		xr_combo_highlight_index(st, next);
		return true;
	}
	if (ks == XK_Up || ks == XK_KP_Up) {
		int prev = (st->highlight_idx <= 0) ? (st->count - 1) : (st->highlight_idx - 1);
		xr_combo_highlight_index(st, prev);
		return true;
	}
	if (ks == XK_Tab || ks == XK_ISO_Left_Tab) {
		bool shift = (ks == XK_ISO_Left_Tab);
		xr_combo_close_popup(st);
		if (shift)
			XawFocusPrevious(st->container, CurrentTime);
		else
			XawFocusNext(st->container, CurrentTime);
		return true;
	}
	if (ks == XK_Return || ks == XK_KP_Enter) {
		if (st->highlight_idx >= 0 && st->highlight_idx < st->count &&
			st->items && st->items[st->highlight_idx]) {
			XawListReturnStruct ret;
			ret.string = st->items[st->highlight_idx];
			ret.list_index = st->highlight_idx;
			xr_combo_list_select(st->list, st, &ret);
		} else {
			xr_combo_close_popup(st);
		}
		return true;
	}
	if (ks == XK_Escape) {
		xr_combo_close_popup(st);
		return true;
	}
	return false;
}

static void xr_combo_popup_key_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_combo_state *st = (xr_combo_state *)client;
	(void)w;
	if (!st || !st->open || !ev || ev->type != KeyPress) return;

	KeySym ks = XLookupKeysym(&ev->xkey, 0);
	if (xr_combo_handle_nav_key(st, ks) && cont)
		*cont = False;
}

static void xr_combo_field_activate(Widget w, XtPointer client, XtPointer call) {
	xr_combo_state *st = (xr_combo_state *)client;
	(void)w; (void)call;
	if (!st || !st->field || st->open) return;
	String str = TextFieldGetString(st->field);
	if (st->handler)
		st->handler(st->container, st->cb_data, (XtPointer)(str ? str : ""));
	XtFree(str);
}

static void xr_combo_toggle_popup(Widget w, XtPointer client, XtPointer call) {
	xr_combo_state *st = (xr_combo_state *)client;
	(void)w; (void)call;
	if (!st || !st->popup || st->count <= 0) return;

	xr_combo_focus_field(st);

	if (st->open) {
		xr_combo_close_popup(st);
		return;
	}

	Window child;
	int rx = 0, ry = 0;
	Dimension cw = 0, ch = 0;
	XtVaGetValues(st->container, XtNwidth, &cw, XtNheight, &ch, NULL);
	XTranslateCoordinates(XtDisplay(st->container), XtWindow(st->container),
		DefaultRootWindow(XtDisplay(st->container)), 0, (int)ch, &rx, &ry, &child);

	XtVaSetValues(st->popup, XtNx, rx, XtNy, ry, XtNwidth, cw > 80 ? cw : 120, NULL);
	XtPopup(st->popup, XtGrabExclusive);
	XtGrabPointer(st->popup, True, ButtonPressMask, GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
	/* Grab keyboard with owner_events=False so all keystrokes go directly to st->popup */
	XtGrabKeyboard(st->popup, False, GrabModeAsync, GrabModeAsync, CurrentTime);
	st->open = true;

	int i, match = 0;
	String cur_txt = TextFieldGetString(st->field);
	if (cur_txt && *cur_txt && st->items) {
		for (i = 0; i < st->count; i++) {
			if (st->items[i] && strcmp(st->items[i], cur_txt) == 0) {
				match = i;
				break;
			}
		}
	}
	XtFree(cur_txt);
	xr_combo_highlight_index(st, match);
}

static void xr_combo_field_input_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_combo_state *st = (xr_combo_state *)client;
	(void)w;
	if (!st || !ev) return;

	if (ev->type == ButtonPress) {
		if (ev->xbutton.button == Button4 || ev->xbutton.button == Button5) {
			if (!st->open && st->popup && st->count > 0) {
				xr_combo_toggle_popup(st->drop_btn, st, NULL);
			} else if (st->open) {
				xr_combo_wheel_eh(w, client, ev, cont);
			}
			if (cont) *cont = False;
			return;
		}
		/* Focus this combo's TextField when clicked so Down arrow opens THIS combo */
		if (ev->xbutton.button == Button1) {
			xr_combo_focus_field(st);
			return;
		}
	}

	if (ev->type != KeyPress) return;

	KeySym ks = XLookupKeysym(&ev->xkey, 0);
	if (st->open) {
		if (xr_combo_handle_nav_key(st, ks) && cont)
			*cont = False;
		return;
	}

	if ((ks == XK_Down || ks == XK_KP_Down || ks == XK_Up || ks == XK_KP_Up) &&
		st->popup && st->count > 0) {
		xr_combo_toggle_popup(st->drop_btn, st, NULL);
		if (cont) *cont = False;
	}
}

ats_wnd xr_create_combo(ats_wnd on, char **data, int datasize,
	_platform_cb handler, void *cb_data) {
	xr_combo_state *st = calloc(1, sizeof(xr_combo_state));
	if (!st) return NULL;
	st->items = data;
	st->count = datasize;
	st->highlight_idx = (data && datasize > 0) ? 0 : -1;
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
		XtNeditable, True,
		XtNallowSelection, True,
		XtNdisplayCaret, False,
		XtNstring, ((data && datasize > 0 && data[0]) ? data[0] : ""),
		XtNleft, XawChainLeft,
		XtNright, XawChainRight,
		NULL);
	TextFieldAutoFocus(st->field);
	XawFocusInstall(st->field, False);
	ats_clipboard_bind(st->field);
	XtAddCallback(st->field, XtNactivateCallback, xr_combo_field_activate, st);
	XtAddEventHandler(st->field, ButtonPressMask | KeyPressMask, False, xr_combo_field_input_eh, st);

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
	XtAddEventHandler(st->drop_btn, ButtonPressMask | KeyPressMask, False, xr_combo_field_input_eh, st);
	XtAddCallback(st->container, XtNdestroyCallback, xr_free_state_cb, st);

	if (data && datasize > 0) {
		st->popup = XtVaCreatePopupShell("comboPopup", overrideShellWidgetClass,
			st->container, XtNborderWidth, 1, NULL);
		XtAddEventHandler(st->popup, ButtonPressMask, False, xr_combo_popup_btn_eh, st);
		XtAddEventHandler(st->popup, KeyPressMask, False, xr_combo_popup_key_eh, st);
		Widget vp = XtVaCreateManagedWidget("comboVP", viewportWidgetClass, st->popup,
			XtNallowVert, True, XtNheight, datasize > 8 ? 160 : datasize * 20 + 6,
			XtNborderWidth, 0, NULL);
		st->list = XtVaCreateManagedWidget("comboList", listWidgetClass, vp,
			XtNlist, data,
			XtNnumberStrings, datasize,
			XtNdefaultColumns, 1,
			XtNforceColumns, True,
			NULL);
		XtAddEventHandler(vp, ButtonPressMask, False, xr_combo_wheel_eh, st);
		XtAddEventHandler(st->list, ButtonPressMask, False, xr_combo_wheel_eh, st);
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

		XRenderFont *df = ats_xrfont_default();
		if (df)
			ctx->font = df;
		XrDrawText(ctx, ind_x + ind_sz + 7, ty, label, (int)strlen(label));
	}

	xr_draw_focus_ring(w);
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
	int w = (int)(strlen(mgr->active_tip) * 8) + 18;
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

/* --- 4. Ruler (xrCanvas Graduated Ticks + Fractional Labels + Drag/Key Scroll) --- */

typedef struct {
	int offset_px;     /* Horizontal scroll offset in pixels (matches MwRuler drag/key behavior) */
	int drag_x;
	int pref_height;   /* Caller-supplied height, or 0 to use actual widget height / 26px fallback */
	bool dragging;
	Cursor cursor;
} xr_ruler_state;

static int xr_floor_div(int a, int b) {
	int q = a / b;
	int r = a % b;
	if (r != 0 && ((r < 0) != (b < 0)))
		q--;
	return q;
}

static int xr_pos_mod(int a, int b) {
	int m = a % b;
	if (m < 0) m += b;
	return m;
}

static void xr_ruler_expose(Widget w, XtPointer client, XtPointer call) {
	xr_ruler_state *st = (xr_ruler_state *)client;
	(void)call;
	Dimension width = 0, actual_h = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &actual_h, NULL);
	int height = actual_h > 0 ? (int)actual_h : ((st && st->pref_height > 0) ? st->pref_height : 26);
	if (width <= 0 || height <= 0) return;

	ats_xr_rect(w, 0, 0, width, height, 0xF8FAFCFF, true);
	ats_xr_rect(w, 0, 0, width, height, 0xCBD5E1FF, false);

	/* Scale tick line lengths proportionally to ruler height */
	int h_major = height > 40 ? height / 3 : 12;
	int h_half = height > 40 ? height / 4 : 9;
	int h_quarter = height > 40 ? height / 6 : 6;
	int h_tenth = height > 40 ? height / 10 : 4;
	int label_y = height - h_major - 6;
	if (label_y < 13) label_y = 13;

	int off = st ? st->offset_px : 0;
	/* 100px = 1.0 major unit; 50px = 0.5; 25px = 1/4 tick; 10px = 1/10 tick */
	int start_val = xr_floor_div(-off, 5) * 5 - 10;
	int val, end_val = (-off) + (int)width + 10;
	char num[24];

	XRenderDrawContext *ctx = XRenderCanvasGetContext(w);
	if (ctx && !ctx->font) {
		XRenderFont *df = ats_xrfont_default();
		if (df)
			ctx->font = df;
		else
			ctx->font = &((XRenderCanvasWidget)w)->canvas.builtin_font;
	}

	for (val = start_val; val <= end_val; val += 5) {
		int m100 = xr_pos_mod(val, 100);
		bool is_major = (m100 == 0);
		bool is_half = (m100 == 50);
		bool is_quarter = (m100 == 25 || m100 == 75);
		bool is_tenth = (xr_pos_mod(val, 10) == 0);

		if (!is_major && !is_half && !is_quarter && !is_tenth)
			continue;

		int x = val + off;
		if (x < -30 || x >= (int)width + 30) continue;

		int tick_h = is_major ? h_major : (is_half ? h_half : (is_quarter ? h_quarter : h_tenth));
		if (x >= 0 && x < (int)width)
			ats_xr_rect(w, x, height - tick_h, 1, tick_h, 0x334155FF, true);

		if (is_major) {
			int whole = xr_floor_div(val, 100);
			snprintf(num, sizeof(num), "%d", whole);
			int tw = ctx ? XrTextWidth(ctx, num, (int)strlen(num)) : (int)strlen(num) * 8;
			ats_xr_text(w, x - tw / 2, label_y, num, 0x0F172AFF);
		} else if (is_half) {
			double half_val = (double)val / 100.0;
			snprintf(num, sizeof(num), "%.1f", half_val);
			int tw = ctx ? XrTextWidth(ctx, num, (int)strlen(num)) : (int)strlen(num) * 8;
			ats_xr_text(w, x - tw / 2, label_y, num, 0x475569FF);
		}
	}

	if (XRenderCanvasGetStateFlags(w) & XRENDER_STATE_FOCUSED)
		ats_xr_rect(w, 1, height - 2, (int)width - 2, 2, 0x3884F4E6, true);
}

static void xr_ruler_input(Widget w, XtPointer client, XtPointer call) {
	xr_ruler_state *st = (xr_ruler_state *)client;
	XRenderCanvasCallbackStruct *cbs = (XRenderCanvasCallbackStruct *)call;
	XEvent *ev = cbs ? cbs->event : NULL;
	if (!st || !ev) return;

	if (ev->type == ButtonPress) {
		if (ev->xbutton.button == Button4) {
			st->offset_px += 25;
			XRenderCanvasRedraw(w);
			return;
		}
		if (ev->xbutton.button == Button5) {
			st->offset_px -= 25;
			XRenderCanvasRedraw(w);
			return;
		}
		if (ev->xbutton.button == Button1) {
			st->dragging = true;
			st->drag_x = ev->xbutton.x;
			if (XtIsRealized(w))
				XSetInputFocus(XtDisplay(w), XtWindow(w), RevertToParent, CurrentTime);
		}
	} else if (ev->type == MotionNotify && st->dragging) {
		int dx = ev->xmotion.x - st->drag_x;
		if (dx != 0) {
			st->offset_px += dx;
			st->drag_x = ev->xmotion.x;
			XRenderCanvasRedraw(w);
		}
	} else if (ev->type == ButtonRelease && ev->xbutton.button == Button1) {
		st->dragging = false;
	} else if (ev->type == KeyPress) {
		KeySym ks = XLookupKeysym(&ev->xkey, 0);
		Dimension width = 0;
		XtVaGetValues(w, XtNwidth, &width, NULL);
		int page_step = width > 40 ? (int)width - 20 : 100;
		bool changed = true;

		if (ks == XK_Left)
			st->offset_px += 10;
		else if (ks == XK_Right)
			st->offset_px -= 10;
		else if (ks == XK_Prior || ks == XK_Page_Up)
			st->offset_px += page_step;
		else if (ks == XK_Next || ks == XK_Page_Down)
			st->offset_px -= page_step;
		else if (ks == XK_Home)
			st->offset_px = 0;
		else
			changed = false;

		if (changed)
			XRenderCanvasRedraw(w);
	}
}

static void xr_ruler_realize_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_ruler_state *st = (xr_ruler_state *)client;
	(void)cont;
	if (!st || !ev || ev->type != MapNotify) return;
	if (st->cursor == None && XtIsRealized(w)) {
		st->cursor = XCreateFontCursor(XtDisplay(w), XC_sb_h_double_arrow);
		XDefineCursor(XtDisplay(w), XtWindow(w), st->cursor);
	}
}

static void xr_ruler_destroy(Widget w, XtPointer client, XtPointer call) {
	xr_ruler_state *st = (xr_ruler_state *)client;
	(void)call;
	if (!st) return;
	if (st->cursor != None && XtDisplayOfObject(w))
		XFreeCursor(XtDisplayOfObject(w), st->cursor);
	free(st);
}

ats_wnd xr_create_ruler(ats_wnd on, int width, int height) {
	xr_ruler_state *st = calloc(1, sizeof(xr_ruler_state));
	if (!st) return NULL;

	st->pref_height = height > 0 ? height : 0;
	int init_h = st->pref_height > 0 ? st->pref_height : 26;

	Widget w = XtVaCreateManagedWidget("Ruler", xrCanvasWidgetClass, on,
		XtNwidth, width > 0 ? width : 200,
		XtNheight, init_h,
		XtNborderWidth, 0,
		NULL);

	XtAddCallback(w, XtNexposeCallback, xr_ruler_expose, st);
	XtAddCallback(w, XtNinputCallback, xr_ruler_input, st);
	XtAddCallback(w, XtNdestroyCallback, xr_ruler_destroy, st);
	XtAddEventHandler(w, StructureNotifyMask, False, xr_ruler_realize_eh, st);
	return w;
}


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

	/* Render smooth multi-stop linear gradient scanline-by-scanline (avoids Xorg/Xwayland
	 * vertical XLinearGradient shader bug when p1.x == p2.x and works on every X11 server) */
	double rad = gs.angle_deg * (M_PI / 180.0);
	double sin_a = sin(rad);
	double cos_a = cos(rad);
	double max_proj = fabs(sin_a) * (double)w + fabs(cos_a) * (double)h;
	if (max_proj < 1e-6) max_proj = 1.0;

	int row;
	for (row = 0; row < h; row++) {
		double t = ((double)row * cos_a) / max_proj;
		if (cos_a < 0.0) t += 1.0;
		if (t < 0.0) t = 0.0;
		if (t > 1.0) t = 1.0;

		/* Find surrounding gradient stops */
		double pos = t * (double)(gs.num_stops - 1);
		int idx0 = (int)pos;
		if (idx0 >= gs.num_stops - 1) idx0 = gs.num_stops - 2;
		if (idx0 < 0) idx0 = 0;
		int idx1 = idx0 + 1;
		double frac = pos - (double)idx0;

		XRenderColor col;
		col.red = (uint16_t)(gs.stops[idx0].red + (gs.stops[idx1].red - gs.stops[idx0].red) * frac);
		col.green = (uint16_t)(gs.stops[idx0].green + (gs.stops[idx1].green - gs.stops[idx0].green) * frac);
		col.blue = (uint16_t)(gs.stops[idx0].blue + (gs.stops[idx1].blue - gs.stops[idx0].blue) * frac);
		col.alpha = 0xFFFF;

		XRenderFillRectangle(dpy, PictOpSrc, ctx->target, &col, x, y + row, (unsigned int)w, 1);
	}
}

/* --- 5. Richtext with Integrated XRender + XPM Formatting Toolbar --- */

typedef struct {
	Widget richtext;
	Widget btn_undo;
	Widget btn_redo;
	Widget btn_cut;
	Widget btn_copy;
	Widget btn_paste;
	Widget btn_bold;
	Widget btn_italic;
	Widget btn_underline;
	Widget btn_strike;
	Widget btn_mono;
	Widget btn_heading;
	Widget btn_smaller;
	Widget btn_larger;
	Widget btn_align_left;
	Widget btn_align_center;
	Widget btn_align_right;
	Widget btn_align_full;
	Widget btn_export_md;
	Widget btn_export_html;
	Widget btn_import_md;
	Widget btn_import_html;
	Widget btn_list_bullet;
	Widget btn_list_number;
} xr_richtext_toolbar_state;

typedef struct {
	Pixmap pm;
	Pixmap mask;
	unsigned int w;
	unsigned int h;
	char *fallback_label;
} xr_rt_icon_data;

static void xr_rt_icon_destroy_cb(Widget w, XtPointer client, XtPointer call) {
	xr_rt_icon_data *ic = (xr_rt_icon_data *)client;
	(void)call;
	if (!ic) return;
	Display *dpy = XtDisplayOfObject(w);
	if (dpy) {
		if (ic->pm != None)   XFreePixmap(dpy, ic->pm);
		if (ic->mask != None) XFreePixmap(dpy, ic->mask);
	}
	free(ic->fallback_label);
	free(ic);
}

static void xr_rt_icon_btn_expose(Widget w, XtPointer client, XtPointer call) {
	xr_rt_icon_data *ic = (xr_rt_icon_data *)client;
	(void)call;
	if (!ic || !XtIsRealized(w)) return;

	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	if (width <= 2 || height <= 2) return;

	unsigned int st_flags = XRenderCanvasGetStateFlags(w);
	Boolean active = (st_flags & XRENDER_STATE_CHECKED) != 0;
	Boolean pressed = (st_flags & XRENDER_STATE_PRESSED) != 0;
	Boolean hovered = (st_flags & XRENDER_STATE_HOVER) != 0;

	uint32_t bg_rgba = pressed ? 0xBFDBFEFF : (active ? 0xDBEAFEFF : (hovered ? 0xE2E8F0FF : 0xF1F5F9FF));
	uint32_t border_rgba = (active || pressed) ? 0x3B82F6FF : (hovered ? 0x94A3B8FF : 0xCBD5E1FF);

	ats_xr_roundrect(w, 0.5, 0.5, (double)width - 1.0, (double)height - 1.0, 4.0, bg_rgba, true);
	ats_xr_roundrect(w, 0.5, 0.5, (double)width - 1.0, (double)height - 1.0, 4.0, border_rgba, false);

	if (ic->pm != None && ic->w > 0 && ic->h > 0) {
		Display *dpy = XtDisplay(w);
		Window win = XtWindow(w);
		GC gc = XCreateGC(dpy, win, 0, NULL);
		int dx = ((int)width - (int)ic->w) / 2;
		int dy = ((int)height - (int)ic->h) / 2;
		if (ic->mask != None) {
			XSetClipMask(dpy, gc, ic->mask);
			XSetClipOrigin(dpy, gc, dx, dy);
		}
		XCopyArea(dpy, ic->pm, win, gc, 0, 0, ic->w, ic->h, dx, dy);
		XFreeGC(dpy, gc);
	} else if (ic->fallback_label) {
		XRenderDrawContext *ctx = XRenderCanvasGetContext(w);
		int len = (int)strlen(ic->fallback_label);
		int tw = ctx ? XrTextWidth(ctx, ic->fallback_label, len) : len * 7;
		int tx = ((int)width - tw) / 2;
		int ty = ((int)height + (ctx && ctx->font ? ctx->font->ascent - ctx->font->descent : 8)) / 2;
		ats_xr_text(w, tx, ty, ic->fallback_label, 0x0F172AFF);
	}
}

static bool xr_rt_load_richicon(Widget w, const char *font_dir, const char *xpm_name,
	Pixmap *out_pm, Pixmap *out_mask, unsigned int *out_w, unsigned int *out_h) {
	*out_pm = None;
	*out_mask = None;
	*out_w = 0;
	*out_h = 0;
	if (!xpm_name) return false;

	const char *dirs[] = {font_dir, getenv("ATHENA_DATA"), "../share", "./share", ATHENA_DATA, NULL};
	char path[1024];
	int i;
	Display *dpy = XtDisplayOfObject(w);
	Window root = DefaultRootWindow(dpy);

	for (i = 0; dirs[i] != NULL; i++) {
		if (!dirs[i] || !*dirs[i]) continue;
		snprintf(path, sizeof(path), "%s/richicons/%s", dirs[i], xpm_name);
		XpmAttributes attr;
		memset(&attr, 0, sizeof(attr));
		attr.valuemask = XpmCloseness | XpmReturnPixels;
		attr.closeness = 40000;
		if (XpmReadFileToPixmap(dpy, root, path, out_pm, out_mask, &attr) == XpmSuccess && *out_pm != None) {
			*out_w = attr.width;
			*out_h = attr.height;
			XpmFreeAttributes(&attr);
			return true;
		}
	}
	return false;
}

static void xr_rt_sync_toolbar(Widget w, XtPointer client, XtPointer call) {
	xr_richtext_toolbar_state *tb = (xr_richtext_toolbar_state *)client;
	(void)call;
	if (!tb || !w || w->core.being_destroyed || !XtIsSubclass(w, richtextWidgetClass)) return;

	RichtextWidget rw = (RichtextWidget)w;
	uint8_t flags = rw->richtext.active_flags;

	if (rw->richtext.text_len > 0) {
		size_t probe = (rw->richtext.sel_end > rw->richtext.sel_start)
			? rw->richtext.sel_start
			: (rw->richtext.cursor_pos > 0 ? rw->richtext.cursor_pos - 1 : 0);
		size_t i;
		for (i = 0; i < rw->richtext.run_count; i++) {
			if (probe >= rw->richtext.runs[i].start &&
				probe < rw->richtext.runs[i].start + rw->richtext.runs[i].len) {
				flags = rw->richtext.runs[i].flags;
				break;
			}
		}
	}

	XRenderCanvasSetToggleState(tb->btn_bold, (flags & XAW_RT_BOLD) != 0, False);
	XRenderCanvasSetToggleState(tb->btn_italic, (flags & XAW_RT_ITALIC) != 0, False);
	XRenderCanvasSetToggleState(tb->btn_underline, (flags & XAW_RT_UNDERLINE) != 0, False);
	XRenderCanvasSetToggleState(tb->btn_strike, (flags & XAW_RT_STRIKE) != 0, False);
	XRenderCanvasSetToggleState(tb->btn_mono, (flags & XAW_RT_MONO) != 0, False);
	XRenderCanvasSetToggleState(tb->btn_heading, (flags & XAW_RT_HEADING) != 0, False);

	uint8_t align = XawRichtextGetAlignment(w);
	XRenderCanvasSetToggleState(tb->btn_align_left, align == XAW_RT_ALIGN_LEFT, False);
	XRenderCanvasSetToggleState(tb->btn_align_center, align == XAW_RT_ALIGN_CENTER, False);
	XRenderCanvasSetToggleState(tb->btn_align_right, align == XAW_RT_ALIGN_RIGHT, False);
	XRenderCanvasSetToggleState(tb->btn_align_full, align == XAW_RT_ALIGN_JUSTIFY, False);

	uint8_t lt = XawRichtextGetList(w);
	XRenderCanvasSetToggleState(tb->btn_list_bullet, lt == XAW_RT_LIST_BULLET, False);
	XRenderCanvasSetToggleState(tb->btn_list_number, lt == XAW_RT_LIST_NUMBERED, False);

	XtSetSensitive(tb->btn_undo, XawRichtextCanUndo(w));
	XtSetSensitive(tb->btn_redo, XawRichtextCanRedo(w));
}

typedef struct {
	xr_richtext_toolbar_state *tb;
	Boolean as_html;
	Boolean tried_primary;
	Atom active_sel;
	Atom req_target;
} xr_rt_clip_import_req;

static void xr_rt_import_text(xr_richtext_toolbar_state *tb, const char *txt, Boolean as_html) {
	if (!tb || !tb->richtext || !txt || !*txt) return;
	if (as_html)
		XawRichtextSetHTML(tb->richtext, txt);
	else
		XawRichtextSetMarkdown(tb->richtext, txt);
	xr_rt_sync_toolbar(tb->richtext, tb, NULL);
	Time tm = CurrentTime;
	XtCallAcceptFocus(tb->richtext, &tm);
}

static char *xr_rt_get_local_clipboard_text(Widget w, Boolean prefer_html) {
	if (main_athena_info) {
		if (prefer_html && main_athena_info->html_buf && *main_athena_info->html_buf)
			return strdup(main_athena_info->html_buf);
		if (main_athena_info->clipboard_buf && *main_athena_info->clipboard_buf)
			return strdup(main_athena_info->clipboard_buf);
		if (main_athena_info->primary_buf && *main_athena_info->primary_buf)
			return strdup(main_athena_info->primary_buf);
	}
	int nbytes = 0;
	char *cut = XFetchBytes(XtDisplayOfObject(w), &nbytes);
	if (cut && nbytes > 0) {
		char *out = malloc((size_t)nbytes + 1);
		if (out) {
			memcpy(out, cut, (size_t)nbytes);
			out[nbytes] = '\0';
		}
		XFree(cut);
		return out;
	}
	if (cut) XFree(cut);
	return NULL;
}

static void xr_rt_clip_selection_cb(Widget w, XtPointer client, Atom *selection,
	Atom *type, XtPointer value, unsigned long *length, int *format) {
	xr_rt_clip_import_req *req = (xr_rt_clip_import_req *)client;
	(void)selection;
	if (!req || !w || w->core.being_destroyed) {
		if (value) XtFree((char *)value);
		free(req);
		return;
	}

	Display *dpy = XtDisplay(w);
	Atom targets_atom = XInternAtom(dpy, "TARGETS", False);
	Atom html_atom = XInternAtom(dpy, "text/html", False);
	Atom utf8_atom = XInternAtom(dpy, "UTF8_STRING", False);

	/* Phase 1: Inspect negotiated TARGETS list from external owner */
	if (req->req_target == targets_atom) {
		Atom chosen = None;
		if (value && *type == XA_ATOM && *format == 32 && *length > 0) {
			Atom *atoms = (Atom *)value;
			unsigned long i;
			Boolean has_html = False, has_utf8 = False, has_str = False;
			for (i = 0; i < *length; i++) {
				if (atoms[i] == html_atom)      has_html = True;
				else if (atoms[i] == utf8_atom) has_utf8 = True;
				else if (atoms[i] == XA_STRING) has_str = True;
			}
			if (req->as_html && has_html) chosen = html_atom;
			else if (has_utf8)            chosen = utf8_atom;
			else if (has_str)             chosen = XA_STRING;
		}
		if (value) XtFree((char *)value);

		if (chosen != None) {
			req->req_target = chosen;
			XtGetSelectionValue(w, req->active_sel, chosen,
				xr_rt_clip_selection_cb, req, CurrentTime);
			return;
		}
		/* Owner did not answer TARGETS; probe text/html (for HTML) or UTF8_STRING directly */
		req->req_target = req->as_html ? html_atom : utf8_atom;
		XtGetSelectionValue(w, req->active_sel, req->req_target,
			xr_rt_clip_selection_cb, req, CurrentTime);
		return;
	}

	/* Phase 2: Payload received */
	if (value && *type != XT_CONVERT_FAIL && *type != None && *length > 0) {
		char *buf = malloc(*length + 1);
		if (buf) {
			memcpy(buf, value, *length);
			buf[*length] = '\0';
			xr_rt_import_text(req->tb, buf, req->as_html);
			free(buf);
		}
		XtFree((char *)value);
		free(req);
		return;
	}
	if (value) XtFree((char *)value);

	/* If text/html failed on this selection, downgrade to UTF8_STRING on same selection */
	if (req->req_target == html_atom) {
		req->req_target = utf8_atom;
		XtGetSelectionValue(w, req->active_sel, utf8_atom,
			xr_rt_clip_selection_cb, req, CurrentTime);
		return;
	}

	/* Fallback 1: try XA_PRIMARY via TARGETS negotiation if CLIPBOARD yielded nothing */
	if (!req->tried_primary) {
		req->tried_primary = True;
		req->active_sel = XA_PRIMARY;
		req->req_target = targets_atom;
		XtGetSelectionValue(w, XA_PRIMARY, targets_atom,
			xr_rt_clip_selection_cb, req, CurrentTime);
		return;
	}

	/* Fallback 2: local clipboard / html buffer or X11 Cut Buffer 0 */
	char *local = xr_rt_get_local_clipboard_text(w, req->as_html);
	if (local) {
		xr_rt_import_text(req->tb, local, req->as_html);
		free(local);
	}
	free(req);
}

static void xr_rt_request_clipboard_import(xr_richtext_toolbar_state *tb, Boolean as_html) {
	if (!tb || !tb->richtext) return;
	Widget w = tb->richtext;
	Display *dpy = XtDisplayOfObject(w);
	Atom clip = XInternAtom(dpy, "CLIPBOARD", False);

	/* Fast path when this app currently owns CLIPBOARD */
	if (main_athena_info && main_athena_info->win != None &&
		XGetSelectionOwner(dpy, clip) == main_athena_info->win) {
		const char *src = (as_html && main_athena_info->html_buf && *main_athena_info->html_buf)
			? main_athena_info->html_buf
			: main_athena_info->clipboard_buf;
		if (src && *src) {
			xr_rt_import_text(tb, src, as_html);
			return;
		}
	}

	xr_rt_clip_import_req *req = calloc(1, sizeof(xr_rt_clip_import_req));
	if (!req) return;
	Atom targets_atom = XInternAtom(dpy, "TARGETS", False);
	req->tb = tb;
	req->as_html = as_html;
	req->tried_primary = False;
	req->active_sel = clip;
	req->req_target = targets_atom;

	XtGetSelectionValue(w, clip, targets_atom, xr_rt_clip_selection_cb, req, CurrentTime);
}

static void xr_rt_toolbar_action_cb(Widget w, XtPointer client, XtPointer call) {
	xr_richtext_toolbar_state *tb = (xr_richtext_toolbar_state *)client;
	(void)call;
	if (!tb || !tb->richtext) return;

	if (w == tb->btn_undo) {
		XawRichtextUndo(tb->richtext);
	} else if (w == tb->btn_redo) {
		XawRichtextRedo(tb->richtext);
	} else if (w == tb->btn_cut) {
		copyToBoth(tb->richtext);
		RichtextWidget rw = (RichtextWidget)tb->richtext;
		if (rw->richtext.editable && rw->richtext.sel_end > rw->richtext.sel_start)
			XawRichtextDeleteRange(tb->richtext, rw->richtext.sel_start, rw->richtext.sel_end);
	} else if (w == tb->btn_copy) {
		copyToBoth(tb->richtext);
	} else if (w == tb->btn_paste) {
		pasteFromClipboard(tb->richtext);
	} else if (w == tb->btn_smaller) {
		XawRichtextStepFontSize(tb->richtext, -1);
	} else if (w == tb->btn_larger) {
		XawRichtextStepFontSize(tb->richtext, 1);
	} else if (w == tb->btn_list_bullet) {
		XawRichtextToggleList(tb->richtext, XAW_RT_LIST_BULLET);
	} else if (w == tb->btn_list_number) {
		XawRichtextToggleList(tb->richtext, XAW_RT_LIST_NUMBERED);
	} else if (w == tb->btn_export_md) {
		char *md = XawRichtextExportMarkdown(tb->richtext);
		if (md) {
			ats_clipboard_set_text(md, True);
			ats_debug("=== Markdown Export (Copied to Clipboard) ===\n%s\n", md);
			free(md);
		}
	} else if (w == tb->btn_export_html) {
		char *html = XawRichtextExportHTML(tb->richtext);
		char *plain = XawRichtextGetText(tb->richtext);
		if (html) {
			ats_clipboard_set_html(html, plain);
			ats_debug("=== HTML Export (Copied as text/html + UTF8_STRING) ===\n%s\n", html);
			free(html);
		}
		free(plain);
	} else if (w == tb->btn_import_md) {
		xr_rt_request_clipboard_import(tb, False);
	} else if (w == tb->btn_import_html) {
		xr_rt_request_clipboard_import(tb, True);
	} else if (w == tb->btn_align_left) {
		XawRichtextSetAlignment(tb->richtext, XAW_RT_ALIGN_LEFT);
	} else if (w == tb->btn_align_center) {
		XawRichtextSetAlignment(tb->richtext, XAW_RT_ALIGN_CENTER);
	} else if (w == tb->btn_align_right) {
		XawRichtextSetAlignment(tb->richtext, XAW_RT_ALIGN_RIGHT);
	} else if (w == tb->btn_align_full) {
		XawRichtextSetAlignment(tb->richtext, XAW_RT_ALIGN_JUSTIFY);
	} else {
		uint8_t bit = 0;
		if (w == tb->btn_bold)           bit = XAW_RT_BOLD;
		else if (w == tb->btn_italic)    bit = XAW_RT_ITALIC;
		else if (w == tb->btn_underline) bit = XAW_RT_UNDERLINE;
		else if (w == tb->btn_strike)    bit = XAW_RT_STRIKE;
		else if (w == tb->btn_mono)      bit = XAW_RT_MONO;
		else if (w == tb->btn_heading)   bit = XAW_RT_HEADING;
		if (bit)
			XawRichtextToggleStyle(tb->richtext, bit);
	}

	xr_rt_sync_toolbar(tb->richtext, tb, NULL);
	Time tm = CurrentTime;
	XtCallAcceptFocus(tb->richtext, &tm);
}

static void xr_rt_color_btn_cb(Widget w, XtPointer client, XtPointer call) {
	xr_richtext_toolbar_state *tb = (xr_richtext_toolbar_state *)client;
	(void)call;
	if (!tb || !tb->richtext) return;

	uint32_t rgba = 0;
	XtVaGetValues(w, XtNradioData, &rgba, NULL);
	XawRichtextSetSelectionColor(tb->richtext, rgba ? rgba : 0x0F172AFF, 0);
	Time tm = CurrentTime;
	XtCallAcceptFocus(tb->richtext, &tm);
	xr_rt_sync_toolbar(w, client, call);
}

static Widget xr_rt_make_icon_btn(Widget parent, const char *font_dir, const char *xpm_name,
	const char *fallback_lbl, int w, Boolean toggle, xr_richtext_toolbar_state *tb) {
	xr_rt_icon_data *ic = calloc(1, sizeof(xr_rt_icon_data));
	if (ic) {
		ic->fallback_label = strdup(fallback_lbl ? fallback_lbl : "");
		xr_rt_load_richicon(parent, font_dir, xpm_name, &ic->pm, &ic->mask, &ic->w, &ic->h);
	}

	Widget btn = XtVaCreateManagedWidget("rtFmtBtn",
		xrCanvasWidgetClass, parent,
		XtNlabel, fallback_lbl ? fallback_lbl : "",
		XtNwidth, w,
		XtNheight, 22,
		XtNcornerRadius, 4,
		XtNtoggleMode, toggle,
		XtNdoubleBuffer, False,
		XtNhighlightThickness, 0,
		NULL);

	XtAddCallback(btn, XtNexposeCallback, xr_rt_icon_btn_expose, ic);
	XtAddCallback(btn, XtNcallback, xr_rt_toolbar_action_cb, tb);
	XtAddCallback(btn, XtNdestroyCallback, xr_rt_icon_destroy_cb, ic);
	return btn;
}

static Widget xr_rt_make_color_btn(Widget parent, const char *hex_bg, uint32_t fg_rgba,
	xr_richtext_toolbar_state *tb) {
	Pixel px = xr_alloc_color(parent, hex_bg);
	Widget btn = XtVaCreateManagedWidget("rtColorBtn",
		xrCanvasWidgetClass, parent,
		XtNlabel, "",
		XtNwidth, 18,
		XtNheight, 20,
		XtNcornerRadius, 4,
		XtNsurfaceColor, px,
		XtNhoverColor, px,
		XtNpressedColor, px,
		XtNborderColor, xr_alloc_color(parent, "#64748B"),
		XtNradioData, (XtPointer)(uintptr_t)fg_rgba,
		XtNhighlightThickness, 1,
		NULL);
	XtAddCallback(btn, XtNcallback, xr_rt_color_btn_cb, tb);
	return btn;
}

static void xr_richtext_click_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	(void)client; (void)cont;
	if (ev && ev->type == ButtonPress && ev->xbutton.button == Button1) {
		Time tm = ev->xbutton.time;
		XtCallAcceptFocus(w, &tm);
	}
}

ats_wnd xr_create_richtext(ats_wnd on, int width, int height) {
	const char *font_dir = getenv("ATHENA_DATA");
	if (!font_dir || !*font_dir) {
		struct stat st;
		if (stat("../share/fonts", &st) == 0)
			font_dir = "../share";
		else if (stat("./share/fonts", &st) == 0)
			font_dir = "./share";
		else
			font_dir = ATHENA_DATA;
	}

	xr_richtext_toolbar_state *tb = calloc(1, sizeof(xr_richtext_toolbar_state));
	if (!tb) return NULL;

	Widget grid = XtVaCreateManagedWidget("RichtextBox",
		rudegridWidgetClass, on,
		XtNyLayout, "28 100%",
		XtNxLayout, "100%",
		XtNwidth, width,
		XtNheight, height,
		XtNborderWidth, 0,
		XtNbackground, xr_alloc_color(on, "#F8FAFC"),
		NULL);

	Widget bar = XtVaCreateManagedWidget("rtToolbar",
		boxWidgetClass, grid,
		XtNgridy, 0,
		XtNheight, 28,
		XtNhSpace, 3,
		XtNvSpace, 3,
		XtNborderWidth, 0,
		XtNbackground, xr_alloc_color(on, "#F1F5F9"),
		NULL);

 	/* Paragraph alignment toggles (share/richicons/h*.xpm) */
	tb->btn_align_left = xr_rt_make_icon_btn(bar, font_dir, "hleft.xpm", "L", 24, True, tb);
	tb->btn_align_center = xr_rt_make_icon_btn(bar, font_dir, "hcenter.xpm", "C", 24, True, tb);
	tb->btn_align_right = xr_rt_make_icon_btn(bar, font_dir, "hright.xpm", "R", 24, True, tb);
	tb->btn_align_full = xr_rt_make_icon_btn(bar, font_dir, "hfull.xpm", "J", 24, True, tb);

	tb->btn_list_bullet = xr_rt_make_icon_btn(bar, font_dir, NULL, "\xE2\x80\xA2", 24, True, tb);
	tb->btn_list_number = xr_rt_make_icon_btn(bar, font_dir, NULL, "1.", 24, True, tb);

	/* History & Clipboard XPM icons from share/richicons/ */
	tb->btn_undo = xr_rt_make_icon_btn(bar, font_dir, "undo.xpm", "Undo", 24, False, tb);
	tb->btn_redo = xr_rt_make_icon_btn(bar, font_dir, "redo.xpm", "Redo", 24, False, tb);
	tb->btn_cut = xr_rt_make_icon_btn(bar, font_dir, "cut.xpm", "Cut", 24, False, tb);
	tb->btn_copy = xr_rt_make_icon_btn(bar, font_dir, "copy.xpm", "Copy", 24, False, tb);
	tb->btn_paste = xr_rt_make_icon_btn(bar, font_dir, "paste.xpm", "Paste", 24, False, tb);

	/* Character formatting toggles */
	tb->btn_bold = xr_rt_make_icon_btn(bar, font_dir, "bold.xpm", "B", 24, True, tb);
	tb->btn_italic = xr_rt_make_icon_btn(bar, font_dir, "italic.xpm", "I", 24, True, tb);
	tb->btn_underline = xr_rt_make_icon_btn(bar, font_dir, "uline.xpm", "U", 24, True, tb);
	tb->btn_strike = xr_rt_make_icon_btn(bar, font_dir, "strike.xpm", "S", 24, True, tb);
	tb->btn_mono = xr_rt_make_icon_btn(bar, font_dir, NULL, "</>", 28, True, tb);
	tb->btn_heading = xr_rt_make_icon_btn(bar, font_dir, NULL, "H1", 26, True, tb);

	/* Font size step buttons (tahoma-9 / tahoma-11 / tahoma-13 / tahoma-16) */
	tb->btn_smaller = xr_rt_make_icon_btn(bar, font_dir, "smaller.xpm", "A-", 24, False, tb);
	tb->btn_larger = xr_rt_make_icon_btn(bar, font_dir, "larger.xpm", "A+", 24, False, tb);

	/* Foreground color swatches */
	xr_rt_make_color_btn(bar, "#0F172A", 0x0F172AFF, tb);
	xr_rt_make_color_btn(bar, "#DC2626", 0xDC2626FF, tb);
	xr_rt_make_color_btn(bar, "#2563EB", 0x2563EBFF, tb);
	xr_rt_make_color_btn(bar, "#16A34A", 0x16A34AFF, tb);
	xr_rt_make_color_btn(bar, "#D97706", 0xD97706FF, tb);

	/* Markdown & HTML export buttons (copies formatted output to X11 clipboard) */
	tb->btn_export_md = xr_rt_make_icon_btn(bar, font_dir, NULL, "MD", 26, False, tb);
	tb->btn_export_html = xr_rt_make_icon_btn(bar, font_dir, NULL, "HTML", 34, False, tb);

	tb->btn_import_md = xr_rt_make_icon_btn(bar, font_dir, NULL, "In-MD", 40, False, tb);
	tb->btn_import_html = xr_rt_make_icon_btn(bar, font_dir, NULL, "In-HTML", 48, False, tb);

	int editor_h = height > 28 ? height - 28 : 120;
	Widget w = XtVaCreateManagedWidget("Richtext", richtextWidgetClass, grid,
		XtNgridy, 1,
		XtNfontDir, font_dir,
		XtNwidth, width,
		XtNheight, editor_h,
		XtNborderWidth, 0,
		XtNbackground, 0xFFFFFF,
		NULL);
	tb->richtext = w;
	XtSetSensitive(tb->btn_undo, False);
	XtSetSensitive(tb->btn_redo, False);
	XtAddCallback(w, XtNcallback, xr_rt_sync_toolbar, tb);
	XtAddCallback(w, XtNdestroyCallback, xr_free_state_cb, tb);
	ats_clipboard_bind(w);
	XawFocusInstall(w, False);
	XtAddEventHandler(w, ButtonPressMask, False, xr_richtext_click_eh, NULL);
	return w;
}

/* =========================================================================
 * XRender Menu Bar Buttons + Xaw95 SimpleMenu Popups (Mowitz-style Grab + Full-Width Separator)
 * ========================================================================= */

#define MAX_XR_MENUS 24

typedef struct {
	Widget top_shell;
	Widget parent_grid;
	Widget menubox;
	Widget sep_line;
	Widget buttons[MAX_XR_MENUS];
	Widget shells[MAX_XR_MENUS];
	KeySym mnemonics[MAX_XR_MENUS];
	int mnemonic_pos[MAX_XR_MENUS]; /* -1 if none */
	int count;
	int open_idx;
	int hover_idx;
	bool is_activated;
} xr_menubar_state;

static void xr_parse_mnemonic(const char *raw, char *clean, size_t clean_sz,
	KeySym *out_ks, int *out_pos) {
	size_t ri = 0, wi = 0;
	*out_ks = NoSymbol;
	*out_pos = -1;
	if (!raw) {
		if (clean_sz > 0) clean[0] = '\0';
		return;
	}
	while (raw[ri] && wi + 1 < clean_sz) {
		if (raw[ri] == '&') {
			if (raw[ri + 1] == '&') {
				clean[wi++] = '&';
				ri += 2;
				continue;
			}
			if (raw[ri + 1] != '\0') {
				char ch = raw[ri + 1];
				if (*out_pos < 0) {
					char ks_buf[2] = {(char)tolower((unsigned char)ch), '\0'};
					*out_pos = (int)wi;
					*out_ks = XStringToKeysym(ks_buf);
				}
				clean[wi++] = ch;
				ri += 2;
				continue;
			}
		}
		clean[wi++] = raw[ri++];
	}
	clean[wi] = '\0';
}

static void xr_menubar_alt_key_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont);
static void xr_menubar_free_cb(Widget w, XtPointer client, XtPointer call) {
	xr_menubar_state *st = (xr_menubar_state *)client;
	(void)call;
	XtRemoveEventHandler(st->top_shell, KeyPressMask, False, xr_menubar_alt_key_eh, st);
	free(client);
}

static void xr_menubar_sep_expose(Widget w, XtPointer client, XtPointer call) {
	(void)client; (void)call;
	Dimension width = 0, height = 0;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, NULL);
	if (width > 0 && height > 0)
		ats_xr_rect(w, 0, 0, (int)width, (int)height, 0xCBD5E1FF, true);
}

static void xr_menubar_redraw_buttons(xr_menubar_state *st) {
	if (!st) return;
	int i;
	for (i = 0; i < st->count; i++) {
		if (st->buttons[i] && XtIsRealized(st->buttons[i]))
			XRenderCanvasRedraw(st->buttons[i]);
	}
}

static void xr_menubtn_expose(Widget w, XtPointer client, XtPointer call) {
	xr_menubar_state *st = (xr_menubar_state *)client;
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
	String label = NULL;
	XtVaGetValues(w, XtNwidth, &width, XtNheight, &height, XtNlabel, &label, NULL);
	if (width <= 0 || height <= 0) return;

	XRenderDrawContext *ctx = XRenderCanvasGetContext(w);
	if (!ctx) return;

	bool is_open = (st->open_idx == idx);
	bool is_hover = (st->hover_idx == idx);

	/* 1. Clear button background to white */
	XrSetColorRGBA(ctx, 255, 255, 255, 255);
	XrClear(ctx, 0, 0, width, height);

	/* 2. Hover or Active rounded highlight fill + crisp outline */
	if (is_open) {
		ats_xr_roundrect(w, 1, 1, (double)width - 2.0, (double)height - 2.0, 4.0, 0xDBEAFEFF, true);
		ats_xr_roundrect(w, 1, 1, (double)width - 2.0, (double)height - 2.0, 4.0, 0x93C5FDFF, false);
	} else if (is_hover) {
		ats_xr_roundrect(w, 1, 1, (double)width - 2.0, (double)height - 2.0, 4.0, 0xE2E8F0FF, true);
		ats_xr_roundrect(w, 1, 1, (double)width - 2.0, (double)height - 2.0, 4.0, 0xCBD5E1FF, false);
	}

	/* 3. Centered menu label + mnemonic underline */
	if (label && *label) {
		XRenderFont *df = ats_xrfont_default();
		if (df)
			ctx->font = df;
		else if (!ctx->font)
			ctx->font = &((XRenderCanvasWidget)w)->canvas.builtin_font;

		int len = (int)strlen(label);
		int tw = XrTextWidth(ctx, label, len);
		int tx = ((int)width - tw) / 2;
		int ty = ((int)height + ctx->font->ascent - ctx->font->descent) / 2;
		XrSetColorRGBA(ctx, 15, 23, 42, 255);
		XrDrawText(ctx, tx, ty, label, len);
		if (st->mnemonic_pos[idx] >= 0 && st->mnemonic_pos[idx] < len) {
			int m_pos = st->mnemonic_pos[idx];
			int pre_w = (m_pos > 0) ? XrTextWidth(ctx, label, m_pos) : 0;
			int char_w = XrTextWidth(ctx, label + m_pos, 1);
			if (char_w < 4) char_w = 4;
			XrFillRect(ctx, tx + pre_w, ty + 2, (unsigned int)char_w, 1);
		}
	}

	xr_draw_focus_ring(w);
}

static void xr_menubar_close_all(xr_menubar_state *st) {
	if (!st) return;
	int prev = st->open_idx;
	st->open_idx = -1;
	st->is_activated = false;
	if (prev >= 0 && prev < st->count && st->shells[prev]) {
		XtUngrabPointer(st->shells[prev], CurrentTime);
		XtPopdown(st->shells[prev]);
		xr_menubar_redraw_buttons(st);
	}

	if (prev >= 0 && prev < st->count && st->buttons[prev]) {
		Time tm = CurrentTime;
		XtCallAcceptFocus(st->buttons[prev], &tm);
	}
}

static void xr_menubar_popup_menu(xr_menubar_state *st, int idx) {
	if (!st || idx < 0 || idx >= st->count) return;
	if (st->open_idx == idx) return;

	int prev_idx = st->open_idx;
	st->open_idx = idx;
	st->is_activated = true;

	if (prev_idx >= 0 && prev_idx < st->count && st->shells[prev_idx]) {
		XtUngrabPointer(st->shells[prev_idx], CurrentTime);
		XtPopdown(st->shells[prev_idx]);
		xr_menubar_redraw_buttons(st);
	}

	Widget btn = st->buttons[idx];
	Widget shell = st->shells[idx];
	if (!btn || !shell) return;

	if (!XtIsRealized(shell))
		XtRealizeWidget(shell);

	Position bx = 0, by = 0;
	XtTranslateCoords(btn, 0, 0, &bx, &by);
	int menu_x = (int)bx;
	int menu_y = (int)by + (int)btn->core.height + 2 * (int)btn->core.border_width;
	int menu_w = (int)shell->core.width + 2 * (int)shell->core.border_width;
	int menu_h = (int)shell->core.height + 2 * (int)shell->core.border_width;
	int scr_w = WidthOfScreen(XtScreen(shell));
	int scr_h = HeightOfScreen(XtScreen(shell));

	if (menu_x + menu_w > scr_w) menu_x = scr_w - menu_w;
	if (menu_x < 0) menu_x = 0;
	if (menu_y + menu_h > scr_h) menu_y = scr_h - menu_h;
	if (menu_y < 0) menu_y = 0;

	XtVaSetValues(shell, XtNx, (Position)menu_x, XtNy, (Position)menu_y, NULL);
	/* Match Mowitz MwMenu.c: XtPopup(XtGrabNone) + owner_events=True pointer grab so
	 * EnterNotify/MotionNotify continue to reach sibling menu bar buttons during hover */
	XtPopup(shell, XtGrabNone);
	XtGrabPointer(shell, True,
		ButtonPressMask | ButtonReleaseMask | EnterWindowMask | LeaveWindowMask | PointerMotionMask,
		GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
	XtSetKeyboardFocus(st->top_shell, shell);
	XSetInputFocus(XtDisplay(shell), XtWindow(shell), RevertToParent, CurrentTime);XtCallActionProc(shell, "next-entry", NULL, NULL, 0);
}

static void xr_menu_shell_popdown_cb(Widget w, XtPointer client, XtPointer call) {
	xr_menubar_state *st = (xr_menubar_state *)client;
	(void)call;
	if (!st) return;
	int i;
	for (i = 0; i < st->count; i++) {
		if (st->shells[i] == w && st->open_idx == i) {
			XtUngrabPointer(w, CurrentTime);
			st->open_idx = -1;
			st->is_activated = false;
			xr_menubar_redraw_buttons(st);
			break;
		}
	}
}

static void xr_menubtn_event_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_menubar_state *st = (xr_menubar_state *)client;
	(void)cont;
	if (!st || !ev) return;

	int i, idx = -1;
	for (i = 0; i < st->count; i++) {
		if (st->buttons[i] == w) {
			idx = i;
			break;
		}
	}
	if (idx < 0) return;

	if (ev->type == ButtonPress && ev->xbutton.button == Button1) {
		if (st->is_activated && st->open_idx == idx) {
			xr_menubar_close_all(st);
		} else {
			xr_menubar_popup_menu(st, idx);
		}
		if (cont) *cont = False;
	} else if (ev->type == EnterNotify) {
		st->hover_idx = idx;
		if (st->is_activated && st->open_idx != idx) {
			xr_menubar_popup_menu(st, idx);
		} else {
			xr_menubar_redraw_buttons(st);
		}
	} else if (ev->type == LeaveNotify) {
		if (st->hover_idx == idx) {
			st->hover_idx = -1;
			xr_menubar_redraw_buttons(st);
		}
	}
}

static void xr_menu_shell_key_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_menubar_state *st = (xr_menubar_state *)client;
	(void)w;
	if (!st || !ev || ev->type != KeyPress || st->open_idx < 0)
		return;

	KeySym ks = XLookupKeysym(&ev->xkey, 0);
	if (ks == XK_Escape) {
		xr_menubar_close_all(st);
		st->is_activated = false;
		st->open_idx = -1;
		if (cont) *cont = False;
		return;
	}
	if (st->count <= 1) return;

	int dir = 0;
	if (ks == XK_Right || ks == XK_KP_Right)
		dir = 1;
	else if (ks == XK_Left || ks == XK_KP_Left)
		dir = -1;
	else
		return;

	int next_idx = (st->open_idx + dir + st->count) % st->count;
	xr_menubar_popup_menu(st, next_idx);
	XtCallActionProc(st->shells[next_idx], "next-entry", NULL, NULL, 0);
	if (cont) *cont = False;
}

static void xr_menu_shell_grab_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_menubar_state *st = (xr_menubar_state *)client;
	(void)cont;
	if (!st || st->open_idx < 0 || !ev) return;

	if (ev->type == ButtonPress) {
		int rx = ev->xbutton.x_root;
		int ry = ev->xbutton.y_root;

		/* Click on a menu bar button toggles/switches */
		int i;
		for (i = 0; i < st->count; i++) {
			if (!st->buttons[i] || !XtIsRealized(st->buttons[i])) continue;
			Position bx = 0, by = 0;
			XtTranslateCoords(st->buttons[i], 0, 0, &bx, &by);
			if (rx >= (int)bx && rx < (int)bx + (int)st->buttons[i]->core.width &&
				ry >= (int)by && ry < (int)by + (int)st->buttons[i]->core.height) {
				if (i == st->open_idx)
					xr_menubar_close_all(st);
				else
					xr_menubar_popup_menu(st, i);
				if (cont) *cont = False;
				return;
			}
		}

		/* Click outside the active SimpleMenu shell dismisses the menu */
		Position sx = 0, sy = 0;
		XtTranslateCoords(w, 0, 0, &sx, &sy);
		int sw = (int)w->core.width + 2 * (int)w->core.border_width;
		int sh = (int)w->core.height + 2 * (int)w->core.border_width;
		if (rx < (int)sx || rx >= (int)sx + sw || ry < (int)sy || ry >= (int)sy + sh) {
			xr_menubar_close_all(st);
			if (cont) *cont = False;
		}
	} else if (ev->type == MotionNotify && st->is_activated) {
		int rx = ev->xmotion.x_root;
		int ry = ev->xmotion.y_root;
		int i;
		for (i = 0; i < st->count; i++) {
			if (i == st->open_idx || !st->buttons[i] || !XtIsRealized(st->buttons[i]))
				continue;
			Position bx = 0, by = 0;
			XtTranslateCoords(st->buttons[i], 0, 0, &bx, &by);
			if (rx >= (int)bx && rx < (int)bx + (int)st->buttons[i]->core.width &&
				ry >= (int)by && ry < (int)by + (int)st->buttons[i]->core.height) {
				xr_menubar_popup_menu(st, i);
				break;
			}
		}
	}
}

static xr_menubar_state *xr_menubar_get_state(Widget menubar) {
	if (!menubar) return NULL;
	XtCallbackList cbs = NULL;
	XtVaGetValues(menubar, XtNdestroyCallback, &cbs, NULL);
	if (!cbs) return NULL;
	int i;
	for (i = 0; cbs[i].callback != NULL; i++) {
		if (cbs[i].callback == xr_menubar_free_cb && cbs[i].closure)
			return (xr_menubar_state *)cbs[i].closure;
	}
	return NULL;
}

static void xr_menubar_alt_key_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_menubar_state *st = (xr_menubar_state *)client;
	(void)w;
	if (!st || !ev || ev->type != KeyPress || st->count <= 0)
		return;

	KeySym ks = XLookupKeysym(&ev->xkey, 0);

	/* F10 toggles menu bar activation (opens first menu or closes active menu) */
	if (ks == XK_F10) {
		if (st->is_activated) {
			xr_menubar_close_all(st);
		} else if (st->buttons[0] && XtIsRealized(st->buttons[0])) {
			Time tm = ev->xkey.time;
			XtCallAcceptFocus(st->buttons[0], &tm);
			xr_menubar_popup_menu(st, 0);
		}
		if (cont) *cont = False;
		return;
	}

	/* Mod1Mask is Alt on X11; ignore if Ctrl is also held */
	if (!(ev->xkey.state & Mod1Mask) || (ev->xkey.state & ControlMask))
		return;

	if (ks >= XK_A && ks <= XK_Z)
		ks = (KeySym)(ks - XK_A + XK_a);

	int i;
	for (i = 0; i < st->count; i++) {
		if (st->mnemonics[i] != NoSymbol && st->mnemonics[i] == ks) {
			if (st->is_activated && st->open_idx == i)
				xr_menubar_close_all(st);
			else
				xr_menubar_popup_menu(st, i);
			if (cont) *cont = False;
			return;
		}
	}
}

ats_wnd xr_create_menubar(ats_wnd parent) {
	XawSimpleMenuAddGlobalActions(XtWidgetToApplicationContext(parent));

	xr_menubar_state *st = calloc(1, sizeof(xr_menubar_state));
	if (!st) return NULL;
	st->open_idx = -1;
	st->hover_idx = -1;
	st->parent_grid = parent;

	/* Split the 26px menu row into a 25px button strip (row 0) + 1px full-width separator (row 1) */
	XtVaSetValues(parent, XtNyLayout, "25 1", NULL);

	Widget bar = XtVaCreateManagedWidget("menubox",
		boxWidgetClass, parent,
		XtNgridy, 0,
		XtNborder, 0,
		XtNborderWidth, 0,
		XtNheight, 25,
		XtNbackground, xr_alloc_color(parent, "#FFFFFF"),
		XtNhSpace, 0,
		XtNvSpace, 1,
		NULL);

	st->sep_line = XtVaCreateManagedWidget("menubarSep",
		xrCanvasWidgetClass, parent,
		XtNgridy, 1,
		XtNheight, 1,
		XtNborderWidth, 0,
		XtNdoubleBuffer, False,
		NULL);
	XtAddCallback(st->sep_line, XtNexposeCallback, xr_menubar_sep_expose, st);

	st->menubox = bar;
	XtAddCallback(bar, XtNdestroyCallback, xr_menubar_free_cb, st);
	Widget top = parent;
	while (top && XtParent(top))
		top = XtParent(top);

	st->top_shell = top;
	if (top)
		XtAddEventHandler(top, KeyPressMask, False, xr_menubar_alt_key_eh, st);

	return bar;
}

static void xr_menubtn_key_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	xr_menubar_state *st = (xr_menubar_state *)client;
	if (!st || !ev || ev->type != KeyPress) return;

	int i, idx = -1;
	for (i = 0; i < st->count; i++) {
		if (st->buttons[i] == w) { idx = i; break; }
	}
	if (idx < 0) return;

	KeySym ks = XLookupKeysym(&ev->xkey, 0);
	if (ks == XK_Right || ks == XK_KP_Right || ks == XK_Left || ks == XK_KP_Left) {
		int dir = (ks == XK_Right || ks == XK_KP_Right) ? 1 : -1;
		int next = (idx + dir + st->count) % st->count;
		if (st->is_activated) {
			xr_menubar_popup_menu(st, next);
		}
		if (st->buttons[next] && XtIsRealized(st->buttons[next])) {
			Time tm = ev->xkey.time;
			XtCallAcceptFocus(st->buttons[next], &tm);
		}
		if (cont) *cont = False;
	} else if (ks == XK_Down || ks == XK_KP_Down || ks == XK_Return || ks == XK_KP_Enter || ks == XK_space) {
		xr_menubar_popup_menu(st, idx);
		if (cont) *cont = False;
	} else if (ks == XK_Escape && st->is_activated) {
		xr_menubar_close_all(st);
		if (cont) *cont = False;
	}
}

ats_wnd xr_create_menubutton(ats_wnd menubar, const char *label, const char *menu_name, Widget *out_shell) {
	Pixel white = xr_alloc_color(menubar, "#FFFFFF");
	xr_menubar_state *st = xr_menubar_get_state(menubar);

	char clean_label[128];
	KeySym mnemonic_ks = NoSymbol;
	int mnemonic_idx = -1;
	xr_parse_mnemonic(label, clean_label, sizeof(clean_label), &mnemonic_ks, &mnemonic_idx);

	int len = (int)strlen(clean_label);
	int text_w = len * 8;
	XRenderFont *df = ats_xrfont_default();
	if (df && len > 0) {
		int i, sum = 0;
		for (i = 0; i < len; i++)
			sum += df->advances[(unsigned char)clean_label[i]];
		if (sum > 0)
			text_w = sum;
	}
	int btn_w = text_w + 16;
	if (btn_w < 38) btn_w = 38;

	Widget btn = XtVaCreateManagedWidget("menubutton",
		xrCanvasWidgetClass, menubar,
		XtNlabel, clean_label,
		XtNwidth, btn_w,
		XtNheight, 23,
		XtNborderWidth, 0,
		XtNhighlightThickness, 0,
		XtNbackground, white,
		NULL);
	XtAddCallback(btn, XtNexposeCallback, xr_menubtn_expose, st);
	XtAddEventHandler(btn, KeyPressMask, False, xr_menubtn_key_eh, st);

	Widget shell = XtVaCreatePopupShell(menu_name,
		simpleMenuWidgetClass, btn,
		XtNborderWidth, 0,
		NULL);

	if (st && st->count < MAX_XR_MENUS) {
		int idx = st->count++;
		st->buttons[idx] = btn;
		st->shells[idx] = shell;
		st->mnemonics[idx] = mnemonic_ks;
		st->mnemonic_pos[idx] = mnemonic_idx;
		XtAddEventHandler(btn, ButtonPressMask | EnterWindowMask | LeaveWindowMask,
			False, xr_menubtn_event_eh, st);
		XtAddCallback(shell, XtNpopdownCallback, xr_menu_shell_popdown_cb, st);
		XtAddEventHandler(shell, KeyPressMask, False, xr_menu_shell_key_eh, st);
		XtAddEventHandler(shell, ButtonPressMask | PointerMotionMask, False, xr_menu_shell_grab_eh, st);
	}

	if (out_shell)
		*out_shell = shell;
	return btn;
}

bool xr_menubar_trigger_mnemonic(Widget menubar, KeySym ks) {
	xr_menubar_state *st = xr_menubar_get_state(menubar);
	if (!st || st->count <= 0) return false;
	if (ks >= XK_A && ks <= XK_Z)
		ks = (KeySym)(ks - XK_A + XK_a);

	int i;
	for (i = 0; i < st->count; i++) {
		if (st->mnemonics[i] != NoSymbol && st->mnemonics[i] == ks) {
			if (st->is_activated && st->open_idx == i)
				xr_menubar_close_all(st);
			else
				xr_menubar_popup_menu(st, i);
			return true;
		}
	}
	return false;
}

/* =========================================================================
 * XRender Pixmap / Image Widget (matches MwImage.c 50x50 default & scaling)
 * ========================================================================= */

#define XR_IMAGE_DEFAULT_W 50
#define XR_IMAGE_DEFAULT_H 50

typedef struct {
	Pixmap pm;
	Pixmap mask;
	unsigned int src_w;
	unsigned int src_h;
	Pixmap scaled_pm;
	Pixmap scaled_mask;
	unsigned int scaled_w;
	unsigned int scaled_h;
	GC gc;
} xr_pixmap_state;

static Pixmap xr_scale_pixmap_x11(Display *dpy, Pixmap src, unsigned int oldw, unsigned int oldh,
	unsigned int neww, unsigned int newh, unsigned int depth) {
	if (src == None || oldw == 0 || oldh == 0 || neww == 0 || newh == 0)
		return None;

	Window root = DefaultRootWindow(dpy);
	Pixmap dst = XCreatePixmap(dpy, root, neww, newh, depth);
	if (dst == None)
		return None;

	if (neww == oldw && newh == oldh) {
		GC gc = XCreateGC(dpy, dst, 0, NULL);
		XCopyArea(dpy, src, dst, gc, 0, 0, oldw, oldh, 0, 0);
		XFreeGC(dpy, gc);
		return dst;
	}

	XImage *im_in = XGetImage(dpy, src, 0, 0, oldw, oldh, AllPlanes, ZPixmap);
	XImage *im_out = XGetImage(dpy, dst, 0, 0, neww, newh, AllPlanes, ZPixmap);
	if (!im_in || !im_out) {
		if (im_in) XDestroyImage(im_in);
		if (im_out) XDestroyImage(im_out);
		XFreePixmap(dpy, dst);
		return None;
	}

	unsigned int x, y;
	for (y = 0; y < newh; y++) {
		unsigned int oy = (y * oldh) / newh;
		for (x = 0; x < neww; x++) {
			unsigned int ox = (x * oldw) / neww;
			XPutPixel(im_out, (int)x, (int)y, XGetPixel(im_in, (int)ox, (int)oy));
		}
	}

	GC gc = XCreateGC(dpy, dst, 0, NULL);
	XPutImage(dpy, dst, gc, im_out, 0, 0, 0, 0, neww, newh);
	XFreeGC(dpy, gc);
	XDestroyImage(im_in);
	XDestroyImage(im_out);
	return dst;
}

static void xr_pixmap_rebuild_scaled(Widget w, xr_pixmap_state *st, unsigned int target_w, unsigned int target_h) {
	Display *dpy = XtDisplay(w);
	if (st->scaled_pm != None) {
		XFreePixmap(dpy, st->scaled_pm);
		st->scaled_pm = None;
	}
	if (st->scaled_mask != None) {
		XFreePixmap(dpy, st->scaled_mask);
		st->scaled_mask = None;
	}
	if (st->gc) {
		XFreeGC(dpy, st->gc);
		st->gc = NULL;
	}

	st->scaled_pm = xr_scale_pixmap_x11(dpy, st->pm, st->src_w, st->src_h,
		target_w, target_h, w->core.depth);
	if (st->mask != None) {
		st->scaled_mask = xr_scale_pixmap_x11(dpy, st->mask, st->src_w, st->src_h,
			target_w, target_h, 1);
	}
	st->scaled_w = target_w;
	st->scaled_h = target_h;
}

static void xr_pixmap_expose(Widget w, XtPointer client, XtPointer call) {
	xr_pixmap_state *st = (xr_pixmap_state *)client;
	(void)call;
	if (!st || st->pm == None || !XtIsRealized(w))
		return;

	Dimension cur_w = 0, cur_h = 0;
	XtVaGetValues(w, XtNwidth, &cur_w, XtNheight, &cur_h, NULL);
	if (cur_w == 0 || cur_h == 0)
		return;

	if (st->scaled_pm == None || st->scaled_w != cur_w || st->scaled_h != cur_h)
		xr_pixmap_rebuild_scaled(w, st, cur_w, cur_h);
	if (st->scaled_pm == None)
		return;

	Display *dpy = XtDisplay(w);
	Window win = XtWindow(w);
	if (!st->gc) {
		st->gc = XCreateGC(dpy, win, 0, NULL);
		if (st->scaled_mask != None) {
			XSetClipMask(dpy, st->gc, st->scaled_mask);
			XSetClipOrigin(dpy, st->gc, 0, 0);
		}
	}

	XCopyArea(dpy, st->scaled_pm, win, st->gc, 0, 0, cur_w, cur_h, 0, 0);
}

static void xr_pixmap_resize(Widget w, XtPointer client, XtPointer call) {
	xr_pixmap_state *st = (xr_pixmap_state *)client;
	(void)call;
	if (!st || !XtIsRealized(w))
		return;

	Display *dpy = XtDisplay(w);
	if (st->scaled_pm != None) {
		XFreePixmap(dpy, st->scaled_pm);
		st->scaled_pm = None;
	}
	if (st->scaled_mask != None) {
		XFreePixmap(dpy, st->scaled_mask);
		st->scaled_mask = None;
	}
	st->scaled_w = 0;
	st->scaled_h = 0;
}

static void xr_pixmap_destroy(Widget w, XtPointer client, XtPointer call) {
	xr_pixmap_state *st = (xr_pixmap_state *)client;
	(void)call;
	if (!st) return;

	Display *dpy = XtDisplayOfObject(w);
	if (dpy) {
		if (st->gc) XFreeGC(dpy, st->gc);
		if (st->scaled_pm != None) XFreePixmap(dpy, st->scaled_pm);
		if (st->scaled_mask != None) XFreePixmap(dpy, st->scaled_mask);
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
	st->src_w = width;
	st->src_h = height;

	Boolean in_tabs = False;
	Widget p = on;
	while (p) {
		if (XtName(p) && strcmp(XtName(p), "tabPages") == 0) {
			in_tabs = True;
			break;
		}
		p = XtParent(p);
	}

	Dimension init_w = in_tabs ? XR_IMAGE_DEFAULT_W : (Dimension)width;
	Dimension init_h = in_tabs ? XR_IMAGE_DEFAULT_H : (Dimension)height;

	Widget w = XtVaCreateManagedWidget(name ? name : "Image",
		xrCanvasWidgetClass, on,
		XtNwidth, init_w,
		XtNheight, init_h,
		XtNborderWidth, 0,
		XtNdoubleBuffer, False,
		NULL);

	XtAddCallback(w, XtNexposeCallback, xr_pixmap_expose, st);
	XtAddCallback(w, XtNresizeCallback, xr_pixmap_resize, st);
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

/* =========================================================================
 * Offscreen XRender ARGB32 Sprite / Picture Helpers (2D Games & Canvases)
 * ========================================================================= */

struct _ats_xrsprite {
	Display *dpy;
	Pixmap pixmap;
	Picture picture;
	int width;
	int height;
	bool smooth;
};

static Display *xr_sprite_resolve_dpy(ats_wnd on) {
	if (on)
		return XtDisplayOfObject(on);
	if (main_athena_info && main_athena_info->dpy)
		return main_athena_info->dpy;
	return NULL;
}

static Picture xr_create_alpha_mask(Display *dpy, Drawable draw, uint8_t alpha) {
	if (alpha == 255)
		return None;
	Pixmap pm = XCreatePixmap(dpy, draw, 1, 1, 8);
	if (pm == None)
		return None;
	XRenderPictFormat *a8 = XRenderFindStandardFormat(dpy, PictStandardA8);
	if (!a8) {
		XFreePixmap(dpy, pm);
		return None;
	}
	XRenderPictureAttributes pa;
	memset(&pa, 0, sizeof(pa));
	pa.repeat = RepeatNormal;
	Picture pic = XRenderCreatePicture(dpy, pm, a8, CPRepeat, &pa);
	XRenderColor col = {0, 0, 0, (uint16_t)((uint32_t)alpha * 257U)};
	XRenderFillRectangle(dpy, PictOpSrc, pic, &col, 0, 0, 1, 1);
	XFreePixmap(dpy, pm);
	return pic;
}

ats_xrsprite ats_xrsprite_from_rgba(ats_wnd on, const unsigned char *rgba, int width, int height) {
	Display *dpy = xr_sprite_resolve_dpy(on);
	if (!dpy || !rgba || width <= 0 || height <= 0)
		return NULL;

	XRenderPictFormat *argb_fmt = XRenderFindStandardFormat(dpy, PictStandardARGB32);
	if (!argb_fmt)
		return NULL;

	Window root = DefaultRootWindow(dpy);
	Pixmap pm = XCreatePixmap(dpy, root, (unsigned int)width, (unsigned int)height, 32);
	if (pm == None)
		return NULL;

	size_t npixels = (size_t)width * (size_t)height;
	uint32_t *premul = malloc(npixels * sizeof(uint32_t));
	if (!premul) {
		XFreePixmap(dpy, pm);
		return NULL;
	}

	size_t i;
	for (i = 0; i < npixels; i++) {
		uint32_t r = rgba[i * 4 + 0];
		uint32_t g = rgba[i * 4 + 1];
		uint32_t b = rgba[i * 4 + 2];
		uint32_t a = rgba[i * 4 + 3];
		if (a == 0) {
			premul[i] = 0;
		} else if (a == 255) {
			premul[i] = (0xFFU << 24) | (r << 16) | (g << 8) | b;
		} else {
			uint32_t pr = (r * a + 127U) / 255U;
			uint32_t pg = (g * a + 127U) / 255U;
			uint32_t pb = (b * a + 127U) / 255U;
			premul[i] = (a << 24) | (pr << 16) | (pg << 8) | pb;
		}
	}

	XVisualInfo vinfo;
	Visual *argb_vis = DefaultVisual(dpy, DefaultScreen(dpy));
	if (XMatchVisualInfo(dpy, DefaultScreen(dpy), 32, TrueColor, &vinfo))
		argb_vis = vinfo.visual;

	XImage *img = XCreateImage(dpy, argb_vis, 32, ZPixmap, 0,
		(char *)premul, (unsigned int)width, (unsigned int)height, 32, 0);
	if (!img) {
		free(premul);
		XFreePixmap(dpy, pm);
		return NULL;
	}

	GC gc = XCreateGC(dpy, pm, 0, NULL);
	XPutImage(dpy, pm, gc, img, 0, 0, 0, 0, (unsigned int)width, (unsigned int)height);
	XFreeGC(dpy, gc);
	XDestroyImage(img); /* also frees premul */

	XRenderPictureAttributes pa;
	memset(&pa, 0, sizeof(pa));
	pa.repeat = RepeatNone;
	Picture pic = XRenderCreatePicture(dpy, pm, argb_fmt, CPRepeat, &pa);
	if (pic == None) {
		XFreePixmap(dpy, pm);
		return NULL;
	}

	ats_xrsprite sp = calloc(1, sizeof(struct _ats_xrsprite));
	if (!sp) {
		XRenderFreePicture(dpy, pic);
		XFreePixmap(dpy, pm);
		return NULL;
	}

	sp->dpy = dpy;
	sp->pixmap = pm;
	sp->picture = pic;
	sp->width = width;
	sp->height = height;
	sp->smooth = false;
	XRenderSetPictureFilter(dpy, pic, FilterNearest, NULL, 0);
	return sp;
}

ats_xrsprite ats_xrsprite_from_xpm(ats_wnd on, char **xpm_data) {
	Display *dpy = xr_sprite_resolve_dpy(on);
	if (!dpy || !xpm_data)
		return NULL;

	Window root = DefaultRootWindow(dpy);
	Pixmap pm = None, mask = None;
	XpmAttributes attr;
	memset(&attr, 0, sizeof(attr));
	attr.valuemask = XpmCloseness | XpmReturnPixels;
	attr.closeness = 40000;

	if (XpmCreatePixmapFromData(dpy, root, xpm_data, &pm, &mask, &attr) != XpmSuccess || pm == None)
		return NULL;

	int w = (int)attr.width;
	int h = (int)attr.height;
	XpmFreeAttributes(&attr);

	if (w <= 0 || h <= 0) {
		XFreePixmap(dpy, pm);
		if (mask != None) XFreePixmap(dpy, mask);
		return NULL;
	}

	XImage *rgb_img = XGetImage(dpy, pm, 0, 0, (unsigned int)w, (unsigned int)h, AllPlanes, ZPixmap);
	XImage *msk_img = (mask != None)
		? XGetImage(dpy, mask, 0, 0, (unsigned int)w, (unsigned int)h, 1, ZPixmap)
		: NULL;

	unsigned char *rgba = malloc((size_t)w * (size_t)h * 4);
	if (!rgb_img || !rgba) {
		free(rgba);
		if (rgb_img) XDestroyImage(rgb_img);
		if (msk_img) XDestroyImage(msk_img);
		XFreePixmap(dpy, pm);
		if (mask != None) XFreePixmap(dpy, mask);
		return NULL;
	}

	int x, y;
	for (y = 0; y < h; y++) {
		for (x = 0; x < w; x++) {
			size_t idx = ((size_t)y * (size_t)w + (size_t)x) * 4;
			unsigned long px = XGetPixel(rgb_img, x, y);
			unsigned char a = (!msk_img || XGetPixel(msk_img, x, y) != 0) ? 255 : 0;
			rgba[idx + 0] = (unsigned char)((px >> 16) & 0xFF);
			rgba[idx + 1] = (unsigned char)((px >> 8) & 0xFF);
			rgba[idx + 2] = (unsigned char)(px & 0xFF);
			rgba[idx + 3] = a;
		}
	}

	XDestroyImage(rgb_img);
	if (msk_img) XDestroyImage(msk_img);
	XFreePixmap(dpy, pm);
	if (mask != None) XFreePixmap(dpy, mask);

	ats_xrsprite sp = ats_xrsprite_from_rgba(on, rgba, w, h);
	free(rgba);
	return sp;
}

ats_xrsprite ats_xrsprite_load_memory(ats_wnd on, const unsigned char *buffer, size_t len) {
	if (!buffer || len == 0)
		return NULL;

	int w = 0, h = 0;
	bool is_webp = false;
	unsigned char *rgba = memory_stbi(buffer, len, &w, &h);
	if (!rgba) rgba = memory_nsvg(buffer, len, &w, &h);
	if (!rgba) rgba = memory_avif(buffer, len, &w, &h);
	if (!rgba) {
		rgba = memory_webp(buffer, len, &w, &h);
		if (rgba) is_webp = true;
	}
	if (!rgba) rgba = memory_tiff(buffer, len, &w, &h);

	if (!rgba || w <= 0 || h <= 0) {
		if (rgba) {
			if (is_webp) WebPFree(rgba);
			else free(rgba);
		}
		return NULL;
	}

	ats_xrsprite sp = ats_xrsprite_from_rgba(on, rgba, w, h);
	if (is_webp) WebPFree(rgba);
	else free(rgba);
	return sp;
}

ats_xrsprite ats_xrsprite_load(ats_wnd on, const char *filename) {
	if (!filename || !*filename)
		return NULL;

	/* Fast path for .xpm files on disk */
	size_t flen = strlen(filename);
	if (flen > 4 && strcasecmp(filename + flen - 4, ".xpm") == 0) {
		Display *dpy = xr_sprite_resolve_dpy(on);
		if (dpy) {
			char **xpm_data = NULL;
			if (XpmReadFileToData((char *)filename, &xpm_data) == XpmSuccess && xpm_data) {
				ats_xrsprite sp = ats_xrsprite_from_xpm(on, xpm_data);
				XpmFree(xpm_data);
				return sp;
			}
		}
	}

	int file_len = 0;
	unsigned char *raw = read_file(filename, &file_len);
	if (!raw || file_len <= 0) {
		free(raw);
		return NULL;
	}

	ats_xrsprite sp = ats_xrsprite_load_memory(on, raw, (size_t)file_len);
	free(raw);
	return sp;
}

void ats_xrsprite_size(ats_xrsprite sprite, int *width, int *height) {
	if (width)  *width = sprite ? sprite->width : 0;
	if (height) *height = sprite ? sprite->height : 0;
}

void ats_xrsprite_set_filter(ats_xrsprite sprite, bool smooth) {
	if (!sprite || !sprite->dpy || sprite->picture == None)
		return;
	sprite->smooth = smooth;
	XRenderSetPictureFilter(sprite->dpy, sprite->picture,
		smooth ? FilterBilinear : FilterNearest, NULL, 0);
}

void ats_xrsprite_free(ats_xrsprite sprite) {
	if (!sprite)
		return;
	if (sprite->dpy) {
		if (sprite->picture != None)
			XRenderFreePicture(sprite->dpy, sprite->picture);
		if (sprite->pixmap != None)
			XFreePixmap(sprite->dpy, sprite->pixmap);
	}

	free(sprite);
}

/* =========================================================================
 * Offscreen Render-to-Texture Target Helpers (Cached Maps & UI Panels)
 * ========================================================================= */
static void xr_sprite_composite(Display *dpy, Picture dst_pic, Drawable root_draw,
	ats_xrsprite sp, int src_x, int src_y, int src_w, int src_h,
	int dst_x, int dst_y, int dst_w, int dst_h,
	double angle_deg, uint8_t alpha);
static void xr_sprite_composite_batch(Display *dpy, Picture dst_pic, Drawable root_draw,
	ats_xrsprite atlas, const ats_xrsprite_item *items, int count);
static XRenderFont *xr_win_resolve_font(Display *dpy, ats_xrfont font);
static void xr_sprite_composite(Display *dpy, Picture dst_pic, Drawable root_draw,
	ats_xrsprite sp, int src_x, int src_y, int src_w, int src_h,
	int dst_x, int dst_y, int dst_w, int dst_h,
	double angle_deg, uint8_t alpha);
static void xr_sprite_composite_tilemap(Display *dpy, Picture dst_pic,
	ats_xrsprite tileset, int tile_w, int tile_h, int dst_tile_w, int dst_tile_h,
	const int *map, int map_cols, int map_rows,
	int cam_x, int cam_y, int view_x, int view_y, int view_w, int view_h);

void ats_xrsprite_clear(ats_xrsprite target, uint32_t clear_rgba) {
	if (!target || !target->dpy || target->picture == None)
		return;

	uint8_t r, g, b, a;
	unpack_rgba(clear_rgba, &r, &g, &b, &a);

	uint32_t alpha16 = (uint32_t)a * 257U;
	XRenderColor col;
	col.alpha = (uint16_t)alpha16;
	col.red = (uint16_t)(((uint32_t)r * 257U * alpha16) / 65535U);
	col.green = (uint16_t)(((uint32_t)g * 257U * alpha16) / 65535U);
	col.blue = (uint16_t)(((uint32_t)b * 257U * alpha16) / 65535U);

	XRenderFillRectangle(target->dpy, PictOpSrc, target->picture, &col,
		0, 0, (unsigned int)target->width, (unsigned int)target->height);
}

ats_xrsprite ats_xrsprite_create_target(ats_wnd on, int width, int height, uint32_t clear_rgba) {
	Display *dpy = xr_sprite_resolve_dpy(on);
	if (!dpy || !(width > 0) || !(height > 0))
		return NULL;

	XRenderPictFormat *argb_fmt = XRenderFindStandardFormat(dpy, PictStandardARGB32);
	if (!argb_fmt)
		return NULL;

	Window root = DefaultRootWindow(dpy);
	Pixmap pm = XCreatePixmap(dpy, root, (unsigned int)width, (unsigned int)height, 32);
	if (pm == None)
		return NULL;

	XRenderPictureAttributes pa;
	memset(&pa, 0, sizeof(pa));
	pa.repeat = RepeatNone;
	Picture pic = XRenderCreatePicture(dpy, pm, argb_fmt, CPRepeat, &pa);
	if (pic == None) {
		XFreePixmap(dpy, pm);
		return NULL;
	}

	ats_xrsprite sp = calloc(1, sizeof(struct _ats_xrsprite));
	if (!sp) {
		XRenderFreePicture(dpy, pic);
		XFreePixmap(dpy, pm);
		return NULL;
	}

	sp->dpy = dpy;
	sp->pixmap = pm;
	sp->picture = pic;
	sp->width = width;
	sp->height = height;
	sp->smooth = false;
	XRenderSetPictureFilter(dpy, pic, FilterNearest, NULL, 0);

	ats_xrsprite_clear(sp, clear_rgba);
	return sp;
}

void ats_xrsprite_rect_to(ats_xrsprite target, int x, int y, int w, int h, uint32_t rgba) {
	if (!target || !target->dpy || target->picture == None || !(w > 0) || !(h > 0))
		return;

	uint8_t r, g, b, a;
	unpack_rgba(rgba, &r, &g, &b, &a);
	if (a == 0)
		return;

	uint32_t alpha16 = (uint32_t)a * 257U;
	XRenderColor col;
	col.alpha = (uint16_t)alpha16;
	col.red = (uint16_t)(((uint32_t)r * 257U * alpha16) / 65535U);
	col.green = (uint16_t)(((uint32_t)g * 257U * alpha16) / 65535U);
	col.blue = (uint16_t)(((uint32_t)b * 257U * alpha16) / 65535U);

	XRenderFillRectangle(target->dpy, PictOpOver, target->picture, &col,
		x, y, (unsigned int)w, (unsigned int)h);
}

void ats_xrsprite_text_to(ats_xrsprite target, ats_xrfont font, int x, int y, const char *text, uint32_t rgba) {
	if (!target || !target->dpy || target->picture == None || !text || !*text)
		return;

	XRenderFont *xf = xr_win_resolve_font(target->dpy, font);
	if (!xf || !xf->glyphset)
		return;

	XRenderPictFormat *a8 = XRenderFindStandardFormat(target->dpy, PictStandardA8);
	if (!a8)
		return;

	uint8_t r, g, b, a;
	unpack_rgba(rgba, &r, &g, &b, &a);
	if (a == 0)
		return;

	uint32_t alpha16 = (uint32_t)a * 257U;
	XRenderColor col;
	col.alpha = (uint16_t)alpha16;
	col.red = (uint16_t)(((uint32_t)r * 257U * alpha16) / 65535U);
	col.green = (uint16_t)(((uint32_t)g * 257U * alpha16) / 65535U);
	col.blue = (uint16_t)(((uint32_t)b * 257U * alpha16) / 65535U);

	Picture brush = CreateSolidBrush(target->dpy, target->pixmap, &col);
	if (brush == None)
		return;

	XRenderCompositeString8(target->dpy, PictOpOver, brush, target->picture,
		a8, xf->glyphset, 0, 0, x, y, text, (int)strlen(text));

	XRenderFreePicture(target->dpy, brush);
}

void ats_xrsprite_draw_to(ats_xrsprite target, ats_xrsprite sprite,
	int src_x, int src_y, int src_w, int src_h,
	int dst_x, int dst_y, int dst_w, int dst_h,
	double angle_deg, uint8_t alpha) {
	if (!target || !target->dpy || target->picture == None || !sprite)
		return;
	xr_sprite_composite(target->dpy, target->picture, target->pixmap,
		sprite, src_x, src_y, src_w, src_h, dst_x, dst_y, dst_w, dst_h, angle_deg, alpha);
}

void ats_xrsprite_draw_batch_to(ats_xrsprite target, ats_xrsprite atlas,
	const ats_xrsprite_item *items, int count) {
	if (!target || !target->dpy || target->picture == None)
		return;
	xr_sprite_composite_batch(target->dpy, target->picture, target->pixmap,
		atlas, items, count);
}

void ats_xrsprite_draw_tilemap_to(ats_xrsprite target, ats_xrsprite tileset,
	int tile_w, int tile_h, int dst_tile_w, int dst_tile_h,
	const int *map, int map_cols, int map_rows,
	int cam_x, int cam_y, int view_x, int view_y, int view_w, int view_h) {
	if (!target || !target->dpy || target->picture == None)
		return;
	xr_sprite_composite_tilemap(target->dpy, target->picture,
		tileset, tile_w, tile_h, dst_tile_w, dst_tile_h,
		map, map_cols, map_rows, cam_x, cam_y, view_x, view_y, view_w, view_h);
}

static void xr_sprite_composite(Display *dpy, Picture dst_pic, Drawable root_draw,
	ats_xrsprite sp, int src_x, int src_y, int src_w, int src_h,
	int dst_x, int dst_y, int dst_w, int dst_h,
	double angle_deg, uint8_t alpha) {
	if (!dpy || dst_pic == None || !sp || sp->picture == None || alpha == 0)
		return;

	if (src_x < 0) src_x = 0;
	if (src_y < 0) src_y = 0;
	if (!(src_w > 0)) src_w = sp->width - src_x;
	if (!(src_h > 0)) src_h = sp->height - src_y;
	if (!(dst_w > 0)) dst_w = src_w;
	if (!(dst_h > 0)) dst_h = src_h;
	if (!(src_w > 0) || !(src_h > 0) || !(dst_w > 0) || !(dst_h > 0))
		return;

	Picture mask_pic = xr_create_alpha_mask(dpy, root_draw, alpha);

	if (src_w == dst_w && src_h == dst_h && 0.001 > fabs(angle_deg)) {
		static const XTransform identity = {{
			{XDoubleToFixed(1.0), 0, 0},
			{0, XDoubleToFixed(1.0), 0},
			{0, 0, XDoubleToFixed(1.0)}
		}};
		XRenderSetPictureTransform(dpy, sp->picture, (XTransform *)&identity);
		XRenderComposite(dpy, PictOpOver, sp->picture, mask_pic, dst_pic,
			src_x, src_y, 0, 0, dst_x, dst_y,
			(unsigned int)dst_w, (unsigned int)dst_h);
	} else {
		/* Inverse transform mapping destination-local (dx, dy) -> source sprite (sx, sy) */
		double rad = -angle_deg * (M_PI / 180.0);
		double c = cos(rad);
		double s = sin(rad);
		double inv_sx = (double)src_w / (double)dst_w;
		double inv_sy = (double)src_h / (double)dst_h;
		double dcx = dst_w * 0.5;
		double dcy = dst_h * 0.5;
		double scx = src_x + src_w * 0.5;
		double scy = src_y + src_h * 0.5;

		double m00 = c * inv_sx;
		double m01 = -s * inv_sx;
		double m10 = s * inv_sy;
		double m11 = c * inv_sy;
		double tx = scx - (m00 * dcx + m01 * dcy);
		double ty = scy - (m10 * dcx + m11 * dcy);

		XTransform xform = {{
			{XDoubleToFixed(m00), XDoubleToFixed(m01), XDoubleToFixed(tx)},
			{XDoubleToFixed(m10), XDoubleToFixed(m11), XDoubleToFixed(ty)},
			{0, 0, XDoubleToFixed(1.0)}
		}};
		XRenderSetPictureTransform(dpy, sp->picture, &xform);
		XRenderComposite(dpy, PictOpOver, sp->picture, mask_pic, dst_pic,
			0, 0, 0, 0, dst_x, dst_y,
			(unsigned int)dst_w, (unsigned int)dst_h);
	}

	if (mask_pic != None)
		XRenderFreePicture(dpy, mask_pic);
}

void ats_xrsprite_draw_ex(ats_wnd canvas, ats_xrsprite sprite,
	int src_x, int src_y, int src_w, int src_h,
	int dst_x, int dst_y, int dst_w, int dst_h,
	double angle_deg, uint8_t alpha) {
	XRenderDrawContext *ctx = XRenderCanvasGetContext(canvas);
	if (!ctx || !ctx->dpy || ctx->target == None || !sprite)
		return;
	xr_sprite_composite(ctx->dpy, ctx->target, DefaultRootWindow(ctx->dpy),
		sprite, src_x, src_y, src_w, src_h, dst_x, dst_y, dst_w, dst_h, angle_deg, alpha);
}

void ats_xrsprite_draw(ats_wnd canvas, ats_xrsprite sprite, int dst_x, int dst_y) {
	ats_xrsprite_draw_ex(canvas, sprite, 0, 0, 0, 0, dst_x, dst_y, 0, 0, 0.0, 255);
}

void ats_win_sprite_draw_ex(ats_t *ui, ats_xrsprite sprite,
	int src_x, int src_y, int src_w, int src_h,
	int dst_x, int dst_y, int dst_w, int dst_h,
	double angle_deg, uint8_t alpha) {
	if (!ui || !ui->dpy || ui->xr_src_pic == None || !sprite)
		return;
	xr_sprite_composite(ui->dpy, ui->xr_src_pic, ui->win,
		sprite, src_x, src_y, src_w, src_h, dst_x, dst_y, dst_w, dst_h, angle_deg, alpha);
}

void ats_win_sprite_draw(ats_t *ui, ats_xrsprite sprite, int dst_x, int dst_y) {
	ats_win_sprite_draw_ex(ui, sprite, 0, 0, 0, 0, dst_x, dst_y, 0, 0, 0.0, 255);
}

static void xr_sprite_composite_batch(Display *dpy, Picture dst_pic, Drawable root_draw,
	ats_xrsprite atlas, const ats_xrsprite_item *items, int count) {
	if (!dpy || dst_pic == None || !atlas || atlas->picture == None || !items || !(count > 0))
		return;

	static const XTransform identity = {{
		{XDoubleToFixed(1.0), 0, 0},
		{0, XDoubleToFixed(1.0), 0},
		{0, 0, XDoubleToFixed(1.0)}
	}};
	bool has_identity = false;
	uint8_t cached_alpha = 255;
	Picture cached_mask = None;
	int i;

	for (i = 0; i < count; i++) {
		const ats_xrsprite_item *it = &items[i];
		uint8_t alpha = (it->alpha == 0 && it->flags == 0 && it->src_w == 0 && it->dst_w == 0)
			? 255 : it->alpha;
		if (alpha == 0)
			continue;

		int sx = it->src_x > 0 ? it->src_x : 0;
		int sy = it->src_y > 0 ? it->src_y : 0;
		int sw = it->src_w > 0 ? it->src_w : (atlas->width - sx);
		int sh = it->src_h > 0 ? it->src_h : (atlas->height - sy);
		int dw = it->dst_w > 0 ? it->dst_w : sw;
		int dh = it->dst_h > 0 ? it->dst_h : sh;
		if (!(sw > 0) || !(sh > 0) || !(dw > 0) || !(dh > 0))
			continue;

		if (alpha != cached_alpha) {
			if (cached_mask != None) {
				XRenderFreePicture(dpy, cached_mask);
				cached_mask = None;
			}
			cached_alpha = alpha;
			if (alpha != 255)
				cached_mask = xr_create_alpha_mask(dpy, root_draw, alpha);
		}

		bool flip_h = (it->flags & ATS_SPRITE_FLIP_H) != 0;
		bool flip_v = (it->flags & ATS_SPRITE_FLIP_V) != 0;

		if (sw == dw && sh == dh && !flip_h && !flip_v && 0.001 > fabs(it->angle_deg)) {
			if (!has_identity) {
				XRenderSetPictureTransform(dpy, atlas->picture, (XTransform *)&identity);
				has_identity = true;
			}
			XRenderComposite(dpy, PictOpOver, atlas->picture, cached_mask, dst_pic,
				sx, sy, 0, 0, it->dst_x, it->dst_y,
				(unsigned int)dw, (unsigned int)dh);
		} else {
			has_identity = false;
			double rad = -it->angle_deg * (M_PI / 180.0);
			double c = cos(rad);
			double s = sin(rad);
			double inv_sx = ((double)sw / (double)dw) * (flip_h ? -1.0 : 1.0);
			double inv_sy = ((double)sh / (double)dh) * (flip_v ? -1.0 : 1.0);
			double dcx = dw * 0.5;
			double dcy = dh * 0.5;
			double scx = sx + sw * 0.5;
			double scy = sy + sh * 0.5;

			double m00 = c * inv_sx;
			double m01 = -s * inv_sx;
			double m10 = s * inv_sy;
			double m11 = c * inv_sy;
			double tx = scx - (m00 * dcx + m01 * dcy);
			double ty = scy - (m10 * dcx + m11 * dcy);

			XTransform xform = {{
				{XDoubleToFixed(m00), XDoubleToFixed(m01), XDoubleToFixed(tx)},
				{XDoubleToFixed(m10), XDoubleToFixed(m11), XDoubleToFixed(ty)},
				{0, 0, XDoubleToFixed(1.0)}
			}};
			XRenderSetPictureTransform(dpy, atlas->picture, &xform);
			XRenderComposite(dpy, PictOpOver, atlas->picture, cached_mask, dst_pic,
				0, 0, 0, 0, it->dst_x, it->dst_y,
				(unsigned int)dw, (unsigned int)dh);
		}
	}

	if (cached_mask != None)
		XRenderFreePicture(dpy, cached_mask);
}

static void xr_sprite_composite_tilemap(Display *dpy, Picture dst_pic,
	ats_xrsprite tileset, int tile_w, int tile_h, int dst_tile_w, int dst_tile_h,
	const int *map, int map_cols, int map_rows,
	int cam_x, int cam_y, int view_x, int view_y, int view_w, int view_h) {
	if (!dpy || dst_pic == None || !tileset || tileset->picture == None || !map)
		return;
	if (!(tile_w > 0) || !(tile_h > 0) || !(map_cols > 0) || !(map_rows > 0))
		return;

	int dw = (dst_tile_w > 0) ? dst_tile_w : tile_w;
	int dh = (dst_tile_h > 0) ? dst_tile_h : tile_h;
	int sheet_cols = tileset->width / tile_w;
	int sheet_rows = tileset->height / tile_h;
	if (!(sheet_cols > 0) || !(sheet_rows > 0))
		return;
	int max_tiles = sheet_cols * sheet_rows;

	/* Frustum culling: compute exact visible column & row bounds */
	int col0 = cam_x / dw;
	int row0 = cam_y / dh;
	int col1 = (cam_x + view_w + dw - 1) / dw;
	int row1 = (cam_y + view_h + dh - 1) / dh;
	if (0 > col0) col0 = 0;
	if (0 > row0) row0 = 0;
	if (col1 > map_cols) col1 = map_cols;
	if (row1 > map_rows) row1 = map_rows;
	if (!(col1 > col0) || !(row1 > row0))
		return;

	bool scaled = (dw != tile_w || dh != tile_h);
	if (!scaled) {
		static const XTransform identity = {{
			{XDoubleToFixed(1.0), 0, 0},
			{0, XDoubleToFixed(1.0), 0},
			{0, 0, XDoubleToFixed(1.0)}
		}};
		XRenderSetPictureTransform(dpy, tileset->picture, (XTransform *)&identity);
	}

	int r, c;
	for (r = row0; r < row1; r++) {
		int dy = view_y + (r * dh) - cam_y;
		for (c = col0; c < col1; c++) {
			int id = map[r * map_cols + c];
			if (!(id > 0) || id > max_tiles)
				continue;

			int tidx = id - 1;
			int sx = (tidx % sheet_cols) * tile_w;
			int sy = (tidx / sheet_cols) * tile_h;
			int dx = view_x + (c * dw) - cam_x;

			if (!scaled) {
				XRenderComposite(dpy, PictOpOver, tileset->picture, None, dst_pic,
					sx, sy, 0, 0, dx, dy,
					(unsigned int)dw, (unsigned int)dh);
			} else {
				double inv_sx = (double)tile_w / (double)dw;
				double inv_sy = (double)tile_h / (double)dh;
				XTransform xform = {{
					{XDoubleToFixed(inv_sx), 0, XDoubleToFixed((double)sx)},
					{0, XDoubleToFixed(inv_sy), XDoubleToFixed((double)sy)},
					{0, 0, XDoubleToFixed(1.0)}
				}};
				XRenderSetPictureTransform(dpy, tileset->picture, &xform);
				XRenderComposite(dpy, PictOpOver, tileset->picture, None, dst_pic,
					0, 0, 0, 0, dx, dy,
					(unsigned int)dw, (unsigned int)dh);
			}
		}
	}
}

void ats_xrsprite_draw_batch(ats_wnd canvas, ats_xrsprite atlas,
	const ats_xrsprite_item *items, int count) {
	XRenderDrawContext *ctx = XRenderCanvasGetContext(canvas);
	if (!ctx || !ctx->dpy || ctx->target == None)
		return;
	xr_sprite_composite_batch(ctx->dpy, ctx->target, DefaultRootWindow(ctx->dpy),
		atlas, items, count);
}

void ats_win_sprite_draw_batch(ats_t *ui, ats_xrsprite atlas,
	const ats_xrsprite_item *items, int count) {
	if (!ui || !ui->dpy || ui->xr_src_pic == None)
		return;
	xr_sprite_composite_batch(ui->dpy, ui->xr_src_pic, ui->win,
		atlas, items, count);
}

void ats_xrsprite_draw_tilemap(ats_wnd canvas, ats_xrsprite tileset,
	int tile_w, int tile_h, int dst_tile_w, int dst_tile_h,
	const int *map, int map_cols, int map_rows,
	int cam_x, int cam_y, int view_x, int view_y, int view_w, int view_h) {
	XRenderDrawContext *ctx = XRenderCanvasGetContext(canvas);
	if (!ctx || !ctx->dpy || ctx->target == None)
		return;
	xr_sprite_composite_tilemap(ctx->dpy, ctx->target,
		tileset, tile_w, tile_h, dst_tile_w, dst_tile_h,
		map, map_cols, map_rows, cam_x, cam_y, view_x, view_y, view_w, view_h);
}

void ats_win_sprite_draw_tilemap(ats_t *ui, ats_xrsprite tileset,
	int tile_w, int tile_h, int dst_tile_w, int dst_tile_h,
	const int *map, int map_cols, int map_rows,
	int cam_x, int cam_y, int view_x, int view_y, int view_w, int view_h) {
	if (!ui || !ui->dpy || ui->xr_src_pic == None)
		return;
	xr_sprite_composite_tilemap(ui->dpy, ui->xr_src_pic,
		tileset, tile_w, tile_h, dst_tile_w, dst_tile_h,
		map, map_cols, map_rows, cam_x, cam_y, view_x, view_y, view_w, view_h);
}

/* =========================================================================
 * Direct GPU XRender Text & HUD Overlay Helpers for ats_t Game Windows
 * ========================================================================= */

static XRenderFont *xr_win_builtin_font = NULL;

static XRenderFont *xr_win_resolve_font(Display *dpy, ats_xrfont font) {
	if (font && font->xf)
		return font->xf;
	if (xr_global_font)
		return xr_global_font;
	if (!xr_win_builtin_font && dpy) {
		XRenderPictFormat *a8 = XRenderFindStandardFormat(dpy, PictStandardA8);
		if (a8) {
			xr_win_builtin_font = calloc(1, sizeof(XRenderFont));
			if (xr_win_builtin_font)
				InitBuiltinFont(dpy, a8, xr_win_builtin_font);
		}
	}
	return xr_win_builtin_font;
}

void ats_win_xr_rect(ats_t *ui, int x, int y, int w, int h, uint32_t rgba) {
	if (!ui || !ui->dpy || ui->xr_src_pic == None || !(w > 0) || !(h > 0))
		return;

	uint8_t r, g, b, a;
	unpack_rgba(rgba, &r, &g, &b, &a);
	if (a == 0)
		return;

	uint32_t alpha16 = (uint32_t)a * 257U;
	XRenderColor col;
	col.alpha = (uint16_t)alpha16;
	col.red = (uint16_t)(((uint32_t)r * 257U * alpha16) / 65535U);
	col.green = (uint16_t)(((uint32_t)g * 257U * alpha16) / 65535U);
	col.blue = (uint16_t)(((uint32_t)b * 257U * alpha16) / 65535U);

	XRenderFillRectangle(ui->dpy, PictOpOver, ui->xr_src_pic, &col,
		x, y, (unsigned int)w, (unsigned int)h);
}

void ats_win_xr_text(ats_t *ui, ats_xrfont font, int x, int y, const char *text, uint32_t rgba) {
	if (!ui || !ui->dpy || ui->xr_src_pic == None || !text || !*text)
		return;

	XRenderFont *xf = xr_win_resolve_font(ui->dpy, font);
	if (!xf || !xf->glyphset)
		return;

	XRenderPictFormat *a8 = XRenderFindStandardFormat(ui->dpy, PictStandardA8);
	if (!a8)
		return;

	uint8_t r, g, b, a;
	unpack_rgba(rgba, &r, &g, &b, &a);
	if (a == 0)
		return;

	uint32_t alpha16 = (uint32_t)a * 257U;
	XRenderColor col;
	col.alpha = (uint16_t)alpha16;
	col.red = (uint16_t)(((uint32_t)r * 257U * alpha16) / 65535U);
	col.green = (uint16_t)(((uint32_t)g * 257U * alpha16) / 65535U);
	col.blue = (uint16_t)(((uint32_t)b * 257U * alpha16) / 65535U);

	Picture brush = CreateSolidBrush(ui->dpy, ui->win, &col);
	if (brush == None)
		return;

	XRenderCompositeString8(ui->dpy, PictOpOver, brush, ui->xr_src_pic,
		a8, xf->glyphset, 0, 0, x, y, text, (int)strlen(text));

	XRenderFreePicture(ui->dpy, brush);
}

int ats_win_xr_text_width(ats_xrfont font, const char *text) {
	if (!text || !*text)
		return 0;
	XRenderFont *xf = font ? font->xf : (xr_global_font ? xr_global_font : xr_win_builtin_font);
	if (!xf)
		return (int)strlen(text) * 8;
	int i, len = (int)strlen(text), total = 0;
	for (i = 0; len > i; i++)
		total += xf->advances[(unsigned char)text[i]];
	return total;
}
