#include <stdio.h>
#include <unistd.h>

#include "BowP.h"

static void Quit(Widget, XtPointer, XtPointer);
static void Back(Widget, XtPointer, XtPointer);
static void Reload(Widget, XtPointer, XtPointer);
static void Forward(Widget, XtPointer, XtPointer);
static void Cancel(Widget, XtPointer, XtPointer);
static void Home(Widget, XtPointer, XtPointer);
static void Dup(Widget, XtPointer, XtPointer);
static void Help(Widget, XtPointer, XtPointer);
static void AddMark(Widget, XtPointer, XtPointer);
static void ViewMark(Widget, XtPointer, XtPointer);
static void Bookmark(Widget, XtPointer, XtPointer);
static void Source(Widget, XtPointer, XtPointer);
static void Save(Widget, XtPointer, XtPointer);
static void Go(Widget, XtPointer, XtPointer);

static void OOpen(Widget, XtPointer, XtPointer);
static void DOpen(Widget, XtPointer, XtPointer);
static void Open(Widget, XtPointer, XtPointer);

static void OFind(Widget, XtPointer, XtPointer);
static void DFind(Widget, XtPointer, XtPointer);
static void Find(Widget, XtPointer, XtPointer);
static void OFindPrev(Widget, XtPointer, XtPointer);

static void HeadLayoutToolbar(BowContext wc) {
	Widget nav, *children = NULL;
	Cardinal num_children = 0, i;
	Dimension nav_w = 0, used_w = 0, cw = 0, bw = 0;
	int dist = 4;

	if (!wc || !wc->url)
		return;

	nav = XtParent(wc->url);
	if (!nav)
		return;

	XtVaGetValues(nav,
		XtNwidth, &nav_w,
		XtNdefaultDistance, &dist,
		XtNchildren, &children,
		XtNnumChildren, &num_children,
		NULL);

	if (nav_w == 0 && wc->toplevel) {
		XtVaGetValues(wc->toplevel, XtNwidth, &nav_w, NULL);
	}
	if (nav_w == 0)
		return;

	used_w = (Dimension)dist;
	for (i = 0; i < num_children; i++) {
		Widget child = children[i];
		if (!child || !XtIsManaged(child) || child == wc->url)
			continue;
		XtVaGetValues(child, XtNwidth, &cw, XtNborderWidth, &bw, NULL);
		used_w += cw + bw * 2 + (Dimension)dist;
	}

	XtVaGetValues(wc->url, XtNborderWidth, &bw, NULL);
	used_w += bw * 2 + (Dimension)dist;

	Dimension url_w = (nav_w > used_w + 40) ? (nav_w - used_w) : 40;
	XtVaSetValues(wc->url, XtNwidth, url_w, NULL);
}

static void ToolbarResizeEH(Widget w, XtPointer closure, XEvent *event, Boolean *cont) {
	(void)w;
	(void)cont;
	if (event->type == ConfigureNotify || event->type == MapNotify) {
		HeadLayoutToolbar((BowContext)closure);
	}
}

static void HeadFocusURLBar(BowContext wc) {
	char *cur;
	int len;

	if (!wc || !wc->url)
		return;

	XtSetKeyboardFocus(wc->toplevel, wc->url);
	if (XtIsRealized(wc->url))
		XSetInputFocus(XtDisplay(wc->url), XtWindow(wc->url), RevertToParent, CurrentTime);

	cur = TextFieldGetString(wc->url);
	len = cur ? (int)strlen(cur) : 0;
	XtVaSetValues(wc->url,
		XtNdisplayCaret, True,
		XtNinsertPosition, len,
		NULL);
	if (len > 0)
		TextFieldSetSelection(wc->url, 0, len, CurrentTime);
	XtFree(cur);
}

static void URLBarClickEH(Widget w, XtPointer closure, XEvent *event, Boolean *cont) {
	BowContext wc = (BowContext)closure;
	(void)w;
	(void)cont;

	if (!wc || !wc->url || event->type != ButtonPress || event->xbutton.button != Button1)
		return;

	/* Select entire URL on first focus click so typing immediately replaces it */
	if (XtGetKeyboardFocusWidget(wc->toplevel) != wc->url) {
		HeadFocusURLBar(wc);
	}
}

