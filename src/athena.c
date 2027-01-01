#include "athenaP.h"
#include "libsmallregex.h"
typedef struct timedaction_s {
	menuitem_t item;
	menu_bar_t *bar;
	app_t *app;
	void *data;
} timedaction_t;

// Safely free `ctx->pip_ximage` and `ctx->pip_sws_ctx` will cause `pip` canvas to be reconstructed.
static void pip_resize(ats_video_info *ctx, int w, int h);
static void toggle_fullscreen(ats_video_info *ctx);
static void toggle_pip(ats_video_info *ctx);
static void ats_bind_wheel_translations(Widget w);
void pasteFromClipboard(Widget w);
void copyToBoth(Widget w);

static ats_t *main_athena_info = NULL;
static volatile bool main_athena_shutdown = false;

#if !defined(ATHENA_ICON)
#	define ATHENA_ICON "../share/pixmaps/athena.xpm"
#endif

#define INFO_ICON "../share/pixmaps/info.xpm"
#define WHY_ICON "../share/pixmaps/why.xpm"
#define SECURITY_ICON "../share/pixmaps/security.xpm"
#define FILEOPEN_ICON "../share/pixmaps/fld_open.xpm"
#define FILEEDIT_ICON "../share/pixmaps/editor.xpm"
#define NONE_ICON "../share/pixmaps/none.xpm"

// load window icons
#include ATHENA_ICON
#include INFO_ICON
#include WHY_ICON
#include SECURITY_ICON
#include FILEOPEN_ICON
#include FILEEDIT_ICON
#include NONE_ICON

static char *fallback[] = {
	"*background: Gray",
	"*Frame.shadowType: solid",
	"*SimpleMenu*shadowWidth: 0",
	"*borderWidth: 0",
	"*font: -*-helvetica-medium-r-normal-*-12-*-*-*-*-*-iso8859-*",
	"*variablewidth*font: -adobe-helvetica-medium-r-normal--*-120-*",
	"*monospaced*font: -*-courier-medium-r-*-*-14-*-*-*-*-*-*",
	"*sans-serif*font: -*-helvetica-medium-r-*-*-12-*-*-*-*-*-*",
	"*serif*font: -*-times-medium-r-*-*-12-*-*-*-*-*-*",
	"<Message>WM_PROTOCOLS: WMProtocols()\n",
	NULL
};

static char *fallback_webview[] = {
	"*borderWidth: 0",
	"*SimpleMenu*shadowWidth: 0",
	"*variablewidth*font: -adobe-helvetica-medium-r-normal--*-120-*",
	"*monospaced*font: -*-courier-medium-r-*-*-14-*-*-*-*-*-*",
	"*sans-serif*font: -*-helvetica-medium-r-*-*-12-*-*-*-*-*-*",
	"*serif*font: -*-times-medium-r-*-*-12-*-*-*-*-*-*",
	"<Message>WM_PROTOCOLS: WMProtocols()\n",

/*General resources */
"font: -*-helvetica-medium-r-normal-*-12-*-*-*-*-*-iso8859-*",
	NULL
};

#define left_click Button1
#define right_click Button3

#undef index

static int find_file(const char *path, char *fn, const char *name) {
	int found = 0;
	struct stat statbuf;
	char *p = NULL, *q;

	if (name[0] == '/') {
		strcpy(fn, name);
		found = !stat(fn, &statbuf);
		return found;
	} else {
		if (path) p = strdup(path);
		else p = strdup(DEFAULT_PIXPATH);
		for (q = strtok(p, ":"); q; q = strtok(NULL, ":")) {
			sprintf(fn, "%s/%s", q, name);
			found = !stat(fn, &statbuf);
			if (found) break;
		}
	}
	free(p);
	return found;
}

#include "xrBridge.c"

static inline void blend_pixel(unsigned char *dst, const unsigned char *src,
	unsigned char bg_r, unsigned char bg_g, unsigned char bg_b) {
	float alpha = src[3] / 255.0f;
	dst[0] = (unsigned char)(src[0] * alpha + bg_r * (1 - alpha));
	dst[1] = (unsigned char)(src[1] * alpha + bg_g * (1 - alpha));
	dst[2] = (unsigned char)(src[2] * alpha + bg_b * (1 - alpha));
}

// Blend RGBA pixel onto white background
static inline void blend_onwhite(unsigned char *dst, unsigned char *src) {
	unsigned char r = src[0];
	unsigned char g = src[1];
	unsigned char b = src[2];
	unsigned char a = src[3];

	// Alpha blending onto white background
	dst[0] = (r * a + 255 * (255 - a)) / 255;
	dst[1] = (g * a + 255 * (255 - a)) / 255;
	dst[2] = (b * a + 255 * (255 - a)) / 255;
}

// Convert raw RGB(A) data to X11 Pixmap
static Pixmap pixmap_from_rgba(Display *dpy, Drawable drawable, int width, int height, unsigned char *data) {
	int x, y, depth = DefaultDepth(dpy, DefaultScreen(dpy));
	Visual *visual = DefaultVisual(dpy, DefaultScreen(dpy));
	if (!dpy || drawable == None || width <= 0 || height <= 0 || !data) {
		fprintf(stderr, "Error: Invalid dimensions (%dx%d) or arguments for Pixmap.\n", width, height);
		return None;
	}

	XImage *ximg = XCreateImage(dpy, visual, depth, ZPixmap, 0, NULL, width, height, 32, 0);
	if (!ximg) {
		fprintf(stderr, "Error: Failed to create XImage.\n");
		return None;
	}

	ximg->data = malloc(ximg->bytes_per_line * height);
	if (!ximg->data) {
		fprintf(stderr, "Error: Memory allocation failed for XImage data.\n");
		XDestroyImage(ximg);
		return None;
	}

	for (y = 0; y < height; y++) {
		for (x = 0; x < width; x++) {
			unsigned char *src = data + (y * width + x) * 3;
			unsigned long pixel = (src[0] << 16) | (src[1] << 8) | src[2];
			XPutPixel(ximg, x, y, pixel);
		}
	}

	Pixmap pixmap = XCreatePixmap(dpy, drawable, width, height, depth);
	if (pixmap == None) {
		fprintf(stderr, "Error: Failed to create Pixmap.\n");
		free(ximg->data);
		XDestroyImage(ximg);
		return None;
	}

	GC gc = XCreateGC(dpy, pixmap, 0, NULL);
	XPutImage(dpy, pixmap, gc, ximg, 0, 0, 0, 0, width, height);
	XFreeGC(dpy, gc);

	XDestroyImage(ximg);
	return pixmap;
}

FORCEINLINE size_t str_length(ats_form field) {
	size_t len = 0;
	String value = TextFieldGetString(field);
	if (value) {
		len = strlen(value);
		free(value);
	}
	return len;
}

FORCEINLINE bool str_is_regex(const char *pattern, ats_str match) {
	return regex_match(pattern, (const char *)match) == 0;
}

FORCEINLINE bool is_ValidEmail(ats_str text) {
	const char *emailRegEx = "A[a-z0-9!#$%&'*+/=?^_`{|}~-]+(?:\\.[a-z0-9!#$%&'*+/=?^_`{|}~-]+)*@(?:[a-z0-9]"
		"(?:[a-z0-9-]*[a-z0-9])?\\.)+[a-z0-9](?:[a-z0-9-]*[a-z0-9])?";
	return str_is_regex(emailRegEx, text);
}

FORCEINLINE bool is_ValidUrl(ats_str text) {
	return str_is_regex("(http|https)://((\\w)*|([0-9]*)|([-|_])*)+([\\.|/]((\\w)*|([0-9]*)|([-|_])*))+", text);
}

bool is_ValidPassword(ats_form field) {
	field_str(passwordValue, field);
	bool capitalResult = str_is_regex(".*[A-Z]+.*", passwordValue);
	bool smallResult = str_is_regex(".*[a-z]+.*", passwordValue);
	bool numberResult = str_is_regex(".*[0-9]+.*", passwordValue);

	return capitalResult && smallResult && numberResult;
}

static FORCEINLINE bool is_MinLength(ats_form text, ats_dialog_t form) {
	return (0 == form.min) ? (bool)true : (int)str_length(text) >= form.min;
}

static FORCEINLINE bool is_MaxLength(ats_form text, ats_dialog_t form) {
	return (0 == form.max) ? (bool)true : (int)str_length(text) <= form.max;
}

static FORCEINLINE bool is_EmailValid(ats_form field, ats_dialog_t form) {
	field_str(value, field);
	return form.kind == field_email ? is_ValidEmail(value) : (bool)true;
}

static FORCEINLINE bool is_UrlValid(ats_form field, ats_dialog_t form) {
	field_str(value, field);
	return form.kind == field_url ? is_ValidUrl(value) : (bool)true;
}

static FORCEINLINE bool is_PasswordValid(ats_form text, ats_dialog_t form) {
	return (form.kind == field_secret) ? is_ValidPassword(text) : (bool)true;
}

FORCEINLINE bool str_field_valid(ats_form field, ats_dialog_t form) {
	bool minimunLengthValidly = is_MinLength(field, form);
	bool maximumLengthValidity = is_MaxLength(field, form);
	bool emailValidity = is_EmailValid(field, form);
	bool passwordValidity = is_PasswordValid(field, form);
	bool urlValidity = is_UrlValid(field, form);
	return (minimunLengthValidly && maximumLengthValidity && emailValidity && passwordValidity && urlValidity);
}

static void hotkey_action(Widget w, XEvent *event, String *params, Cardinal *num_params) {
	if (*num_params == 0)
		return;

	app_t *app = (app_t *)main_athena_info->app;
	menu_bar_t *menubar = main_athena_info->bar_info;
	int i, r, number_items, number_menu = menubar->num_menus;
	for (r = 0; r < number_menu; r++) {
		menu_t *menu = &(menubar->menus[r]);
		number_items = menu->num_items;
		menuitem_t *items = menu->items;
		for (i = 0; i < number_items; i++) {
			if (strcmp(params[0], items[i].alphaKey) == 0) {
				app->self = items[i].index;
				if (items[i].action) {
					if (menubar->override)
						((_platform_cb)items[i].action)(w,
							(menubar->override_data ? menubar->override_data : items[i].data), NULL);
					else
						items[i].action(app, items[i].data);
				}
				return;
			}
		}
	}

	fprintf(stderr, "Unknown hotkey action: %s\n", params[0]);
}

static void _hotkey(ats_t *ats, int k) {
	if (k > 123)
		return;

	app_t *app = (app_t *)ats->app;
	menu_bar_t *menubar = ats->bar_info;
	int i, r, number_items, number_menu = menubar->num_menus;
	for (r = 0; r < number_menu; r++) {
		menu_t *menu = &(menubar->menus[r]);
		menuitem_t *items = menu->items;
		number_items = menu->num_items;
		for (i = 0; i < number_items; i++) {
			if (items[i].alphaKey) {
				if (k == items[i].alphaKey[0]
					|| k == toupper(items[i].alphaKey[0])) {
					app->self = items[i].index;
					if (items[i].action) {
						if (menubar->override)
							((_platform_cb)items[i].action)(app->self,
								(menubar->override_data ? menubar->override_data : items[i].data), NULL);
						else
							items[i].action(app, items[i].data);
					}
					return;
				}
			}
		}
	}
}

Atom ats_display_wm(Display *dpy, Window on, char **icon, ats_t *ui, void (*on_close)(void)) {
	Pixmap pm_icon, mask;
	XWMHints *hints;
	int scrn = DefaultScreen(dpy);
	int dpth = XDefaultDepth(dpy, scrn);

	/* Create the pixmaps accordingly
	 * All the pixmaps MUST have the same height and width */
	XpmAttributes xpmattributes;
	xpmattributes.depth = dpth;
	xpmattributes.valuemask = XpmSize | XpmDepth;
	XpmCreatePixmapFromData(dpy, on, icon, &pm_icon, &mask, &xpmattributes);

	/* Now tell the window manager what the icon is */
	hints = XAllocWMHints();
	hints->flags = IconPixmapHint | IconMaskHint;
	hints->icon_pixmap = pm_icon;
	hints->icon_mask = mask;
	XSetWMHints(dpy, on, hints);

	// Set WM_DELETE_WINDOW protocol, catch close events
	Atom wmDeleteMessage = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
	XSetWMProtocols(dpy, on, &wmDeleteMessage, 1);

	// Alway keep window above others
	Atom wm_state = XInternAtom(dpy, "_NET_WM_STATE", False);
	Atom wm_above = XInternAtom(dpy, "_NET_WM_STATE_ABOVE", False);
	XChangeProperty(dpy, on, wm_state, XA_ATOM, 32, PropModeReplace, (unsigned char *)&wm_above, 1);
	XFree(hints);
	if (ui && on_close)
		ui->closer = on_close;

	return wmDeleteMessage;
}

void ats_icon_set(ats_t *ui, const char *filepath) {
	XpmAttributes xpm_attr;
	XWMHints wm_hints;
	int status = -1;

	ui->screen = DefaultScreen(ui->dpy);
	if (ui->use_icon) {
		/* Create the pixmaps accordingly
	 	 * All the pixmaps MUST have the same height and width */
		xpm_attr.depth = XDefaultDepth(ui->dpy, ui->screen);
		xpm_attr.valuemask = XpmSize | XpmDepth;
		status = XpmCreatePixmapFromData(ui->dpy, ui->win,
			ui->use_icon,
			&ui->icon_pixmap,
			&ui->icon_mask,
			&xpm_attr
		);
	} else if (filepath) {
		// Load XPM icon
		xpm_attr.valuemask = 0; // No special attributes
		status = XpmReadFileToPixmap(ui->dpy, ui->win,
			filepath,
			&ui->icon_pixmap,
			&ui->icon_mask,
			&xpm_attr
		);
	}

	if (status != XpmSuccess) {
		fprintf(stderr, "Failed to load XPM file: %s\n", filepath);
		return;
	}

	ui->icon_set = 1;

	// Set the icon pixmap and mask
	wm_hints.flags = IconPixmapHint | IconMaskHint;
	wm_hints.icon_pixmap = ui->icon_pixmap;
	wm_hints.icon_mask = ui->icon_mask;
	XSetWMHints(ui->dpy, ui->win, &wm_hints);
}

static void WMProtocols(Widget w, XEvent *ev, String *params, Cardinal *nparams) {
}

void verify_form(Widget self, XtPointer client, XtPointer data) {
	ats_t *ui = (ats_t *)client;
	ats_dialog_t form, *fill = (ats_dialog_t *)ui->app->app_array;
	int len, i, numFields = ui->app->code;
	ats_form_cb verify = (ats_form_cb)ui->user_data;
	char *value;
	Widget field;

	for (i = 0; i < numFields; i++) {
		form = fill[i];
		field = (Widget)form.index;
		char error[100] = {0};
		if (str_field_valid(field, form)) {
		} else {
			switch (form.kind) {
				case field_number:
					snprintf(error, sizeof(error), "Error: number must be between %d or %d digits",
						form.min, form.max);
					break;
				case field_text:
					snprintf(error, sizeof(error), "Error: length overflow %d or underflow %d",
						form.max, form.min);
					break;
				case field_secret:
					snprintf(error, sizeof(error), "Error: secret aleast 1 cap, 1 num and minimum %d",
						form.min);
					break;
				case field_email:
					snprintf(error, sizeof(error), "Error: invalid Email");
					break;
			}

			XtVaSetValues(ui->statusLine, XtNlabel, error, XtNforeground, 0xFF0000, NULL);
			XtVaSetValues(field, XtNborderColor, 0xFF0000, NULL);
			return;
		}

		XtVaSetValues(ui->statusLine, XtNlabel, "", NULL);
		XtVaSetValues(field, XtNborderColor, 0x008000, NULL);
		if (verify) {
			char status[260] = {0};
			if (verify(ui->app, form.ID, value, status)) {
				XtVaSetValues(ui->statusLine, XtNlabel, status, NULL);
			} else {
				// Error
				XtVaSetValues(ui->statusLine, XtNlabel, status, NULL);
				return;
			}
		}
	}

	ats_cancel(self);
}

