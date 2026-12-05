#include <athena.h>

static Widget color;
static XColor xcolor;

static String fallback[] = {
	"*background: grey",
	"*MwRichtext.background: white",
	"*MwTextField.background: white",
	"*borderWidth: 0",
	"*Frame.shadowWidth: 1",
	"*font: -*-helvetica-medium-r-normal-*-12-*-*-*-*-*-iso8859-*",
	NULL
};

static char *years[] = {
	"2000", "2001", "2002", "2003", "2004", "2005", "2006",
	"2007", "2008", "2009", "2010", "2011", "2012", "2013",
	"2014", "2015", "2016", "2017", "2018", "2019", "2020"
};

static char *months[] = {
	"January", "February", "March", "April", "May", "June",
	"July", "August", "September", "October", "November", "December"
};

static char *days[] = {
	"Monday", "Tuesday", "Wednesday", "Thursday", "Friday",
	"Saturday", "Sunday"
};

static MwAniScript script0[] = {
	{0, 0, 0, 10, 100, 1, script0 + 1},
	{1000, 0, 0, 100, 10, 1, NULL}};

static MwAniScript script1[] = {{0, 110, 20, 0, 0, 1, NULL}};
static MwAniScript script2[] = {{0, 110, 35, 0, 0, 1, NULL}};
static MwAniScript script3[] = {{0, 110, 50, 0, 0, 1, NULL}};
static MwAniScript script4[] = {{0, 110, 65, 0, 0, 1, NULL}};

static MwAniObject cast[] = {
	{MW_ANI_RECTANGLE, "Object0", script0, 0, "", cast + 1},
	{MW_ANI_STRING, "Object1", script1, 0, "C = play", cast + 2},
	{MW_ANI_STRING, "Object2", script2, 0, "S = pause", cast + 3},
	{MW_ANI_STRING, "Object3", script3, 0, "P = previous frame", cast + 4},
	{MW_ANI_STRING, "Object4", script4, 0, "N = next frame", NULL},
};

static MwFmt myfmt = {"Courier", 150, 1, 0, 0, 0, "red", "yellow", 0,
		MW_VADJ_CENTER, MW_HADJ_LEFT, 0};

/* width height colours a z colour1 colour2 */
static char *mygrad = "100 100 256 0 1 SpringGreen Chartreuse";

static void cb_drag(Widget w, XtPointer client_data, XtPointer call_data) {
	DropPosition *where = (DropPosition *)call_data;
	printf("cb_drag at (%d,%d)\n", where->x, where->y);
}

static void cb_drop(Widget w, XtPointer client_data, XtPointer call_data) {
	intptr_t prot = (intptr_t)call_data;
	int dnd_type;
	Atom xdnd_type;
	char *data;

	switch (prot) {
		case DndDrop:
			printf("cb_drop received OffiX drop\n");
			XtVaGetValues(w,
				XtNdndType, &dnd_type,
				XtNdropData, &data,
				NULL);
			printf("type = %d, data = '%s'\n", dnd_type, data);
			break;
		case XdndDrop:
			printf("cb_drop received Xdnd drop\n");
			XtVaGetValues(w,
				XtNxdndType, &xdnd_type,
				XtNdropData, &data,
				NULL);
#if 1
			printf("type = '%s', data = '%s'\n",
				XGetAtomName(XtDisplay(w), xdnd_type), data);
#else
			printf("type = %ld, data = '%s'\n",
				xdnd_type, data);
#endif
			break;
		case MotifDrop:
			printf("cb_drop received Motif drop\n");
			break;
		default:
			printf("cb_drop received unknown drop\n");
			break;
	}
}

static void redraw_canvas(Widget w, XtPointer client_data, XtPointer call_data) {
	printf("redraw canvas\n");
}

static void cb_spinner(Widget w, XtPointer client_data, XtPointer call_data) {
	intptr_t n = (intptr_t)call_data;
	printf("cb_spinner(%s) => %d\n", XtName(w), n);
}

static void set_color(XColor *xcolor) {
	MwAllocColor(XtDisplay(color), None, xcolor);
	XtVaSetValues(color, XtNbackground, xcolor->pixel, NULL);
}

static void cb_open(__ATS_MENU__) {
	ats_open_dialog(self, (_platform_cb)data);
}

static void cb_quit(__ATS_MENU__) {
	ats_cancel(self->self);
}

static void cb_error(__ATS_MENU__) {
	MwErrorBox(self->self, "Nothing to see here.");
}

static void cb_alert(__ATS_MENU__) {
	char *buttons[] = {"Abort", "Retry", "Continue", "Fail"};
	MwAlertBox(self->self, "An unexpected error didn't occur at all.", buttons, 4);
}

