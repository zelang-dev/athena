#include <X11/IntrinsicP.h>
#include <X11/StringDefs.h>
#include <X11/keysym.h>
#include <X11/Xatom.h>
#include <Xaw95/XawInit.h>
#include <Xaw95/Traversal.h>
#include "TraversalP.h"
#include "RichtextP.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>

#ifndef ATHENA_DATA
#define ATHENA_DATA "/usr/local/share/athena"
#endif

#define RT_PAD_X 8
#define RT_PAD_Y 6

/* Forward declarations */
static void Initialize(Widget req, Widget new_w, ArgList args, Cardinal *num_args);
static void Realize(Widget w, XtValueMask *value_mask, XSetWindowAttributes *attrs);
static void Resize(Widget w);
static void Redisplay(Widget w, XEvent *event, Region region);
static void Destroy(Widget w);
static Boolean SetValues(Widget current, Widget request, Widget new_w, ArgList args, Cardinal *num_args);

static void ActFocusIn(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActFocusOut(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActTabNext(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActTabPrev(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActBtnDown(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActBtnMotion(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActBtnUp(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActScrollUp(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActScrollDown(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActKey(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActToggleBold(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActToggleItalic(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActToggleUnderline(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActToggleStrike(Widget w, XEvent *ev, String *p, Cardinal *n);

static char defaultTranslations[] =
"Shift<KeyDown>Tab:     tabPrev()\n\
	 <KeyDown>Tab:          tabNext()\n\
	 Ctrl<KeyDown>b:        toggleBold()\n\
	 Ctrl<KeyDown>i:        toggleItalic()\n\
	 Ctrl<KeyDown>u:        toggleUnderline()\n\
	 Ctrl<KeyDown>s:        toggleStrike()\n\
	 <FocusIn>:             focusIn()\n\
	 <FocusOut>:            focusOut()\n\
	 <Btn1Down>:            btnDown()\n\
	 <Btn1Motion>:          btnMotion()\n\
	 <Btn1Up>:              btnUp()\n\
	 <Btn4Down>:            scrollUp()\n\
	 <Btn5Down>:            scrollDown()\n\
	 <KeyDown>:             insertChar()";

static XtActionsRec actionsList[] = {
	{"tabNext",         ActTabNext},
	{"tabPrev",         ActTabPrev},
	{"toggleBold",      ActToggleBold},
	{"toggleItalic",    ActToggleItalic},
	{"toggleUnderline", ActToggleUnderline},
	{"toggleStrike",    ActToggleStrike},
	{"focusIn",         ActFocusIn},
	{"focusOut",        ActFocusOut},
	{"btnDown",         ActBtnDown},
	{"btnMotion",       ActBtnMotion},
	{"btnUp",           ActBtnUp},
	{"scrollUp",        ActScrollUp},
	{"scrollDown",      ActScrollDown},
	{"insertChar",      ActKey},
};

#define offset(field) XtOffsetOf(RichtextRec, richtext.field)

static XtResource resources[] = {
	{XtNshadowWidth, XtCShadowWidth, XtRDimension, sizeof(Dimension),
	 XtOffsetOf(RichtextRec, threeD.shadow_width), XtRImmediate, (XtPointer)2},
	{XtNbackground, XtCBackground, XtRPixel, sizeof(Pixel),
	 XtOffsetOf(RichtextRec, core.background_pixel), XtRString, "White"},
	{XtNforeground, XtCForeground, XtRPixel, sizeof(Pixel),
	 offset(foreground), XtRString, "rgb:0f/17/2a"},
	{XtNfocusColor, XtCFocusColor, XtRPixel, sizeof(Pixel),
	 offset(focus_color), XtRString, "rgb:38/84/f4"},
	{XtNstring, XtCString, XtRString, sizeof(String),
	 offset(initial_string), XtRString, NULL},
	{XtNfontDir, XtCFontDir, XtRString, sizeof(String),
	 offset(font_dir), XtRString, NULL},
	{XtNeditable, XtCEditable, XtRBoolean, sizeof(Boolean),
	 offset(editable), XtRImmediate, (XtPointer)True},
	{XtNcallback, XtCCallback, XtRCallback, sizeof(XtCallbackList),
	 offset(change_callbacks), XtRCallback, NULL},
};

#undef offset

RichtextClassRec richtextClassRec = {
	{ /* CoreClassPart */
		/* superclass            */ (WidgetClass)&threeDClassRec,
		/* class_name            */ "Richtext",
		/* widget_size           */ sizeof(RichtextRec),
		/* class_initialize      */ XawInitializeWidgetSet,
		/* class_part_initialize */ NULL,
		/* class_inited          */ False,
		/* initialize            */ Initialize,
		/* initialize_hook       */ NULL,
		/* realize               */ Realize,
		/* actions               */ actionsList,
		/* num_actions           */ XtNumber(actionsList),
		/* resources             */ resources,
		/* num_resources         */ XtNumber(resources),
		/* xrm_class             */ NULLQUARK,
		/* compress_motion       */ True,
		/* compress_exposure     */ XtExposeCompressMultiple,
		/* compress_enterleave   */ True,
		/* visible_interest      */ False,
		/* destroy               */ Destroy,
		/* resize                */ Resize,
		/* expose                */ Redisplay,
		/* set_values            */ SetValues,
		/* set_values_hook       */ NULL,
		/* set_values_almost     */ XtInheritSetValuesAlmost,
		/* get_values_hook       */ NULL,
		/* accept_focus          */ XawAcceptFocus,
		/* version               */ XtVersion,
		/* callback_private      */ NULL,
		/* tm_table              */ defaultTranslations,
		/* query_geometry        */ XtInheritQueryGeometry,
		/* display_accelerator   */ XtInheritDisplayAccelerator,
		/* extension             */ NULL
	},
	{ /* SimpleClassPart */
		/* change_sensitive      */ XtInheritChangeSensitive
	},
	{ /* ThreeDClassPart */
		/* shadowdraw            */ XtInheritXaw3dShadowDraw
	},
	{ /* RichtextClassPart */
		/* extension             */ NULL
	}
};

WidgetClass richtextWidgetClass = (WidgetClass)&richtextClassRec;

/* ============================================================================
 * Pure XRender BDF Loader Delegating to XrLoadBDFFont + Builtin Fallback
 * ============================================================================ */
static void rt_init_fallback_font(Display *dpy, XRenderPictFormat *a8, RtXrFont *out) {
	int i;
	memset(out, 0, sizeof(*out));
	out->dpy = dpy;
	out->glyphset = XRenderCreateGlyphSet(dpy, a8);
	out->ascent = 10;
	out->descent = 3;
	out->owned = false;

	/* Simple 6x10 block glyph fallback when no .bdf file is present */
	uint8_t box[6 * 10];
	memset(box, 0, sizeof(box));
	for (i = 0; i < 6; i++) {
		box[i] = 0xFF;
		box[9 * 6 + i] = 0xFF;
	}
	for (i = 0; i < 10; i++) {
		box[i * 6] = 0xFF;
		box[i * 6 + 5] = 0xFF;
	}

	for (i = 32; i < 127; i++) {
		Glyph gid = (Glyph)i;
		XGlyphInfo gi = {
			.width = (unsigned short)(i == 32 ? 1 : 6),
			.height = (unsigned short)(i == 32 ? 1 : 10),
			.x = 0,
			.y = 9,
			.xOff = 7,
			.yOff = 0
		};
		uint8_t blank[4] = {0};
		const char *data = (i == 32) ? (const char *)blank : (const char *)box;
		int len = (i == 32) ? 4 : (int)sizeof(box);
		XRenderAddGlyphs(dpy, out->glyphset, &gid, &gi, 1, data, len);
		out->advances[i] = 7;
	}
}

static bool rt_try_load_bdf_candidates(Display *dpy, XRenderPictFormat *a8,
	const char *custom_dir, const char *bdf_name, RtXrFont *out) {
	const char *dirs[] = {custom_dir, ATHENA_DATA, "../share", "./share", NULL};
	char path[1024];
	int i;
	(void)a8;

	for (i = 0; dirs[i] != NULL; i++) {
		if (!dirs[i] || !*dirs[i]) continue;
		snprintf(path, sizeof(path), "%s/fonts/%s", dirs[i], bdf_name);
		XRenderFont *loaded = XrLoadBDFFont(dpy, path);
		if (loaded) {
			*out = *loaded;
			out->owned = true;
			free(loaded); /* Transfer glyphset ownership into out without destroying it */
			return true;
		}
	}
	return false;
}

static int rt_font_slot(uint8_t flags) {
	if (flags & XAW_RT_HEADING) return 4;
	if (flags & XAW_RT_MONO)    return 3;
	if (flags & XAW_RT_ITALIC)  return 2;
	if (flags & XAW_RT_BOLD)    return 1;
	return 0;
}

static int rt_measure_span(RichtextWidget rw, const char *str, size_t len, uint8_t flags) {
	if (!str || len == 0) return 0;
	int slot = rt_font_slot(flags);
#ifdef HAVE_XFT
	if (rw->richtext.xft_fonts[slot]) {
		XGlyphInfo ext;
		XftTextExtentsUtf8(XtDisplay((Widget)rw), rw->richtext.xft_fonts[slot],
			(const FcChar8 *)str, (int)len, &ext);
		return ext.xOff;
	}
#endif
	RtXrFont *f = &rw->richtext.fonts[slot];
	int total = 0;
	size_t i;
	for (i = 0; i < len; i++) {
		unsigned char ch = (unsigned char)str[i];
		total += f->advances[ch] ? f->advances[ch] : 7;
	}
	return total;
}

static void rt_font_metrics(RichtextWidget rw, uint8_t flags, int *ascent, int *descent) {
	int slot = rt_font_slot(flags);
#ifdef HAVE_XFT
	if (rw->richtext.xft_fonts[slot]) {
		*ascent = rw->richtext.xft_fonts[slot]->ascent;
		*descent = rw->richtext.xft_fonts[slot]->descent;
		return;
	}
#endif
	*ascent = rw->richtext.fonts[slot].ascent > 0 ? rw->richtext.fonts[slot].ascent : 11;
	*descent = rw->richtext.fonts[slot].descent > 0 ? rw->richtext.fonts[slot].descent : 3;
}

/* ============================================================================
 * Style Run Management & Word-Wrap Line Layout
 * ============================================================================ */
static void rt_ensure_text_cap(RichtextPart *rt, size_t needed) {
	if (needed + 1 <= rt->text_cap) return;
	size_t cap = rt->text_cap ? rt->text_cap * 2 : 256;
	while (cap < needed + 1) cap *= 2;
	rt->text = realloc(rt->text, cap);
	rt->text_cap = cap;
}

static void rt_ensure_run_cap(RichtextPart *rt, size_t needed) {
	if (needed <= rt->run_cap) return;
	size_t cap = rt->run_cap ? rt->run_cap * 2 : 32;
	while (cap < needed) cap *= 2;
	rt->runs = realloc(rt->runs, cap * sizeof(RtStyleRun));
	rt->run_cap = cap;
}

static void rt_normalize_runs(RichtextPart *rt) {
	size_t i = 0;
	while (i < rt->run_count) {
		if (rt->runs[i].len == 0) {
			memmove(&rt->runs[i], &rt->runs[i + 1], (rt->run_count - i - 1) * sizeof(RtStyleRun));
			rt->run_count--;
			continue;
		}
		if (i > 0 &&
			rt->runs[i - 1].start + rt->runs[i - 1].len == rt->runs[i].start &&
			rt->runs[i - 1].flags == rt->runs[i].flags &&
			rt->runs[i - 1].fg_rgba == rt->runs[i].fg_rgba &&
			rt->runs[i - 1].bg_rgba == rt->runs[i].bg_rgba) {
			rt->runs[i - 1].len += rt->runs[i].len;
			memmove(&rt->runs[i], &rt->runs[i + 1], (rt->run_count - i - 1) * sizeof(RtStyleRun));
			rt->run_count--;
			continue;
		}
		i++;
	}
}

static uint8_t rt_style_at(RichtextPart *rt, size_t pos, uint32_t *fg, uint32_t *bg) {
	size_t i;
	for (i = 0; i < rt->run_count; i++) {
		if (pos >= rt->runs[i].start && pos < rt->runs[i].start + rt->runs[i].len) {
			if (fg) *fg = rt->runs[i].fg_rgba;
			if (bg) *bg = rt->runs[i].bg_rgba;
			return rt->runs[i].flags;
		}
	}
	if (fg) *fg = rt->active_fg;
	if (bg) *bg = rt->active_bg;
	return rt->active_flags;
}

static void rt_rebuild_layout(RichtextWidget rw) {
	RichtextPart *rt = &rw->richtext;
	Dimension sw = rw->threeD.shadow_width;
	int inner_w = (int)rw->core.width - 2 * ((int)sw + RT_PAD_X);
	if (inner_w < 40) inner_w = 40;

	rt->line_count = 0;
	int y = (int)sw + RT_PAD_Y;
	size_t pos = 0;

	if (rt->text_len == 0) {
		int asc = 11, desc = 3;
		rt_font_metrics(rw, rt->active_flags, &asc, &desc);
		if (rt->line_cap == 0) {
			rt->line_cap = 16;
			rt->lines = malloc(rt->line_cap * sizeof(RtVisualLine));
		}
		rt->lines[0] = (RtVisualLine) {0, 0, y, asc + desc + 4, asc};
		rt->line_count = 1;
		rt->content_height = y + asc + desc + RT_PAD_Y;
		rt->layout_dirty = False;
		return;
	}

	while (pos <= rt->text_len) {
		if (rt->line_count + 1 > rt->line_cap) {
			rt->line_cap = rt->line_cap ? rt->line_cap * 2 : 32;
			rt->lines = realloc(rt->lines, rt->line_cap * sizeof(RtVisualLine));
		}
		size_t line_start = pos;
		size_t last_space = (size_t)-1;
		int cur_x = 0;
		int max_asc = 10, max_desc = 3;

		while (pos < rt->text_len) {
			if (rt->text[pos] == '\n')
				break;

			uint8_t fl = rt_style_at(rt, pos, NULL, NULL);
			int asc = 10, desc = 3;
			rt_font_metrics(rw, fl, &asc, &desc);
			if (asc > max_asc) max_asc = asc;
			if (desc > max_desc) max_desc = desc;

			int cw = rt_measure_span(rw, &rt->text[pos], 1, fl);
			if (cur_x + cw > inner_w && pos > line_start) {
				if (last_space != (size_t)-1 && last_space > line_start)
					pos = last_space + 1;
				break;
			}
			if (rt->text[pos] == ' ' || rt->text[pos] == '\t')
				last_space = pos;
			cur_x += cw;
			pos++;
		}

		size_t line_len = pos - line_start;
		int line_h = max_asc + max_desc + 4;
		rt->lines[rt->line_count++] = (RtVisualLine) {
			line_start, line_len, y, line_h, max_asc
		};
		y += line_h;

		if (pos < rt->text_len && rt->text[pos] == '\n') {
			pos++;
			if (pos == rt->text_len) {
				if (rt->line_count + 1 > rt->line_cap) {
					rt->line_cap *= 2;
					rt->lines = realloc(rt->lines, rt->line_cap * sizeof(RtVisualLine));
				}
				rt->lines[rt->line_count++] = (RtVisualLine) {pos, 0, y, line_h, max_asc};
				y += line_h;
				break;
			}
		} else if (pos >= rt->text_len) {
			break;
		}
	}

	rt->content_height = y + RT_PAD_Y;
	rt->layout_dirty = False;
}

static void rt_clamp_scroll(RichtextWidget rw) {
	RichtextPart *rt = &rw->richtext;
	int view_h = (int)rw->core.height - 2 * (int)rw->threeD.shadow_width;
	int max_scroll = rt->content_height - view_h;
	if (max_scroll < 0) max_scroll = 0;
	if (rt->scroll_y < 0) rt->scroll_y = 0;
	if (rt->scroll_y > max_scroll) rt->scroll_y = max_scroll;
}

static void rt_ensure_cursor_visible(RichtextWidget rw) {
	RichtextPart *rt = &rw->richtext;
	if (rt->layout_dirty)
		rt_rebuild_layout(rw);
	if (rt->line_count == 0) return;

	size_t i, cur_line = 0;
	for (i = 0; i < rt->line_count; i++) {
		size_t s = rt->lines[i].start;
		size_t e = s + rt->lines[i].len;
		if (rt->cursor_pos >= s && (rt->cursor_pos < e || (rt->cursor_pos == e && i + 1 == rt->line_count) ||
			(rt->cursor_pos == e && e < rt->text_len && rt->text[e] == '\n'))) {
			cur_line = i;
			break;
		}
	}

	int sw = (int)rw->threeD.shadow_width;
	int view_h = (int)rw->core.height - 2 * sw;
	int top = rt->lines[cur_line].y - sw;
	int bot = top + rt->lines[cur_line].height;

	if (top < rt->scroll_y)
		rt->scroll_y = top;
	else if (bot > rt->scroll_y + view_h)
		rt->scroll_y = bot - view_h;

	rt_clamp_scroll(rw);
}

/* ============================================================================
 * XRender Drawing & Double-Buffered Paint
 * ============================================================================ */
static XRenderColor rt_rgba_to_xr(uint32_t rgba) {
	uint8_t r = (rgba >> 24) & 0xFF;
	uint8_t g = (rgba >> 16) & 0xFF;
	uint8_t b = (rgba >> 8) & 0xFF;
	uint8_t a = rgba & 0xFF;
	uint32_t a16 = (uint32_t)a * 257U;
	XRenderColor c;
	c.alpha = (uint16_t)a16;
	c.red = (uint16_t)(((uint32_t)r * 257U * a16) / 65535U);
	c.green = (uint16_t)(((uint32_t)g * 257U * a16) / 65535U);
	c.blue = (uint16_t)(((uint32_t)b * 257U * a16) / 65535U);
	return c;
}

static XRenderColor rt_pixel_to_xr(Display *dpy, Colormap cmap, Pixel px) {
	XColor xc = {.pixel = px & 0x00FFFFFFUL};
	XQueryColor(dpy, cmap, &xc);
	XRenderColor c = {xc.red, xc.green, xc.blue, 0xFFFF};
	return c;
}

static void rt_alloc_backing(RichtextWidget rw) {
	Display *dpy = XtDisplay((Widget)rw);
	RichtextPart *rt = &rw->richtext;
	if (!rt->xrender_ok || !XtIsRealized((Widget)rw)) return;

	if (rt->back_pic) { XRenderFreePicture(dpy, rt->back_pic); rt->back_pic = None; }
	if (rt->back_pm) { XFreePixmap(dpy, rt->back_pm);         rt->back_pm = None; }

	Dimension w = rw->core.width > 0 ? rw->core.width : 1;
	Dimension h = rw->core.height > 0 ? rw->core.height : 1;
	rt->back_pm = XCreatePixmap(dpy, XtWindow((Widget)rw), w, h, rw->core.depth);
	rt->back_pic = XRenderCreatePicture(dpy, rt->back_pm, rt->win_fmt, 0, NULL);
#ifdef HAVE_XFT
	if (rt->xft_draw)
		XftDrawChange(rt->xft_draw, rt->back_pm);
	else
		rt->xft_draw = XftDrawCreate(dpy, rt->back_pm,
			DefaultVisualOfScreen(XtScreen((Widget)rw)), rw->core.colormap);
#endif
}

static void rt_draw_span(RichtextWidget rw, int x, int baseline, int line_top, int line_h,
	const char *str, size_t len, uint8_t flags, uint32_t fg_rgba, uint32_t bg_rgba) {
	if (!str || len == 0) return;
	Display *dpy = XtDisplay((Widget)rw);
	RichtextPart *rt = &rw->richtext;
	int slot = rt_font_slot(flags);
	int w_px = rt_measure_span(rw, str, len, flags);

	if ((bg_rgba & 0xFF) != 0) {
		XRenderColor bgc = rt_rgba_to_xr(bg_rgba);
		XRenderFillRectangle(dpy, PictOpOver, rt->back_pic, &bgc,
			x, line_top, (unsigned)w_px, (unsigned)line_h);
	}

#ifdef HAVE_XFT
	if (rt->xft_draw && rt->xft_fonts[slot]) {
		XRenderColor xr = rt_rgba_to_xr(fg_rgba);
		XftColor xc;
		XftColorAllocValue(dpy, DefaultVisualOfScreen(XtScreen((Widget)rw)),
			rw->core.colormap, &xr, &xc);
		XftDrawStringUtf8(rt->xft_draw, &xc, rt->xft_fonts[slot],
			x, baseline, (const FcChar8 *)str, (int)len);
		XftColorFree(dpy, DefaultVisualOfScreen(XtScreen((Widget)rw)),
			rw->core.colormap, &xc);
	} else
#endif
	{
		XRenderColor fg = rt_rgba_to_xr(fg_rgba);
		XRenderFillRectangle(dpy, PictOpSrc, rt->brush_pic, &fg, 0, 0, 1, 1);
		XRenderCompositeString8(dpy, PictOpOver, rt->brush_pic, rt->back_pic,
			rt->a8_fmt, rt->fonts[slot].glyphset, 0, 0, x, baseline, str, (int)len);
		/* Faux bold if dedicated bold BDF was not loaded */
		if ((flags & XAW_RT_BOLD) && !rt->fonts[1].owned) {
			XRenderCompositeString8(dpy, PictOpOver, rt->brush_pic, rt->back_pic,
				rt->a8_fmt, rt->fonts[slot].glyphset, 0, 0, x + 1, baseline, str, (int)len);
		}
	}

	XRenderColor deco = rt_rgba_to_xr(fg_rgba);
	if (flags & XAW_RT_UNDERLINE)
		XRenderFillRectangle(dpy, PictOpOver, rt->back_pic, &deco, x, baseline + 2, (unsigned)w_px, 1);
	if (flags & XAW_RT_STRIKE) {
		int asc = 10, desc = 3;
		rt_font_metrics(rw, flags, &asc, &desc);
		XRenderFillRectangle(dpy, PictOpOver, rt->back_pic, &deco, x, baseline - asc / 3, (unsigned)w_px, 1);
	}
}

static void rt_request_redraw(Widget w) {
	if (XtIsRealized(w))
		Redisplay(w, NULL, NULL);
}

static size_t rt_hit_test(RichtextWidget rw, int click_x, int click_y) {
	RichtextPart *rt = &rw->richtext;
	if (rt->layout_dirty)
		rt_rebuild_layout(rw);
	if (rt->line_count == 0)
		return 0;

	int doc_y = click_y + rt->scroll_y;
	size_t i, line_idx = rt->line_count - 1;
	for (i = 0; i < rt->line_count; i++) {
		if (doc_y < rt->lines[i].y + rt->lines[i].height) {
			line_idx = i;
			break;
		}
	}

	RtVisualLine *ln = &rt->lines[line_idx];
	int x = (int)rw->threeD.shadow_width + RT_PAD_X;
	size_t p = ln->start;
	size_t end = ln->start + ln->len;

	while (p < end) {
		uint8_t fl = rt_style_at(rt, p, NULL, NULL);
		int cw = rt_measure_span(rw, &rt->text[p], 1, fl);
		if (click_x < x + cw / 2)
			return p;
		x += cw;
		p++;
	}
	return end;
}

static void rt_notify_changed(RichtextWidget rw) {
	if (XtHasCallbacks((Widget)rw, XtNcallback) == XtCallbackHasSome)
		XtCallCallbackList((Widget)rw, rw->richtext.change_callbacks, NULL);
}

/* ============================================================================
 * Xt Widget Methods
 * ============================================================================ */
static void Initialize(Widget req, Widget new_w, ArgList args, Cardinal *num_args) {
	(void)req; (void)args; (void)num_args;
	RichtextWidget rw = (RichtextWidget)new_w;
	RichtextPart *rt = &rw->richtext;

	if (rw->core.width == 0)  rw->core.width = 300;
	if (rw->core.height == 0) rw->core.height = 200;

	rt->text_cap = 256;
	rt->text = calloc(1, rt->text_cap);
	rt->text_len = 0;

	rt->run_cap = 32;
	rt->runs = calloc(rt->run_cap, sizeof(RtStyleRun));
	rt->run_count = 0;

	rt->lines = NULL;
	rt->line_count = 0;
	rt->line_cap = 0;
	rt->scroll_y = 0;
	rt->cursor_pos = 0;
	rt->sel_start = rt->sel_end = rt->sel_anchor = 0;
	rt->active_flags = XAW_RT_NORMAL;
	rt->active_fg = 0x0F172AFF;
	rt->active_bg = 0;
	rt->focused = False;
	rt->dragging = False;
	rt->layout_dirty = True;

	if (rt->initial_string && *rt->initial_string)
		XawRichtextAppendSpan(new_w, rt->initial_string, XAW_RT_NORMAL, rt->active_fg, 0);
}

static void Realize(Widget w, XtValueMask *value_mask, XSetWindowAttributes *attrs) {
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	Display *dpy = XtDisplay(w);
	int ev_base, err_base;

	attrs->bit_gravity = NorthWestGravity;
	*value_mask |= CWBitGravity;
	(*richtextClassRec.core_class.superclass->core_class.realize)(w, value_mask, attrs);

	rt->xrender_ok = XRenderQueryExtension(dpy, &ev_base, &err_base);
	if (!rt->xrender_ok) return;

	XWindowAttributes xwa;
	XGetWindowAttributes(dpy, XtWindow(w), &xwa);
	rt->win_fmt = XRenderFindVisualFormat(dpy, xwa.visual);
	rt->a8_fmt = XRenderFindStandardFormat(dpy, PictStandardA8);
	rt->win_pic = XRenderCreatePicture(dpy, XtWindow(w), rt->win_fmt, 0, NULL);

	Pixmap pm1 = XCreatePixmap(dpy, XtWindow(w), 1, 1, 32);
	XRenderPictFormat *argb32 = XRenderFindStandardFormat(dpy, PictStandardARGB32);
	XRenderPictureAttributes pa = {.repeat = RepeatNormal};
	rt->brush_pic = XRenderCreatePicture(dpy, pm1, argb32, CPRepeat, &pa);
	XFreePixmap(dpy, pm1);

	/* Load pure XRender BDF fonts via XrLoadBDFFont with lightweight fallback */
	const char *bdf_files[] = {
		"helvR12.bdf",  /* 0: Normal */
		"helvB10.bdf",  /* 1: Bold */
		"helvO10.bdf",  /* 2: Italic */
		"tahoma-9.bdf", /* 3: Monospace / UI */
		"helvBO10.bdf"  /* 4: Heading */
	};

	int i;
	for (i = 0; i < 5; i++) {
		if (!rt_try_load_bdf_candidates(dpy, rt->a8_fmt, rt->font_dir, bdf_files[i], &rt->fonts[i]))
			rt_init_fallback_font(dpy, rt->a8_fmt, &rt->fonts[i]);
	}

#ifdef HAVE_XFT
	const char *xft_names[] = {
		"Sans-11",
		"Sans-11:bold",
		"Sans-11:italic",
		"Monospace-10",
		"Sans-15:bold"
	};
	for (i = 0; i < 5; i++)
		rt->xft_fonts[i] = XftFontOpenName(dpy, DefaultScreen(dpy), xft_names[i]);
#endif

	rt_alloc_backing(rw);
}

static void Resize(Widget w) {
	RichtextWidget rw = (RichtextWidget)w;
	rw->richtext.layout_dirty = True;
	rt_alloc_backing(rw);
	rt_clamp_scroll(rw);
}

static void Redisplay(Widget w, XEvent *event, Region region) {
	(void)event; (void)region;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	Display *dpy = XtDisplay(w);

	if (!rt->xrender_ok || !XtIsRealized(w)) return;
	if (!rt->back_pic) rt_alloc_backing(rw);
	if (!rt->back_pic) return;

	if (rt->layout_dirty)
		rt_rebuild_layout(rw);

	Dimension width = rw->core.width;
	Dimension height = rw->core.height;
	Dimension sw = rw->threeD.shadow_width;

	/* 1. Fill background onto double-buffer Picture */
	XRenderColor bg = rt_pixel_to_xr(dpy, rw->core.colormap, rw->core.background_pixel);
	XRenderFillRectangle(dpy, PictOpSrc, rt->back_pic, &bg, 0, 0, width, height);

	/* 2. Clip text & selection rendering inside 3D border */
	XRectangle clip = {
		.x = (short)sw,
		.y = (short)sw,
		.width = (unsigned short)(width > 2 * sw ? width - 2 * sw : 1),
		.height = (unsigned short)(height > 2 * sw ? height - 2 * sw : 1)
	};
	XRenderSetPictureClipRectangles(dpy, rt->back_pic, 0, 0, &clip, 1);

	XRenderColor sel_bg = rt_rgba_to_xr(0xDBEAFEFF);
	int base_x = (int)sw + RT_PAD_X;
	size_t li;

	for (li = 0; li < rt->line_count; li++) {
		RtVisualLine *ln = &rt->lines[li];
		int draw_y = ln->y - rt->scroll_y;
		if (draw_y + ln->height < (int)sw) continue;
		if (draw_y > (int)height - (int)sw) break;

		int baseline = draw_y + ln->ascent + 2;
		int cur_x = base_x;
		size_t p = ln->start;
		size_t line_end = ln->start + ln->len;

		while (p < line_end) {
			uint32_t fg = rt->active_fg, bg_c = 0;
			uint8_t fl = rt_style_at(rt, p, &fg, &bg_c);
			bool in_sel = (rt->sel_end > rt->sel_start && p >= rt->sel_start && p < rt->sel_end);

			size_t run_end = p + 1;
			while (run_end < line_end) {
				uint32_t nfg = rt->active_fg, nbg = 0;
				uint8_t nfl = rt_style_at(rt, run_end, &nfg, &nbg);
				bool nsel = (rt->sel_end > rt->sel_start && run_end >= rt->sel_start && run_end < rt->sel_end);
				if (nfl != fl || nfg != fg || nbg != bg_c || nsel != in_sel)
					break;
				run_end++;
			}

			size_t span_len = run_end - p;
			int span_w = rt_measure_span(rw, &rt->text[p], span_len, fl);
			if (in_sel) {
				XRenderFillRectangle(dpy, PictOpOver, rt->back_pic, &sel_bg,
					cur_x, draw_y, (unsigned)span_w, (unsigned)ln->height);
			}
			rt_draw_span(rw, cur_x, baseline, draw_y, ln->height,
				&rt->text[p], span_len, fl, fg, in_sel ? 0 : bg_c);
			cur_x += span_w;
			p = run_end;
		}

		/* Draw caret if cursor lies on this visual line */
		bool cursor_on_line = (rt->cursor_pos >= ln->start &&
			(rt->cursor_pos < line_end ||
				(rt->cursor_pos == line_end && (li + 1 == rt->line_count ||
					(line_end < rt->text_len && rt->text[line_end] == '\n')))));

		if (rt->focused && rt->editable && cursor_on_line) {
			int cx = base_x;
			size_t cp = ln->start;
			while (cp < rt->cursor_pos && cp < line_end) {
				uint8_t fl = rt_style_at(rt, cp, NULL, NULL);
				cx += rt_measure_span(rw, &rt->text[cp], 1, fl);
				cp++;
			}
			XRenderColor caret_col = rt_rgba_to_xr(0x0F172AFF);
			XRenderFillRectangle(dpy, PictOpSrc, rt->back_pic, &caret_col,
				cx, draw_y + 2, 1, (unsigned)(ln->height - 4));
		}
	}

	/* Reset clip mask before blitting and drawing border/focus ring */
	XRenderPictureAttributes pa_noclip = {.clip_mask = None};
	XRenderChangePicture(dpy, rt->back_pic, CPClipMask, &pa_noclip);

	/* 3. Present backing store to window */
	XRenderComposite(dpy, PictOpSrc, rt->back_pic, None, rt->win_pic,
		0, 0, 0, 0, 0, 0, width, height);

	/* 4. Draw ThreeD border + 1px #3884F4 focus ring matching TextField & xrCanvas */
	if (richtextClassRec.threeD_class.shadowdraw)
		(*richtextClassRec.threeD_class.shadowdraw)(w, event, region, False);

	if (rt->focused && width > 2 && height > 2) {
		XRenderColor fc = rt_pixel_to_xr(dpy, rw->core.colormap, rt->focus_color);
		XRenderFillRectangle(dpy, PictOpSrc, rt->win_pic, &fc, 0, 0, width, 1);
		XRenderFillRectangle(dpy, PictOpSrc, rt->win_pic, &fc, 0, (int)height - 1, width, 1);
		XRenderFillRectangle(dpy, PictOpSrc, rt->win_pic, &fc, 0, 0, 1, height);
		XRenderFillRectangle(dpy, PictOpSrc, rt->win_pic, &fc, (int)width - 1, 0, 1, height);
	}
}

static Boolean SetValues(Widget current, Widget request, Widget new_w, ArgList args, Cardinal *num_args) {
	(void)request; (void)args; (void)num_args;
	RichtextWidget cur = (RichtextWidget)current;
	RichtextWidget nw = (RichtextWidget)new_w;
	Boolean redraw = False;

	if (cur->richtext.initial_string != nw->richtext.initial_string) {
		XawRichtextClear(new_w);
		if (nw->richtext.initial_string && *nw->richtext.initial_string)
			XawRichtextAppendSpan(new_w, nw->richtext.initial_string, XAW_RT_NORMAL, nw->richtext.active_fg, 0);
		redraw = True;
	}
	if (cur->core.background_pixel != nw->core.background_pixel ||
		cur->richtext.foreground != nw->richtext.foreground ||
		cur->richtext.focus_color != nw->richtext.focus_color ||
		cur->richtext.editable != nw->richtext.editable) {
		redraw = True;
	}
	return redraw;
}

static void Destroy(Widget w) {
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	Display *dpy = XtDisplay(w);
	int i;

	if (dpy) {
		for (i = 0; i < 5; i++) {
			if (rt->fonts[i].glyphset) {
				XRenderFreeGlyphSet(dpy, rt->fonts[i].glyphset);
				rt->fonts[i].glyphset = 0;
			}
#ifdef HAVE_XFT
			if (rt->xft_fonts[i]) {
				XftFontClose(dpy, rt->xft_fonts[i]);
				rt->xft_fonts[i] = NULL;
			}
#endif
		}
#ifdef HAVE_XFT
		if (rt->xft_draw) {
			XftDrawDestroy(rt->xft_draw);
			rt->xft_draw = NULL;
		}
#endif
		if (rt->brush_pic) { XRenderFreePicture(dpy, rt->brush_pic); rt->brush_pic = None; }
		if (rt->back_pic) { XRenderFreePicture(dpy, rt->back_pic);  rt->back_pic = None; }
		if (rt->back_pm) { XFreePixmap(dpy, rt->back_pm);         rt->back_pm = None; }
		if (rt->win_pic) { XRenderFreePicture(dpy, rt->win_pic);   rt->win_pic = None; }
	}

	free(rt->text);
	free(rt->runs);
	free(rt->lines);
}

/* ============================================================================
 * Translation Action Handlers
 * ============================================================================ */
static void ActFocusIn(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)ev; (void)p; (void)n;
	RichtextWidget rw = (RichtextWidget)w;
	if (!rw->richtext.focused) {
		rw->richtext.focused = True;
		rt_request_redraw(w);
	}
}

static void ActFocusOut(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)ev; (void)p; (void)n;
	RichtextWidget rw = (RichtextWidget)w;
	if (rw->richtext.focused) {
		rw->richtext.focused = False;
		rt_request_redraw(w);
	}
}

static void ActTabNext(Widget w, XEvent *ev, String *p, Cardinal *n) {
	Time tm = (ev && ev->type == KeyPress) ? ev->xkey.time : CurrentTime;
	(void)p; (void)n;
	XawFocusNext(w, tm);
}

static void ActTabPrev(Widget w, XEvent *ev, String *p, Cardinal *n) {
	Time tm = (ev && ev->type == KeyPress) ? ev->xkey.time : CurrentTime;
	(void)p; (void)n;
	XawFocusPrevious(w, tm);
}

static void ActBtnDown(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)p; (void)n;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	if (!ev || ev->type != ButtonPress) return;

	Time tm = ev->xbutton.time;
	XawAcceptFocus(w, &tm);

	size_t pos = rt_hit_test(rw, ev->xbutton.x, ev->xbutton.y);
	rt->cursor_pos = pos;
	rt->sel_anchor = pos;
	rt->sel_start = rt->sel_end = pos;
	rt->dragging = True;
	rt_request_redraw(w);
}

static void ActBtnMotion(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)p; (void)n;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	if (!rt->dragging || !ev || ev->type != MotionNotify) return;

	size_t pos = rt_hit_test(rw, ev->xmotion.x, ev->xmotion.y);
	rt->cursor_pos = pos;
	if (pos < rt->sel_anchor) {
		rt->sel_start = pos;
		rt->sel_end = rt->sel_anchor;
	} else {
		rt->sel_start = rt->sel_anchor;
		rt->sel_end = pos;
	}
	rt_ensure_cursor_visible(rw);
	rt_request_redraw(w);
}

static void ActBtnUp(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)ev; (void)p; (void)n;
	RichtextWidget rw = (RichtextWidget)w;
	rw->richtext.dragging = False;
}

static void ActScrollUp(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)ev; (void)p; (void)n;
	RichtextWidget rw = (RichtextWidget)w;
	rw->richtext.scroll_y -= 36;
	rt_clamp_scroll(rw);
	rt_request_redraw(w);
}

static void ActScrollDown(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)ev; (void)p; (void)n;
	RichtextWidget rw = (RichtextWidget)w;
	rw->richtext.scroll_y += 36;
	rt_clamp_scroll(rw);
	rt_request_redraw(w);
}

static void ActToggleBold(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)ev; (void)p; (void)n;
	XawRichtextToggleStyle(w, XAW_RT_BOLD);
}

static void ActToggleItalic(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)ev; (void)p; (void)n;
	XawRichtextToggleStyle(w, XAW_RT_ITALIC);
}

static void ActToggleUnderline(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)ev; (void)p; (void)n;
	XawRichtextToggleStyle(w, XAW_RT_UNDERLINE);
}

static void ActToggleStrike(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)ev; (void)p; (void)n;
	XawRichtextToggleStyle(w, XAW_RT_STRIKE);
}

static void ActKey(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)p; (void)n;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	if (!ev || ev->type != KeyPress) return;

	char buf[32];
	KeySym ks = NoSymbol;
	int len = XLookupString(&ev->xkey, buf, (int)sizeof(buf) - 1, &ks, NULL);
	bool shift = (ev->xkey.state & ShiftMask) != 0;
	bool ctrl = (ev->xkey.state & ControlMask) != 0;

	/* Select All (Ctrl+A) */
	if (ctrl && (ks == XK_a || ks == XK_A)) {
		rt->sel_start = 0;
		rt->sel_end = rt->text_len;
		rt->sel_anchor = 0;
		rt->cursor_pos = rt->text_len;
		rt_request_redraw(w);
		return;
	}

	/* Navigation keys */
	if (ks == XK_Left || ks == XK_Right || ks == XK_Up || ks == XK_Down ||
		ks == XK_Home || ks == XK_End || ks == XK_Page_Up || ks == XK_Page_Down) {
		if (!shift)
			rt->sel_anchor = rt->cursor_pos;

		if (ks == XK_Left && rt->cursor_pos > 0) {
			rt->cursor_pos--;
		} else if (ks == XK_Right && rt->cursor_pos < rt->text_len) {
			rt->cursor_pos++;
		} else if (ks == XK_Home) {
			while (rt->cursor_pos > 0 && rt->text[rt->cursor_pos - 1] != '\n')
				rt->cursor_pos--;
		} else if (ks == XK_End) {
			while (rt->cursor_pos < rt->text_len && rt->text[rt->cursor_pos] != '\n')
				rt->cursor_pos++;
		} else if (ks == XK_Up || ks == XK_Down || ks == XK_Page_Up || ks == XK_Page_Down) {
			if (rt->layout_dirty) rt_rebuild_layout(rw);
			size_t i, cur_line = 0;
			int cur_x = (int)rw->threeD.shadow_width + RT_PAD_X;
			for (i = 0; i < rt->line_count; i++) {
				if (rt->cursor_pos >= rt->lines[i].start &&
					rt->cursor_pos <= rt->lines[i].start + rt->lines[i].len) {
					cur_line = i;
					break;
				}
			}
			size_t cp = rt->lines[cur_line].start;
			while (cp < rt->cursor_pos) {
				uint8_t fl = rt_style_at(rt, cp, NULL, NULL);
				cur_x += rt_measure_span(rw, &rt->text[cp], 1, fl);
				cp++;
			}
			int step = (ks == XK_Page_Up || ks == XK_Page_Down) ? 8 : 1;
			int target_line = (int)cur_line + ((ks == XK_Up || ks == XK_Page_Up) ? -step : step);
			if (target_line < 0) target_line = 0;
			if (target_line >= (int)rt->line_count) target_line = (int)rt->line_count - 1;
			rt->cursor_pos = rt_hit_test(rw, cur_x, rt->lines[target_line].y - rt->scroll_y + 2);
		}

		if (shift) {
			if (rt->cursor_pos < rt->sel_anchor) {
				rt->sel_start = rt->cursor_pos;
				rt->sel_end = rt->sel_anchor;
			} else {
				rt->sel_start = rt->sel_anchor;
				rt->sel_end = rt->cursor_pos;
			}
		} else {
			rt->sel_start = rt->sel_end = rt->sel_anchor = rt->cursor_pos;
		}
		rt_ensure_cursor_visible(rw);
		rt_request_redraw(w);
		return;
	}

	if (!rt->editable || ctrl) return;

	if (ks == XK_BackSpace) {
		if (rt->sel_end > rt->sel_start) {
			XawRichtextDeleteRange(w, rt->sel_start, rt->sel_end);
		} else if (rt->cursor_pos > 0) {
			XawRichtextDeleteRange(w, rt->cursor_pos - 1, rt->cursor_pos);
		}
		return;
	}

	if (ks == XK_Delete) {
		if (rt->sel_end > rt->sel_start) {
			XawRichtextDeleteRange(w, rt->sel_start, rt->sel_end);
		} else if (rt->cursor_pos < rt->text_len) {
			XawRichtextDeleteRange(w, rt->cursor_pos, rt->cursor_pos + 1);
		}
		return;
	}

	if (ks == XK_Return || ks == XK_KP_Enter) {
		if (rt->sel_end > rt->sel_start)
			XawRichtextDeleteRange(w, rt->sel_start, rt->sel_end);
		XawRichtextInsertText(w, rt->cursor_pos, "\n", 1);
		return;
	}

	if (len > 0 && (unsigned char)buf[0] >= 0x20 && (unsigned char)buf[0] != 0x7F) {
		buf[len] = '\0';
		if (rt->sel_end > rt->sel_start)
			XawRichtextDeleteRange(w, rt->sel_start, rt->sel_end);
		XawRichtextInsertText(w, rt->cursor_pos, buf, len);
	}
}

/* ============================================================================
 * Public C API
 * ============================================================================ */
void XawRichtextClear(Widget w) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;

	rt->text_len = 0;
	if (rt->text) rt->text[0] = '\0';
	rt->run_count = 0;
	rt->cursor_pos = 0;
	rt->sel_start = rt->sel_end = rt->sel_anchor = 0;
	rt->scroll_y = 0;
	rt->layout_dirty = True;
	rt_request_redraw(w);
	rt_notify_changed(rw);
}