static void alert_prompt_cb(Widget self, XtPointer client, XtPointer data) {
	ats_t *ui = (ats_t *)client;
	Button *buttons = (Button *)ui->app->app_array;
	int i, numFields = ui->app->code;

	for (i = 0; i < numFields; i++) {
		if (self == buttons[i].result) {
			ui->app->code = buttons[i].ID;
			ui->app->is_alert = false;
			ats_cancel(self);
			break;
		}
	}
}

FORCEINLINE void cancel_form(Widget self, XtPointer client, XtPointer data) {
	ats_cancel(self);
}

static void tab_editable_field(Widget self, XtPointer client, XtPointer data) {
	ats_t *ui = (ats_t *)client;
	ats_dialog_t *fill = (ats_dialog_t *)ui->app->app_array;
	ats_form field;
	int i, numFields = ui->app->code;
	(void)data;

	for (i = 0; i < numFields; i++) {
		if (self == fill[i].index)
			break;
	}

	XtVaSetValues(self, XtNdisplayCaret, False, NULL);
	field = ((i + 1) == numFields) ? fill[0].index : fill[i + 1].index;
	XtSetKeyboardFocus(ui->topLevel, field);
	if (XtIsRealized(field))
		XSetInputFocus(XtDisplay(field), XtWindow(field), RevertToParent, CurrentTime);
	XtVaSetValues(field, XtNdisplayCaret, True, NULL);
}

void verify_field(Widget self, XtPointer client, XtPointer data) {
	TextFieldReturnStruct *ret = (TextFieldReturnStruct *)data;
	//XtVaSetValues(self, XtNvalue, ret->string, NULL);
}

FORCEINLINE ats_wnd ats_richtext_set(ats_wnd on, int width, int height) {
	ats_wnd w = xr_create_richtext(on, width, height);
	ats_bind_wheel_translations(w);
	xr_tabs_register_page(on, "Richtext", XtParent(w));
	return w;
}

FORCEINLINE char *ats_richtext_export_markdown(ats_wnd rt) {
	return XawRichtextExportMarkdown(rt);
}

FORCEINLINE char *ats_richtext_export_html(ats_wnd rt) {
	return XawRichtextExportHTML(rt);
}

FORCEINLINE void ats_richtext_import_markdown(ats_wnd rt, const char *md) {
	XawRichtextSetMarkdown(rt, md);
}

FORCEINLINE void ats_richtext_import_html(ats_wnd rt, const char *html) {
	XawRichtextSetHTML(rt, html);
}

FORCEINLINE ats_wnd ats_ruler_set(ats_wnd on, int width, int height) {
	ats_wnd w = xr_create_ruler(on, width, height);
	xr_tabs_register_page(on, "Ruler", w);
	return w;
}

FORCEINLINE ats_wnd ats_vslider_set(ats_wnd on, int height, int thumb, _platform_cb cb, void *data) {
	return xr_create_slider(on, thumb, height, true, cb, data);
 }

FORCEINLINE ats_wnd ats_slider_set(ats_wnd on, int width, int thumb, _platform_cb cb, void *data) {
	return xr_create_slider(on, width, thumb, false, cb, data);
 }

FORCEINLINE ats_wnd ats_spinner_set(ats_wnd on, int min, int max, int step,
	int initial_value, _platform_cb handler, void *data) {
	return xr_create_spinner(on, min, max, step, initial_value, handler, data);
}

FORCEINLINE ats_wnd ats_combo_set(ats_wnd on, char **data, int datasize,
	_platform_cb handler, void *cb_data) {
	return xr_create_combo(on, data, datasize, handler, cb_data);
}

FORCEINLINE ats_wnd ats_animator_set(ats_wnd on, MwAniObject *cast, const char *gradient) {
	ats_wnd w = xr_create_animator(on, cast, gradient);
	xr_tabs_register_page(on, "Animator", w);
	return w;
}

 FORCEINLINE ats_wnd ats_field_reset(ats_wnd field, size_t bgColor, char *initial, int width, bool is_secret) {
	 XtVaSetValues(field,
		 XtNbackground, bgColor,
		 XtNwidth, width,
		 XtNstring, initial,
		 XtNinsertPosition, 0,
		 XtNresizable, True,
		 XtNdisplayCaret, False,
		 XtNeditable, True,
		 XtNecho, is_secret,
		 NULL);
 }

 FORCEINLINE ats_wnd ats_field_set(ats_t *ui, ats_wnd on, ats_wnd alignto, char *initial, int x, int y,
	 int width, field_types kind, _platform_cb activate) {
	Widget sibling = (alignto && XtParent(alignto) == on) ? alignto : NULL;
	ats_wnd text = XtVaCreateManagedWidget("sans-serif", textfieldWidgetClass, on,
		XtNwidth, width,
		XtNstring, initial,
		XtNborder, 0,
		XtNinsertPosition, 0,
		XtNdisplayCaret, False,
		XtNallowSelection, True,
		XtNresizable, True,
		XtNeditable, True,
		XtNecho, (kind == field_secret ? False : True),
		XtNborderColor, ATHENA_COLOR,
		XtNbackground, 0xffffff,
		XtNx, x,
		XtNy, y,
		XtNheight, 20,
		XtNleft, XawChainLeft,
		XtNright, XawRubber,
		XtNtop, XawChainTop,
		XtNbottom, XawRubber,
		(sibling ? XtNfromVert : XtNborderWidth),
		(sibling ? (XtArgVal)sibling : (XtArgVal)0),
		NULL);

	TextFieldAutoFocus(text);
	XawFocusInstall(text, False);
	XtAddCallback(text, XtNactivateCallback, activate, ui);
	ats_clipboard_bind(text);
	return text;
}

FORCEINLINE ats_wnd ats_textfield_set(ats_wnd on, char *initial, int x, int y, int width, int height) {
	ats_wnd text = XtVaCreateManagedWidget("textfield", textfieldWidgetClass, on,
		XtNstring, initial,
		XtNborder, 0,
		XtNdisplayCaret, False,
		XtNallowSelection, True,
		XtNresizable, True,
		XtNeditable, True,
		XtNecho, True,
		XtNborderColor, ATHENA_COLOR,
		XtNbackground, 0xffffff,
		XtNx, x,
		XtNgridy, y,
		XtNwidth, width,
		XtNheight, height,
		XtNleft, XtChainLeft,
		XtNright, XawRubber,
		NULL);

	TextFieldAutoFocus(text);
	ats_clipboard_bind(text);
	XawFocusInstall(text, False);
	return text;
}

FORCEINLINE void ats_alignfield(ats_wnd self, ats_wnd to, bool is_vert) {
	if (is_vert)
		XtVaSetValues(self, XtNleft, XawRubber, XtNfromVert, to, NULL);
	else
		XtVaSetValues(self,	XtNright, XawRubber, XtNfromHoriz, to, NULL);
}

FORCEINLINE ats_wnd ats_viewportfull_set(const char *tag, ats_wnd on, ats_wnd alignto, int width,
	int height, bool force_bars, bool allowHoriz, bool alignVert) {
	ats_wnd view = XtVaCreateManagedWidget(tag,
		viewportWidgetClass, on,
		XtNallowHoriz, allowHoriz,
		XtNwidth, width,
		XtNheight, height,
		XtNallowVert, True,
		XtNuseBottom, True,
		XtNuseRight, True,
		XtNforceBars, force_bars,
		XtNborder, 0,
		XtNborderWidth, 0,
		XtNbackground, 0xffffff,
		(alignVert ? XtNfromVert : XtNfromHoriz), alignto,
		NULL, 0);
	ats_bind_wheel_translations(view);
	return view;
}

FORCEINLINE ats_wnd ats_viewport_set(ats_wnd on, int row, bool force_bars, bool allow_horizontal) {
	ats_wnd view = XtVaCreateManagedWidget("viewport",
		viewportWidgetClass, on,
		XtNallowHoriz, allow_horizontal,
		XtNallowVert, True,
		XtNuseBottom, True,
		XtNuseRight, True,
		XtNforceBars, force_bars,
		XtNborder, 0,
		XtNborderWidth, 0,
		XtNgridy, row,
		XtNxLayout, "100%",
		XtNborderWidth, 0,
		XtNbackground, 0xffffff,
		NULL, 0);

	ats_bind_wheel_translations(view);
	return view;
}

ats_wnd ats_mainarea_set(ats_t *ui, ats_wnd on, int row) {
	return XtVaCreateManagedWidget("mainarea",
		rudegridWidgetClass, on,
		XtNgridy, row,
		XtNx, 0,
		XtNborder, 0,
		XtNborderWidth, 0,
		XtNorientation, XtorientVertical,
		XtNxLayout, "100%",
		NULL);
}

void ats_draw_image(ats_wnd on, Drawable d, GC gc, int x, int y,
	unsigned char *_image, int width, int height) {
	Display *dpy = XtDisplay(on);
	int screen = DefaultScreen(dpy);
	Visual *visual = DefaultVisual(dpy, screen);
	int i, j, depth = DefaultDepth(dpy, screen);
	int bitmap_pad = XBitmapPad(dpy);
	int format = ZPixmap;
	int offset = 0;
	int bytes_per_line = 0;

	XImage *ximg = XCreateImage(dpy, visual, depth, format, offset, NULL,
		width, height, bitmap_pad, bytes_per_line);
	if (!ximg) {
		fprintf(stderr, "Failed to create XImage.\n");
		return;
	}

	ximg->data = malloc(ximg->bytes_per_line * height);
	if (!ximg->data) {
		fprintf(stderr, "Memory allocation failed.\n");
		XDestroyImage(ximg);
		return;
	}

	// Fill XImage pixels
	for (i = 0; i < height; i++) {
		for (j = 0; j < width; j++) {
			unsigned char rgb[3];
			blend_onwhite(rgb, _image + (i * width + j) * 4);
			unsigned long pixel = (rgb[0] << 16) | (rgb[1] << 8) | rgb[2];
			XPutPixel(ximg, j, i, pixel);
		}
	}

	XPutImage(dpy, d, gc, ximg, 0, 0, x, y, width, height);
	XDestroyImage(ximg);
}

static Pixmap ats_load_pixmap(ats_wnd on, const char *path, Pixmap *mask_out) {
	if (!on || !path || !*path)
		return None;

	char fn[1024];
	static char *pixpath, *athena_data;
	char pp2[1024];
	int found = 0;

	if (!athena_data) {
		athena_data = getenv("ATHENA_DATA");
		if (!athena_data) athena_data = ATHENA_DATA;
	}
	if (!pixpath) {
		pixpath = getenv("PIXPATH");
		if (!pixpath) {
			sprintf(fn, "%s/pixmaps", athena_data);
			pixpath = strdup(fn);
		}
	}

	found = find_file(pixpath, fn, path);
	if (!found) {
		sprintf(pp2, "%s/pixmaps", athena_data);
		found = find_file(pp2, fn, path);
	}

	if (!found)
		found = find_file("../share/pixmaps:./share/pixmaps", fn, path);

	if (!found) {
		fprintf(stderr, "Pixmap %s not found in %s\n", path, fn);
		return None;
	}

	Display *dpy = XtDisplayOfObject(on);
	Window root = DefaultRootWindow(dpy);
	Pixmap pm = None;
	Pixmap mask = None;
	XpmAttributes attr;

	memset(&attr, 0, sizeof(attr));
	attr.valuemask = XpmCloseness | XpmReturnPixels;
	attr.closeness = 40000;

	if (XpmReadFileToPixmap(dpy, root, fn, &pm, &mask, &attr) == XpmSuccess && pm != None) {
		XpmFreeAttributes(&attr);
		if (mask_out) {
			*mask_out = mask;
		} else if (mask != None) {
			/* Flatten transparent XPM pixels onto parent background when no mask is used */
			Pixel bg = 0;
			unsigned int w = attr.width, h = attr.height;
			Window r_ret;
			int rx, ry;
			unsigned int b_ret, d_ret;
			if (XGetGeometry(dpy, pm, &r_ret, &rx, &ry, &w, &h, &b_ret, &d_ret)) {
				XtVaGetValues(on, XtNbackground, &bg, NULL);
				Pixmap flat = XCreatePixmap(dpy, root, w, h, d_ret);
				GC gc = XCreateGC(dpy, flat, 0, NULL);
				XSetForeground(dpy, gc, bg);
				XFillRectangle(dpy, flat, gc, 0, 0, w, h);
				XSetClipMask(dpy, gc, mask);
				XSetClipOrigin(dpy, gc, 0, 0);
				XCopyArea(dpy, pm, flat, gc, 0, 0, w, h, 0, 0);
				XFreeGC(dpy, gc);
				XFreePixmap(dpy, pm);
				XFreePixmap(dpy, mask);
				return flat;
			}
			XFreePixmap(dpy, mask);
		}
		return pm;
	}

	if (mask_out)
		*mask_out = None;
	return ats_image_get(on, dpy, path, NULL, 0);
}

ats_wnd ats_image_set(ats_wnd on, char *pixmap) {
	Pixmap mask = None;
	Pixmap pm = ats_load_pixmap(on, pixmap, &mask);
	if (pm == None)
		return NULL;

	return xr_create_pixmap_widget(on, "Image", pm, mask);
}

static Pixmap ats_load_pixmap_from_data(ats_wnd on, char **xpm_data, Pixmap *mask_out) {
	if (!on || !xpm_data)
		return None;

	Display *dpy = XtDisplayOfObject(on);
	Window root = DefaultRootWindow(dpy);
	Pixmap pm = None;
	Pixmap mask = None;
	XpmAttributes attr;

	memset(&attr, 0, sizeof(attr));
	attr.valuemask = XpmCloseness | XpmReturnPixels;
	attr.closeness = 40000;

	if (XpmCreatePixmapFromData(dpy, root, xpm_data, &pm, &mask, &attr) != XpmSuccess || pm == None) {
		if (mask_out)
			*mask_out = None;
		return None;
	}

	XpmFreeAttributes(&attr);

	if (mask_out) {
		*mask_out = mask;
		return pm;
	}

	if (mask != None) {
		Pixel bg = 0;
		unsigned int w = 0, h = 0, b_ret = 0, d_ret = 0;
		Window r_ret = None;
		int rx = 0, ry = 0;

		if (XGetGeometry(dpy, pm, &r_ret, &rx, &ry, &w, &h, &b_ret, &d_ret)) {
			XtVaGetValues(on, XtNbackground, &bg, NULL);
			Pixmap flat = XCreatePixmap(dpy, root, w, h, d_ret);
			GC gc = XCreateGC(dpy, flat, 0, NULL);
			XSetForeground(dpy, gc, bg);
			XFillRectangle(dpy, flat, gc, 0, 0, w, h);
			XSetClipMask(dpy, gc, mask);
			XSetClipOrigin(dpy, gc, 0, 0);
			XCopyArea(dpy, pm, flat, gc, 0, 0, w, h, 0, 0);
			XFreeGC(dpy, gc);
			XFreePixmap(dpy, pm);
			XFreePixmap(dpy, mask);
			return flat;
		}
		XFreePixmap(dpy, mask);
	}

	return pm;
}