static void cb_about(__ATS_MENU__) {
	printf("cb_about(%s)\n", XtName(self->ats->wnd));
	MwAboutAthena(self->ats->topLevel);
}

static void cb_video(__ATS_MENU__) {
	ats_t ui = {0};
	if (ats_video_set(&ui, NULL,
		"https://test-videos.co.uk/vids/bigbuckbunny/mp4/h264/360/Big_Buck_Bunny_360_10s_1MB.mp4")) {
		ats_active(&ui);
		ats_destroy(&ui);
	}
}

static void select_tab(Widget w, XtPointer client_data, XtPointer call_data) {
	Widget label = (Widget)client_data;
	intptr_t pos = (intptr_t)call_data;
	char *n = MwTabbingPosToText(w, pos);
	XtVaSetValues(label, XtNlabel, n, NULL);
}

static char *table_text(void *p, int r, int c) {
	static char b[1024];
	sprintf(b, "%d*%d = %d", r, c, r * c);
	return b;
}

static void CommandCB(Widget cmd, XtPointer client, XtPointer data) {
	ats_t *ui = (ats_t *)client;
	Widget *yesFrames = (Widget *)ui->app->app_array;
	Widget yesBut = yesFrames[1], yesFrame = yesFrames[0], noFrame = yesFrames[2];
	if (cmd == yesBut) {
		XtVaSetValues(yesFrame, XtNshadowType, Lowered, 0);
		XtVaSetValues(noFrame, XtNshadowType, Blank, 0);
	} else {
		XtVaSetValues(yesFrame, XtNshadowType, Blank, 0);
		XtVaSetValues(noFrame, XtNshadowType, Lowered, 0);
	}
}

static void list_cb(Widget w, XtPointer client_data, XtPointer call_data) {
	printf("list_cb(%s) => %s\n", XtName(w), (String)call_data);
}

static void return_cb(Widget self, XtPointer client, XtPointer data) {
	TextFieldReturnStruct *ret = (TextFieldReturnStruct *)data;
	printf("changed: string = %s\n", ret->string);
}

