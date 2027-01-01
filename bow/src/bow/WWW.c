/*
 * WWW.c
 */

#include <stdio.h>

#include "common.h"
#include "../../../src/athenaP.h"

#include <X11/keysym.h>
#include "../../../src/Xaw95/TraversalP.h"

#include "WWWP.h"
#include "Geom.h"

#define WMethod(x) ((x) != NULL ? (x):10)

/* Guard flag to suppress WWWResize when expanding document size inside Viewport */
static Boolean in_draw_size = False;

static void WWWPressAction(Widget, XEvent *, String *, Cardinal *);
static void WWWDragAction(Widget, XEvent *, String *, Cardinal *);
static void WWWReleaseAction(Widget, XEvent *, String *, Cardinal *);
static void WWWCopyAction(Widget, XEvent *, String *, Cardinal *);
static void WWWPasteAction(Widget, XEvent *, String *, Cardinal *);
static void WWWPastePrimaryAction(Widget, XEvent *, String *, Cardinal *);
static void WWWSelectAllAction(Widget, XEvent *, String *, Cardinal *);

/*
 * Action prototypes
 */
static void WWWMotionAction(Widget, XEvent *, String *, Cardinal *);
static void WWWSelectAction(Widget, XEvent *, String *, Cardinal *);
static void WWWExposeAction(Widget, XEvent *, String *, Cardinal *);
static void WWWPageUpAction(Widget, XEvent *, String *, Cardinal *);
static void WWWPageDownAction(Widget, XEvent *, String *, Cardinal *);
static void WWWPageLeftAction(Widget, XEvent *, String *, Cardinal *);
static void WWWPageRightAction(Widget, XEvent *, String *, Cardinal *);
static void WWWScrollHomeAction(Widget, XEvent *, String *, Cardinal *);
static void WWWScrollEndAction(Widget, XEvent *, String *, Cardinal *);
static void WWWScrollUpAction(Widget, XEvent *, String *, Cardinal *);
static void WWWScrollDownAction(Widget, XEvent *, String *, Cardinal *);
static void WWWScrollLeftAction(Widget, XEvent *, String *, Cardinal *);
static void WWWScrollRightAction(Widget, XEvent *, String *, Cardinal *);
static void WWWWheelAction(Widget, XEvent *, String *, Cardinal *);

static char defaultTranslations[] =
"<Btn1Down>:     press() \n\
 <Btn1Motion>:   drag() \n\
 <Btn1Up>:       release() \n\
 <Btn2Up>:       paste_primary() \n\
 <Btn3Up>:       select() \n\
 <Expose>:       expose() \n\
 <Motion>:       motion() \n\
 Ctrl<Key>c:     copy() \n\
 Ctrl<Key>C:     copy() \n\
 Ctrl<Key>v:     paste() \n\
 Ctrl<Key>V:     paste() \n\
 Ctrl<Key>a:     select_all() \n\
 Ctrl<Key>A:     select_all() \n\
 :<BtnDown>: 	wheel()\n\
 :<Key>BackSpace: page_up()\n\
 :<Key>Page_Up: page_up()\n\
 :<Key>KP_Page_Up: page_up()\n\
 :<Key>space: page_down()\n\
 :<Key>Page_Down: page_down()\n\
 :<Key>KP_Page_Down: page_down()\n\
 :s<Key>Up: page_up()\n\
 :s<Key>KP_Up: page_up()\n\
 :s<Key>Down: page_down()\n\
 :s<Key>KP_Down: page_down()\n\
 :s<Key>Left: page_left()\n\
 :s<Key>KP_Left: page_left()\n\
 :s<Key>Right: page_right()\n\
 :s<Key>KP_Right: page_right()\n\
 :<Key>Up: scroll_up()\n\
 :<Key>KP_Up: scroll_up()\n\
 :<Key>Down: scroll_down()\n\
 :<Key>KP_Down: scroll_down()\n\
 :<Key>Left: scroll_left()\n\
 :<Key>KP_Left: scroll_left()\n\
 :<Key>Right: scroll_right()\n\
 :<Key>KP_Right: scroll_right()\n\
 :<Key>Home: scroll_home()\n\
 :<Key>KP_Home: scroll_home()\n\
 :<Key>End: scroll_end()\n\
 :<Key>KP_End: scroll_end()\n\
";