ats_wnd ats_xpmdata_set(ats_wnd on, char **xpm_data) {
	Pixmap mask = None;
	Pixmap pm = ats_load_pixmap_from_data(on, xpm_data, &mask);
	if (pm == None)
		return NULL;

	return xr_create_pixmap_widget(on, "XpmImage", pm, mask);
}

#include "anyimage.c"

Pixmap ats_image_get(ats_wnd alpha, Display *dpy, const char *filename, unsigned char *memoryimage, int imagelen) {
	int i, len, x = 0, y = 0;
	bool has_image = false, is_webp = false;
	unsigned *dp;
	unsigned char *data = NULL, *file = NULL;

	if (filename) {
		if ((file = read_file(filename, &len))) {
			if ((data = memory_stbi(file, len, &x, &y))
				|| (data = memory_nsvg(file, len, &x, &y))
				|| (data = memory_avif(file, len, &x, &y))) {
				has_image = true;
			} else if ((data = memory_webp(file, len, &x, &y))) {
				is_webp = true;
				has_image = true;
			} else if ((data = memory_tiff(file, len, &x, &y))) {
				has_image = true;
			}

			free(file);
		}
	} else if (memoryimage && imagelen) {
		if ((data = memory_stbi(memoryimage, imagelen, &x, &y))
			|| (data = memory_nsvg(memoryimage, imagelen, &x, &y))
			|| (data = memory_avif(memoryimage, imagelen, &x, &y))) {
			has_image = true;
		} else if ((data = memory_webp(memoryimage, imagelen, &x, &y))) {
			is_webp = true;
			has_image = true;
		} else if ((data = memory_tiff(memoryimage, imagelen, &x, &y))) {
			has_image = true;
		}
	}

	if (!has_image || !data || x <= 0 || y <= 0) {
		fprintf(stderr, "Failed to load image or invalid dimensions (%dx%d)\n", x, y);
		if (data) {
			if (is_webp) WebPFree(data);
			else free(data);
		}

		return None;
	}

	// Determine background color
	XColor bg;
	unsigned char bg_r = 255, bg_g = 255, bg_b = 255; // default white
	Colormap cmap = DefaultColormap(dpy, DefaultScreen(dpy));

	// Get `alpha` background color of top-level widget
	XtVaGetValues(alpha, XtNbackground, &bg.pixel, NULL);
	XQueryColor(dpy, cmap, &bg);
	bg_r = bg.red >> 8;
	bg_g = bg.green >> 8;
	bg_b = bg.blue >> 8;

	// Blend alpha onto background
	unsigned char *rgb_data = malloc(x * y * 3);
	if (!rgb_data) {
		fprintf(stderr, "Error: Memory allocation failed for RGB buffer.\n");
		if (is_webp) WebPFree(data);
		else free(data);

		return 0;
	}

	for (i = 0; i < x * y; i++)
		blend_pixel(&rgb_data[i * 3], &data[i * 4], bg_r, bg_g, bg_b);
	if (is_webp) WebPFree(data);
	else free(data);

	Pixmap pixmap = pixmap_from_rgba(dpy, DefaultRootWindow(dpy), x, y, rgb_data);
	free(rgb_data);
	if (pixmap == None) {
		fprintf(stderr, "Failed to create pixmap.\n");
		return 0;
	}

	return pixmap;
}

FORCEINLINE ats_wnd ats_anyimage_set(ats_t *ui, ats_wnd on, char *path) {
	Display *dpy = (ui && ui->dpy) ? ui->dpy : XtDisplayOfObject(on);
	Pixmap pm = ats_image_get(on, dpy, path, NULL, 0);
	if (pm != None)
		return xr_create_pixmap_widget(on, "Anyimage", pm, None);

	return NULL;
}

FORCEINLINE ats_wnd ats_listfull_set(const char *tag, ats_wnd on, char **itemlist, int nlists, int columns,
	int columnsSpacing, int rowSpacing, bool columnForced, bool listVert, _platform_cb action, void *data) {
	Widget list = XtVaCreateManagedWidget(tag,
		listWidgetClass, on,
		XtNlist, itemlist,
		XtNnumberStrings, nlists,
		XtNdefaultColumns, columns,
		XtNcolumnSpacing, columnsSpacing,
		XtNrowSpacing, rowSpacing,
		XtNforceColumns, columnForced,
		XtNverticalList, listVert,
		NULL);
	ats_bind_wheel_translations(list);
	ats_callback_set(list, action, (XtPointer)data);
	return list;
}

FORCEINLINE ats_wnd ats_list_set(const char *tag, ats_wnd on, _platform_cb action, void *data) {
	Widget list = XtVaCreateManagedWidget(tag,
		listWidgetClass, on, NULL);
	ats_bind_wheel_translations(list);
	ats_callback_set(list, action, (XtPointer)data);
	return list;
}

FORCEINLINE ats_wnd ats_buttonfull_set(const char *tag, ats_wnd on, ats_wnd alignVert,
	ats_wnd alignHoriz, const char *label, _platform_cb action, void *data) {
	Widget button = XtVaCreateManagedWidget(tag,
		xrCanvasWidgetClass, on,
		XtNlabel, label,
		XtNborder, 1,
		XtNborderColor, ATHENA_COLOR,
		XtNdoubleBuffer, True,
		XtNborderWidth, 1,
		(alignVert ? XtNfromVert : XtNleft), (alignVert ? alignVert : (void *)(intptr_t)XtChainLeft),
		(alignHoriz ? XtNfromHoriz : XtNright), (alignHoriz ? alignHoriz : (void *)(intptr_t)XtChainLeft),
		NULL);

	XtAddCallback(button, XtNcallback, action, data);
	return button;
}

FORCEINLINE ats_wnd ats_button_set(ats_t *ui, ats_wnd on, ats_wnd alignto, const char *label,
	_platform_cb action, int is_vert) {
	Widget sibling = (alignto && XtParent(alignto) == on) ? alignto : NULL;
	Widget button = XtVaCreateManagedWidget("button",
		xrCanvasWidgetClass, on,
		XtNlabel, label,
		XtNwidth, 80,
		XtNheight, 22,
		XtNcornerRadius, 4,
		XtNdoubleBuffer, True,
		XtNborderColor, ATHENA_COLOR,
		XtNleft, XawChainRight,
		XtNright, XawChainRight,
		XtNtop, XawChainRight,
		XtNbottom, XawChainRight,
		(sibling ? (is_vert == 1 ? XtNfromVert : XtNfromHoriz) : XtNborderWidth),
		(sibling ? (XtArgVal)sibling : (XtArgVal)0),
		NULL);

	if (strcmp(XtName(on), "frame") == 0) {
		Pixel pbg = 0;
		XtVaGetValues(on, XtNbackground, &pbg, NULL);
		XtVaSetValues(button,
			XtNbackground, pbg,
			XtNsurfaceColor, pbg,
			XtNborderColor, pbg,
			XtNhighlightThickness, 0,
			XtNcornerRadius, 0,
			NULL);
	}

	XtAddCallback(button, XtNcallback, action, ui);
	return button;
}

ats_wnd ats_buttons_set(ats_t *ui, ats_wnd on, ats_wnd alignto, const char *label,
	_platform_cb action, int is_vert, int number, int y) {
	Widget button = XtVaCreateManagedWidget("Buttons",
		xrCanvasWidgetClass, on,
		XtNlabel, label,
		XtNwidth, 80,
		XtNheight, 20,
		XtNcornerRadius, 4,
		XtNborderWidth, 0,
		XtNdoubleBuffer, True,
		XtNfont, main_athena_info->font_button,
		XtNborderColor, (ui->app->code > 2 ? 0x800000 : 0x8FAEC4),
		XtNx, ((number - 1) * 80),
		XtNy, ui->height - 26,
		XtNgridy, y,
		XtNgridx, number,
		XtNleft, XtChainLeft,
		XtNright, XtChainLeft,
		XtNtop, XtChainLeft,
		XtNbottom, XtChainBottom,
		XtNfromHoriz, alignto,
		NULL);

	if (is_vert == 1 && !ui->buttons_vert) {
		ui->buttons_vert = true;
		XtVaSetValues(button,
			XtNleft, XtChainRight,
			XtNright, XtChainRight,
			XtNtop, XtChainRight,
			XtNbottom, XtChainBottom,
			XtNfromVert, alignto,
			NULL);
	}

	XtAddCallback(button, XtNcallback, action, ui);
	return button;
}

static void display_track_cb(Widget w, XtPointer client_data, XEvent *event, Boolean *continue_to_dispatch) {
	Widget sub = (Widget)client_data;
	if (sub && event->type == ConfigureNotify) {
		XConfigureEvent *cevent = &event->xconfigure;
		Window child;
		int root_x, root_y;
		XTranslateCoordinates(cevent->display, cevent->window,
			RootWindow(cevent->display, DefaultScreen(cevent->display)),
			0, 0, &root_x, &root_y, &child);

		XtVaSetValues(sub, XtNx, root_x + 10, XtNy, root_y + 10, NULL);
	}
}

void ats_display_top(ats_wnd on, ats_wnd top, ats_wnd sync, bool remove) {
	if (!remove) {
		Display *dpy = XtDisplay(on);
		Window win = XtWindow(on);

		Atom wm_type = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
		Atom type_utility = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_UTILITY", False);
		XChangeProperty(dpy, win, wm_type, XA_ATOM, 32,
			PropModeReplace, (unsigned char *)&type_utility, 1);

		Atom wm_state = XInternAtom(dpy, "_NET_WM_STATE", False);
		Atom wm_above = XInternAtom(dpy, "_NET_WM_STATE_ABOVE", False);
		XChangeProperty(dpy, win, wm_state, XA_ATOM, 32, PropModeReplace, (unsigned char *)&wm_above, 1);

		XSetWMProtocols(dpy, win, NULL, 0);
		XSetInputFocus(dpy, win, RevertToParent, CurrentTime);
		if (sync && top)
			XtAddEventHandler(top, StructureNotifyMask, False, display_track_cb, sync);
	} else if (sync && top) {
		XtRemoveEventHandler(top, StructureNotifyMask, True, display_track_cb, sync);
	}
}

static void dialog_input_cb(Widget w, XtPointer client_data, XEvent *event, Boolean *continue_to_dispatch) {
	Widget inputbox = (Widget)client_data;
	if (event->type == KeyPress || event->type == KeyRelease) {
		if (inputbox) {
			XtDispatchEventToWidget(inputbox, event);
			*continue_to_dispatch = False;
		}
	}
}

FORCEINLINE ats_wnd ats_dialogwindow_set(ats_wnd on, const char *tag, unsigned long bg_color, const char *label, char *value) {
	int on_x, on_y;
	XtVaGetValues(on, XtNx, &on_x, XtNy, &on_y, NULL);
	ats_wnd bg_label, dialog = XtVaCreateManagedWidget(tag, dialogWidgetClass, on,
		XtNx, on_x + 10, XtNy, on_y + 10, XtNlabel, label, XtNvalue, value,
		XtNbackground, bg_color, NULL);

	if ((bg_label = XtNameToWidget(dialog, "label")))
		XtVaSetValues(bg_label, XtNbackground, bg_color, XtNforeground, 0xFFFFFF, NULL);

	XtAddEventHandler(on, KeyPressMask | KeyReleaseMask, False, dialog_input_cb, XtNameToWidget(dialog, "value"));
	return dialog;
}

FORCEINLINE ats_wnd ats_modalwindow_set(ats_wnd on, const char *tagtitle) {
	return XtVaAppCreateShell(tagtitle, tagtitle, overrideShellWidgetClass, XtDisplay(on),
		XtNx, 25, XtNy, 25, NULL);
}

int ats_dialog_box(ats_t *ui, const char *title, Form *fill, int numFields, ats_form_cb verify) {
	int i, y = 0, max_width = 0, spacing = 30;

	/* calculate form width based off longest field width */
	for (i = 0; i < numFields; i++) {
		if (fill[i].width > max_width)
			max_width = fill[i].width;
	}

	ui->user_data = verify;
	ui->app->code = numFields;
	ui->use_icon = none_xpm;
	/* calculate form height based off number of text fields provided */
	if (ats_window(ui, title, max_width + 20, numFields * 49, -1)) {
		Widget text = NULL, form = ats_formwindow_set(ui->topLevel, 0);
		for (i = 0; i < numFields; i++) {
			/* Setup spacing between each `textfield` with `caption/label` */
			y += spacing;
			if (fill[i].caption)
				text = ats_labelfull_set("label", form, text, fill[i].caption, 6, y - 12, True);

			text = ats_field_set(ui, form, text, fill[i].value, 5, y - 5,
				fill[i].width, fill[i].kind, verify_field);

			XtAddCallback(text, XtNvalueChangedCallback, verify_field, ui);
			XtAddCallback(text, XtNtabCallback, tab_editable_field, ui);
			//XtAddCallback(text, XtNmodifyVerifyCallback, editable_field, ui);
			fill[i].index = text;
		}

		ats_wnd button = ats_button_set(ui, form, text, "Confirm", verify_form, 1);
		text = ats_button_set(ui, form, button, "Cancel", cancel_form, 1);

		/* Setup statusline area in form for `error` feedback*/
		ui->statusLine = ats_statusline_set(form, text, "Fill out", 0, 0, ui->width - 20);
		ats_foreground_set(ui->statusLine, "dark green");

		/* Store provided `Form` for `verify_form` button click verification process */
		ui->app->app_array = (void **)fill;
		ui->app->app_data = (void *)form;
		ui->app->name = ui->title;
		ui->app->wnd = ui->topLevel;
		ui->app->ats = ui;
		ui->wnd = ui->topLevel;
		if (numFields > 0 && fill[0].index) {
			XtSetKeyboardFocus(ui->topLevel, fill[0].index);
			if (XtIsRealized(fill[0].index))
				XSetInputFocus(XtDisplay(fill[0].index), XtWindow(fill[0].index), RevertToParent, CurrentTime);
			XtVaSetValues(fill[0].index, XtNdisplayCaret, True, NULL);
		}
		return 1;
	}

	return 0;
}

static size_t line_count(const char *text, const char *seps, int *count) {
	char *last, *tok, *data;
	int i;
	size_t max_line_size = 0, temp = 0;
	*count = 0;
	data = strdup(text);
	for (tok = strtok(data, seps); tok != NULL; tok = strtok(NULL, seps)) {
		temp = strlen(tok);
		if (temp > max_line_size)
			max_line_size = temp;
		(*count)++;
	}

	free(data);
	return max_line_size;
}

void ats_center(ats_wnd on) {
	Position x, y;
	Dimension w1, h1;
	Window root;
	int rx, ry, rw, rh, rb, rd;

	XtVaGetValues(on, XtNwidth, &w1, XtNheight, &h1, NULL);
	XGetGeometry(XtDisplay(on), DefaultRootWindow(XtDisplay(on)), &root, &rx, &ry, &rw, &rh, &rb, &rd);
	x = (rw - w1) / 2;
	y = (rh - h1) / 2;
	XtVaSetValues(on, XtNx, x,XtNy, y, NULL);
}