static void URLBarKeyEH(Widget w, XtPointer closure, XEvent *event, Boolean *cont) {
	BowContext wc = (BowContext)closure;
	KeySym ks;
	char buf[8];

	if (!wc || event->type != KeyPress)
		return;

	XLookupString(&event->xkey, buf, sizeof(buf), &ks, NULL);

	/* Ctrl+L focuses & selects the URL bar from anywhere in the window */
	if ((event->xkey.state & ControlMask) && (ks == XK_l || ks == XK_L)) {
		HeadFocusURLBar(wc);
		if (cont) *cont = False;
		return;
	}

	/* Ctrl+F opens in-page Find dialog */
	if ((event->xkey.state & ControlMask) && (ks == XK_f || ks == XK_F)) {
		Find(w, (XtPointer)wc, NULL);
		if (cont) *cont = False;
		return;
	}

	/* Escape inside URL bar restores current page URL and returns focus to WWW */
	if (w == wc->url && ks == XK_Escape) {
		char *cur = StackGetCurrentURL(wc->tstack);
		if (cur)
			TextFieldSetString(wc->url, cur);
		XtVaSetValues(wc->url, XtNdisplayCaret, False, NULL);
		if (wc->www) {
			Widget draw_w = WWWGetDrawWidget(wc->www);
			if (draw_w) {
				XtSetKeyboardFocus(wc->toplevel, draw_w);
				if (XtIsRealized(draw_w))
					XSetInputFocus(XtDisplay(draw_w), XtWindow(draw_w), RevertToParent, CurrentTime);
			}
		}
		if (cont) *cont = False;
	}
}

static void DrawLeaveEH(Widget w, XtPointer closure, XEvent *event, Boolean *cont) {
	BowContext wc = (BowContext)closure;
	(void)w;
	(void)cont;

	if (wc && event->type == LeaveNotify && wc->hover_url != NULL) {
		HeadPrintMessage(wc, "");
	}
}

/*
 * HeadCreate
 *
 * Setup bow in a widget.
 */