static XtActionsRec actionsList[] =
{
  {"expose",        WWWExposeAction},
  {"press",         WWWPressAction},
  {"drag",          WWWDragAction},
  {"release",       WWWReleaseAction},
  {"select",        WWWSelectAction},
  {"motion",        WWWMotionAction},
  {"copy",          WWWCopyAction},
  {"paste",         WWWPasteAction},
  {"paste_primary", WWWPastePrimaryAction},
  {"select_all",    WWWSelectAllAction},
  {"wheel", 		WWWWheelAction},
  {"page_up",       WWWPageUpAction},
  {"page_down",     WWWPageDownAction},
  {"page_left",     WWWPageLeftAction},
  {"page_right",    WWWPageRightAction},
  {"scroll_up",     WWWScrollUpAction},
  {"scroll_down",   WWWScrollDownAction},
  {"scroll_left",   WWWScrollLeftAction},
  {"scroll_right",  WWWScrollRightAction},
  {"scroll_home",   WWWScrollHomeAction},
  {"scroll_end",    WWWScrollEndAction},
};

#define offset(field) XtOffsetOf(WWWRec, www.field)
static XtResource resources[] =
{
  {XtNbackground, XtCBackground, XtRPixel, sizeof(Pixel),
	offset(background), XtRString, XtDefaultBackground},

  {XtNforeground, XtCForeground, XtRPixel, sizeof(Pixel),
	offset(foreground), XtRString, XtDefaultForeground},
};
#undef offset

static void WWWInitialize(Widget, Widget, ArgList, Cardinal *);
void WWWResize(Widget);
static void WWWRealize(Widget, XtValueMask *,
	XSetWindowAttributes *);
static Boolean WWWSetValues(Widget, Widget, Widget,
	ArgList, Cardinal *);
static XtGeometryResult WWWGeometryManager(Widget,
	XtWidgetGeometry *,
	XtWidgetGeometry *);
static XtGeometryResult WWWPreferredGeometry(Widget,
	XtWidgetGeometry *,
	XtWidgetGeometry *);

static void WWWGetValuesHook(Widget, ArgList, Cardinal *);

static Dimension FixDim(unsigned int);

/* Scrollbar handling functions (retained for API/callback compatibility) */
static void RedrawThumbs(WWWWidget);
static void ScrollUpDownProc(Widget, XtPointer, XtPointer);
static void ThumbProc(Widget, XtPointer, XtPointer);

WWWClassRec wwwClassRec =
{
  { /* core_class fields */
		/* superclass         */    (WidgetClass)&compositeClassRec,
		/* class_name         */    "WWW",
		/* widget_size        */    sizeof(WWWRec),
		/* class_initialize   */    NULL,
		/* class_part_init    */    NULL,
		/* class_inited       */    FALSE,
		/* initialize         */    WWWInitialize,
		/* initialize_hook    */    NULL,
		/* realize            */    WWWRealize,
		/* actions            */    NULL,
		/* num_actions        */    0,
		/* resources          */    resources,
		/* num_resources      */    XtNumber(resources),
		/* xrm_class          */    NULLQUARK,
		/* compress_motion    */    FALSE,
		/* compress_exposure  */    FALSE,
		/* compress_enterleave*/    FALSE,
		/* visible_interest   */    FALSE,
		/* destroy            */    NULL,
		/* resize             */    WWWResize,
		/* expose             */    NULL,
		/* set_values         */    WWWSetValues,
		/* set_values_hook    */    NULL,
		/* set_values_almost  */    XtInheritSetValuesAlmost,
		/* get_values_hook    */    WWWGetValuesHook,
		/* accept_focus       */    XawAcceptFocus,
		/* version            */    XtVersion,
		/* callback_private   */    NULL,
		/* tm_table           */    NULL,
		/* query_geometry     */	WWWPreferredGeometry,
		/* display_accelerator*/	XtInheritDisplayAccelerator,
		/* extension          */	NULL
	  },
	  { /* composite_class fields */
		  /* geometry_manager   */   WWWGeometryManager,
		  /* change_managed     */   NULL,
		  /* insert_child       */   XtInheritInsertChild,
		  /* delete_child       */   XtInheritDeleteChild,
		  /* extension          */   NULL
		},
		{ /* www_class fields */
		  NULL,
		}
};

WidgetClass wwwWidgetClass = (WidgetClass)&wwwClassRec;

static Widget WWWGetShell(Widget w) {
	while (w && !XtIsShell(w))
		w = XtParent(w);
	return w;
}

/*
 * WWWGetValuesHook
 */
static void WWWGetValuesHook(Widget w, ArgList args, Cardinal *num_args) {
	WWWWidget rw = (WWWWidget)w;
	int i;

	for (i = 0; i < *num_args; i++) {
		if (strcmp(args[i].name, XtNbackground) == 0) {
			*((Pixel *)args[i].value) = rw->www.background;
		}
		if (strcmp(args[i].name, XtNforeground) == 0) {
			*((Pixel *)args[i].value) = rw->www.foreground;
		}
	}
}

/*
 * WWWResize
 */
void WWWResize(Widget w) {
	WWWWidget rw;

	if (XtClass(w) != wwwWidgetClass) return;
	if (in_draw_size) return;

	rw = (WWWWidget)w;
	if (rw->www.resize_callback != NULL) {
		(rw->www.resize_callback)(w, rw->www.resize_closure, NULL);
	}
}