static void close_clicked(Widget self, XtPointer client, XtPointer data) {
	ats_t *ui = (ats_t *)client;
	ui->app->is_alert = false;
	ats_cancel(self);
}

static void ats_about_dialog(char **xpm_data, char *pixmap, char *message) {
	Widget topbox, label, command, image;
	int textLines = 0;
	ats_t ui = {0};
	size_t width = line_count(message, "\n", &textLines);

	ui.use_icon = xpm_data ? xpm_data : info_xpm;
	if (ats_window(&ui, "About", (width * 8) + 80, (textLines * 45), -1)) {
		topbox = XtVaCreateManagedWidget("topbox",
			rudegridWidgetClass, ui.topLevel,
			XtNxLayout, "10 60 4 50% 60 50% 4 60 10",
			XtNyLayout, "4 50% 60 50% 4 22 10",
			NULL);

		if (xpm_data) {
			image = ats_xpmdata_set(topbox, xpm_data);
		} else if (pixmap && strcmp(pixmap, INFO_ICON) != 0) {
			image = ats_image_set(topbox, pixmap);
		} else {
			image = ats_xpmdata_set(topbox, info_xpm);
		}

		if (image)
			XtVaSetValues(image, XtNgridx, 1, XtNgridy, 2, NULL);

		label = XtVaCreateManagedWidget("label",
			labelWidgetClass, topbox,
			XtNlabel, message ? message : "",
			XtNfont, main_athena_info->font,
			XtNborderWidth, 0,
			XtNgridx, 3,
			XtNgridy, 1,
			XtNgridWidth, 7,
			XtNgridHeight, 3,
			NULL);

		command = XtVaCreateManagedWidget("command",
			xrCanvasWidgetClass, topbox,
			XtNgridx, 4,
			XtNgridy, 5,
			XtNlabel, "OK",
			XtNfont, main_athena_info->font_button,
			XtNborderWidth, 0,
			XtNheight, 22,
			XtNwidth, 80,
			XtNcornerRadius, 4,
			NULL);

		XtAddCallback(command, XtNcallback, close_clicked, &ui);

		ui.app->app_data = topbox;
		ui.app->name = ui.title;
		ui.app->wnd = ui.topLevel;
		ui.app->ats = &ui;
		ui.app->is_alert = true;
		ui.wnd = ui.topLevel;

		ats_center(ui.wnd);
		ats_active(&ui);
		ats_destroy(&ui);
	}
}

void ats_about_box(char *pixmap, char *message) {
	ats_about_dialog(NULL, pixmap, message);
}

void ats_about_xpm(char **xpm_data, char *message) {
	ats_about_dialog(xpm_data, NULL, message);
}

void ats_about_athena(void) {
	char b[1024];
	sprintf(b, "%s\n\nhttps://github.com/zelang-dev/athena",
		_("This program is part of Athena Toolset,\n"
			"an effort to create a full-featured, graphical\n"
			"user inteface package for Unix and X."));
	ats_about_dialog(athena, NULL, b);
}

static int ats_message_dialog(char **xpm_data, const char *title, const char *message, Button *buttons, int numButtons) {
	ats_t ui = {0};
	int i = -1, but_h, but_w, textLines = 0;
	char layout[256] = "100%";
	size_t width = line_count(message, "\n", &textLines);

	but_w = numButtons == 1 ? 54 : (numButtons * 22) + 40;
	but_h = numButtons == 1 ? 18 : (numButtons * 6);

	if (xpm_data) {
		ui.use_icon = xpm_data;
	} else if (numButtons > 2) {
		ui.use_icon = security;
	} else if (numButtons == 2) {
		ui.use_icon = why_xpm;
	} else {
		ui.use_icon = info_xpm;
	}

	if (ats_window(&ui, title, (width * 9) + but_w,
		(textLines * 42) + but_h, -1)) {
		ui.app->code = numButtons;

		for (i = 0; i < numButtons; i++)
			strncat(layout, " 70", sizeof(layout) - strlen(layout) - 1);

		strncat(layout, " 0", sizeof(layout) - strlen(layout) - 1);
		ats_wnd grid = XtVaCreateManagedWidget("topbox",
			rudegridWidgetClass, ui.wnd,
			XtNyLayout, "10 100% 10 20",
			XtNxLayout, layout,
			NULL);

		Widget text = NULL, prompt = ats_boxwindow_set(grid, 1);
		XtVaSetValues(prompt, XtNgridWidth, numButtons + 1, XtNhSpace, 8, NULL);
		ats_xpmdata_set(prompt, ui.use_icon);

		text = XtVaCreateManagedWidget("label", labelWidgetClass, prompt,
			XtNlabel, _((String)message),
			XtNgridWidth, ui.app->code + 1,
			XtNborder, 0,
			XtNfont, main_athena_info->font,
			XtNborderWidth, 0,
			XtNmargin, 0,
			XtNgridx, 0,
			XtNgridy, 1,
			XtNleft, XawChainLeft,
			XtNfromVert, text, NULL);

		for (i = 0; i < numButtons; i++) {
			buttons[i].ID = i + 1;
			text = ats_buttons_set(&ui, grid, text, buttons[i].label, alert_prompt_cb, true, i + 1, 3);
			buttons[i].result = text;
		}

		ui.app->app_data = prompt;
		ui.app->app_array = (void **)buttons;
		ui.app->name = ui.title;
		ui.app->wnd = ui.topLevel;
		ui.app->ats = &ui;
		ui.app->is_alert = true;
		ui.wnd = ui.topLevel;

		ats_active(&ui);
		i = ui.app->code;
		ats_destroy(&ui);
	}

	return i;
}

int ats_message_box(const char *title, const char *message, Button *buttons, int numButtons) {
	return ats_message_dialog(NULL, title, message, buttons, numButtons);
}

int ats_message_xpm(char **xpm_data, const char *title, const char *message, Button *buttons, int numButtons) {
	return ats_message_dialog(xpm_data, title, message, buttons, numButtons);
}

FORCEINLINE void ats_background_set(ats_wnd on, char *to_color) {
	Pixel px = xr_alloc_color(on, to_color);
	if (XtIsSubclass(on, xrCanvasWidgetClass)) {
		XtVaSetValues(on, XtNbackground, px, XtNsurfaceColor, px,
			XtNhoverColor, px, XtNborderColor, px, NULL);
	} else {
		XtVaSetValues(on, XtNbackground, px, NULL);
		if (XtIsComposite(on)) {
			WidgetList children = NULL;
			Cardinal num_children = 0, i;
			XtVaGetValues(on, XtNchildren, &children, XtNnumChildren, &num_children, NULL);
			for (i = 0; i < num_children; i++) {
				const char *name = XtName(children[i]);
				if (name && (strcmp(name, "check") == 0 || strcmp(name, "radio") == 0)) {
					XtVaSetValues(children[i], XtNbackground, px, NULL);
					XRenderCanvasRedraw(children[i]);
				}
			}
		}
	}
}

FORCEINLINE void ats_foreground_set(ats_wnd on, char *to_color) {
	XtVaSetValues(on, XtNforeground, xr_alloc_color(on, to_color), NULL);
}

FORCEINLINE ats_wnd ats_label_set(ats_wnd on, char *label) {
	return XtVaCreateManagedWidget("label", labelWidgetClass, on,
		XtNlabel, label, XtNfont, main_athena_info->font, XtNborderWidth, 0, NULL);
}

FORCEINLINE ats_wnd ats_labelalign_set(ats_wnd on, char *label, chain_type left, chain_type right) {
	return XtVaCreateManagedWidget("labelalign", labelWidgetClass, on,
		XtNlabel, label,
		XtNleft, left,
		XtNright, right, NULL);
}

FORCEINLINE ats_wnd ats_labelfull_set(char *tag, ats_wnd on, ats_wnd alignto,
	char *label, int x, int y, bool is_vert) {
	return XtVaCreateManagedWidget(tag, labelWidgetClass, on, XtNlabel, label,
		XtNfont, main_athena_info->font,
		XtNborder, 0,
		XtNborderWidth, 0,
		//XtNwidth, width,
		XtNheight, 9,
		XtNx, x,
		XtNy, y,
		XtNleft, XtChainLeft,
		(is_vert ? XtNfromVert : XtNfromHoriz), alignto, NULL);
}

FORCEINLINE ats_wnd ats_tabs_set(ats_t *ui, int row) {
	return xr_create_tabs(ui->grid, row);
}

FORCEINLINE ats_wnd ats_tabsbox_set(char *title, ats_wnd on) {
	ats_wnd page = XtVaCreateManagedWidget(title, boxWidgetClass, on,
		XtNborderWidth, 0, NULL);
	xr_tabs_register_page(on, title, page);
	return page;
}

FORCEINLINE ats_wnd ats_tabsgrid_set(char *title, ats_wnd on, const char *yLayout) {
	ats_wnd page = XtVaCreateManagedWidget(title, rudegridWidgetClass, on,
		XtNyLayout, yLayout, XtNborder, 0, XtNborderWidth, 0, NULL);
	xr_tabs_register_page(on, title, page);
	return page;
}

FORCEINLINE ats_wnd ats_boxwindow_set(ats_wnd on, int row) {
	return XtVaCreateManagedWidget("boxwindow", boxWidgetClass, on,
		XtNgridy, row, XtNy, row, XtNborderWidth, 0, NULL);
}

FORCEINLINE ats_wnd ats_boxspace_set(ats_wnd on, int vertical, int horizontal) {
	return XtVaCreateManagedWidget("boxspace", boxWidgetClass, on,
		XtNborderWidth, 0,
		XtNvSpace, vertical,
		XtNhSpace, horizontal, NULL);
}

FORCEINLINE ats_wnd ats_formwindow_set(ats_wnd on, int row) {
	return XtVaCreateManagedWidget("formwindow", formWidgetClass, on,
		XtNgridy, row, XtNy, row, XtNborder, 0, XtNborderWidth, 0, NULL);
}

FORCEINLINE void ats_callback_set(ats_wnd on, _platform_cb action, void *with) {
	XtAddCallback(on, XtNcallback, action, with);
}

FORCEINLINE ats_wnd ats_statusline_set(ats_wnd on, ats_wnd alignto, const char *initial, int x, int y, int width) {
	return XtVaCreateManagedWidget("statusline", labelWidgetClass, on,
		XtNwidth, width,
		XtNlabel, initial,
		XtNfont, main_athena_info->font,
		XtNborder, 0,
		XtNborderWidth, 0,
		XtNheight, 10,
		XtNx, x,
		XtNy, y,
		XtNgridy, y,
		XtNfromVert, alignto, NULL);
}

FORCEINLINE ats_wnd ats_status_set(ats_wnd on, const char *initial, int row, int width, int height) {
	return XtVaCreateManagedWidget("status", textfieldWidgetClass, on,
		XtNwidth, width,
		XtNstring, initial,
		XtNheight, height,
		XtNy, row,
		XtNgridy, row,
		XtNborder, 0,
		XtNborderWidth, 0,
		XtNdisplayCaret, False,
		XtNallowSelection, False,
		XtNresizable, True,
		XtNeditable, False, NULL);
}

static Boolean source_changed = FALSE;
FORCEINLINE void SourceChanged(Widget w, XtPointer  junk, XtPointer garbage) {
	XtRemoveCallback(w, XtNcallback, SourceChanged, NULL);
	source_changed = TRUE;
}

FORCEINLINE void ResetSourceChanged(Widget widget) {
	XtAddCallback(XawTextGetSource(widget), XtNcallback, SourceChanged, NULL);
	source_changed = FALSE;
}

/* Extract selected text (or full string fallback) from any Athena/Xaw/WWW widget */
static char *ats_extract_widget_text(Widget w, Boolean selection_only) {
	if (!w || !main_athena_info)
		return NULL;

	if (XtIsSubclass(w, asciiTextWidgetClass)) {
		XawTextPosition begin = 0, end = 0;
		XawTextGetSelectionPos(w, &begin, &end);
		if (end > begin) {
			Widget src = XawTextGetSource(w);
			XawTextBlock blk;
			size_t total = (size_t)(end - begin);
			char *out = (char *)malloc(total + 1);
			size_t copied = 0;
			XawTextPosition pos = begin;
			if (!out)
				return NULL;
			while (pos < end) {
				int to_read = (int)((end - pos) > 4096 ? 4096 : (end - pos));
				XawTextSourceRead(src, pos, &blk, to_read);
				if (blk.length <= 0)
					break;
				strncpy(out + copied, blk.ptr, (size_t)blk.length);
				copied += (size_t)blk.length;
				pos += blk.length;
			}
			out[copied] = '\0';
			return out;
		}
		if (!selection_only) {
			char *s = NULL;
			XtVaGetValues(w, XtNstring, &s, NULL);
			return s ? strdup(s) : NULL;
		}
		return NULL;
	}

	if (XtIsSubclass(w, richtextWidgetClass)) {
		RichtextWidget rw = (RichtextWidget)w;
		if (rw->richtext.sel_end > rw->richtext.sel_start && rw->richtext.text) {
			size_t len = rw->richtext.sel_end - rw->richtext.sel_start;
			char *out = malloc(len + 1);
			if (out) {
				memcpy(out, rw->richtext.text + rw->richtext.sel_start, len);
				out[len] = '\0';
			}
			return out;
		}
		if (!selection_only)
			return XawRichtextGetText(w);
		return NULL;
	}

	/* Fallback for custom widgets (e.g., WWW) that expose XtNstring or selection */
	if (!selection_only) {
		char *s = NULL;
		XtVaGetValues(w, XtNstring, &s, NULL);
		return s ? strdup(s) : NULL;
	}
	return NULL;
}

/* Insert pasted text at the cursor in any Athena/Xaw/WWW widget */
static void ats_insert_widget_text(Widget w, const char *text) {
	if (!w || !text || !*text)
		return;

	if (XtIsSubclass(w, asciiTextWidgetClass)) {
		XawTextBlock blk;
		XawTextPosition begin = 0, end = 0;
		XawTextGetSelectionPos(w, &begin, &end);
		if (end <= begin)
			begin = end = XawTextGetInsertionPoint(w);
		blk.firstPos = 0;
		blk.length = (int)strlen(text);
		blk.ptr = (char *)text;
		blk.format = FMT8BIT;
		XawTextReplace(w, begin, end, &blk);
		XawTextSetInsertionPoint(w, begin + blk.length);
		return;
	}

	if (XtIsSubclass(w, richtextWidgetClass)) {
		RichtextWidget rw = (RichtextWidget)w;
		if (rw->richtext.sel_end > rw->richtext.sel_start)
			XawRichtextDeleteRange(w, rw->richtext.sel_start, rw->richtext.sel_end);
		XawRichtextInsertText(w, XawRichtextGetCursor(w), text, -1);
		return;
	}

	XtVaSetValues(w, XtNstring, (XtArgVal)text, NULL);
}

