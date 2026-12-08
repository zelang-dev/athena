/*
 * BowRender.h
 */
#ifndef __BOWRENDER_H__
#define __BOWRENDER_H__ 1

#include "url.h"

#include "BowGUI.h"
#include "BowSource.h"

/*
 * A whole bunch of types with which to cause trouble and confuse.
 */
typedef struct BowRenderP *BowRender;

typedef struct
{
  char *content;
  void *class_context;
  void *(*init)(BowRender, void *, void *);
  void (*add)(void *);
  void (*end)(void *);
  void (*destroy)(void *);
  void (*cancel)(void *);
  void *(*getstate)(void *);
  void (*class_destroy)(void *);
  byte *(*query)(void *, char *);
  int (*search)(void *, char *, int);
  bool (*select)(void *, int, int, char *);
  bool (*motion)(void *, int, int);
  bool (*expose)(void *, int, int, unsigned int, unsigned int);
  char *(*get_text_range)(void *closure, int x1, int y1, int x2, int y2, bool select_all);
  void (*paste_text)(void *closure, const char *text);
} BowRenderHooks;

/*
 * render.c
 */

typedef void (*BowRenderActionProc)(void *, BowRender,
						   BowRequest *,
						   char *);

/* Called by the render user/caller */
BowRender RenderCreate(BowContext,
				      BowGUI, BowSink,
				      BowRenderHooks *,
				      BowRenderHooks *,
				      void *, void *,
				      BowRenderActionProc,
				      void *);
void RenderAdd(BowRender);
void RenderEnd(BowRender);
void RenderDestroy(BowRender);
void RenderCancel(BowRender);
char *RenderQuery(BowRender, char *);

/*
 * Returns -1 for not found
 * Returns -2 for end of document
 * Returns 0 for found
 *
 * third argument 0 for continue search
 * third argument 1 for start search from beginning
 */
int RenderSearch(BowRender, char *, int);
void RenderSelect(BowRender, int, int, char *);
void RenderMotion(BowRender, int, int);
void RenderExpose(BowRender, int, int, unsigned int, unsigned int);
char *RenderGetTextRange(BowRender, int, int, int, int, bool);
void RenderPasteText(BowRender, const char *);

void *RenderGetState(BowRender);

BowGUI RenderToGUI(BowRender);
BowSink RenderToSink(BowRender);
BowContext RenderToContext(BowRender);

void RenderSendMessage(BowRender, char *);

void RenderAction(BowRender, BowRequest *, char *);

int RenderAddHooks(BowResources, BowRenderHooks *);
BowRenderHooks *RenderGetHooks(BowResources, char *);

BowResources RenderToResources(BowRender);

#endif