static void CreateWidgets(BowContext wc) {
	Widget paned, box, form;
	int tool_row = 0;

	wc->toplevel = wc->athena->topLevel;

/*
 * Split `Main window` into grid layout, Menu,
 * Button & Url field, WWW content, and Status pane.
 *
 * If `webview`, no menus, show toolbar `buttons` only if set.
 */
	if (wc->athena->webview_set) {
		wc->athena->grid = ats_gridthree_set(wc->toplevel, (wc->athena->web->showtoolbar ? 20 : 0), 20);
	} else {
		tool_row = 1;
		wc->athena->toolheight = 20;
		ats_menubar_set(wc->athena, 2);

		static menuitem_t menu_items[] = {
			{110, "Open", (_menu_cb)Open, "O", NULL},
			{111, "Save", (_menu_cb)Save, "S", NULL},
			{__ATS_SEPERATOR__},
			{112, "Quit", (_menu_cb)Quit, "Q", NULL},
		};

		static menuitem_t menu_items_two[] = {
			{113, "Bookmark", (_menu_cb)Bookmark, "M", NULL},
			{114, "Find", (_menu_cb)Find, "F", NULL},
			{115, "Source", (_menu_cb)Source, "V", NULL},
			{__ATS_SEPERATOR__},
			{116, "Help", (_menu_cb)Help, "H", NULL},
		};

		wc->athena->bar_info->override = true;
		wc->athena->bar_info->override_data = wc;
		if (!ats_font_set(wc->athena, helvetica)
			|| !ats_menu_set(wc->athena, 0, menu_items, 4, 1, "File")
			|| !ats_menu_set(wc->athena, 1, menu_items_two, 5, 2, "Tools")) {
			fprintf(stderr, "Error: can't create `font` or `menu` items!\n");
			return;
		}
	}
	paned = wc->athena->grid;

/*
 * Button pane(s)
 */
	if (!wc->athena->webview_set || wc->athena->web->showtoolbar) {
		box = ats_navigation_set(paned, tool_row);
		wc->athena->app->app_data = (void *)wc;
		wc->home = ats_toolbar_set(wc->athena, box, Home, NULL, "Home", false);
		wc->back = ats_toolbar_set(wc->athena, box, Back, NULL, "<", false);
		wc->forward = ats_toolbar_set(wc->athena, box, Forward, NULL, ">", false);
		wc->reload = ats_toolbar_set(wc->athena, box, Reload, NULL, "<>", false);
		wc->cancel = ats_toolbar_set(wc->athena, box, Cancel, NULL, "Stop", false);
		form = wc->cancel;

		XtSetSensitive(wc->back, False);
		XtSetSensitive(wc->forward, False);
		XtSetSensitive(wc->cancel, False);

		/*
		 * URL pane
		 */
		wc->url = ats_textfield_set(box, "", 0, 1, (wc->athena->width - (40 * (wc->athena->numtools + 1))), 20);
		XtVaSetValues(wc->url, XtNborderColor, 0xffffff, NULL);
		ats_alignfield(wc->url, form, false);
		wc->athena->webview_set = true;
		wc->athena->web->width = wc->athena->width;
		wc->athena->web->height = wc->athena->height;
		wc->athena->web->priv.inspector_window = wc->url;

		form = ats_toolbar_set(wc->athena, box, Go, NULL, "Go", false);
		ats_alignfield(form, wc->url, false);
		XtAddEventHandler(box, StructureNotifyMask, False, ToolbarResizeEH, (XtPointer)wc);
		XtAddEventHandler(wc->url, ButtonPressMask, False, URLBarClickEH, (XtPointer)wc);
		XtAddEventHandler(wc->url, KeyPressMask, False, URLBarKeyEH, (XtPointer)wc);
		XtOverrideTranslations(wc->url, XtParseTranslationTable("<Key>Return: ReturnAction()"));
	}

/*
 * WWW widget
 */
	box = ats_mainarea_set(wc->athena, paned, tool_row + 1);

/*
 * Message `statusline` pane.
 */
	wc->message = ats_status_set(paned, "", tool_row + 2, 500, 10);
	ats_alignfield(wc->message, box, false);

	paned = ats_viewport_set(box, 0, false, false);
	wc->tstack = StackCreateToplevel(wc, paned);
	XtRealizeWidget(wc->toplevel);
	XtAddEventHandler(wc->toplevel, KeyPressMask, False, URLBarKeyEH, (XtPointer)wc);
	wc->athena->win = XtWindow(wc->toplevel);
	wc->athena->app->app_data = wc->toplevel;
	wc->athena->app->wnd = paned;
	wc->athena->app->name = wc->athena->title;
	wc->athena->web->priv.ats = wc->athena;
	wc->athena->web->priv.context = wc;

	/* Route keyboard events (PageUp/PageDown/Arrows/Space) to the WWW draw widget */
	{
		Widget clip = XtNameToWidget(paned, "clip");
		Widget www_w = clip ? XtNameToWidget(clip, "www") : NULL;
		if (!www_w && clip && XtIsComposite(clip)) {
			WidgetList ch = NULL;
			Cardinal n = 0;
			XtVaGetValues(clip, XtNchildren, &ch, XtNnumChildren, &n, NULL);
			if (n > 0) www_w = ch[0];
		}

		if (www_w) {
			Widget draw_w = WWWGetDrawWidget(www_w);
			if (draw_w) {
				XtSetKeyboardFocus(wc->toplevel, draw_w);
				XtAddEventHandler(draw_w, LeaveWindowMask, False, DrawLeaveEH, (XtPointer)wc);
			}
		}

		wc->www = www_w;
	}

	if (!wc->athena->webview_set || wc->athena->web->showtoolbar)
		HeadLayoutToolbar(wc);

	wc->athena->wmDeleteMessage = ats_display_wm(wc->cres->dpy, wc->athena->win, wc->athena->use_icon, NULL, NULL);
	XtOverrideTranslations(wc->toplevel, XtParseTranslationTable("<Message>WM_PROTOCOLS: DeleteAction()"));
}

/*
 * HeadDestroy
 */
void HeadDestroy(BowContext wc) {
	StackDestroy(wc->tstack);
	GListRemoveItem(wc->cres->heads, wc);
	ats_t *ui = wc->athena;
	ats_cancel(ui->topLevel);
	free(wc->hover_url);
	wc->hover_url = NULL;
	MPDestroy(wc->mp);
	BowRemoveReference(wc->cres);
	ui->exited = 1;
}

/*
 * ClearDialogValue
 */
static void ClearDialogValue(Widget w, XtPointer cldata, XtPointer cbdata) {
	if ((w = XtParent(w)) != NULL)
		XtVaSetValues(w, XtNvalue, "", NULL);
}

/*
 * CreateDialog
 */
