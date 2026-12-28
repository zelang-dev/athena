#ifndef _XRenderCanvas_h
#define _XRenderCanvas_h

#include <X11/Intrinsic.h>
#include <X11/extensions/Xrender.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include "Xaw95/Richtext.h"

/* Resource names & classes (Core Canvas + Athena Command/Toggle/Radio/Simple compatible) */
#define XtNdoubleBuffer           "doubleBuffer"
#define XtCDoubleBuffer           "DoubleBuffer"
#define XtNexposeCallback         "exposeCallback"
#define XtNinputCallback          "inputCallback"
#define XtNresizeCallback         "resizeCallback"
#define XtNalpha                  "alpha"
#define XtCAlpha                  "Alpha"

/* Custom Cursor & Sensitivity Dimming Resources (XawSimple / XawCommand compatible) */
#ifndef XtNcursor
#define XtNcursor                 "cursor"
#endif
#ifndef XtCCursor
#define XtCCursor                 "Cursor"
#endif
#ifndef XtNcursorName
#define XtNcursorName             "cursorName"
#endif
#ifndef XtCCursorName
#define XtCCursorName             "CursorName"
#endif
#ifndef XtNinsensitiveCursor
#define XtNinsensitiveCursor      "insensitiveCursor"
#endif
#ifndef XtNinsensitiveCursorName
#define XtNinsensitiveCursorName  "insensitiveCursorName"
#endif
#define XtNinsensitiveAlpha       "insensitiveAlpha"
#define XtCInsensitiveAlpha       "InsensitiveAlpha"

/* Theme & Color Resources (Configurable in C or Xresources via XtRPixel) */
#ifndef XtNforeground
#define XtNforeground             "foreground"
#endif
#ifndef XtCForeground
#define XtCForeground             "Foreground"
#endif
#define XtNsurfaceColor           "surfaceColor"
#define XtCSurfaceColor           "SurfaceColor"
#define XtNhoverColor             "hoverColor"
#define XtCHoverColor             "HoverColor"
#define XtNpressedColor           "pressedColor"
#define XtCPressedColor           "PressedColor"
#define XtNaccentColor            "accentColor"
#define XtCAccentColor            "AccentColor"
#define XtNfocusColor             "focusColor"
#define XtCFocusColor             "FocusColor"
#define XtNactiveTextColor        "activeTextColor"
#define XtCActiveTextColor        "ActiveTextColor"

/* Interactive Button / Toggle / Radio Resources */
#define XtNtoggleMode             "toggleMode"
#define XtCToggleMode             "ToggleMode"
#define XtNhighlightThickness     "highlightThickness"
#define XtCHighlightThickness     "HighlightThickness"
#define XtNcornerRadius           "cornerRadius"
#define XtCCornerRadius           "CornerRadius"
#ifndef XtNlabel
#define XtNlabel                  "label"
#endif
#ifndef XtNstate
#define XtNstate                  "state"
#endif
#ifndef XtCState
#define XtCState                  "State"
#endif
#ifndef XtNcallback
#define XtNcallback               "callback"
#endif
#ifndef XtNradioGroup
#define XtNradioGroup             "radioGroup"
#endif
#ifndef XtCRadioGroup
#define XtCRadioGroup             "RadioGroup"
#endif
#ifndef XtNradioData
#define XtNradioData              "radioData"
#endif
#ifndef XtCRadioData
#define XtCRadioData              "RadioData"
#endif

/* Callback reason constants (Xt Intrinsics / Athena-safe, no Motif headers required) */
#define XRENDER_CR_NONE     0
#define XRENDER_CR_EXPOSE   1
#define XRENDER_CR_INPUT    2
#define XRENDER_CR_RESIZE   3
#define XRENDER_CR_ACTIVATE 4

/* Interactive visual state bitmask */
#define XRENDER_STATE_NORMAL   0x00
#define XRENDER_STATE_HOVER    0x01
#define XRENDER_STATE_PRESSED  0x02
#define XRENDER_STATE_FOCUSED  0x04
#define XRENDER_STATE_CHECKED  0x08
#define XRENDER_STATE_DISABLED 0x10

