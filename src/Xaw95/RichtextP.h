#ifndef _XawRichtextP_h
#define _XawRichtextP_h

#include <X11/IntrinsicP.h>
#include <X11/extensions/Xrender.h>
#include "ThreeDP.h"
#include <Xaw95/Richtext.h>
#include <xrCanvas.h>

#ifdef HAVE_XFT
#include <X11/Xft/Xft.h>
#endif

#define RT_LIST_INDENT 22

typedef XRenderFont RtXrFont;
typedef struct {
	size_t   start;
	size_t   len;
	uint8_t  flags;
	uint32_t fg_rgba;
	uint32_t bg_rgba; /* 0 = transparent */
} RtStyleRun;

typedef struct {
	size_t  start;
	size_t  len;
	int     y;
	int     height;
	int     ascent;
	int     width;
	uint8_t align;      /* XAW_RT_ALIGN_* */
	uint8_t list_type;  /* XAW_RT_LIST_* */
	int     list_index; /* 1-based item index for XAW_RT_LIST_NUMBERED */
	Boolean first_line; /* True on the first visual line of a paragraph */
	Boolean hard_break; /* True if ended by '\n' or end-of-text */
} RtVisualLine;

typedef struct {
	char *text;
	size_t      text_len;
	RtStyleRun *runs;
	size_t      run_count;
	uint8_t *para_aligns;
	uint8_t *para_lists;
	size_t      para_count;
	size_t      cursor_pos;
} RtUndoEntry;

typedef struct {
	XtPointer extension;
} RichtextClassPart;

typedef struct _RichtextClassRec {
	CoreClassPart      core_class;
	SimpleClassPart    simple_class;
	ThreeDClassPart    threeD_class;
	RichtextClassPart  richtext_class;
} RichtextClassRec;

extern RichtextClassRec richtextClassRec;

typedef struct {
	/* Public Resources */
	String         initial_string;
	String         font_dir;
	Boolean        editable;
	Pixel          foreground;
	Pixel          focus_color;
	XtCallbackList change_callbacks;

	/* Document Buffer & Style Runs */
	char *text;
	size_t         text_len;
	size_t         text_cap;
	RtStyleRun *runs;
	size_t         run_count;
	size_t         run_cap;

	/* Wrapped Visual Line Table */
	RtVisualLine *lines;
	size_t         line_count;
	size_t         line_cap;
	int            content_height;
	int            scroll_y;

	/* Caret, Active Typing Style & Selection */
	size_t         cursor_pos;
	size_t         sel_anchor;
	size_t         sel_start;
	size_t         sel_end;
	uint8_t        active_flags;
	uint32_t       active_fg;
	uint32_t       active_bg;
	Boolean        focused;
	Boolean        dragging;
	Boolean        layout_dirty;

	Time         last_click_time;
	int          last_click_x;
	int          last_click_y;
	int          click_count;      /* 1 = single, 2 = word, 3 = paragraph */
	size_t       click_anchor_s;   /* Initial double/triple-click selection start */
	size_t       click_anchor_e;   /* Initial double/triple-click selection end */

	/* Pure XRender Backing Store & Font Slots (0=Reg, 1=Bold, 2=Italic, 3=Mono, 4=Heading) */
	Boolean            xrender_ok;
	XRenderPictFormat *win_fmt;
	XRenderPictFormat *a8_fmt;
	Picture            win_pic;
	Pixmap             back_pm;
	Picture            back_pic;
	Picture            brush_pic;
	RtXrFont           fonts[8];

	int          font_tier;       /* 0=9pt, 1=11pt (default), 2=13pt, 3=16pt */
	RtUndoEntry *undo_stack;
	int          undo_count;
	int          undo_cap;
	RtUndoEntry *redo_stack;
	int          redo_count;
	int          redo_cap;
	Boolean      in_undo_redo;

	uint8_t 	*para_aligns;
	uint8_t     *para_lists;
	size_t       para_count;
	size_t       para_cap;
	uint8_t      active_align;
#ifdef HAVE_XFT
	XftDraw *xft_draw;
	XftFont *xft_fonts[5];
#endif
} RichtextPart;

typedef struct _RichtextRec {
	CorePart      core;
	SimplePart    simple;
	ThreeDPart    threeD;
	RichtextPart  richtext;
} RichtextRec;

#endif /* _XawRichtextP_h */