/*
 * WWWRealize
 */
static void WWWRealize(Widget w, XtValueMask *valueMask, XSetWindowAttributes *attributes) {
	(*wwwWidgetClass->core_class.superclass->core_class.realize)
		(w, valueMask, attributes);
}

static XtGeometryResult WWWPreferredGeometry(Widget w, XtWidgetGeometry *con, XtWidgetGeometry *reply) {
	WWWWidget rw = (WWWWidget)w;

	XtResizeWidget(rw->www.clip, con->width > 0 ? con->width : 100,
		con->height > 0 ? con->height : 100, 0);

	return(XtGeometryYes);
}

/*
 * WWWGeometryManager
 */
static XtGeometryResult WWWGeometryManager(Widget w, XtWidgetGeometry *request, XtWidgetGeometry *reply) {
	return(XtGeometryNo);
}

/*
 * WWWSetValues
 */
Boolean WWWSetValues(Widget c, Widget r, Widget n, ArgList args, Cardinal *count) {
	return(False);
}

static void RedrawThumbs(WWWWidget rw) {
	Widget child = rw->www.child;
	Widget clip = rw->www.clip;
	Dimension length, total;
	Position top;

	if (!rw->www.use_scroll) return;

	if (rw->www.horiz_bar != (Widget)NULL) {
		top = -(child->core.x);
		length = clip->core.width;
		total = child->core.width;

		XawScrollbarSetThumb(rw->www.horiz_bar,
			(float)top / (float)total,
			(float)length / (float)total);
	}

	if (rw->www.vert_bar != (Widget)NULL) {
		top = -(child->core.y);
		length = clip->core.height;
		total = child->core.height;

		XawScrollbarSetThumb(rw->www.vert_bar,
			(float)top / (float)total,
			(float)length / (float)total);
	}
}

/*
 * WWWMoveChild
 * Delegates scrolling to the parent Xaw95 Viewport widget when internal
 * scrollbars are disabled, preventing double scrollbars.
 */
void WWWMoveChild(Widget w, int x, int y) {
	WWWWidget rw = (WWWWidget)w;
	Widget parent = XtParent(w);
	register Widget child = rw->www.child;
	register Widget clip = rw->www.clip;

	Widget vp = XtParent(w);
	if (!rw->www.use_scroll && vp != NULL && XtIsSubclass(vp, viewportWidgetClass)) {
		XawViewportSetCoordinates(vp, (Position)(-x), (Position)(-y));
		return;
	}

	if (-x + (int)clip->core.width > (int)child->core.width) {
		x = -(child->core.width - clip->core.width);
	}

	if (-y + (int)clip->core.height > (int)child->core.height) {
		y = -(child->core.height - clip->core.height);
	}

	if (x >= 0) x = 0;
	if (y >= 0) y = 0;

	/* Mmmm hairy cast */
	XtMoveWidget(child, (Position)x, (Position)y);

	RedrawThumbs(rw);
}

static void ScrollUpDownProc(Widget widget, XtPointer closure, XtPointer call_data) {
	WWWWidget rw = (WWWWidget)XtParent(widget);
	register Widget child = rw->www.child;
	int pix = (__intptr_t)call_data;
	Position x, y;

	if (child == NULL) return;  /* no child to scroll. */

	x = child->core.x - ((widget == rw->www.horiz_bar) ? pix : 0);
	y = child->core.y - ((widget == rw->www.vert_bar) ? pix : 0);
	WWWMoveChild((Widget)rw, (int)x, (int)y);
}

static void ThumbProc(Widget widget, XtPointer closure, XtPointer call_data) {
	WWWWidget rw = (WWWWidget)XtParent(widget);
	register Widget child = rw->www.child;
	Position x, y;
	float *percent = (float *)call_data;

	if (child == NULL) return;  /* no child to scroll. */

	if (widget == rw->www.horiz_bar) x = -(int)(*percent * child->core.width);
	else x = child->core.x;

	if (widget == rw->www.vert_bar) y = -(int)(*percent * child->core.height);
	else y = child->core.y;

	WWWMoveChild((Widget)rw, (int)x, (int)y);
}

static void WWWFocusOnMapEH(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	(void)client; (void)cont;
	if (ev->type == MapNotify || ev->type == EnterNotify) {
		Widget shell = WWWGetShell(w);
		if (shell)
			XtSetKeyboardFocus(shell, w);
		if (XtIsRealized(w))
			XSetInputFocus(XtDisplay(w), XtWindow(w), RevertToParent, CurrentTime);
	}
}

/*
 * WWWInitialize
 */
