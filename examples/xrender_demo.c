
#include <athena.h>
#include <X11/StringDefs.h>

/* Sample Dark Theme fallback resources (overridable via ~/.Xresources) */
static String fallback_resources[] = {
	"*background:            #181c24",
	"*foreground:            #e6edf3",
	"*surfaceColor:          #242b38",
	"*hoverColor:            #2f394a",
	"*pressedColor:          #1f6feb",
	"*accentColor:           #2f81f7",
	"*borderColor:           #3d4759",
	"*focusColor:            #58a6ff",
	"*activeTextColor:       #ffffff",
	"*cornerRadius:          6",
	"*highlightThickness:    2",
	NULL
};

static void OnButtonActivate(Widget w, XtPointer client_data, XtPointer call_data) {
	const char *name = (const char *)client_data;
	XRenderCanvasCallbackStruct *cb = (XRenderCanvasCallbackStruct *)call_data;
	const char *active_radio = (const char *)XRenderCanvasGetCurrentRadio(w);
	printf("[%s] Activated! state=%s flags=0x%02X radio_data=%s active_in_group=%s\n",
		name,
		cb->state ? "ON" : "OFF",
		cb->ui_flags,
		cb->radio_data ? (const char *)cb->radio_data : "none",
		active_radio ? active_radio : "none");
}

static void OnCustomCanvasExpose(Widget w, XtPointer client_data, XtPointer call_data) {
	(void)client_data;
	XRenderCanvasCallbackStruct *cb = (XRenderCanvasCallbackStruct *)call_data;
	XRenderDrawContext *ctx = XRenderCanvasGetContext(w);

	uint8_t bg_a = (cb->ui_flags & XRENDER_STATE_HOVER) ? 240 : 200;
	XrSetColorRGBA(ctx, 40, 90, 180, bg_a);
	XrFillRoundedRect(ctx, 10, 10, cb->width - 20, cb->height - 20, 8.0);

	XrSetColorRGBA(ctx, 180, 210, 255, 255);
	XrDrawRoundedRect(ctx, 10, 10, cb->width - 20, cb->height - 20, 8.0, 2.0);

	const char *msg = (cb->ui_flags & XRENDER_STATE_PRESSED)
		? "Custom Canvas: Pressed!"
		: "Custom Canvas: Hover or Click Me";
	XrSetColorRGBA(ctx, 255, 255, 255, 255);
	XrDrawText(ctx, 24, 42, msg, (int)strlen(msg));
}

int main(int argc, char **argv) {
	XtAppContext app;
	Widget toplevel = XtVaAppInitialize(&app, "XRenderDemo", NULL, 0, &argc, argv, fallback_resources, NULL);

	Widget box = ats_boxwindow_set(toplevel, 0);

	/* 1. Drop-in XawCommand replacement (inherits theme resources) */
	Widget push_btn = ats_xr_window("toggleBtn", box, 180, 36);
	ats_xr_config(push_btn, "Push Button", 0, 0, NULL, NULL,
		OnButtonActivate, (XtPointer)"PushButton");

	/* 2. Drop-in XawToggle replacement with per-widget accent color override */
	Widget toggle_btn = ats_xr_window("toggleBtn", box, 180, 36);
	ats_xr_color(toggle_btn, "#2ea043", 8, 0, 0, 0, 0, 0);
	ats_xr_config(toggle_btn, "Toggle Option", True, True, NULL, NULL,
		OnButtonActivate, (XtPointer)"ToggleButton");

	/* 3. Drop-in XawToggle Radio-Group Exclusion (3 mutually exclusive options) */
	Widget radio_a = ats_xr_window("radioA", box, 118, 36);
	ats_xr_config(radio_a, "Mode A", 0, 0, NULL, "MODE_A",
		OnButtonActivate, (XtPointer)"RadioA");

	Widget radio_b = ats_xr_window("radioB", box, 118, 36);
	ats_xr_config(radio_b, "Mode B", 0, 0, radio_a, (XtPointer)"MODE_B",
		OnButtonActivate, (XtPointer)"RadioB");

	Widget radio_c = ats_xr_window("radioC", box, 118, 36);
	ats_xr_config(radio_c, "Mode C", 0, 0, radio_a, (XtPointer)"MODE_C",
		OnButtonActivate, (XtPointer)"RadioC");

	/* 4. Custom owner-drawn interactive canvas */
	Widget canvas = ats_xr_window("canvas", box, 370, 70);
	XtAddCallback(canvas, XtNexposeCallback, OnCustomCanvasExpose, NULL);

	XtRealizeWidget(toplevel);
	XtAppMainLoop(app);
	return 0;
}