Widget CreateDialog(Widget p, char *name, void (*ofunc)(), void (*dfunc)(),
	void (*rfunc)(), XtPointer closure) {
	Widget w, dw;

	w = ats_modalwindow_set(p, name);
	dw = ats_dialogwindow_set(w, "dialog", ATHENA_COLOR, name, "");
	XawDialogAddButton(dw, "ok", ofunc, closure);
	XawDialogAddButton(dw, "clear", ClearDialogValue, closure);
	XawDialogAddButton(dw, "dismiss", dfunc, closure);

	XtRealizeWidget(w);
	ats_display_top(w, p, w, false);

	return(w);
}

/*
 * GetDialogWidget
 */
Widget GetDialogWidget(Widget w) {
	return(XtNameToWidget(w, "dialog"));
}

/*
 * OOpen
 */
static void OOpen(Widget ww, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	char *url;

	if ((url = XawDialogGetValueString(GetDialogWidget(wc->openpop))) == NULL) return;

	StackOpen(wc->tstack, RequestCreate(wc->cres, url, NULL));
	XtPopdown(wc->openpop);
}

/*
 * DOpen
 */
static void DOpen(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;

	ats_display_top(w, wc->toplevel, wc->openpop, true);
	XtPopdown(wc->openpop);
}

/*
 * Open
 */
static void Open(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;

	if (wc->openpop == NULL) {
		wc->openpop = CreateDialog(wc->toplevel, "Enter URL",
			OOpen, DOpen, OOpen, (XtPointer)wc);
	}
	XtPopup(wc->openpop, XtGrabNone);
}

/*
 * Back
 */
static void Back(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	StackBack(wc->tstack);
}

/*
 * Forward
 */
static void Forward(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	(void)w;
	(void)cbdata;
	StackForward(wc->tstack);
}

/*
 * Reload
 */
static void Reload(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	StackReload(wc->tstack);
}

/*
 * Cancel
 */
static void Cancel(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	StackCancel(wc->tstack);
}

/*
 * Quit
 */
static void Quit(Widget w, XtPointer cldata, XtPointer cbdata) {
	HeadDestroy((BowContext)cldata);
}

/*
 * Source
 */
static void Source(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;

	if (wc->cres->plainhooks == NULL) XtVaSetValues(w, XtNstate, False, NULL);
	else {
		if (cbdata) StackSetRender(wc->tstack, wc->cres->plainhooks);
		else StackSetRender(wc->tstack, NULL);
		StackRedraw(wc->tstack);
	}
}

/*
 * Save
 */
static void Save(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	char *url;
	BowRequest *wr;

	if ((url = StackGetCurrentURL(wc->tstack)) == NULL) return;

	if ((wr = RequestCreate(wc->cres, url, NULL)) == NULL) {
		TextFieldSetString(wc->message, "Invalid URL.");
		return;
	}
	DownloadOpen(wc->cres, wr);
}

/*
 * Home
 */
static void Home(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	StackHome(wc->tstack);
}

/*
 * Help
 */
static void Help(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	char *url;

	if ((url = ResourceGetString(wc->cres, "bow.helpURL")) != NULL) {
		StackOpen(wc->tstack, RequestCreate(wc->cres, url, NULL));
	}
}

/*
 * Dup
 */
static void Dup(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	char *url;
	BowRequest *wr;

	/* grab URL from to-be-cloned window */
	if ((url = ResourceGetString(wc->cres, "bow.cloneHome")) == NULL) {
		url = StackGetCurrentURL(wc->tstack);
	}

	if (url != NULL) wr = RequestCreate(wc->cres, url, NULL);
	else wr = NULL;

	HeadCreate(wc->cres, NULL, wr);
}

static void Go(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	char *url;
	(void)w;
	(void)cbdata;

	if (!wc || !wc->url)
		return;

	url = TextFieldGetString(wc->url);
	if (url != NULL && url[0] != '\0') {
		StackOpen(wc->tstack, RequestCreate(wc->cres, url, NULL));
	}
	XtFree(url);
}

/*
 * AddMark
 */
void AddMark(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	char *title;
	char *url;
	BowRender wn;

	if (wc->cres->bc == NULL) return;

	wn = StackToRender(wc->tstack);
	if ((url = RenderQuery(wn, "url")) == NULL) return;
	if ((title = RenderQuery(wn, "title")) == NULL) title = url;

	BookmarkAdd(wc->cres->bc, title, url);
}

/*
 * ViewMark
 */