static void WWWInitialize(Widget r, Widget n, ArgList args, Cardinal *count) {
	WWWWidget new = (WWWWidget)n;

	/*
	 * Avoid zero.
	 */
	if (new->core.width < 5) new->core.width = 5;
	if (new->core.height < 5) new->core.height = 5;

	new->www.use_scroll = false;

	new->www.resize_closure = NULL;
	new->www.resize_callback = NULL;
	new->www.motion_callback = NULL;
	new->www.motion_closure = NULL;
	new->www.select_callback = NULL;
	new->www.select_closure = NULL;
	new->www.expose_callback = NULL;
	new->www.expose_closure = NULL;

	new->www.selecting = False;
	new->www.has_selection = False;
	new->www.sel_start_x = 0;
	new->www.sel_start_y = 0;
	new->www.sel_end_x = 0;
	new->www.sel_end_y = 0;
	new->www.selected_text = NULL;
	new->www.clipboard_atom = XInternAtom(XtDisplay(n), "CLIPBOARD", False);
	new->www.get_text_callback = NULL;
	new->www.get_text_closure = NULL;
	new->www.paste_callback = NULL;
	new->www.paste_closure = NULL;

	/*
	 * Keep internal scrollbars unmapped so the enclosing Xaw95 Viewport
	 * exclusively owns and renders the scrollbars on the right/bottom.
	 */
	new->www.vert_bar = XtVaCreateWidget("vert_bar",
		scrollbarWidgetClass, n,
		XtNmappedWhenManaged, False,
		NULL);
	XtManageChild(new->www.vert_bar);

	XtAddCallback(new->www.vert_bar, XtNscrollProc,
		ScrollUpDownProc, (XtPointer)new);
	XtAddCallback(new->www.vert_bar, XtNjumpProc,
		ThumbProc, (XtPointer)new);

	new->www.horiz_bar = XtVaCreateWidget("horiz_bar",
		scrollbarWidgetClass, n,
		XtNmappedWhenManaged, False,
		NULL);
	XtManageChild(new->www.horiz_bar);

	XtAddCallback(new->www.horiz_bar, XtNscrollProc,
		ScrollUpDownProc, (XtPointer)new);
	XtAddCallback(new->www.horiz_bar, XtNjumpProc,
		ThumbProc, (XtPointer)new);

	new->www.clip = XtVaCreateWidget("clip",
		geomWidgetClass, n,
		XtNwidth, new->core.width,
		XtNheight, new->core.height,
		XtNborderWidth, 0,
		NULL);
	XtManageChild(new->www.clip);

	new->www.child = XtVaCreateWidget("child",
		geomWidgetClass, new->www.clip,
		XtNwidth, new->www.clip->core.width,
		XtNheight, new->www.clip->core.height,
		XtNborderWidth, 0,
		NULL);
	XtManageChild(new->www.child);

	static Boolean actions_added = False;
	if (!actions_added) {
		XtAppAddActions(XtWidgetToApplicationContext(n),
			actionsList, XtNumber(actionsList));
		actions_added = True;
	}

	XawFocusInstall(new->www.child, False);
	XtAddEventHandler(new->www.child, StructureNotifyMask | EnterWindowMask, False,
		WWWFocusOnMapEH, NULL);
	XtOverrideTranslations(new->www.child, XtParseTranslationTable(defaultTranslations));
}

/*
 * FixDim
 */
static Dimension FixDim(unsigned int d) {
	if (d > 0x7ffd) return(0x7ffd);
	return((Dimension)d);
}

/*
 * WWWGetDrawWidget
 */
Widget WWWGetDrawWidget(Widget w) {
	WWWWidget rw = (WWWWidget)w;
	return(rw->www.child);
}

/*
 * WWWGetSize
 */
int WWWGetDrawSize(Widget w, unsigned int *width, unsigned int *height) {
	WWWWidget rw = (WWWWidget)w;

	*width = (unsigned int)rw->www.child->core.width;
	*height = (unsigned int)rw->www.child->core.height;

	return(0);
}

static Dimension WWWVisibleWidth(Widget vp) {
	Widget clip = vp ? XtNameToWidget(vp, "clip") : NULL;
	return (clip && clip->core.width > 0) ? clip->core.width : (vp ? vp->core.width : 100);
}

static Dimension WWWVisibleHeight(Widget vp) {
	Widget clip = vp ? XtNameToWidget(vp, "clip") : NULL;
	return (clip && clip->core.height > 0) ? clip->core.height : (vp ? vp->core.height : 100);
}

static void WWWWheelAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	Widget vp = XtParent((Widget)rw);
	int delta = 0;
	(void)params;
	(void)num_params;

	if (!xe || xe->type != ButtonPress)
		return;
	if (xe->xbutton.button == Button4)
		delta = 48;
	else if (xe->xbutton.button == Button5)
		delta = -48;
	else
		return;

	if (!rw->www.use_scroll && vp && XtIsSubclass(vp, viewportWidgetClass)) {
		WWWMoveChild((Widget)rw, rw->core.x, rw->core.y + delta);
		return;
	}
	WWWMoveChild((Widget)rw, rw->www.child->core.x, rw->www.child->core.y + delta);
}

