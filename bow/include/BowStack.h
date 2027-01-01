/*
 * BowStack.h
 */
#ifndef __BOWSTACK_H__
#define __BOWSTACK_H__

typedef struct BowStackP *BowStack;

BowStack StackCreate(BowStack, int, int,
				    unsigned int, unsigned int,
				    BowRenderActionProc, void *);
char *StackGetCurrentURL(BowStack);
void StackBack(BowStack);
void StackForward(BowStack);
bool StackCanBack(BowStack);
bool StackCanForward(BowStack);
void StackHome(BowStack);
void StackOpen(BowStack, BowRequest *);
void StackReload(BowStack);
void StackCancel(BowStack);
void StackRedraw(BowStack);
void StackDestroy(BowStack);
BowStack StackFromGUI(BowContext, BowGUI);
BowStack StackGetParent(BowStack);
void StackAction(BowStack, BowRequest *, char *);

#endif