void ats_clipboard_set_text(const char *text, Boolean make_primary) {
	ats_t *ui = main_athena_info;
	if (!ui || !text || !*text)
		return;

	free(ui->clipboard_buf);
	ui->clipboard_buf = strdup(text);
	free(ui->html_buf);
	ui->html_buf = NULL;
	if (make_primary) {
		free(ui->primary_buf);
		ui->primary_buf = strdup(text);
	}

	if (ui->dpy && ui->win) {
		XSetSelectionOwner(ui->dpy, ui->clipboardAtom, ui->win, CurrentTime);
		if (make_primary)
			XSetSelectionOwner(ui->dpy, ui->primaryAtom, ui->win, CurrentTime);
		XStoreBytes(ui->dpy, text, (int)strlen(text));
		XFlush(ui->dpy);
	}
}

void ats_clipboard_set_html(const char *html, const char *plain_fallback) {
	ats_t *ui = main_athena_info;
	if (!ui || !html || !*html)
		return;

	const char *plain = (plain_fallback && *plain_fallback) ? plain_fallback : html;
	ats_clipboard_set_text(plain, True);
	free(ui->html_buf);
	ui->html_buf = strdup(html);
}

void copyToClipboard(Widget w) {
	char *text = ats_extract_widget_text(w, True);
	if (!text)
		text = ats_extract_widget_text(w, False);
	if (text) {
		ats_clipboard_set_text(text, False);
		free(text);
	}
}

void copyToBoth(Widget w) {
	char *text = ats_extract_widget_text(w, True);
	if (!text)
		text = ats_extract_widget_text(w, False);
	if (text) {
		ats_clipboard_set_text(text, True);
		free(text);
	}
}

void pasteFromClipboard(Widget w) {
	ats_t *ui = main_athena_info;
	if (!ui || !ui->dpy || !ui->win)
		return;
	ui->paste_target = w;
	XConvertSelection(ui->dpy, ui->clipboardAtom, ui->utf8Atom,
		ui->utf8Atom, ui->win, CurrentTime);
	XFlush(ui->dpy);
}

void pasteFromPrimary(Widget w) {
	ats_t *ui = main_athena_info;
	if (!ui || !ui->dpy || !ui->win)
		return;
	ui->paste_target = w;
	XConvertSelection(ui->dpy, ui->primaryAtom, ui->utf8Atom,
		ui->utf8Atom, ui->win, CurrentTime);
	XFlush(ui->dpy);
}

/* Auto-own PRIMARY when selection changes in AsciiText */
void ats_clipboard_selection(Widget w, XtPointer client_data, XtPointer call_data) {
	ats_t *ui = main_athena_info;
	char *text;
	(void)client_data;
	(void)call_data;

	if (!ui)
		return;
	text = ats_extract_widget_text(w, True);
	if (text && *text) {
		free(ui->primary_buf);
		ui->primary_buf = text;
		if (ui->dpy && ui->win) {
			XSetSelectionOwner(ui->dpy, ui->primaryAtom, ui->win, CurrentTime);
			XFlush(ui->dpy);
		}
	} else {
		free(text);
	}
}

/* Global keyboard/mouse handler attached to every widget */
void ats_clipboard_keyhandler(Widget w, XtPointer client_data, XEvent *event, Boolean *cont) {
	(void)client_data;

	/* Let WWW widget handle its own selection/clipboard actions */
	if (w && XtParent(w) && strcmp(XtName(w), "child") == 0
		&& XtParent(w) && strcmp(XtName(XtParent(w)), "clip") == 0) {
		return;
	}

	if (event->type == KeyPress) {
		KeySym keysym;
		char buffer[16];
		XLookupString(&event->xkey, buffer, sizeof(buffer), &keysym, NULL);

		unsigned int state = event->xkey.state;
		if ((state & ControlMask) && (keysym == XK_c || keysym == XK_C)) {
			copyToBoth(w);
			if (cont) *cont = False;
		} else if ((state & ControlMask) && (keysym == XK_x || keysym == XK_X)) {
			copyToBoth(w);
			if (XtIsSubclass(w, asciiTextWidgetClass)) {
				XawTextPosition b = 0, e = 0;
				XawTextGetSelectionPos(w, &b, &e);
				if (e > b) {
					XawTextBlock empty = {0, 0, "", FMT8BIT};
					XawTextReplace(w, b, e, &empty);
				}
			} else if (XtIsSubclass(w, richtextWidgetClass)) {
				RichtextWidget rw = (RichtextWidget)w;
				if (rw->richtext.editable && rw->richtext.sel_end > rw->richtext.sel_start)
					XawRichtextDeleteRange(w, rw->richtext.sel_start, rw->richtext.sel_end);
			}
			if (cont) *cont = False;
		} else if ((state & ControlMask) && (keysym == XK_v || keysym == XK_V)) {
			pasteFromClipboard(w);
			if (cont) *cont = False;
		} else if ((state & ShiftMask) && keysym == XK_Insert) {
			pasteFromPrimary(w);
			if (cont) *cont = False;
		}
	} else if (event->type == ButtonRelease && event->xbutton.button == Button2) {
		pasteFromPrimary(w);
		if (cont) *cont = False;
	}
}

/* Handle SelectionRequest on ui->win: serve TARGETS, UTF8_STRING, STRING, TEXT */
void handleSelectionRequest(Widget w, XEvent *event) {
	ats_t *ui = main_athena_info;
	XSelectionRequestEvent *req = &event->xselectionrequest;
	XSelectionEvent sel;
	const char *text = NULL;
	(void)w;

	if (!ui)
		return;

	if (req->property == None) {
		req->property = req->target;
	}

	memset(&sel, 0, sizeof(sel));
	sel.type = SelectionNotify;
	sel.display = req->display;
	sel.requestor = req->requestor;
	sel.selection = req->selection;
	sel.target = req->target;
	sel.time = req->time;
	sel.property = None;

	if (req->selection == ui->primaryAtom)
		text = ui->primary_buf ? ui->primary_buf : ui->clipboard_buf;
	else
		text = ui->clipboard_buf ? ui->clipboard_buf : ui->primary_buf;

	if (req->target == ui->targetsAtom) {
		Atom targets[5];
		int ntargets = 0;
		targets[ntargets++] = ui->targetsAtom;
		if (ui->html_buf && req->selection == ui->clipboardAtom)
			targets[ntargets++] = ui->htmlAtom;
		targets[ntargets++] = ui->utf8Atom;
		targets[ntargets++] = XA_STRING;
		targets[ntargets++] = XInternAtom(ui->dpy, "TEXT", False);
		XChangeProperty(ui->dpy, req->requestor, req->property,
			XA_ATOM, 32, PropModeReplace, (unsigned char *)targets, ntargets);
		sel.property = req->property;
	} else if (req->target == ui->htmlAtom && ui->html_buf && req->selection == ui->clipboardAtom) {
		XChangeProperty(ui->dpy, req->requestor, req->property,
			req->target, 8, PropModeReplace,
			(unsigned char *)ui->html_buf, (int)strlen(ui->html_buf));
		sel.property = req->property;
	} else if (text != NULL &&
		(req->target == ui->utf8Atom || req->target == XA_STRING ||
			req->target == XInternAtom(ui->dpy, "TEXT", False))) {
		XChangeProperty(ui->dpy, req->requestor, req->property,
			req->target, 8, PropModeReplace,
			(unsigned char *)text, (int)strlen(text));
		sel.property = req->property;
	}

	XSendEvent(ui->dpy, req->requestor, False, 0, (XEvent *)&sel);
	XFlush(ui->dpy);
}

/* Handle SelectionNotify on ui->win: insert into ui->paste_target with fallbacks */
void handleSelectionNotify(Widget w, XEvent *event) {
	ats_t *ui = main_athena_info;
	Widget target;
	(void)w;

	if (!ui)
		return;

	target = ui->paste_target;

	if (event->xselection.property == None) {
		/* 1. If UTF8_STRING failed on CLIPBOARD, retry XA_STRING */
		if (event->xselection.selection == ui->clipboardAtom &&
			event->xselection.target == ui->utf8Atom) {
			XConvertSelection(ui->dpy, ui->clipboardAtom, XA_STRING,
				XA_STRING, ui->win, CurrentTime);
			return;
		}
		/* 2. If CLIPBOARD failed completely, fall back to PRIMARY */
		if (event->xselection.selection == ui->clipboardAtom) {
			XConvertSelection(ui->dpy, ui->primaryAtom, ui->utf8Atom,
				ui->utf8Atom, ui->win, CurrentTime);
			return;
		}
		/* 3. Final fallback: internal buffer or XA_CUT_BUFFER0 */
		if (ui->clipboard_buf && target) {
			ats_insert_widget_text(target, ui->clipboard_buf);
		} else if (target) {
			int nbytes = 0;
			char *cut = XFetchBytes(ui->dpy, &nbytes);
			if (cut && nbytes > 0) {
				char *tmp = (char *)malloc((size_t)nbytes + 1);
				if (tmp) {
					memcpy(tmp, cut, (size_t)nbytes);
					tmp[nbytes] = '\0';
					ats_insert_widget_text(target, tmp);
					free(tmp);
				}
			}
			if (cut) XFree(cut);
		}
		return;
	}

	Atom actualType;
	int actualFormat;
	unsigned long nitems, bytesAfter;
	unsigned char *prop = NULL;
	if (XGetWindowProperty(ui->dpy, ui->win, event->xselection.property, 0, (~0L),
		True, AnyPropertyType, &actualType, &actualFormat, &nitems, &bytesAfter, &prop) == Success) {
		if (prop && nitems > 0 && target) {
			char *tmp = (char *)malloc(nitems + 1);
			if (tmp) {
				memcpy(tmp, prop, nitems);
				tmp[nitems] = '\0';
				ats_insert_widget_text(target, tmp);
				free(tmp);
			}
		}
		if (prop)
			XFree(prop);
	}
}

void ats_clipboard_bind(ats_wnd w) {
	if (!w)
		return;
	XtAddEventHandler(w, KeyPressMask | ButtonReleaseMask, False,
		ats_clipboard_keyhandler, NULL);
}

static void ats_viewport_wheel_step(Widget vp, int delta_y) {
	if (!vp || !XtIsSubclass(vp, viewportWidgetClass)) return;
	Widget clip = XtNameToWidget(vp, "clip");
	if (!clip) return;

	/* Find the reparented scrolled child inside Viewport */
	WidgetList children = NULL;
	Cardinal num = 0, i;
	Widget child = NULL;
	XtVaGetValues(vp, XtNchildren, &children, XtNnumChildren, &num, NULL);
	for (i = 0; i < num; i++) {
		const char *nm = XtName(children[i]);
		if (nm && strcmp(nm, "clip") != 0 && strcmp(nm, "threeD") != 0 &&
			strcmp(nm, "vertical") != 0 && strcmp(nm, "horizontal") != 0) {
			child = children[i];
			break;
		}
	}
	if (!child) return;

	Position cur_x = 0, cur_y = 0;
	XtVaGetValues(child, XtNx, &cur_x, XtNy, &cur_y, NULL);
	/* XawViewportSetCoordinates takes positive scroll offsets */
	int next_y = (int)(-cur_y) + delta_y;
	if (next_y < 0) next_y = 0;
	XawViewportSetCoordinates(vp, (Position)(-cur_x), (Position)next_y);
}

static void ats_wheel_event_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	(void)client;
	if (!w || !ev || ev->type != ButtonPress) return;
	if (ev->xbutton.button != Button4 && ev->xbutton.button != Button5) return;

	/* Let WWW widget handle its own wheel translations */
	if (XtParent(w) && XtParent(XtParent(w)) &&
		strcmp(XtName(w), "child") == 0 &&
		strcmp(XtName(XtParent(w)), "clip") == 0) {
		return;
	}

	int dir = (ev->xbutton.button == Button4) ? -1 : 1;

	/* Walk up to the nearest enclosing Viewport and scroll it smoothly */
	Widget p = w;
	while (p) {
		if (XtIsSubclass(p, viewportWidgetClass)) {
			ats_viewport_wheel_step(p, dir * 36);
			if (cont) *cont = False;
			return;
		}
		p = XtParent(p);
	}
}

static void ats_viewport_child_eh(Widget w, XtPointer client, XEvent *ev, Boolean *cont) {
	(void)client; (void)cont;
	if (!w || !ev || ev->type != CreateNotify) return;
	Widget child = XtWindowToWidget(XtDisplay(w), ev->xcreatewindow.window);
	if (child && child != w)
		XtAddEventHandler(child, ButtonPressMask, False, ats_wheel_event_eh, NULL);
}

static void ats_bind_wheel_translations(Widget w) {
	if (!w) return;
	if (XtIsSubclass(w, asciiTextWidgetClass)) {
		static XtTranslations text_wheel_trans = NULL;
		if (!text_wheel_trans) {
			text_wheel_trans = XtParseTranslationTable(
				"<Btn4Down>: scroll-one-line-down() scroll-one-line-down() scroll-one-line-down()\n"
				"<Btn5Down>: scroll-one-line-up() scroll-one-line-up() scroll-one-line-up()\n");
		}
		XtOverrideTranslations(w, text_wheel_trans);
	} else if (XtIsSubclass(w, viewportWidgetClass)) {
		XtAddEventHandler(w, ButtonPressMask, False, ats_wheel_event_eh, NULL);
		XtAddEventHandler(w, SubstructureNotifyMask, False, ats_viewport_child_eh, NULL);
		Widget clip = XtNameToWidget(w, "clip");
		if (clip) {
			XtAddEventHandler(clip, ButtonPressMask, False, ats_wheel_event_eh, NULL);
			XtAddEventHandler(clip, SubstructureNotifyMask, False, ats_viewport_child_eh, NULL);
		}
	} else if (XtIsSubclass(w, listWidgetClass)) {
		XtAddEventHandler(w, ButtonPressMask, False, ats_wheel_event_eh, NULL);
	}
}

ats_wnd ats_ascii_set(ats_wnd on, ats_str tagtitle, char *buffer, ats_editmode mode,
	ats_texttype type, int width, int height) {
	Widget textwindow = XtVaCreateManagedWidget(tagtitle, asciiTextWidgetClass, on,
		XtNtype, type,
		XtNeditType, mode,
		XtNscrollVertical, XawtextScrollWhenNeeded,
		XtNscrollHorizontal, XawtextScrollWhenNeeded,
		XtNwidth, width,
		XtNheight, height,
		XtNshowGrip, True,
		XtNstring, buffer,
		XtNfont, (main_athena_info && main_athena_info->font
			? main_athena_info->font
			: XLoadQueryFont(XtDisplayOfObject(on), helvetica)),
		XtNborder, 0,
		XtNborderWidth, 0,
		XtNborderColor, ATHENA_COLOR,
		XtNbackground, 0xFFFFFF,
		NULL);

	Widget src = XawTextGetSource(textwindow);
	if (src)
		XtAddCallback(src, XtNcallback, ats_clipboard_selection, NULL);
	ats_bind_wheel_translations(textwindow);
	ats_clipboard_bind(textwindow);
	return textwindow;
}

ats_wnd ats_console(ats_wnd on, ats_str title, char *buffer, int width, int height) {

	Widget textwindow = ats_ascii_set(on, title, buffer, XawtextRead, XawAsciiString, width, height);
	return textwindow;
}

static void ats_opendlg_done_cb(ats_wnd self, XtPointer client, XtPointer filepath) {
	ats_t *dlg = (ats_t *)client;
	if (dlg && filepath) {
		free(dlg->user_data);
		dlg->user_data = strdup((const char *)filepath);
	}
	ats_cancel(self);
}