/*
 * WWWSetDrawSize
 * Expands clip, child, and the WWW widget itself to the full document size at (0,0)
 * while suppressing WWWResize so layout updates do not trigger a redraw loop.
 */
int WWWSetDrawSize(Widget w, unsigned int width, unsigned int height) {
	WWWWidget rw = (WWWWidget)w;
	Widget vp = XtParent(w);
	Dimension dw = FixDim(width);
	Dimension dh = FixDim(height);
	Dimension reply_w, reply_h;
	XtGeometryResult res;

	if (dw < 5) dw = 5;
	if (dh < 5) dh = 5;

	if (vp && XtIsSubclass(vp, viewportWidgetClass)) {
		Dimension vis_w = WWWVisibleWidth(vp);
		Dimension vis_h = WWWVisibleHeight(vp);
		if (dw < vis_w) dw = vis_w;
		if (dh < vis_h) dh = vis_h;
	}

	in_draw_size = True;

	XtSetMappedWhenManaged(rw->www.vert_bar, False);
	XtSetMappedWhenManaged(rw->www.horiz_bar, False);

	XtConfigureWidget(rw->www.clip, 0, 0, dw, dh, 0);
	XtConfigureWidget(rw->www.child, 0, 0, dw, dh, 0);

	if (rw->core.width != dw || rw->core.height != dh) {
		res = XtMakeResizeRequest(w, dw, dh, &reply_w, &reply_h);
		if (res == XtGeometryAlmost) {
			XtMakeResizeRequest(w, reply_w, reply_h, NULL, NULL);
		}
	}

	in_draw_size = False;

	return(0);
}

void WWWGetScrollPosition(Widget w, int *x, int *y) {
	WWWWidget rw = (WWWWidget)w;
	Widget vp = XtParent(w);

	if (!rw->www.use_scroll && vp && XtIsSubclass(vp, viewportWidgetClass)) {
		*x = (int)(w->core.x);
		*y = (int)(w->core.y);
		return;
	}

	*x = (int)(rw->www.child->core.x);
	*y = (int)(rw->www.child->core.y);
}

/*
 * WWWSetScrollBar
 * Always keep internal scrollbars disabled in favor of the outer Xaw95 Viewport.
 */
void WWWSetScrollBar(Widget w, bool use_scroll) {
	WWWWidget rw = (WWWWidget)w;

	(void)use_scroll;
	rw->www.use_scroll = false;

	XtSetMappedWhenManaged(rw->www.vert_bar, False);
	XtSetMappedWhenManaged(rw->www.horiz_bar, False);
}

/*
 * WWWSetResizeCallback
 */
void WWWSetResizeCallback(Widget w, void (*callback)(), void *closure) {
	WWWWidget rw = (WWWWidget)w;

	rw->www.resize_callback = callback;
	rw->www.resize_closure = closure;
}

/*
 * WWWSetMotionCallback
 */
void WWWSetMotionCallback(Widget w, void (*callback)(), void *closure) {
	WWWWidget rw = (WWWWidget)w;

	rw->www.motion_callback = callback;
	rw->www.motion_closure = closure;
}

/*
 * WWWSetSelectCallback
 */
void WWWSetSelectCallback(Widget w, void (*callback)(), void *closure) {
	WWWWidget rw = (WWWWidget)w;

	rw->www.select_callback = callback;
	rw->www.select_closure = closure;
}

/*
 * WWWSetExposeCallback
 */
void WWWSetExposeCallback(Widget w, void (*callback)(), void *closure) {
	WWWWidget rw = (WWWWidget)w;

	rw->www.expose_callback = callback;
	rw->www.expose_closure = closure;
}

/*
 * WWWExposeAction
 */
static void WWWExposeAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));

	if (rw->www.expose_callback != NULL) {
		(rw->www.expose_callback) (w, rw->www.expose_closure,
			xe->xexpose.x, xe->xexpose.y,
			xe->xexpose.width, xe->xexpose.height);
	}
}

/*
 * WWWSelectAction
 */
static void WWWSelectAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));

	if (rw->www.select_callback != NULL) {
		(rw->www.select_callback) (w, rw->www.select_closure,
			xe->xbutton.x, xe->xbutton.y,
			xe->xbutton.button);
	}
}

/*
 * WWWMotionAction
 */
static void WWWMotionAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));

	if (rw->www.motion_callback != NULL) {
		(rw->www.motion_callback) (w, rw->www.motion_closure,
			xe->xmotion.x, xe->xmotion.y);
	}
}


/*
 * WWWPageUpAction
 */
