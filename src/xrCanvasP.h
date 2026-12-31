#ifndef _XRenderCanvasP_h
#define _XRenderCanvasP_h

#include <X11/IntrinsicP.h>
#include <X11/CoreP.h>
#include "xrCanvas.h"

typedef struct {
	XtPointer extension;
} XRenderCanvasClassPart;

typedef struct _XRenderCanvasClassRec {
	CoreClassPart          core_class;
	XRenderCanvasClassPart xrender_canvas_class;
} XRenderCanvasClassRec;

extern XRenderCanvasClassRec xrCanvasClassRec;

typedef struct {
	/* Public Resources */
	Boolean        double_buffer;
	unsigned char  alpha;
	Pixel          foreground;
	Pixel          surface_color;
	Pixel          hover_color;
	Pixel          pressed_color;
	Pixel          accent_color;
	Pixel          border_color;
	Pixel          focus_color;
	Pixel          active_text_color;
	String         label;
	Boolean        toggle_mode;
	Boolean        state;
	Dimension      highlight_thickness;
	Dimension      corner_radius;
	Widget         radio_group;     /* Leader/peer widget passed via XtNradioGroup */
	XtPointer      radio_data;      /* Unique identifier for this radio button */
	XtCallbackList expose_callbacks;
	XtCallbackList input_callbacks;
	XtCallbackList resize_callbacks;
	XtCallbackList activate_callbacks;

	/* Circular Radio-Group Ring Pointers */
	Widget         radio_prev;
	Widget         radio_next;

	/* Interactive State Flags */
	Boolean        hovered;
	Boolean        pressed;
	Boolean        focused;

	/* Private XRender State */
	Boolean            xrender_supported;
	XRenderPictFormat *win_format;
	XRenderPictFormat *alpha_format;
	Picture            win_picture;
	Pixmap             back_pixmap;
	Picture            back_picture;
	XRenderFont        builtin_font;
	XRenderDrawContext draw_ctx;
} XRenderCanvasPart;

typedef struct _XRenderCanvasRec {
	CorePart          core;
	XRenderCanvasPart canvas;
} XRenderCanvasRec;

extern Picture CreateSolidBrush(Display *dpy, Drawable draw, XRenderColor *color);
extern void InitBuiltinFont(Display *dpy, XRenderPictFormat *a8_fmt, XRenderFont *out_font);
#endif /* _XRenderCanvasP_h */