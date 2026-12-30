#include <X11/IntrinsicP.h>
#include <X11/StringDefs.h>
#include <X11/keysym.h>
#include <X11/Xatom.h>
#include <Xaw95/XawInit.h>
#include "TraversalP.h"
#include "RichtextP.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include <unistd.h>

#ifdef USE_DEBUG
#	undef ATHENA_DATA
#	undef DEFAULT_PIXPATH
#	undef DEFAULT_DATAPATH
#	define ATHENA_DATA "./share"
#	define DEFAULT_PIXPATH "./share/pixmaps"
#	define DEFAULT_DATAPATH ATHENA_DATA
#else
#	ifndef ATHENA_DATA
#		define ATHENA_DATA "/usr/local/share/athena"
#	endif
#	ifndef DEFAULT_PIXPATH
#		define DEFAULT_PIXPATH "/usr/local/share/athena/pixmaps"
#	endif
#	ifndef DEFAULT_DATAPATH
#		define DEFAULT_DATAPATH ATHENA_DATA
#	endif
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

static void rt_free_undo_entries(RtUndoEntry *arr, int count);
static void rt_push_snapshot(RtUndoEntry **stack, int *count, int *cap, RichtextPart *rt);
static void rt_record_undo(RichtextPart *rt);
static void rt_restore_snapshot(RichtextWidget rw, RtUndoEntry *e);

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
static void ActUndo(Widget w, XEvent *ev, String *p, Cardinal *n);
static void ActRedo(Widget w, XEvent *ev, String *p, Cardinal *n);

static char defaultTranslations[] =
	"Shift<KeyDown>Tab:     tabPrev()\n\
	 <KeyDown>Tab:          tabNext()\n\
	 Ctrl<KeyDown>z:        undo()\n\
	 Ctrl<KeyDown>y:        redo()\n\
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
	{"undo",            ActUndo},
	{"redo",            ActRedo},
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