static void WWWPageUpAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	Widget vp = XtParent((Widget)rw);
	(void)xe;
	(void)params;
	(void)num_params;

	if (!rw->www.use_scroll && vp && XtIsSubclass(vp, viewportWidgetClass)) {
		WWWMoveChild((Widget)rw, rw->core.x, rw->core.y + (int)WWWVisibleHeight(vp) / 2);
		return;
	}
	WWWMoveChild((Widget)rw, rw->www.child->core.x, rw->www.child->core.y + (int)rw->www.clip->core.height / 2);
}

/*
 * WWWPageDownAction
 */
static void WWWPageDownAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	Widget vp = XtParent((Widget)rw);
	(void)xe;
	(void)params;
	(void)num_params;

	if (!rw->www.use_scroll && vp && XtIsSubclass(vp, viewportWidgetClass)) {
		WWWMoveChild((Widget)rw, rw->core.x, rw->core.y - (int)WWWVisibleHeight(vp) / 2);
		return;
	}
	WWWMoveChild((Widget)rw, rw->www.child->core.x, rw->www.child->core.y - (int)rw->www.clip->core.height / 2);
}

/*
 * WWWPageLeftAction
 */
static void WWWPageLeftAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	Widget vp = XtParent((Widget)rw);
	(void)xe;
	(void)params;
	(void)num_params;

	if (!rw->www.use_scroll && vp && XtIsSubclass(vp, viewportWidgetClass)) {
		WWWMoveChild((Widget)rw, rw->core.x + (int)WWWVisibleWidth(vp) / 2, rw->core.y);
		return;
	}
	WWWMoveChild((Widget)rw, rw->www.child->core.x + (int)rw->www.clip->core.width / 2, rw->www.child->core.y);
}

/*
 * WWWPageRightAction
 */
static void WWWPageRightAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	Widget vp = XtParent((Widget)rw);
	(void)xe;
	(void)params;
	(void)num_params;

	if (!rw->www.use_scroll && vp && XtIsSubclass(vp, viewportWidgetClass)) {
		WWWMoveChild((Widget)rw, rw->core.x - (int)WWWVisibleWidth(vp) / 2, rw->core.y);
		return;
	}
	WWWMoveChild((Widget)rw, rw->www.child->core.x - (int)rw->www.clip->core.width / 2, rw->www.child->core.y);
}

/*
 * WWWScrollUpAction
 */
static void WWWScrollUpAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	Widget vp = XtParent((Widget)rw);
	(void)xe;
	(void)params;
	(void)num_params;

	if (!rw->www.use_scroll && vp && XtIsSubclass(vp, viewportWidgetClass)) {
		WWWMoveChild((Widget)rw, rw->core.x, rw->core.y + 10);
		return;
	}
	WWWMoveChild((Widget)rw, rw->www.child->core.x, rw->www.child->core.y + 10);
}

/*
 * WWWScrollDownAction
 */
static void WWWScrollDownAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	Widget vp = XtParent((Widget)rw);
	(void)xe;
	(void)params;
	(void)num_params;

	if (!rw->www.use_scroll && vp && XtIsSubclass(vp, viewportWidgetClass)) {
		WWWMoveChild((Widget)rw, rw->core.x, rw->core.y - 10);
		return;
	}
	WWWMoveChild((Widget)rw, rw->www.child->core.x, rw->www.child->core.y - 10);
}

/*
 * WWWScrollLeftAction
 */
static void WWWScrollLeftAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	Widget vp = XtParent((Widget)rw);
	(void)xe;
	(void)params;
	(void)num_params;

	if (!rw->www.use_scroll && vp && XtIsSubclass(vp, viewportWidgetClass)) {
		WWWMoveChild((Widget)rw, rw->core.x + 10, rw->core.y);
		return;
	}
	WWWMoveChild((Widget)rw, rw->www.child->core.x + 10, rw->www.child->core.y);
}

/*
 * WWWScrollRightAction
 */
static void WWWScrollRightAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	Widget vp = XtParent((Widget)rw);
	(void)xe;
	(void)params;
	(void)num_params;

	if (!rw->www.use_scroll && vp && XtIsSubclass(vp, viewportWidgetClass)) {
		WWWMoveChild((Widget)rw, rw->core.x - 10, rw->core.y);
		return;
	}
	WWWMoveChild((Widget)rw, rw->www.child->core.x - 10, rw->www.child->core.y);
}

/*
 * WWWScrollHomeAction
 */
static void WWWScrollHomeAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	Widget vp = XtParent((Widget)rw);
	(void)xe;
	(void)params;
	(void)num_params;

	if (!rw->www.use_scroll && vp && XtIsSubclass(vp, viewportWidgetClass)) {
		WWWMoveChild((Widget)rw, rw->core.x, 0);
		return;
	}
	WWWMoveChild((Widget)rw, rw->www.child->core.x, 0);
}

/*
 * WWWScrollEndAction
 */
