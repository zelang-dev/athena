#ifndef _XawRichtext_h
#define _XawRichtext_h

#include <X11/Intrinsic.h>
#include <Xaw95/ThreeD.h>
#include <stdint.h>
#include <stdbool.h>

/* Style bitmask flags for rich-text runs */
#define XAW_RT_NORMAL    0x00
#define XAW_RT_BOLD      0x01
#define XAW_RT_ITALIC    0x02
#define XAW_RT_UNDERLINE 0x04
#define XAW_RT_STRIKE    0x08
#define XAW_RT_MONO      0x10
#define XAW_RT_HEADING   0x20

/* Paragraph alignment flags */
#define XAW_RT_ALIGN_LEFT    0
#define XAW_RT_ALIGN_CENTER  1
#define XAW_RT_ALIGN_RIGHT   2
#define XAW_RT_ALIGN_JUSTIFY 3

/* Paragraph list types */
#define XAW_RT_LIST_NONE     0
#define XAW_RT_LIST_BULLET   1
#define XAW_RT_LIST_NUMBERED 2

/* Resources */
#ifndef XtNstring
#define XtNstring "string"
#endif
#ifndef XtNeditable
#define XtNeditable "editable"
#endif
#ifndef XtCEditable
#define XtCEditable "Editable"
#endif
#define XtNfontDir  "fontDir"
#define XtCFontDir  "FontDir"
#define XtNfocusColor "focusColor"
#define XtCFocusColor "FocusColor"

/* Class record & pointer types */
extern WidgetClass richtextWidgetClass;

typedef struct _RichtextClassRec *RichtextWidgetClass;
typedef struct _RichtextRec *RichtextWidget;

/* Public C API */
void XawRichtextClear(Widget w);
void XawRichtextAppendSpan(Widget w, const char *text, uint8_t flags,
	uint32_t fg_rgba, uint32_t bg_rgba);
void XawRichtextInsertText(Widget w, size_t pos, const char *text, int len);
void XawRichtextDeleteRange(Widget w, size_t start, size_t end);
void XawRichtextToggleStyle(Widget w, uint8_t flag_bit);
void XawRichtextSetSelectionColor(Widget w, uint32_t fg_rgba, uint32_t bg_rgba);
char *XawRichtextGetText(Widget w); /* Caller must free() */
size_t XawRichtextGetLength(Widget w);
size_t XawRichtextGetCursor(Widget w);
void XawRichtextSetCursor(Widget w, size_t pos);
void XawRichtextUndo(Widget w);
void XawRichtextRedo(Widget w);
Boolean XawRichtextCanUndo(Widget w);
Boolean XawRichtextCanRedo(Widget w);
void XawRichtextStepFontSize(Widget w, int delta); /* -1 smaller, +1 larger */
void    XawRichtextSetAlignment(Widget w, uint8_t align);
uint8_t XawRichtextGetAlignment(Widget w);
void    XawRichtextToggleList(Widget w, uint8_t list_type);
uint8_t XawRichtextGetList(Widget w);
char *XawRichtextExportMarkdown(Widget w); /* Caller must free() */
char *XawRichtextExportHTML(Widget w);     /* Caller must free() */
void XawRichtextSetMarkdown(Widget w, const char *md);
void XawRichtextSetHTML(Widget w, const char *html);

#endif /* _XawRichtext_h */