int main(int argc, char **argv) {
	ats_wnd animator, canvas;
	ats_wnd richtext, ruler, slider, vslider;
	ats_wnd spinner, table, textfield;
	ats_wnd yesNoFrames[3], yesBut, yesFrame, noFrame;
	int i, error = -1;
	ats_t ui = {0};

	if (ats_window(&ui, "Athena UI", 650, 470, false)
		&& ats_menubar_set(&ui, 3)) {
		ats_dragdrop_set(&ui, "text/plain", 0, cb_drop, cb_drag);
		ats_dragdrop_update(&ui, "text/uri-list", 1);

		ats_background_set(ui.wnd, "light blue");
		menuitem_t items[] = {
			{110, "Open", cb_open, "o", NULL},
			{__ATS_SEPERATOR__},
			{111, "Quit", cb_quit, "q", NULL},
		};

		menuitem_t items_two[] = {
			{112, "Alert", cb_alert, "A", NULL},
			{113, "Error", cb_error, "E", NULL},
			{116, "Video", cb_video, "V", NULL},
		};

		menuitem_t items_three[] = {
			{114, "Contents", NULL, "C", NULL},
			{__ATS_SEPERATOR__},
			{115, "About", cb_about, "I", NULL},
		};

		if (!ats_font_set(&ui, helvetica)
			|| !ats_menu_set(&ui, 0, items, 3, 1, "File")
			|| !ats_menu_set(&ui, 1, items_two, 3, 2, "Misc")
			|| !ats_menu_set(&ui, 2, items_three, 3, 3, "Help")) {
			error = -2;
		}

		if (error == -1) {
			ats_wnd tabs = ats_tabs_set(&ui, 1);
			ats_wnd checkbox = ats_tabsbox_set("Check/Radio", tabs);
			ats_background_set(checkbox, "dark green");

			ats_checkradio_set(checkbox, "Check!", false);
			ats_checkradio_set(checkbox, "Radio!", true);
			ats_checkradio_set(checkbox, "Radio!", true);
			ats_checkradio_set(checkbox, "Check!", false);

			ats_wnd combobox = ats_tabsbox_set("Combo", tabs);
			ats_combo_set(combobox, years, ats_sizeof(years), list_cb);
			ats_combo_set(combobox, days, ats_sizeof(days), list_cb);
			ats_combo_set(combobox, months, ats_sizeof(months), list_cb);
			ats_wnd combo = ats_combo_set(combobox, NULL, 0, list_cb);
			ats_combofield_set(combo, "athena");


			XLockDisplay(ui.dpy);
			ats_wnd boxframe = ats_tabsbox_set("Frames", tabs);
			ats_wnd frame1 = ats_frame_set(boxframe, Blank, 3);
			ats_label_set(frame1, "Blank");
			frame1 = ats_frame_set(boxframe, Solid, 3);
			ats_label_set(frame1, "Solid");
			frame1 = ats_frame_set(boxframe, Raised, 3);
			ats_label_set(frame1, "Raised");
			frame1 = ats_frame_set(boxframe, Lowered, 3);
			ats_label_set(frame1, "Lowered");
			frame1 = ats_frame_set(boxframe, Ridge, 3);
			ats_label_set(frame1, "Ridge");
			frame1 = ats_frame_set(boxframe, Groove, 3);
			ats_label_set(frame1, "Groove");
			frame1 = ats_frame_set(boxframe, Plateau, 3);
			ats_label_set(frame1, "Plateau");
			frame1 = ats_frame_set(boxframe, Trough, 3);
			ats_label_set(frame1, "Trough");

			frame1 = ats_frame_set(boxframe, Ridge, 3);
			ats_background_set(frame1, "maroon");
			frame1 = ats_label_set(frame1, "color");
			ats_background_set(frame1, "maroon");

			frame1 = ats_frame_set(boxframe, Solid, 3);
			frame1 = ats_frame_set(frame1, Lowered, 3);
			frame1 = ats_frame_set(frame1, Plateau, 3);
			ats_label_set(frame1, "Nested");

			ui.app->app_array = (void **)yesNoFrames;
			yesFrame = ats_frame_set(boxframe, Lowered, 1);
			yesNoFrames[0] = yesFrame;
			yesNoFrames[1] = ats_button_set(&ui, yesFrame, frame1, "Yes", CommandCB, true);
			noFrame = ats_frame_set(boxframe, Blank, 1);
			yesNoFrames[2] = noFrame;
			ats_button_set(&ui, noFrame, yesFrame, "No", CommandCB, false);
			XUnlockDisplay(ui.dpy);

			ats_wnd box = ats_tabsbox_set("Images", tabs);
			ats_wnd image = ats_anyimage_set(&ui, box, "../examples/control-panel-128px.png");
			ats_tooltip_set(&ui, image, "control-panel `png` image");
			image = ats_image_set(box, "netscape.xpm");
			ats_tooltip_set(&ui, image, "netscape `xpm` image");
			image = ats_anyimage_set(&ui, box, "../examples/parrot-webp.webp");
			ats_tooltip_set(&ui, image, "parrot `webp` image");
			image = ats_anyimage_set(&ui, box, "../examples/cow-avif.avif");
			ats_tooltip_set(&ui, image, "cow `avif` image");
			image = ats_anyimage_set(&ui, box, "../examples/red-outer-rings-icon.svg");
			ats_tooltip_set(&ui, image, "rings `svg` image");

			ats_t video = {0};
			ats_wnd movie = ats_tabsbox_set("Video", tabs);
			ats_video_set(&video, movie, "https://test-videos.co.uk/vids/jellyfish/mp4/h264/360/Jellyfish_360_10s_1MB.mp4");
			ats_video_assign(&video, &ui);
			ats_tooltip_set(&ui, movie, "Jellyfish Movie");

			box = ats_tabsbox_set("TextField", tabs);
			textfield = ats_field_set(&ui, box, image, "Name", 0, 0, 100, field_text, return_cb);
			//ats_field_reset(textfield, 0xffffff, "Name", 100, true);
			ats_tooltip_set(&ui, textfield, "username field");

			textfield = ats_field_set(&ui, box, textfield, "Password", 0, 0, 100, field_secret, return_cb);
			//ats_field_reset(textfield, 0xffffff, "no echo", 100, false);
			ats_tooltip_set(&ui, textfield, "password field");

			box = ats_tabsgrid_set("Pages/Tabbing", tabs, "100% 30");
			frame1 = ats_tabwindow_set(box, "Click tab to rename", select_tab);
			ats_tabinsert(frame1, "Page 1", 1);
			ats_tabinsert(frame1, "Page 2", 2);

			ats_richtext_set(tabs, 310, 300);
			ats_ruler_set(tabs, 320, 300);
			ats_animator_set(tabs, cast, mygrad);

			box = ats_tabsbox_set("Sliders", tabs);
			ats_slider_set(box, 100, 30);
			ats_vslider_set(box, 100, 30);

			box = ats_tabsbox_set("Spinner", tabs);
			ats_spinner_set(box, -100, 100, 10, 0, cb_spinner);
			ats_spinner_set(box, -1000, 0, 20, 0, cb_spinner);
			ats_spinner_set(box, 0, 1000, 5, 10, cb_spinner);

			error = ats_handler(&ui);
		}

		ats_close(&ui);
	}

	return error;
}