void XawRichtextAppendSpan(Widget w, const char *text, uint8_t flags,
	uint32_t fg_rgba, uint32_t bg_rgba) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass) || !text || !*text) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	size_t slen = strlen(text);
	size_t start = rt->text_len;

	rt_ensure_text_cap(rt, rt->text_len + slen);
	memcpy(rt->text + rt->text_len, text, slen);
	rt->text_len += slen;
	rt->text[rt->text_len] = '\0';

	rt_ensure_run_cap(rt, rt->run_count + 1);
	rt->runs[rt->run_count++] = (RtStyleRun) {
		.start = start,
		.len = slen,
		.flags = flags,
		.fg_rgba = fg_rgba ? fg_rgba : rt->active_fg,
		.bg_rgba = bg_rgba
	};
	rt_normalize_runs(rt);

	rt->cursor_pos = rt->text_len;
	rt->sel_start = rt->sel_end = rt->sel_anchor = rt->cursor_pos;
	rt->layout_dirty = True;
	rt_request_redraw(w);
	rt_notify_changed(rw);
}

void XawRichtextInsertText(Widget w, size_t pos, const char *text, int len) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass) || !text) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	size_t ins_len = (len < 0) ? strlen(text) : (size_t)len;
	if (ins_len == 0) return;
	if (pos > rt->text_len) pos = rt->text_len;

	rt_ensure_text_cap(rt, rt->text_len + ins_len);
	memmove(rt->text + pos + ins_len, rt->text + pos, rt->text_len - pos + 1);
	memcpy(rt->text + pos, text, ins_len);
	rt->text_len += ins_len;

	/* Shift existing style runs after insertion point */
	size_t i;
	for (i = 0; i < rt->run_count; i++) {
		if (rt->runs[i].start >= pos) {
			rt->runs[i].start += ins_len;
		} else if (rt->runs[i].start + rt->runs[i].len > pos) {
			/* Split run at pos */
			size_t left_len = pos - rt->runs[i].start;
			size_t right_len = rt->runs[i].len - left_len;
			RtStyleRun tail = rt->runs[i];
			rt->runs[i].len = left_len;
			tail.start = pos + ins_len;
			tail.len = right_len;
			rt_ensure_run_cap(rt, rt->run_count + 1);
			memmove(&rt->runs[i + 2], &rt->runs[i + 1], (rt->run_count - i - 1) * sizeof(RtStyleRun));
			rt->runs[i + 1] = tail;
			rt->run_count++;
			i++;
		}
	}

	rt_ensure_run_cap(rt, rt->run_count + 1);
	rt->runs[rt->run_count++] = (RtStyleRun) {
		.start = pos,
		.len = ins_len,
		.flags = rt->active_flags,
		.fg_rgba = rt->active_fg,
		.bg_rgba = rt->active_bg
	};
	rt_normalize_runs(rt);

	rt->cursor_pos = pos + ins_len;
	rt->sel_start = rt->sel_end = rt->sel_anchor = rt->cursor_pos;
	rt->layout_dirty = True;
	rt_ensure_cursor_visible(rw);
	rt_request_redraw(w);
	rt_notify_changed(rw);
}