static void WWWScrollEndAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	Widget vp = XtParent((Widget)rw);
	(void)xe;
	(void)params;
	(void)num_params;

	if (!rw->www.use_scroll && vp && XtIsSubclass(vp, viewportWidgetClass)) {
		int bottom_y = (int)WWWVisibleHeight(vp) - (int)rw->core.height;
		if (bottom_y > 0) bottom_y = 0;
		WWWMoveChild((Widget)rw, rw->core.x, bottom_y);
		return;
	}
	int bottom_y = (int)rw->www.clip->core.height - (int)rw->www.child->core.height;
	if (bottom_y > 0) bottom_y = 0;
	WWWMoveChild((Widget)rw, rw->www.child->core.x, bottom_y);
}

static void WWWSelectAllAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	(void)xe;
	(void)params;
	(void)num_params;

	if (rw->www.get_text_callback != NULL) {
		char *txt = (rw->www.get_text_callback)((Widget)rw, rw->www.get_text_closure,
			0, 0, (int)rw->www.child->core.width, (int)rw->www.child->core.height, True);
		WWWSetSelectedText((Widget)rw, txt);
		free(txt);
	}
}

static Boolean WWWConvertSelection(Widget w, Atom *selection, Atom *target,
	Atom *type_return, XtPointer *value_return,
	unsigned long *length_return, int *format_return) {
	WWWWidget rw = (WWWWidget)w;
	Display *dpy = XtDisplay(w);
	Atom targets_atom = XInternAtom(dpy, "TARGETS", False);
	Atom utf8_atom = XInternAtom(dpy, "UTF8_STRING", False);
	Atom text_atom = XInternAtom(dpy, "TEXT", False);
	Atom compound_atom = XInternAtom(dpy, "COMPOUND_TEXT", False);

	if (!rw->www.selected_text || rw->www.selected_text[0] == '\0')
		return False;

	if (*target == targets_atom) {
		Atom *targets = (Atom *)XtMalloc(sizeof(Atom) * 5);
		targets[0] = targets_atom;
		targets[1] = utf8_atom;
		targets[2] = XA_STRING;
		targets[3] = text_atom;
		targets[4] = compound_atom;

		*type_return = XA_ATOM;
		*value_return = (XtPointer)targets;
		*length_return = 5;
		*format_return = 32;
		return True;
	}

	if (*target == utf8_atom || *target == XA_STRING ||
		*target == text_atom || *target == compound_atom) {
		size_t len = strlen(rw->www.selected_text);
		char *buf = (char *)XtMalloc(len + 1);
		memcpy(buf, rw->www.selected_text, len + 1);

		*type_return = (*target == utf8_atom) ? utf8_atom : XA_STRING;
		*value_return = (XtPointer)buf;
		*length_return = (unsigned long)len;
		*format_return = 8;
		return True;
	}

	return False;
}

static void WWWLoseSelection(Widget w, Atom *selection) {
	WWWWidget rw = (WWWWidget)w;
	if (*selection == XA_PRIMARY) {
		rw->www.has_selection = False;
		if (rw->www.expose_callback != NULL) {
			(rw->www.expose_callback)(rw->www.child, rw->www.expose_closure,
				0, 0, rw->www.child->core.width, rw->www.child->core.height);
		}
	}
}

void WWWSetSelectedText(Widget w, const char *text) {
	WWWWidget rw = (WWWWidget)w;

	if (rw->www.selected_text != NULL) {
		XtFree(rw->www.selected_text);
		rw->www.selected_text = NULL;
	}

	if (text != NULL && *text != '\0') {
		rw->www.selected_text = XtNewString(text);
		rw->www.has_selection = True;
	} else {
		rw->www.has_selection = False;
	}
}

char *WWWGetSelectedText(Widget w) {
	WWWWidget rw = (WWWWidget)w;
	return rw->www.selected_text;
}

void WWWCopySelection(Widget w) {
	WWWWidget rw = (WWWWidget)w;
	Display *dpy = XtDisplay(w);
	Time ts = XtLastTimestampProcessed(dpy);

	if (rw->www.clipboard_atom == None)
		rw->www.clipboard_atom = XInternAtom(dpy, "CLIPBOARD", False);

	if (rw->www.selected_text == NULL || rw->www.selected_text[0] == '\0')
		return;

	if (ts == 0) ts = CurrentTime;

	XtOwnSelection(w, XA_PRIMARY, ts, WWWConvertSelection, WWWLoseSelection, NULL);
	XtOwnSelection(w, rw->www.clipboard_atom, ts, WWWConvertSelection, NULL, NULL);
}