void ViewMark(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	MemPool mp;
	char *filename;
	char *url;
	const char *fformat = "file:%s";

	mp = MPCreate();

	if ((filename = ResourceGetFilename(wc->cres,
		mp, "bookmark.filename")) == NULL) {
		return;
	}

	url = (char *)MPGet(mp, strlen(fformat) + strlen(filename) + 1);
	sprintf(url, fformat, filename);
	StackOpen(wc->tstack, RequestCreate(wc->cres, url, NULL));

	MPDestroy(mp);
}

/*
 * Bookmark
 */
static void Bookmark(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;

	wc->cres->bmcontext = wc;
	if (wc->cres->bc != NULL)
		BookmarkShow(wc->cres->bc);
}

static void HeadRunFind(BowContext wc, int mode) {
	char *str;
	int hit;
	char status[128];

	if (!wc || !wc->findpop)
		return;

	str = XawDialogGetValueString(GetDialogWidget(wc->findpop));
	if (str == NULL || str[0] == '\0') {
		HeadPrintMessage(wc, "Enter search text.");
		return;
	}

	hit = RenderSearch(StackToRender(wc->tstack), str, mode);
	if (hit > 0) {
		snprintf(status, sizeof(status), "Match #%d: \"%s\"", hit, str);
		HeadPrintMessage(wc, status);
	} else {
		snprintf(status, sizeof(status), "Not found: \"%s\"", str);
		HeadPrintMessage(wc, status);
	}
}

/*
 * OFind (Next match)
 */
static void OFind(Widget w, XtPointer cldata, XtPointer cbdata) {
	(void)w;
	(void)cbdata;
	HeadRunFind((BowContext)cldata, 0);
}

/*
 * OFindPrev (Previous match)
 */
static void OFindPrev(Widget w, XtPointer cldata, XtPointer cbdata) {
	(void)w;
	(void)cbdata;
	HeadRunFind((BowContext)cldata, 1);
}

/*
 * DFind (Dismiss search dialog and clear match highlight)
 */
static void DFind(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	(void)cbdata;

	RenderSearch(StackToRender(wc->tstack), NULL, -1);
	HeadPrintMessage(wc, "");
	ats_display_top(w, wc->toplevel, wc->findpop, true);
	XtPopdown(wc->findpop);
}

/*
 * Find
 */
static void Find(Widget w, XtPointer cldata, XtPointer cbdata) {
	BowContext wc = (BowContext)cldata;
	(void)w;
	(void)cbdata;

	if (wc->findpop == NULL) {
		Widget dw;
		wc->findpop = ats_modalwindow_set(wc->toplevel, "Search");
		dw = ats_dialogwindow_set(wc->findpop, "dialog", ATHENA_COLOR, "Find in Page", "");
		XawDialogAddButton(dw, "next", OFind, (XtPointer)wc);
		XawDialogAddButton(dw, "prev", OFindPrev, (XtPointer)wc);
		XawDialogAddButton(dw, "clear", ClearDialogValue, (XtPointer)wc);
		XawDialogAddButton(dw, "dismiss", DFind, (XtPointer)wc);
		XtRealizeWidget(wc->findpop);
		ats_display_top(wc->findpop, wc->toplevel, wc->findpop, false);
	}
	XtPopup(wc->findpop, XtGrabNone);
	Widget val = XtNameToWidget(GetDialogWidget(wc->findpop), "value");
	if (val) {
		XtSetKeyboardFocus(wc->findpop, val);
		if (XtIsRealized(val))
			XSetInputFocus(XtDisplay(val), XtWindow(val), RevertToParent, CurrentTime);
	}
}

/*
 * HeadCreate
 *
 * Frontend that sorts out which URL to use for a new head and then
 * creates a new head.
 */