void XawRichtextDeleteRange(Widget w, size_t start, size_t end) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;

	if (start > rt->text_len) start = rt->text_len;
	if (end > rt->text_len) end = rt->text_len;
	if (end <= start) return;

	size_t del_len = end - start;
	memmove(rt->text + start, rt->text + end, rt->text_len - end + 1);
	rt->text_len -= del_len;

	size_t i;
	for (i = 0; i < rt->run_count; i++) {
		size_t rs = rt->runs[i].start;
		size_t re = rs + rt->runs[i].len;
		if (re <= start) {
			continue;
		} else if (rs >= end) {
			rt->runs[i].start -= del_len;
		} else if (rs >= start && re <= end) {
			rt->runs[i].len = 0;
		} else if (rs < start && re > end) {
			rt->runs[i].len -= del_len;
		} else if (rs < start && re <= end) {
			rt->runs[i].len = start - rs;
		} else if (rs >= start && re > end) {
			rt->runs[i].start = start;
			rt->runs[i].len = re - end;
		}
	}
	rt_normalize_runs(rt);

	rt->cursor_pos = start;
	rt->sel_start = rt->sel_end = rt->sel_anchor = start;
	rt->layout_dirty = True;
	rt_ensure_cursor_visible(rw);
	rt_request_redraw(w);
	rt_notify_changed(rw);
}