static void WWWReceiveSelection(Widget w, XtPointer client_data, Atom *selection,
	Atom *type, XtPointer value, unsigned long *length, int *format) {
	WWWWidget rw = (WWWWidget)w;
	(void)client_data;
	(void)selection;
	(void)format;

	if (value == NULL || *type == XT_CONVERT_FAIL || *length == 0) {
		if (value != NULL)
			XtFree((char *)value);
		return;
	}

	char *pasted = (char *)XtMalloc(*length + 1);
	memcpy(pasted, value, *length);
	pasted[*length] = '\0';
	XtFree((char *)value);

	if (rw->www.paste_callback != NULL) {
		(rw->www.paste_callback)(w, rw->www.paste_closure, pasted);
	}

	XtFree(pasted);
}

static void WWWRequestSelectionFrom(Widget w, Atom selection) {
	Display *dpy = XtDisplay(w);
	Time ts = XtLastTimestampProcessed(dpy);
	Atom utf8_atom = XInternAtom(dpy, "UTF8_STRING", False);
	if (ts == 0) ts = CurrentTime;
	XtGetSelectionValue(w, selection, utf8_atom, WWWReceiveSelection, NULL, ts);
}

void WWWRequestPaste(Widget w) {
	WWWWidget rw = (WWWWidget)w;
	Display *dpy = XtDisplay(w);

	if (rw->www.clipboard_atom == None)
		rw->www.clipboard_atom = XInternAtom(dpy, "CLIPBOARD", False);

	WWWRequestSelectionFrom(w, rw->www.clipboard_atom);
}

static void WWWPressAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	Widget shell = WWWGetShell(w);
	(void)params;
	(void)num_params;

	if (shell)
		XtSetKeyboardFocus(shell, w);
	if (XtIsRealized(w))
		XSetInputFocus(XtDisplay(w), XtWindow(w), RevertToParent, CurrentTime);

	rw->www.selecting = True;
	rw->www.sel_start_x = xe->xbutton.x;
	rw->www.sel_start_y = xe->xbutton.y;
	rw->www.sel_end_x = xe->xbutton.x;
	rw->www.sel_end_y = xe->xbutton.y;
}

static void WWWDragAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	(void)params;
	(void)num_params;

	if (!rw->www.selecting)
		return;

	rw->www.sel_end_x = xe->xmotion.x;
	rw->www.sel_end_y = xe->xmotion.y;

	if (rw->www.get_text_callback != NULL) {
		char *txt = (rw->www.get_text_callback)((Widget)rw, rw->www.get_text_closure,
			rw->www.sel_start_x, rw->www.sel_start_y,
			rw->www.sel_end_x, rw->www.sel_end_y, False);
		WWWSetSelectedText((Widget)rw, txt);
		free(txt);
	}
}

static void WWWReleaseAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	int dx = xe->xbutton.x - rw->www.sel_start_x;
	int dy = xe->xbutton.y - rw->www.sel_start_y;
	Boolean was_drag = rw->www.selecting && (dx * dx + dy * dy > 9);

	rw->www.selecting = False;
	rw->www.sel_end_x = xe->xbutton.x;
	rw->www.sel_end_y = xe->xbutton.y;

	if (was_drag) {
		if (rw->www.get_text_callback != NULL) {
			char *txt = (rw->www.get_text_callback)((Widget)rw, rw->www.get_text_closure,
				rw->www.sel_start_x, rw->www.sel_start_y,
				rw->www.sel_end_x, rw->www.sel_end_y, False);
			WWWSetSelectedText((Widget)rw, txt);
			free(txt);
		}
		return;
	}

	/* Single click without drag -> clear highlight and activate link/element */
	WWWSetSelectedText((Widget)rw, NULL);
	if (rw->www.get_text_callback != NULL) {
		free((rw->www.get_text_callback)((Widget)rw, rw->www.get_text_closure,
			0, 0, 0, 0, False));
	}
	WWWSelectAction(w, xe, params, num_params);

}

static void WWWCopyAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	(void)xe;
	(void)params;
	(void)num_params;

	WWWCopySelection((Widget)rw);
}

static void WWWPasteAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	(void)xe;
	(void)params;
	(void)num_params;

	WWWRequestPaste((Widget)rw);
}

static void WWWPastePrimaryAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	WWWWidget rw = (WWWWidget)XtParent(XtParent(w));
	(void)xe;
	(void)params;
	(void)num_params;

	WWWRequestSelectionFrom((Widget)rw, XA_PRIMARY);
}

void WWWSetGetTextCallback(Widget w,
	char *(*callback)(Widget, void *, int, int, int, int, Boolean), void *closure) {
	WWWWidget rw = (WWWWidget)w;
	rw->www.get_text_callback = callback;
	rw->www.get_text_closure = closure;
}

void WWWSetPasteCallback(Widget w, void (*callback)(Widget, void *, const char *), void *closure) {
	WWWWidget rw = (WWWWidget)w;
	rw->www.paste_callback = callback;
	rw->www.paste_closure = closure;
}