void HeadCreate(BowResources cres, BowRequest *first, BowRequest *lastresort) {
	BowContext wc;
	char *buffer;
	char *url;
	int count;
	MemPool mp;
	BowRequest *wr = NULL;
	char base_url[255];

	/*
	 * Default base URL; this allows filenames to be used on the
	 * command line
	 */
	strcpy(base_url, "file:");
	getcwd(base_url + 5, sizeof(base_url) - 5);
	strcat(base_url, "/");

	BowAddReference(cres);

	mp = MPCreate();
	wc = (BowContext)MPCGet(mp, sizeof(struct BowContextP));
	wc->athena = cres->ats;
	wc->mp = mp;
	wc->cres = cres;

	GListAddHead(cres->heads, wc);

	CreateWidgets(wc);

	/*
	 * If an override URL is supplied then try to use that.
	 */
	if (first != NULL) wr = first;

	/*
	 * Look inside the cutbuffer for a valid URL.
	 */
	if (wr == NULL) {
		buffer = XFetchBytes(cres->dpy, &count);
		if (count > 0) {
			mp = MPCreate();
			url = (char *)MPCGet(mp, count + 1);
			memcpy(url, buffer, count);
			url[count] = '\0';

			XFree(buffer);

			if ((wr = RequestCreate(wc->cres, url, base_url)) != NULL) {
			}

			MPDestroy(mp);
		}
	}

	/*
	 * Look for the caller-supplied last resort.
	 */
	if (wr == NULL && lastresort != NULL) wr = lastresort;

	/*
	 * Check the standard environment variable.
	 */
	if (wr == NULL) {
		if ((url = getenv("WWW_HOME")) != NULL) {
			if ((wr = RequestCreate(wc->cres, url, base_url)) == NULL) {
				fprintf(stderr, "WWW_HOME (%s) is invalid.\n", url);
			}
		}
	}

	/*
	 * Check the bow resource variable.
	 */
	if (wr == NULL) {
		if ((url = ResourceGetString(wc->cres, "bow.homeURL")) != NULL) {
			if ((wr = RequestCreate(wc->cres, url, base_url)) == NULL) {
				fprintf(stderr, "bow.homeURL (%s) is invalid.\n", url);
			}
		}
	}

	/*
	 * This better work...
	 */
	if (wr == NULL) {
		wr = RequestCreate(wc->cres, "file:/", NULL);
	}

	myassert(wr != NULL, "ERROR: No valud URLs found for new head.\n");
	StackOpen(wc->tstack, wr);
}

void HeadUpdateNavState(BowContext wc, bool loading, bool can_back, bool can_forward) {
	if (!wc)
		return;

	wc->loading = loading;

	if (wc->back)
		XtSetSensitive(wc->back, can_back ? True : False);
	if (wc->forward)
		XtSetSensitive(wc->forward, can_forward ? True : False);
	if (wc->cancel)
		XtSetSensitive(wc->cancel, loading ? True : False);
	if (wc->reload) {
		XtSetSensitive(wc->reload, loading ? False : True);
		XtVaSetValues(wc->reload, XtNlabel, loading ? "..." : "<>", NULL);
	}
}

static bool IsLoaderStatus(const char *msg) {
	if (!msg || msg[0] == '\0')
		return true;
	return (strcmp(msg, "Done") == 0 ||
		strcmp(msg, "Stopped.") == 0 ||
		strcmp(msg, "Invalid URL.") == 0 ||
		strncmp(msg, "Loading", 7) == 0 ||
		strncmp(msg, "Connecting", 10) == 0 ||
		strncmp(msg, "Reading", 7) == 0 ||
		strncmp(msg, "Resolving", 9) == 0 ||
		strncmp(msg, "Transferring", 12) == 0);
}

/*
 * HeadPrintMessage
 *
 * Shows link hover previews cleanly in the status bar without letting
 * background loader messages overwrite an active hovered URL.
 */
void HeadPrintMessage(BowContext wc, char *message) {
	if (!wc || !wc->message)
		return;

	if (message == NULL)
		message = "";

	/* Pointer left link: restore loading status or idle status bar */
	if (message[0] == '\0') {
		if (wc->hover_url != NULL) {
			free(wc->hover_url);
			wc->hover_url = NULL;
			TextFieldSetString(wc->message, wc->loading ? "Loading..." : "");
		}
		return;
	}

	/* Keep hovered link visible if a background loader message arrives mid-hover */
	if (IsLoaderStatus(message)) {
		if (wc->hover_url == NULL)
			TextFieldSetString(wc->message, message);
		return;
	}

	/* Link preview URL (from HTMLPrintAnchor) */
	if (wc->hover_url == NULL || strcmp(wc->hover_url, message) != 0) {
		free(wc->hover_url);
		wc->hover_url = strdup(message);
		TextFieldSetString(wc->message, wc->hover_url);
	}
}

/*
 * HeadPrintURL
 */
void HeadPrintURL(BowContext wc, char *url) {
	if (!wc)
		return;
	if (url == NULL)
		url = "";
	if (wc->url) {
		TextFieldSetString(wc->url, url);
		XtVaSetValues(wc->url, XtNdisplayCaret, False, NULL);
	}
}