void ats_editfile(ats_wnd self, XtPointer parent, XtPointer filepath) {
	ats_t ui = {0};

	if (filepath == NULL) {
		if (self) ats_cancel(self);
		return;
	}

	if (parent) {
		ats_opendlg_done_cb(self, parent, filepath);
		return;
	}

	ui.use_icon = editor_xpm;
	if (ats_window(&ui, (const char *)filepath, 400, 400, false)) {
		Widget textwindow = ats_ascii_set(ui.topLevel, "editfile", (char *)filepath,
			XawtextEdit, XawAsciiFile, 400, 400);
		ResetSourceChanged(textwindow);

		ui.wnd = ui.topLevel;
		ui.app->wnd = ui.topLevel;
		ui.app->app_data = textwindow;
		ui.app->name = (const char *)filepath;
		ui.app->ats = &ui;

		ats_active(&ui);
		ats_destroy(&ui);
	}
}

void ats_open_dialog(app_t *self, _platform_cb open_handler) {
	(void)self;
	ats_t ui = {0};
	char *filter = "*";
	char *dir = "./";
	char *initial = "";

	ui.use_icon = fld_open_xpm;
	if (ats_window(&ui, "Open Dialog", 400, 400, false)) {
		Widget fileSelect = XtVaCreateManagedWidget("fileSelector",
			fileSelectWidgetClass, ui.topLevel, NULL, 0);

		if (open_handler)
			XtAddCallback(fileSelect, XtNcallback, open_handler, &ui);
		else
			XtAddCallback(fileSelect, XtNcallback, (XtCallbackProc)ats_opendlg_done_cb, &ui);

		FileSelectSet(fileSelect, dir, filter, initial);
		ui.app->app_data = (void *)fileSelect;
		ui.app->name = "Select File";
		ui.app->wnd = ui.topLevel;
		ui.app->ats = &ui;

		ats_active(&ui);
		char *chosen = (char *)ui.user_data;
		ui.user_data = NULL;
		ats_destroy(&ui);

		if (chosen) {
			ats_editfile(NULL, NULL, chosen);
			free(chosen);
		}
	}
}

void ats_save_dialog(app_t *self, _platform_cb save_handler) {
	//XawAsciiSaveAsFile(XawTextGetSource(self), data);
	//ResetSourceChanged(self);
}

void ats_cancel(ats_wnd self) {
	Display *display = XtDisplayOfObject(self);
	Window win = XtWindowOfObject(self);
	XEvent ev;

	memset(&ev, 0, sizeof(ev));
	ev.xclient.type = ClientMessage;
	ev.xclient.window = win;
	ev.xclient.message_type = XInternAtom(display, "WM_PROTOCOLS", true);
	ev.xclient.format = 32;
	ev.xclient.data.l[0] = XInternAtom(display, "WM_DELETE_WINDOW", false);
	ev.xclient.data.l[1] = CurrentTime;
	XSendEvent(display, win, False, NoEventMask, &ev);
	XSync(display, False);
}

void ats_active(ats_t *ui) {
	XtAppContext context = XtWidgetToApplicationContext((Widget)ui->app->app_data);
	if (!ui->dpy) {
		ui->dpy = XtDisplayOfObject((Widget)ui->app->app_data);
		XtRealizeWidget(ui->app->wnd);

		ui->win = XtWindow(ui->app->wnd);
		ui->wmDeleteMessage = ats_display_wm(ui->dpy, ui->win, athena, NULL, NULL);
		XStoreName(ui->dpy, ui->win, ui->app->name);
		XMapWindow(ui->dpy, ui->win);
	} else {
		XStoreName(ui->dpy, ui->win, ui->app->name);
		XFlush(ui->dpy);
	}

	for (;;) {
		XtAppNextEvent(context, &ui->xev);
		if (ui->xev.type == SelectionRequest && ui->app->app_data) {
			handleSelectionRequest((Widget)ui->app->app_data, &ui->xev);
		} else if (ui->xev.type == SelectionNotify && ui->app->app_data) {
			handleSelectionNotify((Widget)ui->app->app_data, &ui->xev);
		}

		XtDispatchEvent(&ui->xev);
		if (ui->xev.xclient.type == ClientMessage && !ui->app->is_alert
			&& ui->xev.xclient.data.l[0] == ui->wmDeleteMessage) {
			if (ui->av.video_set) {
				if (ui->av.pip_mode)
					toggle_pip(&ui->av);

				if (ui->av.is_fullscreen)
					toggle_fullscreen(&ui->av);

				XFlush(ui->av.display);
			}

			if (ui->closer)
				ui->closer();
			break;
		} else if (ui->av.video_set) {
			if (ui->av.pip_mode && ui->av.pip_win && ui->xev.type == ConfigureNotify
				&& ui->xev.xconfigure.window == ui->av.pip_win) {
				pip_resize(&ui->av, ui->xev.xconfigure.width, ui->xev.xconfigure.height);
			} else if (ui->xev.type == KeyPress) {
				pthread_mutex_lock(&ui->av.media_mutex);
				KeySym key = XLookupKeysym(&ui->xev.xkey, 0);
				if (ui->av.is_fullscreen && key == XK_End)
					toggle_fullscreen(&ui->av);
				else if (key == XK_Escape)
					ui->av.state = STATE_STOPPED;
				pthread_mutex_unlock(&ui->av.media_mutex);
			}
		}
	}
	//XtUnrealizeWidget(ui->app->wnd);
}

static void ats_timemenu_cb(XtPointer self, XtIntervalId *id) {
	timedaction_t *delayed = (timedaction_t *)self;
	if (delayed->bar->override)
		((_platform_cb)delayed->item.action)(self,
			(delayed->bar->override_data ? delayed->bar->override_data : delayed->item.data), delayed->data);
	else
		delayed->item.action(delayed->app, delayed->item.data);

	free(delayed);
}

static void ats_menu_cb(Widget self, XtPointer client, XtPointer data) {
	ats_t *ui = (ats_t *)client;
	menu_bar_t *menubar = ui->bar_info;
	int i, r, number_items, number_menu = menubar->num_menus;
	for (r = 0; r < number_menu; r++) {
		menu_t *menu = &(menubar->menus[r]);
		menuitem_t *items = menu->items;
		number_items = menu->num_items;
		for (i = 0; i < number_items; i++) {
			if (self == items[i].index) {
				ui->app->ats = ui;
				ui->app->wnd = ui->topLevel;
				ui->app->self = self;
				if (items[i].action) {
					timedaction_t *delay = malloc(sizeof(timedaction_t));
					if (delay) {
						delay->app = ui->app;
						delay->bar = menubar;
						delay->item = items[i];
						delay->data = data;
						XtAppAddTimeOut(ui->app_con, 1, ats_timemenu_cb, delay);
					}
				}
				return;
			}
		}
	}
}

int ats_menu_set(ats_t *ui, int num_menu, menuitem_t *items, int numof_items, int menu_id, char *name) {
	int r = 0;
	menu_t *menu = &(ui->bar_info->menus[num_menu]);

	menu->num_items = numof_items;
	menu->selected = none_selected;
	menu->menu_id = menu_id;
	menu->items = items;
	char clean_name[64];
	xr_parse_mnemonic(name, clean_name, sizeof(clean_name), &(KeySym){NoSymbol}, &(int) { -1 });
	snprintf(menu->menu_name, sizeof(menu->menu_name), "%smenu", clean_name);
	Widget menubutton = xr_create_menubutton(ui->bar_info->hMenubar, _(name), menu->menu_name, &menu->hMenu);
	if (menubutton && menu->hMenu) {
		XtInstallAccelerators(ui->bar_info->hMenubar, menu->hMenu);
		// add menu items
		for (r = 0; r < numof_items; r++) {
			if (items[r].item_name == NULL && items[r].action == NULL) {
				XtVaCreateManagedWidget("-", smeLineObjectClass, menu->hMenu, NULL);
			} else {
				if (items[r].alphaKey != NULL) {
					char alphaKey[65] = {0};
					char alpha[65] = {0};
					snprintf(alphaKey, sizeof(alphaKey), "%s  Ctrl+%s", items[r].item_name, items[r].alphaKey);
					menubutton = XtVaCreateManagedWidget(items[r].item_name,
						smeBSBObjectClass, menu->hMenu,
						XtNlabel, _(alphaKey),
						XtNborderWidth, 0,
						XtNfont, (ui->font == NULL ? main_athena_info->font : ui->font),
						XtNbackground, xr_alloc_color(menu->hMenu, "#DBEAFE"),
						XtNforeground, xr_alloc_color(menu->hMenu, "#0F172A"),
						NULL);
					snprintf(alpha, sizeof(alpha),
						"<Ctrl>%s:	hotkey(%s)\n", items[r].alphaKey, items[r].item_name);
					strncat(ui->bar_info->trans, alpha,
						sizeof(ui->bar_info->trans) - strlen(ui->bar_info->trans) - 1);
				} else {
					menubutton = XtVaCreateManagedWidget(items[r].item_name,
						smeBSBObjectClass, menu->hMenu,
						XtNlabel, _(items[r].item_name),
						XtNborderWidth, 0,
						XtNfont, (ui->font == NULL ? main_athena_info->font : ui->font),
						XtNbackground, xr_alloc_color(menu->hMenu, "#DBEAFE"),
						XtNforeground, xr_alloc_color(menu->hMenu, "#0F172A"),
						NULL);
				}
				items[r].index = menubutton;
				XtAddCallback(menubutton, XtNcallback, ats_menu_cb, ui);
			}
		}

		// Apply translations to toplevel
		XtOverrideTranslations(ui->topLevel, XtParseTranslationTable(ui->bar_info->trans));
		if (XtIsRealized(ui->topLevel))
			XtRealizeWidget(ui->bar_info->hMenubar);
	}

	return r;
}

int ats_font_set(ats_t *ui, const char *font) {
	ui->font = XLoadQueryFont(XtDisplayOfObject(ui->topLevel), font);
	if (ui->xr_font) {
		ats_xrfont_free(ui->xr_font);
		ui->xr_font = NULL;
	}

	ui->xr_font = ats_xrfont_load_named(ui->topLevel, font);
	if (ui->xr_font) {
		ats_xrfont_set_default(ui->xr_font);
	}

	return (ui->font != NULL || ui->xr_font != NULL);
}

int ats_menubar_set(ats_t *ui, int numof_menus) {
	if ((ui->bar_info = (menu_bar_t *)calloc(1, sizeof(menu_bar_t)))) {
		ui->grid = (ui->toolheight)
			? ats_windowgrid_set(ui, 26, ui->toolheight, 20)
			: ats_gridthree_set(ui->topLevel, 26, 20);
		XtVaSetValues(ui->grid,
			XtNwidth, ui->width,
			XtNheight, ui->height,
			XtNbackground, xr_alloc_color(ui->topLevel, "#FFFFFF"),
			NULL);
		ui->bar_info->menubox = ats_grid_set(ui->grid);
		XtVaSetValues(ui->bar_info->menubox, XtNbackground,
			xr_alloc_color(ui->grid, "#FFFFFF"), NULL);
		ui->bar_info->hMenubar = xr_create_menubar(ui->bar_info->menubox);
		ui->bar_info->num_menus = numof_menus;
		ui->bar_info->menus = (menu_t *)calloc(1, GetNumMenus(ui->bar_info) * sizeof(menu_t));
		ui->bar_info->state = 0;
		if (XtIsRealized(ui->topLevel))
			XtRealizeWidget(ui->grid);
		return 1;
	}

	return 0;
}

static int _ATS_KEYCODES[124] = {XK_BackSpace,8,XK_Delete,127,XK_Down,18,XK_End,5,XK_Escape,27,XK_Home,2,XK_Insert,26,XK_Left,20,XK_Page_Down,4,XK_Page_Up,3,XK_Return,10,XK_Right,19,XK_Tab,9,XK_Up,17,XK_apostrophe,39,XK_backslash,92,XK_bracketleft,91,XK_bracketright,93,XK_comma,44,XK_equal,61,XK_grave,96,XK_minus,45,XK_period,46,XK_semicolon,59,XK_slash,47,XK_space,32,XK_a,65,XK_b,66,XK_c,67,XK_d,68,XK_e,69,XK_f,70,XK_g,71,XK_h,72,XK_i,73,XK_j,74,XK_k,75,XK_l,76,XK_m,77,XK_n,78,XK_o,79,XK_p,80,XK_q,81,XK_r,82,XK_s,83,XK_t,84,XK_u,85,XK_v,86,XK_w,87,XK_x,88,XK_y,89,XK_z,90,XK_0,48,XK_1,49,XK_2,50,XK_3,51,XK_4,52,XK_5,53,XK_6,54,XK_7,55,XK_8,56,XK_9,57};

int ats_handler(ats_t *ui) {
	XFlush(ui->dpy);
	while (true) {
		if (!ui->app_con || ui->exited)
			return 0;

		XtAppNextEvent(ui->app_con, &ui->xev);
		if (ui->xev.type == SelectionRequest) {
			handleSelectionRequest(ui->wnd, &ui->xev);
		} else if (ui->xev.type == SelectionNotify) {
			handleSelectionNotify(ui->wnd, &ui->xev);
		}

		XtDispatchEvent(&ui->xev);
		switch (ui->xev.type) {
			case ConfigureNotify:
				break;
			case KeyPress:
			case KeyRelease: {
					int m = ui->xev.xkey.state;
					KeySym k = XkbKeycodeToKeysym(ui->dpy, ui->xev.xkey.keycode, 0, 0);
					ui->mod = (!!(m & ControlMask)) | (!!(m & ShiftMask) << 1)
						| (!!(m & Mod1Mask) << 2) | (!!(m & Mod4Mask) << 3);
					if (ui->xev.type == KeyPress && k) {
						if (ui->mod & 1)
							_hotkey(ui, (int)k);
						else if ((ui->mod & 4) && ui->bar_info && ui->bar_info->hMenubar)
							xr_menubar_trigger_mnemonic(ui->bar_info->hMenubar, k);
					}
					break;
				}
			case ButtonPress:
			case ButtonRelease:
				ui->mouse = (ui->xev.type == ButtonPress);
				break;
			case MotionNotify:
				ui->x = ui->xev.xmotion.x, ui->y = ui->xev.xmotion.y;
				break;
			case Expose:
				if (ui->bar_info)
					XGetWindowAttributes(ui->dpy, ui->win, &(ui->bar_info->gwa));
				break;
			case ClientMessage:
				if (ui->xev.xclient.data.l[0] == ui->wmDeleteMessage) {
					if (ui->av.video_set) {
						if (ui->app->is_video) {
							if (ui->app->ats->av.pip_mode)
								toggle_pip(&ui->app->ats->av);
							if (ui->app->ats->av.is_fullscreen)
								toggle_fullscreen(&ui->app->ats->av);
							XFlush(ui->app->ats->av.display);
						} else {
							if (ui->av.pip_mode)
								toggle_pip(&ui->av);
							if (ui->av.is_fullscreen)
								toggle_fullscreen(&ui->av);
							XFlush(ui->av.display);
						}
					}

					if (ui->closer)
						ui->closer();
					return 0;
				}
			default:
				break;
		}
	}
}