/* Real 8x12 ASCII (32..126) fallback bitmap font so text is always readable even without .bdf files */
static const uint8_t rt_font8x12[95][12] = {
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* ' ' */
	{0x00,0x18,0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x18,0x00,0x00}, /* '!' */
	{0x00,0x36,0x36,0x24,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* '"' */
	{0x00,0x36,0x36,0x7F,0x36,0x36,0x7F,0x36,0x36,0x00,0x00,0x00}, /* '#' */
	{0x0C,0x3E,0x63,0x60,0x3C,0x0E,0x63,0x63,0x3E,0x0C,0x00,0x00}, /* '$' */
	{0x00,0x62,0x66,0x0C,0x18,0x30,0x66,0x46,0x00,0x00,0x00,0x00}, /* '%' */
	{0x00,0x1C,0x36,0x36,0x1C,0x3B,0x6E,0x66,0x3B,0x00,0x00,0x00}, /* '&' */
	{0x00,0x18,0x18,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* ''' */
	{0x00,0x0E,0x18,0x30,0x30,0x30,0x30,0x18,0x0E,0x00,0x00,0x00}, /* '(' */
	{0x00,0x38,0x0C,0x06,0x06,0x06,0x06,0x0C,0x38,0x00,0x00,0x00}, /* ')' */
	{0x00,0x00,0x36,0x1C,0x7F,0x1C,0x36,0x00,0x00,0x00,0x00,0x00}, /* '*' */
	{0x00,0x00,0x18,0x18,0x7E,0x18,0x18,0x00,0x00,0x00,0x00,0x00}, /* '+' */
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30,0x00,0x00}, /* ',' */
	{0x00,0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* '-' */
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00}, /* '.' */
	{0x00,0x02,0x06,0x0C,0x18,0x30,0x60,0x40,0x00,0x00,0x00,0x00}, /* '/' */
	{0x00,0x3C,0x66,0x6E,0x76,0x66,0x66,0x66,0x3C,0x00,0x00,0x00}, /* '0' */
	{0x00,0x18,0x38,0x78,0x18,0x18,0x18,0x18,0x7E,0x00,0x00,0x00}, /* '1' */
	{0x00,0x3C,0x66,0x06,0x0C,0x18,0x30,0x60,0x7E,0x00,0x00,0x00}, /* '2' */
	{0x00,0x3C,0x66,0x06,0x1C,0x06,0x06,0x66,0x3C,0x00,0x00,0x00}, /* '3' */
	{0x00,0x0C,0x1C,0x3C,0x6C,0x7E,0x0C,0x0C,0x0C,0x00,0x00,0x00}, /* '4' */
	{0x00,0x7E,0x60,0x7C,0x06,0x06,0x06,0x66,0x3C,0x00,0x00,0x00}, /* '5' */
	{0x00,0x1C,0x30,0x60,0x7C,0x66,0x66,0x66,0x3C,0x00,0x00,0x00}, /* '6' */
	{0x00,0x7E,0x66,0x06,0x0C,0x18,0x18,0x18,0x18,0x00,0x00,0x00}, /* '7' */
	{0x00,0x3C,0x66,0x66,0x3C,0x66,0x66,0x66,0x3C,0x00,0x00,0x00}, /* '8' */
	{0x00,0x3C,0x66,0x66,0x3E,0x06,0x0C,0x18,0x38,0x00,0x00,0x00}, /* '9' */
	{0x00,0x00,0x00,0x18,0x18,0x00,0x18,0x18,0x00,0x00,0x00,0x00}, /* ':' */
	{0x00,0x00,0x00,0x18,0x18,0x00,0x18,0x18,0x30,0x00,0x00,0x00}, /* ';' */
	{0x00,0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00,0x00,0x00,0x00}, /* '<' */
	{0x00,0x00,0x00,0x7E,0x00,0x7E,0x00,0x00,0x00,0x00,0x00,0x00}, /* '=' */
	{0x00,0x30,0x18,0x0C,0x06,0x0C,0x18,0x30,0x00,0x00,0x00,0x00}, /* '>' */
	{0x00,0x3C,0x66,0x06,0x0C,0x18,0x18,0x00,0x18,0x00,0x00,0x00}, /* '?' */
	{0x00,0x3C,0x66,0x6E,0x6A,0x6E,0x60,0x62,0x3C,0x00,0x00,0x00}, /* '@' */
	{0x00,0x18,0x3C,0x66,0x66,0x7E,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'A' */
	{0x00,0x7C,0x66,0x66,0x7C,0x66,0x66,0x66,0x7C,0x00,0x00,0x00}, /* 'B' */
	{0x00,0x3C,0x66,0x60,0x60,0x60,0x60,0x66,0x3C,0x00,0x00,0x00}, /* 'C' */
	{0x00,0x78,0x6C,0x66,0x66,0x66,0x66,0x6C,0x78,0x00,0x00,0x00}, /* 'D' */
	{0x00,0x7E,0x60,0x60,0x7C,0x60,0x60,0x60,0x7E,0x00,0x00,0x00}, /* 'E' */
	{0x00,0x7E,0x60,0x60,0x7C,0x60,0x60,0x60,0x60,0x00,0x00,0x00}, /* 'F' */
	{0x00,0x3C,0x66,0x60,0x60,0x6E,0x66,0x66,0x3E,0x00,0x00,0x00}, /* 'G' */
	{0x00,0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'H' */
	{0x00,0x3C,0x18,0x18,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00}, /* 'I' */
	{0x00,0x1E,0x06,0x06,0x06,0x06,0x66,0x66,0x3C,0x00,0x00,0x00}, /* 'J' */
	{0x00,0x66,0x6C,0x78,0x70,0x78,0x6C,0x66,0x66,0x00,0x00,0x00}, /* 'K' */
	{0x00,0x60,0x60,0x60,0x60,0x60,0x60,0x60,0x7E,0x00,0x00,0x00}, /* 'L' */
	{0x00,0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0x63,0x00,0x00,0x00}, /* 'M' */
	{0x00,0x66,0x76,0x7E,0x7E,0x6E,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'N' */
	{0x00,0x3C,0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x00,0x00,0x00}, /* 'O' */
	{0x00,0x7C,0x66,0x66,0x7C,0x60,0x60,0x60,0x60,0x00,0x00,0x00}, /* 'P' */
	{0x00,0x3C,0x66,0x66,0x66,0x66,0x6E,0x3C,0x0E,0x00,0x00,0x00}, /* 'Q' */
	{0x00,0x7C,0x66,0x66,0x7C,0x6C,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'R' */
	{0x00,0x3C,0x66,0x60,0x3C,0x06,0x06,0x66,0x3C,0x00,0x00,0x00}, /* 'S' */
	{0x00,0x7E,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x00,0x00,0x00}, /* 'T' */
	{0x00,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x00,0x00,0x00}, /* 'U' */
	{0x00,0x66,0x66,0x66,0x66,0x66,0x3C,0x3C,0x18,0x00,0x00,0x00}, /* 'V' */
	{0x00,0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x63,0x00,0x00,0x00}, /* 'W' */
	{0x00,0x66,0x66,0x3C,0x18,0x3C,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'X' */
	{0x00,0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0x18,0x00,0x00,0x00}, /* 'Y' */
	{0x00,0x7E,0x06,0x0C,0x18,0x30,0x60,0x60,0x7E,0x00,0x00,0x00}, /* 'Z' */
	{0x00,0x3C,0x30,0x30,0x30,0x30,0x30,0x30,0x3C,0x00,0x00,0x00}, /* '[' */
	{0x00,0x40,0x60,0x30,0x18,0x0C,0x06,0x02,0x00,0x00,0x00,0x00}, /* '\' */
	{0x00,0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,0x0C,0x3C,0x00,0x00,0x00}, /* ']' */
	{0x00,0x18,0x3C,0x66,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* '^' */
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x7E,0x00,0x00}, /* '_' */
	{0x00,0x30,0x18,0x0C,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* '`' */
	{0x00,0x00,0x00,0x3C,0x06,0x3E,0x66,0x66,0x3E,0x00,0x00,0x00}, /* 'a' */
	{0x00,0x60,0x60,0x7C,0x66,0x66,0x66,0x66,0x7C,0x00,0x00,0x00}, /* 'b' */
	{0x00,0x00,0x00,0x3C,0x66,0x60,0x60,0x66,0x3C,0x00,0x00,0x00}, /* 'c' */
	{0x00,0x06,0x06,0x3E,0x66,0x66,0x66,0x66,0x3E,0x00,0x00,0x00}, /* 'd' */
	{0x00,0x00,0x00,0x3C,0x66,0x7E,0x60,0x66,0x3C,0x00,0x00,0x00}, /* 'e' */
	{0x00,0x1C,0x36,0x30,0x7C,0x30,0x30,0x30,0x30,0x00,0x00,0x00}, /* 'f' */
	{0x00,0x00,0x00,0x3E,0x66,0x66,0x66,0x3E,0x06,0x66,0x3C,0x00}, /* 'g' */
	{0x00,0x60,0x60,0x7C,0x66,0x66,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'h' */
	{0x00,0x18,0x00,0x38,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00}, /* 'i' */
	{0x00,0x0C,0x00,0x1C,0x0C,0x0C,0x0C,0x0C,0x6C,0x6C,0x38,0x00}, /* 'j' */
	{0x00,0x60,0x60,0x66,0x6C,0x78,0x6C,0x66,0x66,0x00,0x00,0x00}, /* 'k' */
	{0x00,0x38,0x18,0x18,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00}, /* 'l' */
	{0x00,0x00,0x00,0x66,0x7F,0x7F,0x6B,0x63,0x63,0x00,0x00,0x00}, /* 'm' */
	{0x00,0x00,0x00,0x7C,0x66,0x66,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'n' */
	{0x00,0x00,0x00,0x3C,0x66,0x66,0x66,0x66,0x3C,0x00,0x00,0x00}, /* 'o' */
	{0x00,0x00,0x00,0x7C,0x66,0x66,0x66,0x7C,0x60,0x60,0x60,0x00}, /* 'p' */
	{0x00,0x00,0x00,0x3E,0x66,0x66,0x66,0x3E,0x06,0x06,0x06,0x00}, /* 'q' */
	{0x00,0x00,0x00,0x6E,0x76,0x60,0x60,0x60,0x60,0x00,0x00,0x00}, /* 'r' */
	{0x00,0x00,0x00,0x3E,0x60,0x3C,0x06,0x66,0x3C,0x00,0x00,0x00}, /* 's' */
	{0x00,0x30,0x30,0x7C,0x30,0x30,0x30,0x36,0x1C,0x00,0x00,0x00}, /* 't' */
	{0x00,0x00,0x00,0x66,0x66,0x66,0x66,0x66,0x3E,0x00,0x00,0x00}, /* 'u' */
	{0x00,0x00,0x00,0x66,0x66,0x66,0x66,0x3C,0x18,0x00,0x00,0x00}, /* 'v' */
	{0x00,0x00,0x00,0x63,0x63,0x6B,0x7F,0x36,0x36,0x00,0x00,0x00}, /* 'w' */
	{0x00,0x00,0x00,0x66,0x3C,0x18,0x3C,0x66,0x66,0x00,0x00,0x00}, /* 'x' */
	{0x00,0x00,0x00,0x66,0x66,0x66,0x66,0x3E,0x06,0x66,0x3C,0x00}, /* 'y' */
	{0x00,0x00,0x00,0x7E,0x0C,0x18,0x30,0x60,0x7E,0x00,0x00,0x00}, /* 'z' */
	{0x00,0x0E,0x18,0x18,0x70,0x18,0x18,0x18,0x0E,0x00,0x00,0x00}, /* '{' */
	{0x00,0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x18,0x00,0x00,0x00}, /* '|' */
	{0x00,0x70,0x18,0x18,0x0E,0x18,0x18,0x18,0x70,0x00,0x00,0x00}, /* '}' */
	{0x00,0x32,0x4C,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}  /* '~' */
};

/* ============================================================================
 * Pure XRender BDF Loader Delegating to XrLoadBDFFont + Builtin Fallback
 * ============================================================================ */
static void rt_init_fallback_font(Display *dpy, XRenderPictFormat *a8, RtXrFont *out) {
	int i, row, col;
	memset(out, 0, sizeof(*out));
	out->dpy = dpy;
	out->glyphset = XRenderCreateGlyphSet(dpy, a8);
	out->ascent = 9;
	out->descent = 3;
	out->owned = false;

	Glyph gids[95];
	XGlyphInfo ginfos[95];
	uint8_t *alpha_buf = calloc(95, 8 * 12);

	for (i = 0; i < 95; i++) {
		int code = 32 + i;
		gids[i] = (Glyph)code;
		ginfos[i].width = 8;
		ginfos[i].height = 12;
		ginfos[i].x = 0;
		ginfos[i].y = 9;
		ginfos[i].xOff = 8;
		ginfos[i].yOff = 0;
		out->advances[code] = 8;

		uint8_t *dst = alpha_buf + (i * 8 * 12);
		for (row = 0; row < 12; row++) {
			uint8_t bits = rt_font8x12[i][row];
			for (col = 0; col < 8; col++)
				dst[row * 8 + col] = (bits & (0x80 >> col)) ? 0xFF : 0x00;
		}
	}

	XRenderAddGlyphs(dpy, out->glyphset, gids, ginfos, 95, (const char *)alpha_buf, 95 * 8 * 12);
	free(alpha_buf);
}

static bool rt_try_load_bdf_candidates(Display *dpy, XRenderPictFormat *a8,
	const char *custom_dir, const char *const *bdf_names, RtXrFont *out) {
	char exe_share[1024] = {0};
	ssize_t n = readlink("/proc/self/exe", exe_share, sizeof(exe_share) - 1);
	if (n > 0) {
		exe_share[n] = '\0';
		char *slash = strrchr(exe_share, '/');
		if (slash) {
			*slash = '\0';
			snprintf(exe_share + strlen(exe_share),
				sizeof(exe_share) - strlen(exe_share), "/../share");
		}
	}

	const char *dirs[] = {
		custom_dir,
		getenv("ATHENA_DATA"),
		exe_share[0] ? exe_share : NULL,
		"../share",
		"./share",
		ATHENA_DATA,
		"/usr/local/share/athena",
		NULL
	};
	char path[1024];
	int i, j;
	(void)a8;

	for (j = 0; bdf_names[j] != NULL; j++) {
		for (i = 0; dirs[i] != NULL; i++) {
			if (!dirs[i] || !*dirs[i]) continue;
			snprintf(path, sizeof(path), "%s/fonts/%s", dirs[i], bdf_names[j]);
			XRenderFont *loaded = XrLoadBDFFont(dpy, path);
			if (loaded) {
				*out = *loaded;
				out->owned = true;
				free(loaded);
				return true;
			}
		}
	}
	return false;
}

static int rt_font_slot(RichtextWidget rw, uint8_t flags) {
	if (flags & XAW_RT_HEADING) return 7;
	if (flags & XAW_RT_MONO)    return 6;
	if (flags & XAW_RT_ITALIC)  return 5;
	int tier = rw->richtext.font_tier;
	if (tier < 0) tier = 0;
	if (tier > 3) tier = 3;
	return tier; /* 0=tahoma-9, 1=tahoma-11, 2=tahoma-13, 3=tahoma-16 */
}

static int rt_measure_span(RichtextWidget rw, const char *str, size_t len, uint8_t flags) {
	if (!str || len == 0) return 0;
	int slot = rt_font_slot(rw, flags);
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
	int bold_extra = (flags & XAW_RT_BOLD) ? 1 : 0;
	size_t i;
	for (i = 0; i < len; i++) {
		unsigned char ch = (unsigned char)str[i];
		total += (f->advances[ch] ? f->advances[ch] : 7) + bold_extra;
	}
	return total;
}

static void rt_font_metrics(RichtextWidget rw, uint8_t flags, int *ascent, int *descent) {
	int slot = rt_font_slot(rw, flags);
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

static size_t rt_count_paragraphs(const RichtextPart *rt) {
	size_t count = 1, i;
	for (i = 0; i < rt->text_len; i++) {
		if (rt->text[i] == '\n') count++;
	}
	return count;
}

static size_t rt_para_index_at(const RichtextPart *rt, size_t pos) {
	size_t idx = 0, i;
	if (pos > rt->text_len) pos = rt->text_len;
	for (i = 0; i < pos; i++) {
		if (rt->text[i] == '\n') idx++;
	}
	return idx;
}

static void rt_sync_para_aligns(RichtextPart *rt) {
	size_t needed = rt_count_paragraphs(rt);
	if (needed > rt->para_cap) {
		size_t new_cap = needed + 16;
		uint8_t *pa = realloc(rt->para_aligns, new_cap);
		uint8_t *pl = realloc(rt->para_lists, new_cap);
		if (!pa || !pl) return;
		rt->para_aligns = pa;
		rt->para_lists = pl;
		rt->para_cap = new_cap;
	}
	if (needed > rt->para_count) {
		memset(rt->para_aligns + rt->para_count, rt->active_align, needed - rt->para_count);
		memset(rt->para_lists + rt->para_count, XAW_RT_LIST_NONE, needed - rt->para_count);
	}
	rt->para_count = needed;
}

static int rt_line_start_x(const RichtextWidget rw, const RtVisualLine *ln) {
	int pad = (int)rw->threeD.shadow_width + RT_PAD_X;
	if (ln->list_type != XAW_RT_LIST_NONE)
		pad += RT_LIST_INDENT;
	int inner_w = (int)rw->core.width - pad - ((int)rw->threeD.shadow_width + RT_PAD_X);
	if (inner_w < 1) inner_w = 1;

	if (ln->align == XAW_RT_ALIGN_CENTER) {
		int x = pad + (inner_w - ln->width) / 2;
		return x > pad ? x : pad;
	}
	if (ln->align == XAW_RT_ALIGN_RIGHT) {
		int x = pad + inner_w - ln->width;
		return x > pad ? x : pad;
	}
	return pad;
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
	int base_inner_w = (int)rw->core.width - 2 * ((int)sw + RT_PAD_X);
	if (base_inner_w < 40) base_inner_w = 40;

	rt_sync_para_aligns(rt);
	rt->line_count = 0;
	int y = (int)sw + RT_PAD_Y;
	size_t pos = 0;
	size_t para_idx = 0;
	int numbered_seq = 0;
	Boolean is_first_line = True;

	if (rt->text_len == 0) {
		int asc = 11, desc = 3;
		rt_font_metrics(rw, rt->active_flags, &asc, &desc);
		if (rt->line_cap == 0) {
			rt->line_cap = 16;
			rt->lines = malloc(rt->line_cap * sizeof(RtVisualLine));
		}
		uint8_t al = (rt->para_count > 0) ? rt->para_aligns[0] : rt->active_align;
		uint8_t lt = (rt->para_count > 0) ? rt->para_lists[0] : XAW_RT_LIST_NONE;
		int seq = (lt == XAW_RT_LIST_NUMBERED) ? 1 : 0;
		rt->lines[0] = (RtVisualLine) {0, 0, y, asc + desc + 4, asc, 0, al, lt, seq, True, True};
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

		uint8_t cur_align = (para_idx < rt->para_count) ? rt->para_aligns[para_idx] : XAW_RT_ALIGN_LEFT;
		uint8_t cur_list = (para_idx < rt->para_count) ? rt->para_lists[para_idx] : XAW_RT_LIST_NONE;

		if (is_first_line) {
			if (cur_list == XAW_RT_LIST_NUMBERED)
				numbered_seq++;
			else
				numbered_seq = 0;
		}

		int list_indent = (cur_list != XAW_RT_LIST_NONE) ? RT_LIST_INDENT : 0;
		int wrap_w = base_inner_w - list_indent;
		if (wrap_w < 24) wrap_w = 24;

		size_t line_start = pos;
		size_t last_space = (size_t)-1;
		int cur_x = 0;
		int max_asc = 10, max_desc = 3;
		Boolean wrapped = False;

		while (pos < rt->text_len) {
			if (rt->text[pos] == '\n')
				break;

			uint8_t fl = rt_style_at(rt, pos, NULL, NULL);
			int asc = 10, desc = 3;
			rt_font_metrics(rw, fl, &asc, &desc);
			if (asc > max_asc) max_asc = asc;
			if (desc > max_desc) max_desc = desc;

			int cw = rt_measure_span(rw, &rt->text[pos], 1, fl);
			if (cur_x + cw > wrap_w && pos > line_start) {
				if (last_space != (size_t)-1 && last_space > line_start)
					pos = last_space + 1;
				wrapped = True;
				break;
			}
			if (rt->text[pos] == ' ' || rt->text[pos] == '\t')
				last_space = pos;
			cur_x += cw;
			pos++;
		}

		size_t line_len = pos - line_start;
		int line_w = 0;
		size_t k;
		for (k = line_start; k < pos; k++) {
			uint8_t fl = rt_style_at(rt, k, NULL, NULL);
			line_w += rt_measure_span(rw, &rt->text[k], 1, fl);
		}

		int line_h = max_asc + max_desc + 4;
		rt->lines[rt->line_count++] = (RtVisualLine) {
			line_start, line_len, y, line_h, max_asc, line_w,
			cur_align, cur_list, numbered_seq, is_first_line, !wrapped
		};
		y += line_h;
		is_first_line = False;

		if (pos < rt->text_len && rt->text[pos] == '\n') {
			pos++;
			para_idx++;
			is_first_line = True;
			if (pos == rt->text_len) {
				if (rt->line_count + 1 > rt->line_cap) {
					rt->line_cap *= 2;
					rt->lines = realloc(rt->lines, rt->line_cap * sizeof(RtVisualLine));
				}
				uint8_t tail_align = (para_idx < rt->para_count) ? rt->para_aligns[para_idx] : rt->active_align;
				uint8_t tail_list = (para_idx < rt->para_count) ? rt->para_lists[para_idx] : XAW_RT_LIST_NONE;
				int tail_seq = (tail_list == XAW_RT_LIST_NUMBERED) ? (numbered_seq + 1) : 0;
				rt->lines[rt->line_count++] = (RtVisualLine) {
					pos, 0, y, line_h, max_asc, 0, tail_align, tail_list, tail_seq, True, True
				};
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
	int slot = rt_font_slot(rw, flags);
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

		RtXrFont *f = &rt->fonts[slot];
		int gx = x;
		int bold_extra = (flags & XAW_RT_BOLD) ? 1 : 0;
		size_t ci;
		for (ci = 0; ci < len; ci++) {
			unsigned char ch = (unsigned char)str[ci];
			int cw = (f->advances[ch] ? f->advances[ch] : 7) + bold_extra;
			if (ch >= 32) {
				char c_str = (char)ch;
				XRenderCompositeString8(dpy, PictOpOver, rt->brush_pic, rt->back_pic,
					rt->a8_fmt, f->glyphset, 0, 0, gx, baseline, &c_str, 1);
				if (flags & XAW_RT_BOLD) {
					XRenderCompositeString8(dpy, PictOpOver, rt->brush_pic, rt->back_pic,
						rt->a8_fmt, f->glyphset, 0, 0, gx + 1, baseline, &c_str, 1);
				}
			}
			gx += cw;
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
	int x = rt_line_start_x(rw, ln);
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
	rt->font_tier = 1;
	rt->active_align = XAW_RT_ALIGN_LEFT;
	rt_sync_para_aligns(rt);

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
	const char *slot_candidates[8][3] = {
		{"tahoma-9.bdf",  "helvR10.bdf",  NULL}, /* 0: Size 9 */
		{"tahoma-11.bdf", "helvR12.bdf",  NULL}, /* 1: Size 11 (Default) */
		{"tahoma-13.bdf", "helvR12.bdf",  NULL}, /* 2: Size 13 */
		{"tahoma-16.bdf", "helvBO10.bdf", NULL}, /* 3: Size 16 */
		{"tahoma-11.bdf", "helvB10.bdf",  NULL}, /* 4: Bold */
		{"helvO10.bdf",   "tahoma-11.bdf",NULL}, /* 5: Italic */
		{"tahoma-9.bdf",  "helvR10.bdf",  NULL}, /* 6: Monospace */
		{"tahoma-16.bdf", "helvBO10.bdf", NULL}  /* 7: Heading */
	};

	int i;
	for (i = 0; i < 8; i++) {
		if (!rt_try_load_bdf_candidates(dpy, rt->a8_fmt, rt->font_dir, slot_candidates[i], &rt->fonts[i]))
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
		int cur_x = rt_line_start_x(rw, ln);
		size_t p = ln->start;
		size_t line_end = ln->start + ln->len;

		/* Draw bullet dot or numbered prefix in the left list gutter */
		if (ln->first_line && ln->list_type != XAW_RT_LIST_NONE) {
			int marker_x = ((int)sw + RT_PAD_X) + 4;
			if (ln->list_type == XAW_RT_LIST_BULLET) {
				XRenderColor dot_col = rt_rgba_to_xr(0x0F172AFF);
				int dot_y = draw_y + ln->ascent - 3;
				XRenderFillRectangle(dpy, PictOpSrc, rt->back_pic, &dot_col,
					marker_x + 4, dot_y, 4, 4);
			} else if (ln->list_type == XAW_RT_LIST_NUMBERED) {
				char num_buf[24];
				int nlen = snprintf(num_buf, sizeof(num_buf), "%d.", ln->list_index);
				if (nlen > 0) {
					rt_draw_span(rw, marker_x, baseline, draw_y, ln->height,
						num_buf, (size_t)nlen, XAW_RT_NORMAL, 0x0F172AFF, 0);
				}
			}
		}

		/* Compute per-space stretch for full justification on wrapped lines */
		int list_indent = (ln->list_type != XAW_RT_LIST_NONE) ? RT_LIST_INDENT : 0;
		int inner_w = (int)width - 2 * base_x - list_indent;
		int space_count = 0, extra_px = 0;
		if (ln->align == XAW_RT_ALIGN_JUSTIFY && !ln->hard_break && inner_w > ln->width) {
			size_t sp;
			for (sp = ln->start; sp < line_end; sp++) {
				if (rt->text[sp] == ' ') space_count++;
			}
			if (space_count > 0)
				extra_px = inner_w - ln->width;
		}
		int space_seen = 0;

		while (p < line_end) {
			uint32_t fg = rt->active_fg, bg_c = 0;
			uint8_t fl = rt_style_at(rt, p, &fg, &bg_c);
			bool in_sel = (rt->sel_end > rt->sel_start && p >= rt->sel_start && p < rt->sel_end);
			if (space_count > 0)
				cur_x += (extra_px / space_count) + (space_seen < (extra_px % space_count) ? 1 : 0);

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
			int cx = rt_line_start_x(rw, ln);
			size_t cp = ln->start;
			int c_sp = 0;
			while (cp < rt->cursor_pos && cp < line_end) {
				uint8_t fl = rt_style_at(rt, cp, NULL, NULL);
				cx += rt_measure_span(rw, &rt->text[cp], 1, fl);
				if (space_count > 0 && rt->text[cp] == ' ') {
					cx += (extra_px / space_count) + (c_sp < (extra_px % space_count) ? 1 : 0);
					c_sp++;
				}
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

static void rt_free_undo_entries(RtUndoEntry *arr, int count) {
	int i;
	if (!arr) return;
	for (i = 0; i < count; i++) {
		free(arr[i].text);
		free(arr[i].runs);
		free(arr[i].para_aligns);
		free(arr[i].para_lists);
	}
}

static void rt_push_snapshot(RtUndoEntry **stack, int *count, int *cap, RichtextPart *rt) {
	if (*count >= 64) {
		free((*stack)[0].text);
		free((*stack)[0].runs);
		free((*stack)[0].para_aligns);
		free((*stack)[0].para_lists);
		memmove(&(*stack)[0], &(*stack)[1], (size_t)(*count - 1) * sizeof(RtUndoEntry));
		(*count)--;
	}
	if (*count + 1 > *cap) {
		*cap = *cap ? *cap * 2 : 16;
		*stack = realloc(*stack, (size_t)(*cap) * sizeof(RtUndoEntry));
	}
	RtUndoEntry e = {0};
	e.text_len = rt->text_len;
	e.text = malloc(rt->text_len + 1);
	if (e.text) {
		if (rt->text && rt->text_len > 0)
			memcpy(e.text, rt->text, rt->text_len);
		e.text[rt->text_len] = '\0';
	}
	e.run_count = rt->run_count;
	if (rt->run_count > 0 && rt->runs) {
		e.runs = malloc(rt->run_count * sizeof(RtStyleRun));
		if (e.runs)
			memcpy(e.runs, rt->runs, rt->run_count * sizeof(RtStyleRun));
	}
	e.para_count = rt->para_count;
	if (rt->para_count > 0 && rt->para_aligns) {
		e.para_aligns = malloc(rt->para_count * sizeof(uint8_t));
		if (e.para_aligns)
			memcpy(e.para_aligns, rt->para_aligns, rt->para_count * sizeof(uint8_t));
	}
	if (rt->para_count > 0 && rt->para_lists) {
		e.para_lists = malloc(rt->para_count * sizeof(uint8_t));
		if (e.para_lists)
			memcpy(e.para_lists, rt->para_lists, rt->para_count * sizeof(uint8_t));
	}
	e.cursor_pos = rt->cursor_pos;
	(*stack)[(*count)++] = e;
}

static void rt_restore_snapshot(RichtextWidget rw, RtUndoEntry *e) {
	RichtextPart *rt = &rw->richtext;
	rt_ensure_text_cap(rt, e->text_len);
	if (e->text && e->text_len > 0)
		memcpy(rt->text, e->text, e->text_len);
	rt->text_len = e->text_len;
	rt->text[rt->text_len] = '\0';

	rt_ensure_run_cap(rt, e->run_count);
	if (e->runs && e->run_count > 0)
		memcpy(rt->runs, e->runs, e->run_count * sizeof(RtStyleRun));
	rt->run_count = e->run_count;

	if (e->para_count > rt->para_cap) {
		rt->para_cap = e->para_count + 16;
		rt->para_aligns = realloc(rt->para_aligns, rt->para_cap * sizeof(uint8_t));
		rt->para_lists = realloc(rt->para_lists, rt->para_cap * sizeof(uint8_t));
	}
	if (e->para_aligns && e->para_count > 0 && rt->para_aligns) {
		memcpy(rt->para_aligns, e->para_aligns, e->para_count * sizeof(uint8_t));
		if (e->para_lists && rt->para_lists)
			memcpy(rt->para_lists, e->para_lists, e->para_count * sizeof(uint8_t));
		else if (rt->para_lists)
			memset(rt->para_lists, XAW_RT_LIST_NONE, e->para_count * sizeof(uint8_t));
		rt->para_count = e->para_count;
	} else {
		rt->para_count = 0;
		rt_sync_para_aligns(rt);
	}

	rt->cursor_pos = e->cursor_pos <= rt->text_len ? e->cursor_pos : rt->text_len;
	rt->sel_start = rt->sel_end = rt->sel_anchor = rt->cursor_pos;
	size_t pi = rt_para_index_at(rt, rt->cursor_pos);
	if (pi < rt->para_count)
		rt->active_align = rt->para_aligns[pi];

	rt->layout_dirty = True;
	rt_ensure_cursor_visible(rw);
	rt_request_redraw((Widget)rw);
	rt_notify_changed(rw);
}

static void Destroy(Widget w) {
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	Display *dpy = XtDisplay(w);
	int i;

	if (dpy) {
		for (i = 0; i < 8; i++) {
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
	free(rt->para_aligns);
	free(rt->para_lists);
	free(rt->lines);
	rt_free_undo_entries(rt->undo_stack, rt->undo_count);
	rt_free_undo_entries(rt->redo_stack, rt->redo_count);
	free(rt->undo_stack);
	free(rt->redo_stack);
	rt->undo_stack = NULL;
	rt->redo_stack = NULL;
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
static void ActUndo(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)ev; (void)p; (void)n;
	XawRichtextUndo(w);
}

static void ActRedo(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)ev; (void)p; (void)n;
	XawRichtextRedo(w);
}

void XawRichtextUndo(Widget w) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	if (rt->undo_count <= 0) return;

	rt_push_snapshot(&rt->redo_stack, &rt->redo_count, &rt->redo_cap, rt);
	RtUndoEntry e = rt->undo_stack[--rt->undo_count];
	rt->in_undo_redo = True;
	rt_restore_snapshot(rw, &e);
	rt->in_undo_redo = False;
	free(e.text);
	free(e.runs);
	free(e.para_aligns);
	free(e.para_lists);
}

void XawRichtextRedo(Widget w) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	if (rt->redo_count <= 0) return;

	rt_push_snapshot(&rt->undo_stack, &rt->undo_count, &rt->undo_cap, rt);
	RtUndoEntry e = rt->redo_stack[--rt->redo_count];
	rt->in_undo_redo = True;
	rt_restore_snapshot(rw, &e);
	rt->in_undo_redo = False;
	free(e.text);
	free(e.runs);
	free(e.para_aligns);
	free(e.para_lists);
}

Boolean XawRichtextCanUndo(Widget w) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return False;
	return ((RichtextWidget)w)->richtext.undo_count > 0;
}

Boolean XawRichtextCanRedo(Widget w) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return False;
	return ((RichtextWidget)w)->richtext.redo_count > 0;
}

void XawRichtextStepFontSize(Widget w, int delta) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	int next = rw->richtext.font_tier + delta;
	if (next < 0) next = 0;
	if (next > 3) next = 3;
	if (next != rw->richtext.font_tier) {
		rw->richtext.font_tier = next;
		rw->richtext.layout_dirty = True;
		rt_ensure_cursor_visible(rw);
		rt_request_redraw(w);
	}
}

static Boolean rt_is_word_char(unsigned char c) {
	return isalnum(c) || c == '_';
}

static void rt_word_bounds_at(const RichtextPart *rt, size_t pos, size_t *out_s, size_t *out_e) {
	if (!rt || rt->text_len == 0) {
		*out_s = *out_e = 0;
		return;
	}
	if (pos >= rt->text_len)
		pos = rt->text_len - 1;

	size_t s = pos, e = pos + 1;
	unsigned char ch = (unsigned char)rt->text[pos];

	if (ch == '\n') {
		*out_s = pos;
		*out_e = pos + 1;
		return;
	}
	if (rt_is_word_char(ch)) {
		while (s > 0 && rt_is_word_char((unsigned char)rt->text[s - 1])) s--;
		while (e < rt->text_len && rt_is_word_char((unsigned char)rt->text[e])) e++;
	} else if (ch == ' ' || ch == '\t') {
		while (s > 0 && (rt->text[s - 1] == ' ' || rt->text[s - 1] == '\t')) s--;
		while (e < rt->text_len && (rt->text[e] == ' ' || rt->text[e] == '\t')) e++;
	} else {
		/* Punctuation run */
		while (s > 0) {
			unsigned char prev = (unsigned char)rt->text[s - 1];
			if (rt_is_word_char(prev) || isspace(prev)) break;
			s--;
		}
		while (e < rt->text_len) {
			unsigned char next = (unsigned char)rt->text[e];
			if (rt_is_word_char(next) || isspace(next)) break;
			e++;
		}
	}
	*out_s = s;
	*out_e = e;
}

static void rt_para_bounds_at(const RichtextPart *rt, size_t pos, size_t *out_s, size_t *out_e) {
	if (!rt || rt->text_len == 0) {
		*out_s = *out_e = 0;
		return;
	}
	if (pos > rt->text_len)
		pos = rt->text_len;
	if (pos == rt->text_len && pos > 0 && rt->text[pos - 1] != '\n')
		pos--;

	size_t s = pos;
	size_t e = pos;
	while (s > 0 && rt->text[s - 1] != '\n')
		s--;
	while (e < rt->text_len && rt->text[e] != '\n')
		e++;
	if (e < rt->text_len && rt->text[e] == '\n')
		e++; /* Include trailing newline so triple-click + Cut/Delete removes the full line cleanly */

	*out_s = s;
	*out_e = e;
}

static void ActBtnDown(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)p; (void)n;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	if (!ev || ev->type != ButtonPress) return;

	Time tm = ev->xbutton.time;
	XawAcceptFocus(w, &tm);
	rt->focused = True;

	int dx = ev->xbutton.x - rt->last_click_x;
	int dy = ev->xbutton.y - rt->last_click_y;
	if (rt->last_click_time != CurrentTime && tm >= rt->last_click_time &&
		(tm - rt->last_click_time) <= 400 && (dx * dx + dy * dy) <= 16) {
		rt->click_count = (rt->click_count % 3) + 1;
	} else {
		rt->click_count = 1;
	}
	rt->last_click_time = tm;
	rt->last_click_x = ev->xbutton.x;
	rt->last_click_y = ev->xbutton.y;

	size_t pos = rt_hit_test(rw, ev->xbutton.x, ev->xbutton.y);
	if (rt->click_count == 2) {
		size_t ws = 0, we = 0;
		rt_word_bounds_at(rt, pos, &ws, &we);
		rt->sel_start = rt->sel_anchor = rt->click_anchor_s = ws;
		rt->sel_end = rt->cursor_pos = rt->click_anchor_e = we;
	} else if (rt->click_count == 3) {
		size_t ps = 0, pe = 0;
		rt_para_bounds_at(rt, pos, &ps, &pe);
		rt->sel_start = rt->sel_anchor = rt->click_anchor_s = ps;
		rt->sel_end = rt->cursor_pos = rt->click_anchor_e = pe;
	} else {
		rt->cursor_pos = pos;
		rt->sel_anchor = rt->click_anchor_s = rt->click_anchor_e = pos;
		rt->sel_start = rt->sel_end = pos;
	}

	size_t pi = rt_para_index_at(rt, rt->cursor_pos);
	if (pi < rt->para_count)
		rt->active_align = rt->para_aligns[pi];

	rt->dragging = True;
	rt_notify_changed(rw);
	rt_request_redraw(w);
}

static void ActBtnMotion(Widget w, XEvent *ev, String *p, Cardinal *n) {
	(void)p; (void)n;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	if (!rt->dragging || !ev || ev->type != MotionNotify) return;

	size_t pos = rt_hit_test(rw, ev->xmotion.x, ev->xmotion.y);
	if (rt->click_count == 2) {
		size_t ws = 0, we = 0;
		rt_word_bounds_at(rt, pos, &ws, &we);
		if (ws < rt->click_anchor_s) {
			rt->sel_start = rt->cursor_pos = ws;
			rt->sel_end = rt->click_anchor_e;
		} else {
			rt->sel_start = rt->click_anchor_s;
			rt->sel_end = rt->cursor_pos = we;
		}
	} else if (rt->click_count == 3) {
		size_t ps = 0, pe = 0;
		rt_para_bounds_at(rt, pos, &ps, &pe);
		if (ps < rt->click_anchor_s) {
			rt->sel_start = rt->cursor_pos = ps;
			rt->sel_end = rt->click_anchor_e;
		} else {
			rt->sel_start = rt->click_anchor_s;
			rt->sel_end = rt->cursor_pos = pe;
		}
	} else {
		rt->cursor_pos = pos;
		if (pos < rt->sel_anchor) {
			rt->sel_start = pos;
			rt->sel_end = rt->sel_anchor;
		} else {
			rt->sel_start = rt->sel_anchor;
			rt->sel_end = pos;
		}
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
		rt_notify_changed(rw);
		rt_request_redraw(w);
		return;
	}

	if (!rt->editable || ctrl) return;

	if (ks == XK_BackSpace) {
		if (rt->sel_end > rt->sel_start) {
			rt_record_undo(rt);
			XawRichtextDeleteRange(w, rt->sel_start, rt->sel_end);
		} else {
			rt_sync_para_aligns(rt);
			size_t pi = rt_para_index_at(rt, rt->cursor_pos);
			Boolean at_para_start = (rt->cursor_pos == 0 || rt->text[rt->cursor_pos - 1] == '\n');
			if (at_para_start && pi < rt->para_count && rt->para_lists[pi] != XAW_RT_LIST_NONE) {
				rt_record_undo(rt);
				rt->para_lists[pi] = XAW_RT_LIST_NONE;
				rt->layout_dirty = True;
				rt_request_redraw(w);
				rt_notify_changed(rw);
				return;
			}

			if (rt->cursor_pos > 0) {
				if (rt->text[rt->cursor_pos - 1] == '\n' && pi > 0 && pi < rt->para_count) {
					/* Merging paragraph pi into pi - 1: shift metadata arrays down */
					memmove(&rt->para_aligns[pi], &rt->para_aligns[pi + 1],
						(rt->para_count - pi - 1) * sizeof(uint8_t));
					memmove(&rt->para_lists[pi], &rt->para_lists[pi + 1],
						(rt->para_count - pi - 1) * sizeof(uint8_t));
					rt->para_count--;
				}

				XawRichtextDeleteRange(w, rt->cursor_pos - 1, rt->cursor_pos);
			}
		}
		return;
	}

	if (ks == XK_Delete) {
		if (rt->sel_end > rt->sel_start) {
			rt_record_undo(rt);
			XawRichtextDeleteRange(w, rt->sel_start, rt->sel_end);
		} else if (rt->cursor_pos < rt->text_len) {
			XawRichtextDeleteRange(w, rt->cursor_pos, rt->cursor_pos + 1);
		}
		return;
	}

	if (ks == XK_Return || ks == XK_KP_Enter) {
		if (rt->sel_end > rt->sel_start) {
			rt_record_undo(rt);
			XawRichtextDeleteRange(w, rt->sel_start, rt->sel_end);
		}

		rt_sync_para_aligns(rt);
		size_t pi = rt_para_index_at(rt, rt->cursor_pos);
		uint8_t cur_list = (pi < rt->para_count) ? rt->para_lists[pi] : XAW_RT_LIST_NONE;

		/* If pressing Enter on an empty list item, exit list mode instead of adding another bullet */
		if (cur_list != XAW_RT_LIST_NONE) {
			size_t line_s = rt->cursor_pos;
			while (line_s > 0 && rt->text[line_s - 1] != '\n')
				line_s--;

			if (line_s == rt->cursor_pos) {
				rt_record_undo(rt);
				rt->para_lists[pi] = XAW_RT_LIST_NONE;
				rt->layout_dirty = True;
				rt_request_redraw(w);
				rt_notify_changed(rw);
				return;
			}
		}

		size_t old_count = rt->para_count;
		XawRichtextInsertText(w, rt->cursor_pos, "\n", 1);
		rt_sync_para_aligns(rt);
		if (pi + 1 < rt->para_count) {
			if (old_count > pi + 1) {
				memmove(&rt->para_aligns[pi + 2], &rt->para_aligns[pi + 1],
					(old_count - (pi + 1)) * sizeof(uint8_t));
				memmove(&rt->para_lists[pi + 2], &rt->para_lists[pi + 1],
					(old_count - (pi + 1)) * sizeof(uint8_t));
			}

			rt->para_aligns[pi + 1] = rt->para_aligns[pi];
			rt->para_lists[pi + 1] = cur_list;
			rt->layout_dirty = True;
			rt_request_redraw(w);
			rt_notify_changed(rw);
		}
		return;
	}

	if (len > 0 && (unsigned char)buf[0] >= 0x20 && (unsigned char)buf[0] != 0x7F) {
		buf[len] = '\0';
		if (rt->sel_end > rt->sel_start) {
			rt_record_undo(rt);
			XawRichtextDeleteRange(w, rt->sel_start, rt->sel_end);
		}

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

static Boolean rt_target_range(const RichtextPart *rt, Boolean whole_para,
	size_t *out_start, size_t *out_end) {
	if (rt->sel_end > rt->sel_start) {
		*out_start = rt->sel_start;
		*out_end = rt->sel_end;
		return True;
	}
	if (rt->text_len == 0)
		return False;

	if (whole_para) {
		size_t s = rt->cursor_pos;
		size_t e = rt->cursor_pos;
		while (s > 0 && rt->text[s - 1] != '\n') s--;
		while (e < rt->text_len && rt->text[e] != '\n') e++;
		if (e > s) {
			*out_start = s;
			*out_end = e;
			return True;
		}
		return False;
	}

	/* Check word under or immediately adjacent to caret */
	size_t pos = rt->cursor_pos;
	if (pos == rt->text_len && pos > 0) pos--;
	if (isspace((unsigned char)rt->text[pos]) && rt->cursor_pos > 0 &&
		!isspace((unsigned char)rt->text[rt->cursor_pos - 1])) {
		pos = rt->cursor_pos - 1;
	}
	if (isspace((unsigned char)rt->text[pos]))
		return False;

	size_t s = pos, e = pos + 1;
	while (s > 0 && !isspace((unsigned char)rt->text[s - 1])) s--;
	while (e < rt->text_len && !isspace((unsigned char)rt->text[e])) e++;
	*out_start = s;
	*out_end = e;
	return True;
}

static void rt_carve_run_range(RichtextPart *rt, size_t start, size_t end) {
	size_t i = 0;
	while (i < rt->run_count) {
		size_t rs = rt->runs[i].start;
		size_t re = rs + rt->runs[i].len;
		if (re <= start || rs >= end) {
			i++;
			continue;
		}
		if (rs >= start && re <= end) {
			/* Completely covered: remove run */
			memmove(&rt->runs[i], &rt->runs[i + 1], (rt->run_count - i - 1) * sizeof(RtStyleRun));
			rt->run_count--;
			continue;
		}
		if (rs < start && re > end) {
			/* Split into left [rs, start) and right [end, re) */
			RtStyleRun right = rt->runs[i];
			rt->runs[i].len = start - rs;
			right.start = end;
			right.len = re - end;
			rt_ensure_run_cap(rt, rt->run_count + 1);
			memmove(&rt->runs[i + 2], &rt->runs[i + 1], (rt->run_count - i - 1) * sizeof(RtStyleRun));
			rt->runs[i + 1] = right;
			rt->run_count++;
			i += 2;
			continue;
		}
		if (rs < start) {
			rt->runs[i].len = start - rs;
		} else {
			rt->runs[i].start = end;
			rt->runs[i].len = re - end;
		}
		i++;
	}
}

static void rt_insert_sorted_run(RichtextPart *rt, RtStyleRun run) {
	if (run.len == 0) return;
	rt_ensure_run_cap(rt, rt->run_count + 1);
	size_t ins = 0;
	while (ins < rt->run_count && rt->runs[ins].start < run.start)
		ins++;
	if (ins < rt->run_count)
		memmove(&rt->runs[ins + 1], &rt->runs[ins], (rt->run_count - ins) * sizeof(RtStyleRun));
	rt->runs[ins] = run;
	rt->run_count++;
}

void XawRichtextToggleStyle(Widget w, uint8_t flag_bit) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;

	rt->active_flags ^= flag_bit;
	size_t s = 0, e = 0;
	if (rt_target_range(rt, (flag_bit & XAW_RT_HEADING) != 0, &s, &e)) {
		rt_record_undo(rt);
		uint8_t first_fl = rt_style_at(rt, s, NULL, NULL);
		Boolean turn_on = (first_fl & flag_bit) == 0;

		/* Snapshot per-character styles before carving overlapping runs */
		size_t span_len = e - s;
		RtStyleRun *updated = malloc(span_len * sizeof(RtStyleRun));
		if (!updated) return;

		size_t p;
		for (p = s; p < e; p++) {
			uint32_t fg = rt->active_fg, bg = rt->active_bg;
			uint8_t fl = rt_style_at(rt, p, &fg, &bg);
			updated[p - s] = (RtStyleRun) {
				.start = p,
				.len = 1,
				.flags = turn_on ? (uint8_t)(fl | flag_bit) : (uint8_t)(fl & ~flag_bit),
				.fg_rgba = fg,
				.bg_rgba = bg
			};
		}

		rt_carve_run_range(rt, s, e);
		for (p = 0; p < span_len; p++)
			rt_insert_sorted_run(rt, updated[p]);
		free(updated);

		if (turn_on) rt->active_flags |= flag_bit;
		else         rt->active_flags &= (uint8_t)~flag_bit;
		rt_normalize_runs(rt);
		rt->layout_dirty = True;
		rt_ensure_cursor_visible(rw);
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
	size_t s = 0, e = 0;
	if (rt_target_range(rt, False, &s, &e)) {
		rt_record_undo(rt);

		size_t span_len = e - s;
		RtStyleRun *updated = malloc(span_len * sizeof(RtStyleRun));
		if (!updated) return;

		size_t p;
		for (p = s; p < e; p++) {
			uint8_t fl = rt_style_at(rt, p, NULL, NULL);
			updated[p - s] = (RtStyleRun) {
				.start = p,
				.len = 1,
				.flags = fl,
				.fg_rgba = fg_rgba,
				.bg_rgba = bg_rgba
			};
		}

		rt_carve_run_range(rt, s, e);
		for (p = 0; p < span_len; p++)
			rt_insert_sorted_run(rt, updated[p]);
		free(updated);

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

static void rt_record_undo(RichtextPart *rt) {
	if (rt->in_undo_redo) return;
	rt_push_snapshot(&rt->undo_stack, &rt->undo_count, &rt->undo_cap, rt);
	rt_free_undo_entries(rt->redo_stack, rt->redo_count);
	rt->redo_count = 0;
}

void XawRichtextSetAlignment(Widget w, uint8_t align) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	if (align > XAW_RT_ALIGN_JUSTIFY) align = XAW_RT_ALIGN_LEFT;

	rt_record_undo(rt);
	rt_sync_para_aligns(rt);
	rt->active_align = align;

	size_t a = (rt->sel_end > rt->sel_start) ? rt->sel_start : rt->cursor_pos;
	size_t b = (rt->sel_end > rt->sel_start) ? rt->sel_end : rt->cursor_pos;
	size_t p_start = rt_para_index_at(rt, a);
	size_t p_end = rt_para_index_at(rt, b > a ? b - 1 : b);
	size_t p;

	for (p = p_start; p <= p_end && p < rt->para_count; p++)
		rt->para_aligns[p] = align;

	rt->layout_dirty = True;
	rt_ensure_cursor_visible(rw);
	rt_request_redraw(w);
	rt_notify_changed(rw);
}

uint8_t XawRichtextGetAlignment(Widget w) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return XAW_RT_ALIGN_LEFT;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	size_t pi = rt_para_index_at(rt, rt->cursor_pos);
	if (pi < rt->para_count)
		return rt->para_aligns[pi];
	return rt->active_align;
}

/* ============================================================================
 * Markdown & HTML Export
 * ============================================================================ */
typedef struct {
	char *data;
	size_t len;
	size_t cap;
} RtStrBuf;

static void rt_sb_append(RtStrBuf *sb, const char *s, size_t n) {
	if (!sb || !s || n == 0) return;
	if (sb->len + n + 1 > sb->cap) {
		size_t next = sb->cap ? sb->cap * 2 : 256;
		while (next < sb->len + n + 1) next *= 2;
		char *p = realloc(sb->data, next);
		if (!p) return;
		sb->data = p;
		sb->cap = next;
	}
	memcpy(sb->data + sb->len, s, n);
	sb->len += n;
	sb->data[sb->len] = '\0';
}

static void rt_sb_puts(RtStrBuf *sb, const char *s) {
	if (s) rt_sb_append(sb, s, strlen(s));
}

static void rt_sb_putc(RtStrBuf *sb, char c) {
	rt_sb_append(sb, &c, 1);
}

static void rt_sb_html_escaped(RtStrBuf *sb, const char *s, size_t n) {
	size_t i;
	for (i = 0; i < n; i++) {
		switch (s[i]) {
			case '&':  rt_sb_puts(sb, "&amp;");  break;
			case '<':  rt_sb_puts(sb, "&lt;");   break;
			case '>':  rt_sb_puts(sb, "&gt;");   break;
			case '"':  rt_sb_puts(sb, "&quot;"); break;
			default:   rt_sb_putc(sb, s[i]);     break;
		}
	}
}

char *XawRichtextExportMarkdown(Widget w) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return NULL;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	size_t para_idx = 0;
	int num_seq = 0;

	RtStrBuf sb = {0};
	rt_sb_puts(&sb, "");
	if (!rt->text || rt->text_len == 0)
		return sb.data ? sb.data : strdup("");

	size_t pos = 0;
	while (pos < rt->text_len) {
		size_t line_end = pos;
		while (line_end < rt->text_len && rt->text[line_end] != '\n')
			line_end++;

		/* Check if any character on this paragraph carries XAW_RT_HEADING */
		Boolean is_heading = False;
		size_t k;
		for (k = pos; k < line_end; k++) {
			if (rt_style_at(rt, k, NULL, NULL) & XAW_RT_HEADING) {
				is_heading = True;
				break;
			}
		}

		if (is_heading && line_end > pos)
			rt_sb_puts(&sb, "# ");

		uint8_t lt = (para_idx < rt->para_count) ? rt->para_lists[para_idx] : XAW_RT_LIST_NONE;
		if (lt == XAW_RT_LIST_BULLET) {
			num_seq = 0;
			rt_sb_puts(&sb, "- ");
		} else if (lt == XAW_RT_LIST_NUMBERED) {
			char nbuf[24];
			num_seq++;
			snprintf(nbuf, sizeof(nbuf), "%d. ", num_seq);
			rt_sb_puts(&sb, nbuf);
		} else {
			num_seq = 0;
		}

		size_t p = pos;
		while (p < line_end) {
			uint8_t fl = rt_style_at(rt, p, NULL, NULL);
			size_t run_end = p + 1;
			while (run_end < line_end && rt_style_at(rt, run_end, NULL, NULL) == fl)
				run_end++;

			if (fl & XAW_RT_MONO)      rt_sb_putc(&sb, '`');
			if (fl & XAW_RT_STRIKE)    rt_sb_puts(&sb, "~~");
			if (fl & XAW_RT_BOLD)      rt_sb_puts(&sb, "**");
			if (fl & XAW_RT_ITALIC)    rt_sb_putc(&sb, '*');
			if (fl & XAW_RT_UNDERLINE) rt_sb_puts(&sb, "<u>");

			rt_sb_append(&sb, rt->text + p, run_end - p);

			if (fl & XAW_RT_UNDERLINE) rt_sb_puts(&sb, "</u>");
			if (fl & XAW_RT_ITALIC)    rt_sb_putc(&sb, '*');
			if (fl & XAW_RT_BOLD)      rt_sb_puts(&sb, "**");
			if (fl & XAW_RT_STRIKE)    rt_sb_puts(&sb, "~~");
			if (fl & XAW_RT_MONO)      rt_sb_putc(&sb, '`');

			p = run_end;
		}

		if (line_end < rt->text_len && rt->text[line_end] == '\n') {
			rt_sb_putc(&sb, '\n');
			pos = line_end + 1;
			para_idx++;
		} else {
			break;
		}
	}

	return sb.data ? sb.data : strdup("");
}

char *XawRichtextExportHTML(Widget w) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return NULL;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;

	RtStrBuf sb = {0};
	rt_sb_puts(&sb, "");
	if (!rt->text || rt->text_len == 0)
		return sb.data ? sb.data : strdup("");

	rt_sync_para_aligns(rt);
	size_t pos = 0;
	size_t para_idx = 0;

	while (pos <= rt->text_len) {
		size_t line_end = pos;
		while (line_end < rt->text_len && rt->text[line_end] != '\n')
			line_end++;

		Boolean is_heading = False;
		uint8_t open_list = XAW_RT_LIST_NONE;
		size_t k;
		for (k = pos; k < line_end; k++) {
			if (rt_style_at(rt, k, NULL, NULL) & XAW_RT_HEADING) {
				is_heading = True;
				break;
			}
		}

		uint8_t align = (para_idx < rt->para_count) ? rt->para_aligns[para_idx] : XAW_RT_ALIGN_LEFT;
		uint8_t lt = (para_idx < rt->para_count) ? rt->para_lists[para_idx] : XAW_RT_LIST_NONE;
		const char *tag = (lt != XAW_RT_LIST_NONE) ? "li" : (is_heading ? "h1" : "p");
		rt_sb_putc(&sb, '<');
		rt_sb_puts(&sb, tag);
		if (align == XAW_RT_ALIGN_CENTER)
			rt_sb_puts(&sb, " style=\"text-align:center\"");
		else if (align == XAW_RT_ALIGN_RIGHT)
			rt_sb_puts(&sb, " style=\"text-align:right\"");
		else if (align == XAW_RT_ALIGN_JUSTIFY)
			rt_sb_puts(&sb, " style=\"text-align:justify\"");
		rt_sb_putc(&sb, '>');

		if (line_end == pos) {
			rt_sb_puts(&sb, "<br>");
		} else {
			size_t p = pos;
			while (p < line_end) {
				uint32_t fg = rt->active_fg, bg = 0;
				uint8_t fl = rt_style_at(rt, p, &fg, &bg);
				size_t run_end = p + 1;
				while (run_end < line_end) {
					uint32_t nfg = rt->active_fg, nbg = 0;
					uint8_t nfl = rt_style_at(rt, run_end, &nfg, &nbg);
					if (nfl != fl || nfg != fg || nbg != bg) break;
					run_end++;
				}

				Boolean has_color = (fg != 0 && fg != 0x0F172AFF);
				if (has_color) {
					char style_attr[64];
					snprintf(style_attr, sizeof(style_attr), "<span style=\"color:#%06X\">",
						(unsigned int)((fg >> 8) & 0xFFFFFFU));
					rt_sb_puts(&sb, style_attr);
				}
				if (fl & XAW_RT_MONO)      rt_sb_puts(&sb, "<code>");
				if (fl & XAW_RT_BOLD)      rt_sb_puts(&sb, "<strong>");
				if (fl & XAW_RT_ITALIC)    rt_sb_puts(&sb, "<em>");
				if (fl & XAW_RT_UNDERLINE) rt_sb_puts(&sb, "<u>");
				if (fl & XAW_RT_STRIKE)    rt_sb_puts(&sb, "<s>");

				rt_sb_html_escaped(&sb, rt->text + p, run_end - p);

				if (fl & XAW_RT_STRIKE)    rt_sb_puts(&sb, "</s>");
				if (fl & XAW_RT_UNDERLINE) rt_sb_puts(&sb, "</u>");
				if (fl & XAW_RT_ITALIC)    rt_sb_puts(&sb, "</em>");
				if (fl & XAW_RT_BOLD)      rt_sb_puts(&sb, "</strong>");
				if (fl & XAW_RT_MONO)      rt_sb_puts(&sb, "</code>");
				if (has_color)             rt_sb_puts(&sb, "</span>");

				p = run_end;
			}
		}

		rt_sb_puts(&sb, "</");
		rt_sb_puts(&sb, tag);
		rt_sb_puts(&sb, ">\n");

		if (line_end < rt->text_len && rt->text[line_end] == '\n') {
			pos = line_end + 1;
			para_idx++;
		} else {
			break;
		}
	}

	return sb.data ? sb.data : strdup("");
}

/* ============================================================================
 * Markdown & HTML Import
 * ============================================================================ */
static void rt_import_append_span(RichtextWidget rw, const char *s, size_t len,
	uint8_t flags, uint32_t fg_rgba) {
	if (!s || len == 0) return;
	char *tmp = malloc(len + 1);
	if (!tmp) return;
	memcpy(tmp, s, len);
	tmp[len] = '\0';
	XawRichtextAppendSpan((Widget)rw, tmp, flags, fg_rgba, 0);
	free(tmp);
}

static void rt_import_set_para_align(RichtextPart *rt, size_t para_idx, uint8_t align) {
	if (para_idx >= rt->para_cap) {
		size_t new_cap = para_idx + 16;
		uint8_t *p = realloc(rt->para_aligns, new_cap);
		if (!p) return;
		rt->para_aligns = p;
		rt->para_cap = new_cap;
	}
	while (rt->para_count <= para_idx)
		rt->para_aligns[rt->para_count++] = XAW_RT_ALIGN_LEFT;
	rt->para_aligns[para_idx] = align;
}

void XawRichtextSetMarkdown(Widget w, const char *md) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;

	rt_record_undo(rt);
	XawRichtextClear(w);
	rt->para_count = 0;
	rt_sync_para_aligns(rt);
	if (!md || !*md) return;

	const char *p = md;
	uint32_t default_fg = 0x0F172AFF;

	while (*p) {
		const char *line_end = p;
		while (*line_end && *line_end != '\n' && *line_end != '\r')
			line_end++;

		uint8_t line_flags = XAW_RT_NORMAL;
		const char *cur = p;
		size_t para_idx = 0;

		/* Heading prefix (# .. ######) */
		if (cur < line_end && *cur == '#') {
			const char *h = cur;
			while (h < line_end && *h == '#') h++;
			if (h < line_end && (*h == ' ' || *h == '\t')) {
				line_flags |= XAW_RT_HEADING;
				cur = h + 1;
			}

			if (cur + 1 < line_end && (*cur == '-' || *cur == '*') &&
				(cur[1] == ' ' || cur[1] == '\t') && !(cur[0] == '*' && cur[1] == '*')) {
				rt_sync_para_aligns(rt);
				if (para_idx < rt->para_count)
					rt->para_lists[para_idx] = XAW_RT_LIST_BULLET;
				cur += 2;
			} else {
				const char *d = cur;
				while (d < line_end && isdigit((unsigned char)*d)) d++;
				if (d > cur && d + 1 < line_end && *d == '.' && (d[1] == ' ' || d[1] == '\t')) {
					rt_sync_para_aligns(rt);
					if (para_idx < rt->para_count)
						rt->para_lists[para_idx] = XAW_RT_LIST_NUMBERED;
					cur = d + 2;
				}
			}
		}

		/* Parse inline Markdown tokens (**bold**, *italic*, ~~strike~~, `code`, <u>underline</u>) */
		uint8_t cur_flags = line_flags;
		const char *seg_start = cur;

		while (cur < line_end) {
			if (cur + 1 < line_end && cur[0] == '*' && cur[1] == '*') {
				rt_import_append_span(rw, seg_start, (size_t)(cur - seg_start), cur_flags, default_fg);
				cur_flags ^= XAW_RT_BOLD;
				cur += 2;
				seg_start = cur;
			} else if (cur + 1 < line_end && cur[0] == '~' && cur[1] == '~') {
				rt_import_append_span(rw, seg_start, (size_t)(cur - seg_start), cur_flags, default_fg);
				cur_flags ^= XAW_RT_STRIKE;
				cur += 2;
				seg_start = cur;
			} else if (*cur == '*') {
				rt_import_append_span(rw, seg_start, (size_t)(cur - seg_start), cur_flags, default_fg);
				cur_flags ^= XAW_RT_ITALIC;
				cur += 1;
				seg_start = cur;
			} else if (*cur == '`') {
				rt_import_append_span(rw, seg_start, (size_t)(cur - seg_start), cur_flags, default_fg);
				cur_flags ^= XAW_RT_MONO;
				cur += 1;
				seg_start = cur;
			} else if (cur + 2 < line_end && strncasecmp(cur, "<u>", 3) == 0) {
				rt_import_append_span(rw, seg_start, (size_t)(cur - seg_start), cur_flags, default_fg);
				cur_flags |= XAW_RT_UNDERLINE;
				cur += 3;
				seg_start = cur;
			} else if (cur + 3 < line_end && strncasecmp(cur, "</u>", 4) == 0) {
				rt_import_append_span(rw, seg_start, (size_t)(cur - seg_start), cur_flags, default_fg);
				cur_flags &= (uint8_t)~XAW_RT_UNDERLINE;
				cur += 4;
				seg_start = cur;
			} else {
				cur++;
			}
		}
		rt_import_append_span(rw, seg_start, (size_t)(line_end - seg_start), cur_flags, default_fg);

		p = line_end;
		if (*p == '\r') p++;
		if (*p == '\n') {
			XawRichtextAppendSpan(w, "\n", XAW_RT_NORMAL, default_fg, 0);
			p++;
		}
	}

	rt_sync_para_aligns(rt);
	rt->active_flags = XAW_RT_NORMAL;
	rt->active_fg = default_fg;
	rt->layout_dirty = True;
	rt_ensure_cursor_visible(rw);
	rt_request_redraw(w);
	rt_notify_changed(rw);
}

static uint32_t rt_parse_html_color(const char *tag_start, const char *tag_end, uint32_t fallback) {
	const char *p = tag_start;
	while (p < tag_end) {
		if (strncasecmp(p, "color:", 6) == 0) {
			p += 6;
			while (p < tag_end && isspace((unsigned char)*p)) p++;
			if (p < tag_end && *p == '#') {
				p++;
				char hex[7] = {0};
				int n = 0;
				while (p + n < tag_end && n < 6 && isxdigit((unsigned char)p[n])) {
					hex[n] = p[n];
					n++;
				}
				if (n == 6) {
					uint32_t rgb = (uint32_t)strtoul(hex, NULL, 16);
					return (rgb << 8) | 0xFFU;
				}
			}
		}
		p++;
	}
	return fallback;
}

static uint8_t rt_parse_html_align(const char *tag_start, const char *tag_end) {
	size_t len = (size_t)(tag_end - tag_start);
	char *buf = malloc(len + 1);
	if (!buf) return XAW_RT_ALIGN_LEFT;
	size_t i;
	for (i = 0; i < len; i++)
		buf[i] = (char)tolower((unsigned char)tag_start[i]);
	buf[len] = '\0';

	uint8_t align = XAW_RT_ALIGN_LEFT;
	if (strstr(buf, "text-align:center") || strstr(buf, "text-align: center"))
		align = XAW_RT_ALIGN_CENTER;
	else if (strstr(buf, "text-align:right") || strstr(buf, "text-align: right"))
		align = XAW_RT_ALIGN_RIGHT;
	else if (strstr(buf, "text-align:justify") || strstr(buf, "text-align: justify"))
		align = XAW_RT_ALIGN_JUSTIFY;
	free(buf);
	return align;
}

void XawRichtextSetHTML(Widget w, const char *html) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;

	rt_record_undo(rt);
	XawRichtextClear(w);
	rt->para_count = 0;
	rt_sync_para_aligns(rt);
	if (!html || !*html) return;

	uint32_t default_fg = 0x0F172AFF;
	uint32_t cur_fg = default_fg;
	uint8_t cur_flags = XAW_RT_NORMAL;
	size_t para_idx = 0;
	Boolean in_block = False;
	uint8_t html_list_mode = XAW_RT_LIST_NONE;

	const char *p = html;
	while (*p) {
		if (*p == '<') {
			const char *gt = strchr(p, '>');
			if (!gt) {
				rt_import_append_span(rw, p, strlen(p), cur_flags, cur_fg);
				break;
			}
			const char *t = p + 1;
			while (t < gt && isspace((unsigned char)*t)) t++;
			Boolean closing = False;
			if (t < gt && *t == '/') {
				closing = True;
				t++;
				while (t < gt && isspace((unsigned char)*t)) t++;
			}

			char tag_name[24] = {0};
			int tn = 0;
			while (t + tn < gt && tn < 23 && isalnum((unsigned char)t[tn])) {
				tag_name[tn] = (char)tolower((unsigned char)t[tn]);
				tn++;
			}

			if (strcmp(tag_name, "p") == 0 || strcmp(tag_name, "div") == 0
				|| strcmp(tag_name, "li") == 0 || (tag_name[0] == 'h' && tag_name[1] >= '1'
					&& tag_name[1] <= '6' && tag_name[2] == '\0')) {
				Boolean is_h = (tag_name[0] == 'h');
				if (strcmp(tag_name, "li") == 0) {
					rt_sync_para_aligns(rt);
					if (para_idx < rt->para_count)
						rt->para_lists[para_idx] = html_list_mode;
				}

				if (!closing) {
					if (in_block) {
						XawRichtextAppendSpan(w, "\n", XAW_RT_NORMAL, default_fg, 0);
						para_idx++;
					}
					in_block = True;
					rt_import_set_para_align(rt, para_idx, rt_parse_html_align(t, gt));
					if (is_h) cur_flags |= XAW_RT_HEADING;
				} else {
					if (is_h) cur_flags &= (uint8_t)~XAW_RT_HEADING;
					const char *after = gt + 1;
					while (*after == '\r' || *after == '\n') after++;
					if (*after != '\0') {
						XawRichtextAppendSpan(w, "\n", XAW_RT_NORMAL, default_fg, 0);
						para_idx++;
					}
					in_block = False;
				}
			} else if (strcmp(tag_name, "br") == 0) {
				/* Skip redundant <br> inside an empty <p><br></p> block */
				const char *after = gt + 1;
				while (isspace((unsigned char)*after)) after++;
				if (strncasecmp(after, "</p>", 4) != 0 && strncasecmp(after, "</h", 3) != 0) {
					XawRichtextAppendSpan(w, "\n", XAW_RT_NORMAL, default_fg, 0);
					para_idx++;
				}
			} else if (strcmp(tag_name, "ul") == 0 || strcmp(tag_name, "/ul") == 0) {
				html_list_mode = closing ? XAW_RT_LIST_NONE : XAW_RT_LIST_BULLET;
			} else if (strcmp(tag_name, "ol") == 0 || strcmp(tag_name, "/ol") == 0) {
				html_list_mode = closing ? XAW_RT_LIST_NONE : XAW_RT_LIST_NUMBERED;
			} else if (strcmp(tag_name, "strong") == 0 || strcmp(tag_name, "b") == 0) {
				if (!closing) cur_flags |= XAW_RT_BOLD;
				else          cur_flags &= (uint8_t)~XAW_RT_BOLD;
			} else if (strcmp(tag_name, "em") == 0 || strcmp(tag_name, "i") == 0) {
				if (!closing) cur_flags |= XAW_RT_ITALIC;
				else          cur_flags &= (uint8_t)~XAW_RT_ITALIC;
			} else if (strcmp(tag_name, "u") == 0) {
				if (!closing) cur_flags |= XAW_RT_UNDERLINE;
				else          cur_flags &= (uint8_t)~XAW_RT_UNDERLINE;
			} else if (strcmp(tag_name, "s") == 0 || strcmp(tag_name, "strike") == 0 || strcmp(tag_name, "del") == 0) {
				if (!closing) cur_flags |= XAW_RT_STRIKE;
				else          cur_flags &= (uint8_t)~XAW_RT_STRIKE;
			} else if (strcmp(tag_name, "code") == 0 || strcmp(tag_name, "pre") == 0) {
				if (!closing) cur_flags |= XAW_RT_MONO;
				else          cur_flags &= (uint8_t)~XAW_RT_MONO;
			} else if (strcmp(tag_name, "span") == 0) {
				if (!closing) cur_fg = rt_parse_html_color(t, gt, cur_fg);
				else          cur_fg = default_fg;
			}

			p = gt + 1;
			while (*p == '\r' || *p == '\n') p++;
		} else if (*p == '&') {
			char ch = 0;
			size_t adv = 0;
			if (strncmp(p, "&amp;", 5) == 0) { ch = '&';  adv = 5; } else if (strncmp(p, "&lt;", 4) == 0) { ch = '<';  adv = 4; } else if (strncmp(p, "&gt;", 4) == 0) { ch = '>';  adv = 4; } else if (strncmp(p, "&quot;", 6) == 0) { ch = '"';  adv = 6; } else if (strncmp(p, "&apos;", 6) == 0) { ch = '\''; adv = 6; } else if (strncmp(p, "&nbsp;", 6) == 0) { ch = ' ';  adv = 6; }

			if (adv > 0) {
				rt_import_append_span(rw, &ch, 1, cur_flags, cur_fg);
				p += adv;
			} else {
				rt_import_append_span(rw, p, 1, cur_flags, cur_fg);
				p++;
			}
		} else {
			const char *text_end = p;
			while (*text_end && *text_end != '<' && *text_end != '&' &&
				*text_end != '\r' && *text_end != '\n') {
				text_end++;
			}
			if (text_end > p) {
				rt_import_append_span(rw, p, (size_t)(text_end - p), cur_flags, cur_fg);
				p = text_end;
			} else {
				p++;
			}
		}
	}

	rt_sync_para_aligns(rt);
	rt->active_flags = XAW_RT_NORMAL;
	rt->active_fg = default_fg;
	rt->active_align = rt->para_count > 0 ? rt->para_aligns[0] : XAW_RT_ALIGN_LEFT;
	rt->layout_dirty = True;
	rt_ensure_cursor_visible(rw);
	rt_request_redraw(w);
	rt_notify_changed(rw);
}

void XawRichtextToggleList(Widget w, uint8_t list_type) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;

	rt_record_undo(rt);
	rt_sync_para_aligns(rt);

	size_t a = (rt->sel_end > rt->sel_start) ? rt->sel_start : rt->cursor_pos;
	size_t b = (rt->sel_end > rt->sel_start) ? rt->sel_end : rt->cursor_pos;
	size_t p_start = rt_para_index_at(rt, a);
	size_t p_end = rt_para_index_at(rt, b > a ? b - 1 : b);

	Boolean all_already = True;
	size_t p;
	for (p = p_start; p <= p_end && p < rt->para_count; p++) {
		if (rt->para_lists[p] != list_type) {
			all_already = False;
			break;
		}
	}

	uint8_t next_type = all_already ? XAW_RT_LIST_NONE : list_type;
	for (p = p_start; p <= p_end && p < rt->para_count; p++)
		rt->para_lists[p] = next_type;

	rt->layout_dirty = True;
	rt_ensure_cursor_visible(rw);
	rt_request_redraw(w);
	rt_notify_changed(rw);
}

uint8_t XawRichtextGetList(Widget w) {
	if (!w || !XtIsSubclass(w, richtextWidgetClass)) return XAW_RT_LIST_NONE;
	RichtextWidget rw = (RichtextWidget)w;
	RichtextPart *rt = &rw->richtext;
	size_t pi = rt_para_index_at(rt, rt->cursor_pos);
	if (pi < rt->para_count)
		return rt->para_lists[pi];
	return XAW_RT_LIST_NONE;
}
