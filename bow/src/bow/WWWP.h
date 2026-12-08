/*
 * WWWP.h
 */
#ifndef __WWWP_H__
#define __WWWP_H__

#include "WWW.h"

/*
 * More Xt definitions
 */
typedef struct _WWWClassPart
{
  XtPointer extension;
} WWWClassPart;

typedef struct _WWWClassRec
{
  CoreClassPart	        core_class;
  CompositeClassPart	composite_class;
  WWWClassPart	        www_class;
} WWWClassRec;

extern WWWClassRec wwwClassRec;

typedef struct _WWWPart
{
  /* Public */
  Pixel       foreground;
  Pixel       background;

/* Text selection and clipboard state */
  Boolean selecting;
  Boolean has_selection;
  Position sel_start_x, sel_start_y;
  Position sel_end_x, sel_end_y;
  char *selected_text;
  Atom clipboard_atom;

  /* Optional callbacks into HTML/DOM layer for text extraction & paste */
  char *(*get_text_callback)(Widget, void *, int, int, int, int, Boolean);
  void *get_text_closure;
  void (*paste_callback)(Widget, void *, const char *);
  void *paste_closure;

  /* X Private */
  Widget      vert_bar, horiz_bar;  /* scroll bars */
  Widget      clip;                 /* clips the child */
  Widget      child;                /* the drawing window */
  Widget      menu;                 /* menu widget */

  bool        use_scroll;

  /* other private */
  void        *resize_closure;      /* garbage */
  void        (*resize_callback)(); /* more garbage */
  void        *select_closure;      /* garbage */
  void        (*select_callback)(); /* more garbage */
  void        *motion_closure;      /* garbage */
  void        (*motion_callback)(); /* more garbage */
  void        *expose_closure;      /* garbage */
  void        (*expose_callback)(); /* more garbage */
} WWWPart;

typedef struct _WWWRec
{
  CorePart		core;
  CompositePart     	composite;
  WWWPart		www;
} WWWRec;

#endif