void ats_athena_set(ats_t *ui, char **xpm_icon, const char *title, int width, int height) {
	if (main_athena_info == NULL) {
		ui->width = width;
		ui->height = height;
		ui->title = title;
		// Register hotkey action
		XtActionsRec actions[] = {{"hotkey", hotkey_action}};
		XtAppAddActions(ui->app_con, actions, XtNumber(actions));
		XawFocusInstallActions(ui->app_con);
		ui->use_icon = xpm_icon;
		ui->screen = DefaultScreen(ui->dpy);
		main_athena_info = ui;
		main_athena_info->font = XLoadQueryFont(ui->dpy, "lucidasans-8");
		main_athena_info->font_button = XLoadQueryFont(ui->dpy, lucida);
	}
}

FORCEINLINE int ats_window(ats_t *ui, const char *title, int width, int height, int alloc_buffer) {
	return ats_window_ex(ui, title, width, height, alloc_buffer, NULL, NULL, 0, false, false);
}

int xtErredHandler(Display *dpy, XErrorEvent *event) {
	char b[1000];
	XGetErrorText(dpy, event->error_code, b, 999);
	fprintf(stderr, "Caught X error: %s\n", b);
	return 0;
}

/* xtErrorHandler */
static FORCEINLINE void xtErrorHandler(String msg) {
	fprintf(stderr, "Caught: %s\n", msg);
}

/* xtWarningHandler */
static FORCEINLINE void xtWarningHandler(String msg) {
	fprintf(stderr, "Caught: %s\n", msg);
}

int ats_subwindow_ex(ats_t *ui, const char *title, int width, int height, int alloc_buffer,
	String *resources, XtActionList add_actions, Cardinal num_actions, bool catch_err) {
}

int ats_window_ex(ats_t *ui, const char *title, int width, int height, int alloc_buffer,
	String *resources, XtActionList add_actions, Cardinal num_actions, bool catch_err, bool bypass) {
	int argc = 0;
	char **argv = NULL;

	ui->title = title;
	ui->width = width;
	ui->height = height;
	if (alloc_buffer == true) {
		ui->buf = malloc(ui->width * ui->height * sizeof(uint32_t));
		if (!ui->buf)
			return 0;
	}

	if (main_athena_info == NULL) {
		XInitThreads();
		XtToolkitThreadInitialize();
		XrmInitialize();
		ui->topLevel = XtVaOpenApplication(&ui->app_con, ui->title, NULL, 0,
			&argc, argv, (resources ? resources : fallback), applicationShellWidgetClass,
			XtNwidth, ui->width, XtNheight, ui->height, XtNborderWidth, 0, NULL, 0);

		// Register hotkey action
		XtActionsRec actions[] = {{"hotkey", hotkey_action}};
		XtAppAddActions(ui->app_con, actions, XtNumber(actions));
		if (add_actions)
			XtAppAddActions(ui->app_con, add_actions, num_actions);

		if (!ui->use_icon)
			ui->use_icon = athena;

		ui->dpy = XtDisplayOfObject(ui->topLevel);
		ui->clipboardAtom = XInternAtom(ui->dpy, CLIPBOARD, False);
		ui->primaryAtom = XA_PRIMARY;
		ui->utf8Atom = XInternAtom(ui->dpy, "UTF8_STRING", False);
		ui->htmlAtom = XInternAtom(ui->dpy, "text/html", False);
		ui->saveAtom = XInternAtom(ui->dpy, "SAVE_TARGETS", False);
		ui->targetsAtom = XInternAtom(ui->dpy, "TARGETS", False);
		ui->clipboardMgrAtom = XInternAtom(ui->dpy, "CLIPBOARD_MANAGER", False);
		main_athena_info = ui;
		main_athena_info->wnd = ui->topLevel;
		if (catch_err) {
			XSetErrorHandler(xtErredHandler);
			XtAppSetErrorHandler(ui->app_con, (_noreturn_cb)xtErrorHandler);
			XtAppSetWarningHandler(ui->app_con, xtWarningHandler);
		}

		XawFocusInstallActions(ui->app_con);
	}

	ui->dpy = XtDisplayOfObject(main_athena_info->wnd);
	if (ui->dpy == NULL) {
		XtAppError(ui->app_con, "\n\tCannot connect to X server\n\n");
		return 0;
	}

	ui->screen = DefaultScreen(ui->dpy);
	if (ui->buf) {
		ui->root = RootWindow(ui->dpy, ui->screen);
		ui->win = XCreateSimpleWindow(ui->dpy, ui->root, 0, 0, ui->width, ui->height,
			0, BlackPixel(ui->dpy, ui->screen), WhitePixel(ui->dpy, ui->screen));
		ui->gc = XCreateGC(ui->dpy, ui->win, 0, 0);
	} else {
		if (ui != main_athena_info) {
			ui->topLevel = XtVaAppInitialize(&ui->app_con, (ui->webview_set ? "webview" : ui->title), NULL, 0,
				&argc, argv, (ui->webview_set ? fallback_webview : (resources ? resources : fallback)),
				XtNwidth, ui->width,
				XtNheight, ui->height,
				XtNborderWidth, 0, NULL, 0);
			ui->dpy = XtDisplayOfObject(ui->topLevel);
			ui->screen = DefaultScreen(ui->dpy);
			if (add_actions)
				XtAppAddActions(ui->app_con, add_actions, num_actions);

			XawFocusInstallActions(ui->app_con);
		}

		if (!bypass) {
			XtRealizeWidget(ui->topLevel);
			ui->win = XtWindow(ui->topLevel);
		}
	}

	if (!bypass) {
		XSelectInput(ui->dpy, ui->win, ExposureMask | KeyPressMask | KeyReleaseMask
			| ButtonPressMask | ButtonReleaseMask | PointerMotionMask | StructureNotifyMask);

		ui->wmDeleteMessage = XInternAtom(ui->dpy, "WM_DELETE_WINDOW", False);
		XSetWMProtocols(ui->dpy, ui->win, &ui->wmDeleteMessage, 1);
		if (alloc_buffer == -1) {
			XSizeHints hints;
			hints.flags = PSize | PMinSize | PMaxSize;
			hints.min_width = hints.max_width = hints.base_width = width;
			hints.min_height = hints.max_height = hints.base_height = height;
			XSetWMNormalHints(ui->dpy, ui->win, &hints);
		}

		ats_icon_set(ui, ATHENA_ICON);
		XStoreName(ui->dpy, ui->win, ui->title);
		XMapWindow(ui->dpy, ui->win);
	}

	if (!ui->buf) {
		ui->wnd = ui->topLevel;
		if (!bypass)
			XSync(ui->dpy, 0);
	} else {
		ui->buf_w = ui->width;
		ui->buf_h = ui->height;
		ui->img = XCreateImage(ui->dpy, DefaultVisual(ui->dpy, ui->screen), 24, ZPixmap, 0,
			(char *)ui->buf, ui->buf_w, ui->buf_h, 32, 0);

		int ev_base = 0, err_base = 0;
		if (XRenderQueryExtension(ui->dpy, &ev_base, &err_base)) {
			Visual *vis = DefaultVisual(ui->dpy, ui->screen);
			XRenderPictFormat *fmt = XRenderFindVisualFormat(ui->dpy, vis);
			if (fmt) {
				int depth = DefaultDepth(ui->dpy, ui->screen);
				ui->xr_pix = XCreatePixmap(ui->dpy, ui->win, (unsigned int)ui->buf_w, (unsigned int)ui->buf_h, (unsigned int)depth);
				if (ui->xr_pix != None) {
					XRenderPictureAttributes pa;
					memset(&pa, 0, sizeof(pa));
					ui->xr_src_pic = XRenderCreatePicture(ui->dpy, ui->xr_pix, fmt, 0, &pa);
					ui->xr_win_pic = XRenderCreatePicture(ui->dpy, ui->win, fmt, 0, &pa);
					if (ui->xr_src_pic != None && ui->xr_win_pic != None) {
						XRenderSetPictureFilter(ui->dpy, ui->xr_src_pic, FilterBilinear, NULL, 0);
						ui->xr_has_render = true;
					}
				}
			}
		}
		XSync(ui->dpy, ui->win);
	}

	if (!main_athena_info->font) {
		ui->font = XLoadQueryFont(ui->dpy, "lucidasans-8");
		ui->font_button = XLoadQueryFont(ui->dpy, lucida);
		main_athena_info->font = ui->font;
		main_athena_info->font = ui->font_button;
	}

	return 1;
}

FORCEINLINE ats_wnd ats_frame_set(ats_wnd on, XtShadowType shadowType, int shadowWidth) {
	return xr_create_frame(on, shadowType, shadowWidth);
}

FORCEINLINE void ats_frame_set_radius(ats_wnd frame, double cornerRadius) {
	xr_frame_set_radius(frame, cornerRadius);
}

FORCEINLINE void ats_frame_style_set(ats_wnd frame, XtShadowType shadowType, int shadowWidth) {
	xr_frame_set_style(frame, shadowType, shadowWidth);
}

FORCEINLINE void ats_frame_shadow_set(ats_wnd frame, XtShadowType shadowType) {
	xr_frame_set_shadow(frame, shadowType);
}

FORCEINLINE void ats_frame_width_set(ats_wnd frame, int shadowWidth) {
	xr_frame_set_width(frame, shadowWidth);
}

FORCEINLINE void ats_combofield_set(ats_wnd on, char *text) {
	xr_combo_set_text(on, text);
}

FORCEINLINE ats_wnd ats_checkradio_set(ats_wnd on, char *label, bool is_radio) {
	static Widget last_radio_group = NULL;
	static Widget last_radio_parent = NULL;

	if (is_radio) {
		if (last_radio_parent != on) {
			last_radio_parent = on;
			last_radio_group = NULL;
		}
		Widget cr = xr_create_checkradio(on, label, last_radio_group, true);
		if (!last_radio_group)
			last_radio_group = cr;
		return cr;
	}

	return xr_create_checkradio(on, label, NULL, false);
}

void ats_dragdrop_set(ats_t *ui, const char *mime, int slot, _platform_cb dropfunc, _platform_cb dragfunc) {
	if (!ui || !ui->topLevel || slot < 0 || slot >= MAX_DRAGDROPS || !mime)
		return;

	ui->dragdrop[slot] = XInternAtom(XtDisplay(ui->topLevel), mime, False);
	ui->dragdrop_set = true;
	xr_dragdrop_set(ui->topLevel, mime, slot, dropfunc, dragfunc);
}

FORCEINLINE void ats_dragdrop_update(ats_t *ui, const char *mime, int slot) {
	if (!ui || !ui->topLevel || slot < 0 || slot >= MAX_DRAGDROPS || !ui->dragdrop_set || !mime)
		return;

	ui->dragdrop[slot] = XInternAtom(XtDisplay(ui->topLevel), mime, False);
	xr_dragdrop_update(ui->topLevel, mime, slot);
}

FORCEINLINE void ats_drag_source_set(ats_wnd w, const char **mimes, int num_mimes,
	_platform_drag_data_cb data_cb, void *client_data, const xr_drag_preview_t *preview) {
	xr_drag_source_set(w, mimes, num_mimes, data_cb, client_data, preview);
}

FORCEINLINE void ats_drag_source_clear(ats_wnd w) {
	xr_drag_source_clear(w);
}

FORCEINLINE bool ats_drag_begin(ats_wnd w, const char **mimes, int num_mimes,
	const void *payload, unsigned long payload_len,	const xr_drag_preview_t *preview, Time event_time) {
	return xr_drag_begin(w, mimes, num_mimes, payload, payload_len, preview, event_time);
}

FORCEINLINE ats_wnd ats_tooltip_set(ats_t *ui, ats_wnd on, char *tip) {
	if (!ui->tooltip)
		ui->tooltip = xr_tooltip_create(ui->topLevel);

	xr_tooltip_add(ui->tooltip, on, _(tip));
	return ui->tooltip;
}

ats_wnd ats_toolbar_set(ats_t *ui, ats_wnd on, _platform_cb button, char *imagefile, char *tip, bool showtip) {
	Pixel color;
	Pixmap pm;

	XtVaGetValues(on, XtNbackground, &color, NULL);
	ats_wnd w = XtVaCreateManagedWidget("toolbar", commandWidgetClass, on,
		(!imagefile ? XtNbackground : XtNforeground), (!imagefile ? ATHENA_COLOR : color), NULL);

	if (!imagefile)
		XtVaSetValues(w, XtNlabel, tip, NULL);
	else
		XtVaSetValues(w, XtNbitmap, ats_load_pixmap(on, imagefile, NULL), NULL);

	if (ui->app->app_data && ((ui->bar_info && ui->bar_info->override))
		|| (!ui->web->priv.context && ui->web->showtoolbar && ui->web->priv.webview))
		XtAddCallback(w, XtNcallback, button, (XtPointer)ui->app->app_data);
	else
		XtAddCallback(w, XtNcallback, button, (XtPointer)ui);

	if (tip && showtip)
		ats_tooltip_set(ui, w, tip);

	ui->numtools++;
	return w;
}

FORCEINLINE ats_wnd ats_navigation_set(ats_wnd on, int row) {
	return ats_boxspace_set(ats_gridlayout_set(on, 0, row, "100%", NULL), 0, 0);
}

FORCEINLINE ats_wnd ats_gridtwo_set(ats_wnd on, int leftwidth) {
	snprintf(main_athena_info->layout, sizeof(main_athena_info->layout),
		"%d %s", leftwidth, "100%");
	return XtVaCreateManagedWidget("Gridtwo", rudegridWidgetClass, on,
		XtNxLayout, main_athena_info->layout, XtNborder, 0, XtNborderWidth, 0, NULL);
}

FORCEINLINE ats_wnd ats_gridlayout_set(ats_wnd on, int x, int y, const char *xLayout, const char *yLayout) {
	return XtVaCreateManagedWidget("Gridlayout", rudegridWidgetClass, on,
		XtNgridx, x,
		XtNgridy, y,
		(xLayout == NULL ? XtNborder : XtNxLayout), (xLayout == NULL ? 0 : xLayout),
		(yLayout == NULL ? XtNborderWidth : XtNyLayout), (yLayout == NULL ? 0 : yLayout),
		XtNresizable, True,
		NULL);
}

FORCEINLINE ats_wnd ats_gridbar_set(ats_wnd on, int width, int height, const char *xLayout) {
	return XtVaCreateManagedWidget("Gridbar",
		rudegridWidgetClass, on,
		XtNheight, height,
		XtNwidth, width,
		XtNresizable, True,
		XtNborder, 1,
		XtNborderWidth, 1,
		XtNxLayout, xLayout, NULL);
}

FORCEINLINE ats_wnd ats_grid_set(ats_wnd on) {
	return XtVaCreateManagedWidget("Grid", rudegridWidgetClass, on,
		XtNxLayout, "100%", XtNborder, 0, XtNborderWidth, 0, NULL);
}

FORCEINLINE ats_wnd ats_gridfull_set(ats_wnd on, int bottomheight) {
	snprintf(main_athena_info->layout, sizeof(main_athena_info->layout),
		"%s %d", "100%", bottomheight);
	return XtVaCreateManagedWidget("Gridfull", rudegridWidgetClass, on,
		XtNyLayout, main_athena_info->layout, XtNborder, 0, XtNborderWidth, 0, NULL);
}

FORCEINLINE ats_wnd ats_gridthree_set(ats_wnd on, int topheight, int bottomheight) {
	snprintf(main_athena_info->layout, sizeof(main_athena_info->layout),
		"%d %s %d", topheight, "100%", bottomheight);
	return XtVaCreateManagedWidget("Gridthree", rudegridWidgetClass, on,
		XtNyLayout, main_athena_info->layout, XtNborder, 0, XtNborderWidth, 0, NULL);
}