/* Class record constants */
extern WidgetClass xrCanvasWidgetClass;

typedef struct _XRenderCanvasClassRec *XRenderCanvasWidgetClass;
typedef struct _XRenderCanvasRec *XRenderCanvasWidget;

/* Callback data structure */
typedef struct {
	int          reason;
	XEvent *event;
	Region       region;
	Dimension    width;
	Dimension    height;
	Boolean      state;       /* Current toggle/radio state (True = ON/Selected) */
	unsigned int ui_flags;    /* Bitmask of XRENDER_STATE_* flags */
	XtPointer    radio_data;  /* User value associated with active radio item */
} XRenderCanvasCallbackStruct;

/* Pure-XRender Bitmap Font (Replaces XFontStruct / XftFont without Xft) */
typedef struct {
	Display *dpy;
	GlyphSet  glyphset;
	int       ascent;
	int       descent;
	uint16_t  advances[256];  /* Per-glyph horizontal advance in pixels */
	bool      owned;
} XRenderFont;

/* Drop-in Drawing Context (Replaces X11 GC for text & vector primitives) */
typedef struct {
	Display *dpy;
	Picture      target;      /* Window or backing Pixmap Picture */
	Picture      brush;       /* 1x1 repeating solid color Picture */
	XRenderColor color;       /* Current premultiplied RGBA color */
	XRenderFont *font;        /* Active XRenderFont (defaults to built-in 8x12) */
	int          op;          /* PictOpOver, PictOpSrc, etc. */
} XRenderDrawContext;

typedef	enum {
	Blank,		/* no border */
	Solid,		/* solid border in foreground color */
	Raised,		/* raised 3d look */
	Lowered,	/* pressed 3d look */
	Ridge,		/* raised ridge */
	Groove,		/* indented groove */
	Plateau,	/* raised ridge with flat top */
	Trough /* indented groove with flat bottom */
} XtShadowType;

#define XtNxLayout	"xLayout"
#define XtCXLayout	"XLayout"
#define XtNyLayout	"yLayout"
#define XtCYLayout	"YLayout"

#ifndef XtNshadowType
#	define XtNshadowType "shadowType"
#endif
#ifndef XtNshadowWidth
#	define XtNshadowWidth "shadowWidth"
#endif
#ifndef XtNdropTypes
#	define XtNdropTypes "dropTypes"
#endif
#ifndef XtNdragCallback
#	define XtNdragCallback "dragCallback"
#endif
#ifndef XtNdropCallback
#	define XtNdropCallback "dropCallback"
#endif
#ifndef XtNdndType
#	define XtNdndType "dndType"
#endif
#ifndef XtNxdndType
#	define XtNxdndType "xdndType"
#endif
#ifndef XtNdropData
#	define XtNdropData "dropData"
#endif

enum {
	DndDrop = 1,
	XdndDrop = 2,
	MotifDrop = 3
};

typedef struct {
	int x;
	int y;
} DropPosition;

typedef enum {
	MW_ANI_NONE = 0,
	MW_ANI_LINE,
	MW_ANI_RECTANGLE,
	MW_ANI_ARC,
	MW_ANI_STRING,
	MW_ANI_PIXMAP
} MwAniType;

#ifndef MW_ANIMATOR_TYPES
#define MW_ANIMATOR_TYPES

/* misc stuff originally in animator.h */

#define MW_ANI_OK 0
#define MW_ANI_ERR 1

#define MW_ANI_NONE 0

#define MW_ANI_STOP 1
#define MW_ANI_NEXT 2
#define MW_ANI_PREV 3
#define MW_ANI_CONTINUE 4
#define MW_ANI_QUIT 5

