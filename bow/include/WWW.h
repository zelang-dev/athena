/*
 * WWW.h
 */

#ifndef __WWW_H__
#define __WWW_H__ 1

#include <X11/IntrinsicP.h>
#include <X11/StringDefs.h>
/*
 * Xt widget type definitions
 */
typedef struct _WWWClassRec  *WWWWidgetClass;
typedef struct _WWWRec	     *WWWWidget;

extern WidgetClass           wwwWidgetClass;

/*
 * Prototypes
 */
Widget WWWGetDrawWidget(Widget);
int WWWSetDrawSize(Widget, unsigned int, unsigned int);
int WWWGetDrawSize(Widget, unsigned int *, unsigned int *);
void WWWMoveChild(Widget, int, int);

void WWWSetScrollBar(Widget, bool);

void WWWSetResizeCallback(Widget, void (*)(), void *);
void WWWSetExposeCallback(Widget, void (*)(), void *);
void WWWSetSelectCallback(Widget, void (*)(), void *);
void WWWSetMotionCallback(Widget, void (*)(), void *);

void WWWGetScrollPosition(Widget, int *, int *);

extern void WWWSetSelectedText(Widget w, const char *text);
extern char *WWWGetSelectedText(Widget w);
extern void WWWCopySelection(Widget w);
extern void WWWRequestPaste(Widget w);
extern void WWWSetGetTextCallback(Widget w, char *(*callback)(Widget, void *, int, int, int, int, Boolean), void *closure);
extern void WWWSetPasteCallback(Widget w, void (*callback)(Widget, void *, const char *), void *closure);


#endif