void XawRichtextToggleStyle(Widget w, uint8_t flag_bit) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;

	rt->active_flags ^= flag_bit;
	if (rt->sel_end > rt->sel_start) {
		size_t p;
		for (p = rt->sel_start; p < rt->sel_end; p++) {
			uint32_t fg = rt->active_fg, bg = rt->active_bg;
			uint8_t fl = rt_style_at(rt, p, &fg, &bg);
			rt_ensure_run_cap(rt, rt->run_count + 1);
			rt->runs[rt->run_count++] = (RtStyleRun) {
				.start = p,
				.len = 1,
				.flags = (uint8_t)(fl ^ flag_bit),
				.fg_rgba = fg,
				.bg_rgba = bg
			};
		}
		rt_normalize_runs(rt);
		rt->layout_dirty = True;
		rt_request_redraw(w);
		rt_notify_changed(rw);
	}
}

void XawRichtextSetSelectionColor(Widget w, uint32_t fg_rgba, uint32_t bg_rgba) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;

	rt->active_fg = fg_rgba;
	rt->active_bg = bg_rgba;
	if (rt->sel_end > rt->sel_start) {
		size_t p;
		for (p = rt->sel_start; p < rt->sel_end; p++) {
			uint8_t fl = rt_style_at(rt, p, NULL, NULL);
			rt_ensure_run_cap(rt, rt->run_count + 1);
			rt->runs[rt->run_count++] = (RtStyleRun) {
				.start = p,
				.len = 1,
				.flags = fl,
				.fg_rgba = fg_rgba,
				.bg_rgba = bg_rgba
			};
		}
		rt_normalize_runs(rt);
		rt_request_redraw(w);
		rt_notify_changed(rw);
	}
}

char *XawRichtextGetText(Widget w) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return NULL;
	RichtextWidget rw = (RichtextWidget)w;
	return rw->richtext.text ? strdup(rw->richtext.text) : strdup("");
}

size_t XawRichtextGetLength(Widget w) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return 0;
	return ((RichtextWidget)w)->richtext.text_len;
}

size_t XawRichtextGetCursor(Widget w) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return 0;
	return ((RichtextWidget)w)->richtext.cursor_pos;
}

void XawRichtextSetCursor(Widget w, size_t pos) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	if (pos > rw->richtext.text_len) pos = rw->richtext.text_len;
	rw->richtext.cursor_pos = pos;
	rw->richtext.sel_start = rw->richtext.sel_end = rw->richtext.sel_anchor = pos;
	rt_ensure_cursor_visible(rw);
	rt_request_redraw(w);
}