#define MW_ANI_LINE 1
#define MW_ANI_RECTANGLE 2
#define MW_ANI_ARC 3
#define MW_ANI_ELLIPSE 4
#define MW_ANI_PIXMAP 5
#define MW_ANI_STRING 6
#define MW_ANI_POINT 7
#define MW_ANI_FILLRECT 8
#define MW_ANI_FILLARC 9
#define MW_ANI_FILLELLIPSE 10
#define MW_ANI_PLUGIN 11

#define MW_ANI_X 1
#define MW_ANI_Y 2
#define MW_ANI_WIDTH 3
#define MW_ANI_HEIGHT 4
#define MW_ANI_VISIBLE 5
#define MW_ANI_FORMAT 7
#define MW_ANI_TEXT 8
#endif /* MW_ANIMATOR_TYPES */

typedef struct _MwAniScript {
	int time;
	int x, y;
	int width, height;
	int visible;
	struct _MwAniScript *next;
} MwAniScript;

typedef struct _MwAniObject {
	MwAniType type;
	char *name;
	MwAniScript *script;
	int plugin;
	char *string;
	struct _MwAniObject *next;
} MwAniObject;

enum {
	MW_VADJ_TOP = 0,
	MW_VADJ_CENTER,
	MW_VADJ_BOTTOM
};

enum {
	MW_HADJ_LEFT = 0,
	MW_HADJ_CENTER,
	MW_HADJ_RIGHT
};

typedef struct {
	char *family;
	int size;
	int bold;
	int italic;
	int underline;
	int strikethrough;
	char *fg;
	char *bg;
	int border;
	int vadj;
	int hadj;
	int iso;
} MwFmt;

/* Public Widget, State, Cursor & Radio-Group API (Drop-in compatible with XawToggle/Simple) */
XRenderDrawContext *XRenderCanvasGetContext(Widget w);
unsigned int XRenderCanvasGetStateFlags(Widget w);
Boolean XRenderCanvasGetToggleState(Widget w);
void XRenderCanvasSetToggleState(Widget w, Boolean state, Boolean notify);
void XRenderCanvasChangeRadioGroup(Widget w, Widget radio_group);
XtPointer XRenderCanvasGetCurrentRadio(Widget w);
void XRenderCanvasSetCurrentRadio(Widget w, XtPointer radio_data);
void XRenderCanvasUnsetCurrentRadio(Widget w);
void XRenderCanvasSetCursors(Widget w, Cursor active_cursor, Cursor insensitive_cursor);
XRenderDrawContext *XRenderCanvasGetContext(Widget w);
void XRenderCanvasRedraw(Widget w);

void XrSetColorRGBA(XRenderDrawContext *ctx, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void XrSetColorPixel(XRenderDrawContext *ctx, Colormap cmap, Pixel pixel, uint8_t alpha);
void XrClear(XRenderDrawContext *ctx, int x, int y, unsigned int w, unsigned int h);
void XrFillRect(XRenderDrawContext *ctx, int x, int y, unsigned int w, unsigned int h);
void XrDrawRect(XRenderDrawContext *ctx, int x, int y, unsigned int w, unsigned int h, unsigned int line_w);
void XrFillRoundedRect(XRenderDrawContext *ctx, double x, double y, double w, double h, double radius);
void XrDrawRoundedRect(XRenderDrawContext *ctx, double x, double y, double w, double h, double radius, double lw);
void XrDrawLine(XRenderDrawContext *ctx, double x1, double y1, double x2, double y2, double thickness);
void XrFillPolygon(XRenderDrawContext *ctx, XPointDouble *pts, int npts);

/* Pure-XRender Font & Text API (Supports Built-in Atlas & X11 .bdf Files) */
XRenderFont *XrLoadBDFFont(Display *dpy, const char *bdf_path);
void XrFreeFont(XRenderFont *font);
void XrSetFont(XRenderDrawContext *ctx, XRenderFont *font);
void XrDrawText(XRenderDrawContext *ctx, int x, int y, const char *str, int len);
int XrTextWidth(XRenderDrawContext *ctx, const char *str, int len);

#endif /* _XRenderCanvas_h */