FORCEINLINE ats_wnd ats_gridfour_set(ats_wnd on, int leftwidth, int rightwidth) {
	snprintf(main_athena_info->layout, sizeof(main_athena_info->layout),
		"%d %s %s %d", leftwidth, "50%", "50%", rightwidth);
	return XtVaCreateManagedWidget("Gridfour", rudegridWidgetClass, on,
		XtNxLayout, main_athena_info->layout, XtNborder, 0, XtNborderWidth, 0, NULL);
}

FORCEINLINE ats_wnd ats_windowgrid_set(ats_t *ui, int menuheight, int topheight, int bottomheight) {
	snprintf(ui->layout, sizeof(ui->layout),
		"%d %d %s %d", menuheight, topheight, "100%", bottomheight);
	return XtVaCreateManagedWidget("Windowgrid", rudegridWidgetClass, ui->topLevel,
		XtNyLayout, ui->layout, XtNborder, 0, XtNborderWidth, 0, NULL);
}

FORCEINLINE ats_wnd ats_tabwindow_set(ats_wnd on, char *tabmessage, _platform_cb tabfunc) {
	ats_wnd w = XtVaCreateManagedWidget("tabbing",
		labelWidgetClass, on, XtNlabel, tabmessage, NULL);

	return xr_create_tabstrip(on, tabfunc, (XtPointer)w);
}

FORCEINLINE void ats_tabinsert(ats_wnd tab, char *title, int slot) {
	xr_tabstrip_insert(tab, title, slot);
}

FORCEINLINE ats_wnd ats_canvas_set(ats_wnd on, int width, int height, XtEventHandler action, void *data) {
	ats_wnd canvas = XtVaCreateManagedWidget("canvas", xrCanvasWidgetClass, on,
		XtNwidth, width, XtNheight, height, XtNdoubleBuffer, False, NULL);
	if (action)
		XtAddEventHandler(canvas, StructureNotifyMask, False, action, data);
	return canvas;
}

FORCEINLINE void ats_xr_color(ats_wnd xr, char *accent, int len_accent,
	int cornerradius, int borderwidth, unsigned long bordercolor,
	unsigned long hovercolor, unsigned long surfacecolor) {
	if (accent && len_accent)
		XtVaSetValues(xr, XtVaTypedArg, XtNaccentColor, XtRString, accent, len_accent, NULL);

	if (cornerradius)
		XtVaSetValues(xr, XtNcornerRadius, cornerradius, NULL);

	if (surfacecolor)
		XtVaSetValues(xr, XtNsurfaceColor, surfacecolor, NULL);

	if (hovercolor)
		XtVaSetValues(xr, XtNhoverColor, hovercolor, NULL);

	if (bordercolor)
		XtVaSetValues(xr, XtNborderColor, bordercolor, NULL);

	if (borderwidth)
		XtVaSetValues(xr, XtNborderWidth, borderwidth, NULL);
}

FORCEINLINE void ats_xr_config(ats_wnd xr, char *label, bool state, bool togglemode,
	Widget radiogroup, void *radiodata, XtCallbackProc xr_handler, XtPointer data) {
	if (label)
		XtVaSetValues(xr, XtNlabel, label, NULL);

	if (radiogroup)
		XtVaSetValues(xr, XtNradioGroup, radiogroup, NULL);

	if (radiodata)
		XtVaSetValues(xr, XtNradioData, radiodata, NULL);

	if (togglemode)
		XtVaSetValues(xr, XtNtoggleMode, togglemode, NULL);

	if (state)
		XtVaSetValues(xr, XtNstate, state, NULL);

	if (xr_handler)
		XtAddCallback(xr, XtNcallback, xr_handler, data);
}

FORCEINLINE ats_wnd ats_xr_window(const char *tag, ats_wnd on, int width, int height) {
	return XtVaCreateManagedWidget(tag, xrCanvasWidgetClass, on,
		XtNwidth, width, XtNheight, height, XtNborderWidth, 0, NULL);
}

FORCEINLINE void ats_keybutton_set(ats_wnd on, XtEventHandler action, void *data) {
	XtAddEventHandler(on, KeyPressMask | ButtonPressMask, FALSE, (XtEventHandler)action, data);
}

FORCEINLINE void ats_exposure_set(ats_wnd on, XtEventHandler action, void *data) {
	XtAddEventHandler(on, ExposureMask, FALSE, (XtEventHandler)action, data);
}

FORCEINLINE void ats_motion_set(ats_wnd on, XtEventHandler action, void *data) {
	XtAddEventHandler(on, LeaveWindowMask | PointerMotionMask, FALSE, (XtEventHandler)action, data);
}

int ats_render_image(ats_wnd on, GC gc, XImage *img, int width, int height,
	int overlay_x, int overlay_y, unsigned long overlay_fg_color, char *fmt, ...) {
	va_list ap;
	int r = -1;
	if (img) {
		Display *dpy = XtDisplayOfObject(on);
		XLockDisplay(dpy);
		Window win = XtWindow(on);
		if (win) {
			r = XPutImage(dpy, win, gc, img, 0, 0, 0, 0, width, height);
			if (fmt) {
				char info_string[256];
				va_start(ap, fmt);
				vsnprintf(info_string, sizeof(info_string), fmt, ap);
				va_end(ap);
				XSetForeground(dpy, gc, overlay_fg_color);
				r = XDrawString(dpy, win, gc, overlay_x, overlay_y, info_string, strlen(info_string));
			}
			XFlush(dpy);
		}
		XUnlockDisplay(dpy);
	}

	return r;
}

#include "anyvideo.c"

FORCEINLINE ats_wnd ats_videobox_set(ats_wnd on, ats_wnd vertTo, ats_wnd horizTo) {
	return XtVaCreateManagedWidget("videobox", formWidgetClass, on,
		XtNfromVert, vertTo, XtNfromHoriz, horizTo,
		XtNborder, 0, XtNborderWidth, 0, XtNresizable, True, NULL);
}

FORCEINLINE ats_wnd ats_videocanvas_set(ats_video_info *av, ats_wnd on, int width, int height, XtEventHandler action) {
	av->media_area = ats_canvas_set(on, width, height, action, (void *)av);
	return av->media_area;
}

FORCEINLINE void ats_video_assign(ats_t *av, ats_t *to) {
	to->av = av->av;
	to->app->ats = av;
	to->app->is_video = true;
}

FORCEINLINE int ats_video_set(ats_t *ui, ats_wnd on, char *path) {
	return ats_webvideo_set(ui, on, path, NULL);
}

static void ats_clipboard_persist(ats_t *ui) {
	if (!ui || !ui->dpy || !ui->win || !ui->clipboard_buf || !*ui->clipboard_buf)
		return;

	/* Always save to XA_CUT_BUFFER0 so xterm/X11 clients can still paste */
	XStoreBytes(ui->dpy, ui->clipboard_buf, (int)strlen(ui->clipboard_buf));

	/* Hand off CLIPBOARD ownership to desktop CLIPBOARD_MANAGER (ICCCM SAVE_TARGETS) */
	Window mgr = XGetSelectionOwner(ui->dpy, ui->clipboardMgrAtom);
	if (mgr != None && XGetSelectionOwner(ui->dpy, ui->clipboardAtom) == ui->win) {
		Atom prop = XInternAtom(ui->dpy, "ATENA_SAVE_TARGETS", False);
		XChangeProperty(ui->dpy, ui->win, prop, XA_ATOM, 32,
			PropModeReplace, (unsigned char *)&ui->utf8Atom, 1);
		XConvertSelection(ui->dpy, ui->clipboardMgrAtom, ui->saveAtom,
			prop, ui->win, CurrentTime);
		XSync(ui->dpy, False);

		int i;
		/* Briefly service the clipboard manager's SelectionRequest before closing */
		for (i = 0; i < 20; i++) {
			XEvent ev;
			if (XCheckTypedWindowEvent(ui->dpy, ui->win, SelectionRequest, &ev)) {
				handleSelectionRequest(ui->wnd, &ev);
			} else if (XCheckTypedWindowEvent(ui->dpy, ui->win, SelectionNotify, &ev)) {
				break;
			}
			usleep(5000);
		}
	}
	XFlush(ui->dpy);
}

void ats_close(ats_t *ui) {
	if (ui) {
		if (ui->av.video_set) {
			ats_video_shutdown(&ui->app->ats->av);
		}

		if (ui->bar_info) {
			free(ui->bar_info->menus);
			free(ui->bar_info);
			ui->bar_info = NULL;
		}

		if (ui->xr_font) {
			ats_xrfont_free(ui->xr_font);
			ui->xr_font = NULL;
		}

		if (ui->icon_pixmap)
			XFreePixmap(ui->dpy, ui->icon_pixmap);

		if (ui->icon_mask)
			XFreePixmap(ui->dpy, ui->icon_mask);

		if (ui->gc)
			XFreeGC(ui->dpy, ui->gc);

		if (ui->xr_src_pic != None) {
			XRenderFreePicture(ui->dpy, ui->xr_src_pic);
			ui->xr_src_pic = None;
		}

		if (ui->xr_win_pic != None) {
			XRenderFreePicture(ui->dpy, ui->xr_win_pic);
			ui->xr_win_pic = None;
		}

		if (ui->xr_pix != None) {
			XFreePixmap(ui->dpy, ui->xr_pix);
			ui->xr_pix = None;
		}

		if (ui->buf) {
			ui->img->data = NULL;
			XDestroyImage(ui->img);
			free(ui->buf);
			ui->buf = NULL;
		}

		if (ui->webview_set) {
			if (qjs_is_running(ui->web->priv.webview))
				qjs_exit();
		}

		ats_clipboard_persist(ui);
		if (ui->wnd)
			XtDestroyWidget(ui->wnd);

		if (ui->app_con)
			XtDestroyApplicationContext(ui->app_con);

		if (!ui->wnd && !ui->app_con)
			XDestroyWindow(ui->dpy, ui->win);

		ui = NULL;
	}
}

void ats_destroy(ats_t *ui) {
	if (ui->av.video_set) {
		ats_video_shutdown(&ui->av);
	}

	if (ui->xr_font) {
		ats_xrfont_free(ui->xr_font);
		ui->xr_font = NULL;
	}

	if (ui->icon_pixmap) {
		XFreePixmap(ui->dpy, ui->icon_pixmap);
		ui->icon_pixmap = None;
	}

	if (ui->icon_mask) {
		XFreePixmap(ui->dpy, ui->icon_mask);
		ui->icon_mask = None;
	}

	ats_clipboard_persist(ui);
	XtDestroyWidget(ui->app->wnd);
	XtDestroyApplicationContext(ui->app_con);
}

int ats_graphics_loop(ats_t *ui) {
	if (ui->img && ui->buf) {
		if (ui->xr_has_render && ui->xr_pix != None && ui->xr_src_pic != None && ui->xr_win_pic != None) {
			if (ui->xr_frame_ready) {
				double sx = (ui->width > 0) ? ((double)ui->buf_w / (double)ui->width) : 1.0;
				double sy = (ui->height > 0) ? ((double)ui->buf_h / (double)ui->height) : 1.0;
				XTransform xform = {{
					{XDoubleToFixed(sx), XDoubleToFixed(0.0), XDoubleToFixed(0.0)},
					{XDoubleToFixed(0.0), XDoubleToFixed(sy), XDoubleToFixed(0.0)},
					{XDoubleToFixed(0.0), XDoubleToFixed(0.0), XDoubleToFixed(1.0)}
				}};
				XRenderSetPictureTransform(ui->dpy, ui->xr_src_pic, &xform);
				XRenderComposite(ui->dpy, PictOpSrc, ui->xr_src_pic, None, ui->xr_win_pic,
					0, 0, 0, 0, 0, 0, (unsigned int)ui->width, (unsigned int)ui->height);
				XFlush(ui->dpy);
			}
		} else {
			XPutImage(ui->dpy, ui->win, ui->gc, ui->img, 0, 0, 0, 0,
				(unsigned int)ui->buf_w, (unsigned int)ui->buf_h);
			XFlush(ui->dpy);
		}
	}

	while (XPending(ui->dpy)) {
		XNextEvent(ui->dpy, &ui->xev);
		switch (ui->xev.type) {
			case ConfigureNotify: {
					int nw = ui->xev.xconfigure.width;
					int nh = ui->xev.xconfigure.height;
					if (nw > 0 && nh > 0) {
						ui->width = nw;
						ui->height = nh;
					}
					break;
				}
			case ClientMessage:
				if (ui->xev.xclient.data.l[0] == ui->wmDeleteMessage)
					return -(ClientMessage);
				break;
			case ButtonPress:
			case ButtonRelease:
				ui->mouse = (ui->xev.type == ButtonPress);
				break;
			case MotionNotify: {
					int mx = (ui->width > 0) ? (ui->xev.xmotion.x * ui->buf_w) / ui->width : ui->xev.xmotion.x;
					int my = (ui->height > 0) ? (ui->xev.xmotion.y * ui->buf_h) / ui->height : ui->xev.xmotion.y;
					if (mx < 0) mx = 0;
					if (mx >= ui->buf_w) mx = ui->buf_w - 1;
					if (my < 0) my = 0;
					if (my >= ui->buf_h) my = ui->buf_h - 1;
					ui->x = mx;
					ui->y = my;
					break;
				}
			case KeyPress:
			case KeyRelease: {
					unsigned int i;
					int m = ui->xev.xkey.state;
					int k = XkbKeycodeToKeysym(ui->dpy, ui->xev.xkey.keycode, 0, 0);
					for (i = 0; i < 124; i += 2) {
						if (_ATS_KEYCODES[i] == k) {
							ui->keys[_ATS_KEYCODES[i + 1]] = (ui->xev.type == KeyPress);
							break;
						}
					}
					ui->mod = (!!(m & ControlMask)) | (!!(m & ShiftMask) << 1)

						| (!!(m & Mod1Mask) << 2) | (!!(m & Mod4Mask) << 3);
					break;
				}
			default:
				break;
		}
	}

	/* Upload CPU pixel buffer as the base layer for the upcoming frame */
	if (ui->img && ui->buf && ui->xr_has_render && ui->xr_pix != None) {
		XPutImage(ui->dpy, ui->xr_pix, ui->gc, ui->img, 0, 0, 0, 0,
			(unsigned int)ui->buf_w, (unsigned int)ui->buf_h);
		ui->xr_frame_ready = true;
	}
	return 0;
}

void ats_sleep(int64_t ms) {
	struct timespec ts;
	ts.tv_sec = ms / 1000;
	ts.tv_nsec = (ms % 1000) * 1000000;
	nanosleep(&ts, NULL);
}

int64_t ats_time(void) {
	struct timespec time;
	clock_gettime(CLOCK_REALTIME, &time);
	return time.tv_sec * 1000 + (time.tv_nsec / 1000000);
}

void ats_debug(const char *format, ...) {
#ifdef USE_DEBUG
	char buf[(1024 * 16)] = {0};
	va_list ap;
	va_start(ap, format);
	vsnprintf(buf, sizeof(buf) - 1, format, ap);
	fprintf(stderr, "%s", buf);
	va_end(ap);
#endif
}

#include "webview-athena.c"
