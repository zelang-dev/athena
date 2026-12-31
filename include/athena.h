#ifndef _ATHENA_H
#define _ATHENA_H

#ifndef C_API
#	define C_API extern
#endif

#ifndef trace
#	define Statement(s) do {	\
			s	\
		}	while (0)
#	define trace 		Statement(fprintf(stderr, "%s:%d Trace \n", __FILE__, __LINE__);)
#endif

#ifndef trim_at
#	define trim_at(str, pos) (char *)((uintptr_t)(str) + (pos))
#endif

#ifndef is_empty
#	define is_empty(ptr) 				((void *)(ptr) == NULL)
#endif

#ifndef casting
	/* Cast ~val~, a `non-pointer` to `pointer` like value,
	makes reference if variable. */
#	define casting(val) (void *)((ptrdiff_t)(val))
#endif

#ifndef ats_sizeof
#	define ats_sizeof(data) (sizeof(data)/sizeof(data[0]))
#endif

#ifdef __linux__

#ifndef USE_PLATFORM_ARH
#	define USE_PLATFORM_ARH "Linux x86_64"
#endif

#ifndef _GNU_SOURCE
#	define _GNU_SOURCE
#endif

#ifdef USE_DEBUG
#	undef ATHENA_DATA
#	undef DEFAULT_PIXPATH
#	undef DEFAULT_DATAPATH
#	define ATHENA_DATA "./share"
#	define DEFAULT_PIXPATH "./share/pixmaps"
#	define DEFAULT_DATAPATH ATHENA_DATA
#else
#	ifndef ATHENA_DATA
#		define ATHENA_DATA "/usr/local/share/athena"
#	endif
#	ifndef DEFAULT_PIXPATH
#		define DEFAULT_PIXPATH "/usr/local/share/athena/pixmaps"
#	endif
#	ifndef DEFAULT_DATAPATH
#		define DEFAULT_DATAPATH ATHENA_DATA
#	endif
#endif

#ifndef MAX_PATH_LEN
#	define MAX_PATH_LEN   		2048
#endif

#define CLIPBOARD "CLIPBOARD"
#define lucida "lucidasans-8"
#define lucida_bold "lucidasans-bold-8"
#define helvetica "-*-helvetica-medium-r-normal-*-12-*-*-*-*-*-iso8859-*"
#define helvetica_normal "-*-helvetica-medium-r-normal-*-14-*-*-*-*-*-iso8859-*"
#define helvetica_bold "-*-helvetica-bold-r-normal-*-16-*-*-*-*-*-iso8859-1"
#define helvetica_italic "-*-helvetica-medium-o-normal-*-14-*-*-*-*-*-iso8859-1"
#define times "-*-times-medium-r-*-*-12-*-*-*-*-*-*"
#define courier "-*-courier-medium-r-*-*-14-*-*-*-*-*-*"
#define __ATS_MENU__ 	app_t *self, void *data
#define __ATS_FILE__ 	Widget self, XtPointer client, XtPointer data
#define __ATS_FIELD__ 	__ATS_FILE__
#define __ATS_WEBVIEW__ __ATS_FILE__
#define _DEFAULT_SOURCE 1
#define ARROW_SCROLLBAR 1

#define _NET_WM_STATE_REMOVE        0
#define _NET_WM_STATE_ADD           1
#define _NET_WM_STATE_TOGGLE        2

#define RGB_COLOR(r, g, b)		(r),(g),(b)
#define RGB_BLACK				0,0,0
#define RGB_WHITE				255,255,255
#define RGB_RED					255,0,0
#define RGB_LIME				0,255,0
#define RGB_BLUE				0,0,255
#define RGB_YELLOW				255,255,0
#define RGB_CYAN				0,255,255
#define RGB_MAGENTA				255,0,255
#define RGB_SILVER				192,192,192
#define RGB_GRAY				128,128,128
#define RGB_MAROON				128,0,0
#define RGB_OLIVE				128,128,0
#define RGB_GREEN				0,128,0
#define RGB_PURPLE				128,0,128
#define RGB_TEAL				0,128,128
#define RGB_NAVY				0,0,128
#define RGB_MAROON				128,0,0
#define RGB_DARK_RED			139,0,0
#define RGB_BROWN				165,42,42
#define RGB_FIREBRICK			178,34,34
#define RGB_CRIMSON				220,20,60
#define RGB_RED					255,0,0
#define RGB_TOMATO				255,99,71
#define RGB_CORAL				255,127,80
#define RGB_INDIAN_RED			205,92,92
#define RGB_LIGHT_CORAL			240,128,128
#define RGB_DARK SALMON			233,150,122
#define RGB_SALMON				250,128,114
#define RGB_LIGHT_SALMON		255,160,122
#define RGB_ORANGE_RED			255,69,0
#define RGB_DARK_ORANGE			255,140,0
#define RGB_ORANGE				255,165,0
#define RGB_GOLD				255,215,0
#define RGB_DARK_GOLDEN_ROD		184,134,11
#define RGB_GOLDEN_ROD			218,165,32
#define RGB_PALE_GOLDEN_ROD		238,232,170
#define RGB_DARK_KHAKI			189,183,107
#define RGB_KHAK				240,230,140
#define RGB_OLIVE				128,128,0
#define RGB_YELLOW				255,255,0
#define RGB_YELLOW_GREEN		154,205,50
#define RGB_DARK_OLIVE_GREEN	85,107,47
#define RGB_OLIVE_DRAB			107,142,35
#define RGB_LAWN_GREEN			124,252,0
#define RGB_CHARTREUSE			127,255,0
#define RGB_GREEN_YELLOW		173,255,47
#define RGB_DARK_GREEN			0,100,0
#define RGB_GREEN				0,128,0
#define RGB_FOREST_GREEN		34,139,34
#define RGB_LIME				0,255,0
#define RGB_LIME_GREEN			50,205,50
#define RGB_LIGHT_GREEN			144,238,144
#define RGB_PALE_GREEN			152,251,152
#define RGB_DARK_SEA_GREEN		143,188,143
#define RGB_MEDIUM_SPRING_GREEN	0,250,154
#define RGB_SPRING_GREEN		0,255,127
#define RGB_SEA_GREEN			46,139,87
#define RGB_MEDIUM_AQUA_MARINE	102,205,170
#define RGB_MEDIUM_SEA_GREEN	60,179,113
#define RGB_LIGHT_SEA_GREEN		32,178,170
#define RGB_DARK_SLATE_GRAY		47,79,79
#define RGB_TEAL				0,128,128
#define RGB_DARK_CYAN			0,139,139
#define RGB_AQUA				0,255,255
#define RGB_CYAN				0,255,255
#define RGB_LIGHT_CYAN			224,255,255
#define RGB_DARK_TURQUOISE		0,206,209
#define RGB_TURQUOISE			64,224,208
#define RGB_MEDIUM_TURQUOISE	72,209,204
#define RGB_PALE_TURQUOISE		175,238,238
#define RGB_AQUA_MARINE			127,255,212
#define RGB_POWDER_BLUE			176,224,230
#define RGB_CADET_BLUE			95,158,160
#define RGB_STEEL_BLUE			70,130,180
#define RGB_CORN_FLOWER_BLUE	100,149,237
#define RGB_DEEP_SKY_BLUE		0,191,255
#define RGB_DODGER_BLUE			30,144,255
#define RGB_LIGHT_BLUE			173,216,230
#define RGB_SKY_BLUE			135,206,235
#define RGB_LIGHT_SKY_BLUE		135,206,250
#define RGB_MIDNIGHT_BLUE		25,25,112
#define RGB_NAVY				0,0,128
#define RGB_DARK_BLUE			0,0,139
#define RGB_MEDIUM_BLUE			0,0,205
#define RGB_BLUE				0,0,255
#define RGB_ROYAL_BLUE			65,105,225
#define RGB_BLUE_VIOLET			138,43,226
#define RGB_INDIGO				75,0,130
#define RGB_DARK_SLATE_BLUE		72,61,139
#define RGB_SLATE_BLUE			106,90,205
#define RGB_MEDIUM_SLATE_BLUE	123,104,238
#define RGB_MEDIUM_PURPLE		147,112,219
#define RGB_DARK_MAGENTA		139,0,139
#define RGB_DARK_VIOLET			148,0,211
#define RGB_DARK_ORCHID			153,50,204
#define RGB_MEDIUM_ORCHID		186,85,211
#define RGB_PURPLE				128,0,128
#define RGB_THISTLE				216,191,216
#define RGB_PLUM				221,160,221
#define RGB_VIOLET				238,130,238
#define RGB_FUCHSIA				255,0,255
#define RGB_ORCHID				218,112,214
#define RGB_MEDIUM_VIOLET_RED	199,21,133
#define RGB_PALE_VIOLET_RED		219,112,147
#define RGB_DEEP_PINK			255,20,147
#define RGB_HOT_PINK			255,105,180
#define RGB_LIGHT_PINK			255,182,193
#define RGB_PINK				255,192,203
#define RGB_ANTIQUE_WHITE		250,235,215
#define RGB_BEIGE				245,245,220
#define RGB_BISQUE				255,228,196
#define RGB_BLANCHED_ALMOND		255,235,205
#define RGB_WHEAT				245,222,179
#define RGB_CORN_SILK			255,248,220
#define RGB_LEMON_CHIFFON		255,250,205
#define RGB_LIGHT_GOLDEN_ROD_YELLOW	250,250,210
#define RGB_LIGHT_YELLOW		255,255,224
#define RGB_SADDLE_BROWN		139,69,19
#define RGB_SIENNA				160,82,45
#define RGB_CHOCOLATE			210,105,30
#define RGB_PERU				205,133,63
#define RGB_SANDY_BROWN			244,164,96
#define RGB_BURLY_WOOD			222,184,135
#define RGB_TAN					210,180,140
#define RGB_ROSY_BROWN			188,143,143
#define RGB_MOCCASIN			255,228,181
#define RGB_NAVAJO_WHITE		255,222,173
#define RGB_PEACH_PUFF			255,218,185
#define RGB_MISTY_ROSE			255,228,225
#define RGB_LAVENDER_BLUSH		255,240,245
#define RGB_LINEN				250,240,230
#define RGB_OLD_LACE			253,245,230
#define RGB_PAPAYA_WHIP			255,239,213
#define RGB_SEA_SHELL			255,245,238
#define RGB_MINT_CREAM			245,255,250
#define RGB_SLATE_GRAY			112,128,144
#define RGB_LIGHT_SLATE_GRAY	119,136,153
#define RGB_LIGHT_STEEL_BLUE	176,196,222
#define RGB_LAVENDER			230,230,250
#define RGB_FLORAL_WHITE		255,250,240
#define RGB_ALICE_BLUE			240,248,255
#define RGB_GHOST_WHITE			248,248,255
#define RGB_HONEYDEW			240,255,240
#define RGB_IVORY				255,255,240
#define RGB_AZURE				240,255,255
#define RGB_SNOW				255,250,250
#define RGB_BLACK				0,0,0
#define RGB_DIM_GRAY			105,105,105
#define RGB_GREY				128,128,128
#define RGB_DARK_GREY			169,169,169
#define RGB_SILVER				192,192,192
#define RGB_LIGHT_GREY			211,211,211
#define RGB_GAINSBORO			220,220,220
#define RGB_WHITE_SMOKE			245,245,245
#define RGB_WHITE				255,255,255

#define GetNumMenus(X) 		X->num_menus
#define item_name_limit 	50
#define none_selected 		-1
#define no_menu 			-1
#define max_font_name_length 60
#define MAX_MSGBUTTONS  11
#define MAX_DRAGDROPS  25

#ifndef FORCEINLINE
#	if defined(_MSC_VER) && !defined(__clang__)
#		define FORCEINLINE __forceinline
#	elif defined(__GNUC__)
#		if defined(__STRICT_ANSI__)
#			define FORCEINLINE __inline__ __attribute__((always_inline))
#		else
#			define FORCEINLINE inline __attribute__((always_inline))
#		endif
#	elif defined(__BORLANDC__) || defined(__DMC__) || defined(__SC__)	\
		|| defined(__WATCOMC__) || defined(__LCC__) || defined(__DECC)
#		define FORCEINLINE __inline
#	else /* No inline support. */
#		define FORCEINLINE
#	endif
#endif

#define __ATS_SEPERATOR__ 	0, 0, 0, 0, 0

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <X11/Intrinsic.h>
#include <xrCanvas.h>
#include <X11/StringDefs.h>
#include <X11/Xmu/Converters.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
#include <libavutil/imgutils.h>
#include <libavutil/hwcontext.h>
#include <libavutil/time.h>
#include <alsa/asoundlib.h>
#include <TextField.h>
#include <FileSelect.h>
#include <Gridbox.h>
#include <Rudegrid.h>

/* Form Edge constants, same as `XawEdgeType`distance */
typedef enum {
	ChainTop,		/* Keep this edge a constant distance from
				   the top of the form */
	ChainBottom,		/* Keep this edge a constant distance from
				   the bottom of the form */
	ChainLeft,		/* Keep this edge a constant distance from
				   the left of the form */
	ChainRight,		/* Keep this edge a constant distance from
				   the right of the form */
	ChainRubber			/* Keep this edge a proportional distance
				   from the edges of the form*/
} chain_type;

typedef enum {
	field_text = 4900,
	field_number,
	field_date,
	field_email,
	field_secret,
	field_url,
	field_viewport,
	field_radio,
	field_check,
	field_regex,
} field_types;

enum {
	ID_ATS_ICON = 900,
	ID_ATS_MENU = 1000,
	ID_ATS_CONTROL = 2000,
	ID_ATS_CONFIRM,
	ID_ATS_CANCEL,
	ID_ATS_RESET,
	ID_ATS_STATUS = 3000,
	ID_ATS_ERROR,
	ID_ATS_VERIFIED,
	ID_ATS_STATIC = 4000,
};

typedef __attribute__((noreturn)) void (*_noreturn_cb)(char *);
typedef struct ats_info_s ats_t;

/* Opaque XRender font handle (keeps XRender/GlyphSet private to src/) */
typedef struct _ats_xrfont *ats_xrfont;

/*
 * - `XawtextRead` read only
 * - `XawtextAppend` append
 * - `XawtextEdit` read/write */
typedef XawTextEditType ats_editmode;

/*
 * - `XawAsciiFile` buffer has filename, opened in `ats_editmode`
 * - `XawAsciiString` display buffer, modifiable based on `ats_editmode` */
typedef XawAsciiType ats_texttype;

typedef Widget ats_wnd;
typedef XFontStruct *ats_font;
typedef Colormap ats_color;
typedef Widget ats_menu;
typedef Widget ats_form;
typedef String ats_str;

#define field_str(value, field)		String value = TextFieldGetString(field)

typedef struct Buttons_s {
	int ID;
	char *label;
	ats_wnd result;
} Button;
typedef Button ats_buttons[MAX_MSGBUTTONS];

typedef struct Forms_s {
	uintptr_t ID;
	field_types kind;
	char *caption;
	char *value;
	int width;
	int max;
	int min;
	ats_form index;
} Form;
typedef Form ats_dialog_t;

// Playback State Tracking
typedef enum { STATE_PLAYING, STATE_PAUSED, STATE_STOPPED } PlayState;
#define MAX_AUDIO_FRAME_SIZE 192000

// Structure to hold `video/media` state
typedef struct {
	// Athena context, Display & Resize Properties
	Display *display;
	GC gc, pip_gc;
	Window win, pip_win, top_win;
	Widget media_area, top_area;
	XImage *ximage, *pip_ximage;
	unsigned char *image_buffer, *pip_image_buffer;
	int canvas_w, canvas_h, pip_w, pip_h;
	long long last_move_time;
	int is_fullscreen, video_set;
	int win_w, win_h, saved_x, saved_y, saved_w, saved_h;

	// FFmpeg context
	char filepath[256];
	AVRational time_base;
	AVFormatContext *fmt_ctx;
	AVCodecContext *video_ctx;
	AVCodecContext *audio_ctx;
	struct SwsContext *sws_ctx, *pip_sws_ctx;
	SwrContext *swr_ctx;
	AVDictionaryEntry *meta;
	int video_stream_idx;
	int audio_stream_idx;
	double aspect_ratio, full_aspect;
	uint8_t *buffer;
	int buffer_width;
	int buffer_height;

	// Threading, State & Seeking
	PlayState state;
	pthread_t media_tid;
	pthread_mutex_t media_mutex;
	int64_t seek_target_pts;
	int64_t current_pts;
	XtIntervalId hide_timeout_id;
	int pip_mode;
	float volume; 		// 0.0 to 1.0
	double progress;	// 0.0 to 1.0
	double audio_clock;
	volatile bool seek_requested, quit, has_audio, finished, controls_visible;

	// html5/javascript <video> integration
	bool muted;
	bool loop;
	bool show_controls;
	bool embedded_in_dom;
	int  video_width;
	int  video_height;
	void *user_data;
	void *on_loadedmetadata;
	void *on_timeupdate;
	void *on_play;
	void *on_pause;
	void *on_ended;
	void *on_volumechange;

	// Native ALSA Sound Device
	snd_pcm_t *pcm_handle;
} ats_video_info;

typedef void (*_html5_cb)(ats_video_info *, void *);

// ffmpeg to html5/javascript <video> tag
typedef struct {
	int  width;          /* 0 = stream width (fallback 300) */
	int  height;         /* 0 = stream height (fallback 150) */
	bool autoplay;
	bool loop;
	bool muted;
	bool controls;
	bool embedded_in_dom;/* true when hosted inside libhtml5 scrolling document */
	void *userdata;
	_html5_cb on_loadedmetadata;
	_html5_cb on_timeupdate;
	_html5_cb on_play;
	_html5_cb on_pause;
	_html5_cb on_ended;
	_html5_cb on_volumechange;
} ats_video_opts;

typedef struct {
	/* `Application` main Window handle */
	ats_wnd wnd;
	/* App's custom handle */
	void *app_data;
	/* App's custom title */
	const char *name;
	void **app_array;
	ats_t *ats;
	/* App's custom code */
	unsigned long code;
	ats_wnd self;
	int is_alert;
	int is_video;
} app_t;

typedef struct QJS_Info Bow_QJS;
typedef struct HtmlNode_S HtmlDom_t;
typedef struct JS_AsyncTask JS_Task;
typedef struct JS_ESMPromise JS_Promise;
typedef struct JS_EventsList JS_Listener;
typedef struct JS_Mutation JS_Observer;
typedef struct JS_CanvasContext JS_Canvas;
typedef struct BowResourcesP *BowResources;
typedef struct BowStackP *BowStack;
typedef struct BowContextP *BowContext;
typedef struct BowTaskP *BowTask;
typedef struct BowTimeOutP *BowTimeOut;

#if defined(USE_QUICKJS_NG) || defined(QUICKJS_NG)
typedef struct JSValue JSValue;
#else
typedef uint64_t JSValue;
#endif

typedef BowResources bow_t;
typedef BowContext bowview_t;
typedef BowStack bowdata_t;

typedef struct hist hist_t;
struct webview_priv {
	Widget inspector_window;
	int ready;
	int js_busy;
	int should_exit;
	ats_t *ats;
	bow_t webview;
	bowview_t context;
	hist_t *backhist, *forwhist;
};

typedef XtCallbackProc _platform_cb;
typedef void (*_menu_cb)(app_t *self, void *data);
typedef void (*ats_file_cb)(app_t *, const char *);
typedef bool (*ats_form_cb)(const app_t *, uint32_t field_id, void *, char *err);
typedef struct dialog_button_s {
	char label[32];
	_platform_cb action;
	ats_wnd result;
} ats_dialog_button;

typedef struct Dialog_s {
	int width, height, numFields, numButtons;
	Form *field;
	ats_dialog_button button[MAX_MSGBUTTONS];
	ats_wnd result;
} Dialog;

typedef struct {
	int menu_id;
	char *item_name;
	_menu_cb action;
	char *alphaKey;
	void *data;
	ats_menu index;
} menuitem_t;

typedef struct menu_s {
	menuitem_t *items;	// menu items
	int num_items;	// # of menu items
	int active;
	int selected;
	int menu_id;
	char menu_name[32];
	ats_menu hMenu;
	ats_font hFont;
	double x_start;
	double x_end;
	double width;
} menu_t;

typedef struct {
	int bar_ready;
	int state;
	int num_menus;
	/* main menu */
	menu_t *menus;
#if __linux__
	bool override;
	void *override_data;
	XWindowAttributes gwa;
	ats_menu menubox;
	char trans[256];
#endif
	char *font_names;
	ats_font font_info;
	ats_menu hMenubar;
} menu_bar_t;

typedef struct webview webview_t;
typedef void (*webview_external_invoke_cb_t)(webview_t *w, const char *arg);
struct webview {
	const char *url;
	const char *title;
	int width;
	int height;
	int resizable;
	int showtoolbar;
	int debug;
	webview_external_invoke_cb_t external_invoke_cb;
	struct webview_priv priv;
	ats_font statusline;
	void *userdata;
};

struct ats_info_s {
	menu_bar_t *bar_info;
	int width;
	int height;
	int x;
	int y;
	int mouse;
	int error;
	int mod;       /* mod is 4 bits mask, ctrl=1, shift=2, alt=4, meta=8 */
	int keys[256]; /* keys are mostly ASCII, but arrows are 17..20 */
	const char *title;
	uint32_t *buf;
	ats_wnd wnd;
	ats_font font;
	ats_color txtCr, bkCr;
	/* For passing data to custom `Window` handler routine */
	void *user_data;
	app_t app[1];
	webview_t web[1];
#if __linux__
	int buf_w, buf_h;
	Pixmap xr_pix;
	Picture xr_src_pic;
	Picture xr_win_pic;
	bool xr_has_render;
	bool xr_frame_ready;
	bool webview_set, icon_set, dragdrop_set, buttons_vert;
	int screen, toolheight, autohide_visible, numtools;
	long long mouse_moved_time;
	XtIntervalId autohide_id;
	Pixel color;
	Colormap cmap;
	Window win, root;
	Pixmap icon_pixmap, icon_mask;
	Atom clipboardAtom, primaryAtom, utf8Atom, htmlAtom, saveAtom, targetsAtom, clipboardMgrAtom;
	char *clipboard_buf;
	char *html_buf;
	char *primary_buf;
	Widget paste_target;
	Atom exited, code, wmDeleteMessage, dragdrop[MAX_DRAGDROPS + 1];
	XEvent xev;
	Widget topLevel, statusLine, grid, tooltip, autohide;
	Display *dpy;
	XtAppContext app_con;
	GC gc;
	XVisualInfo *vi;
	XImage *img;
	XFontStruct *font_button;
	ats_xrfont xr_font;
	void (*closer)(void);
	char **use_icon, layout[32];
	ats_video_info av;
#endif
};

#ifdef __cplusplus
extern "C" {
#endif

#if !defined(X11_WINDOW_ICON)
#	define X11_WINDOW_ICON "../share/icon_32x32.xpm"
#endif

#if !defined(ATHENA_COLOR)
#	define ATHENA_COLOR 0xDAA520
#endif

#include X11_WINDOW_ICON

C_API void ats_athena_set(ats_t *ui, char **xpm_icon, const char *title, int width, int height);
C_API void ats_active(ats_t *ui);
C_API void ats_destroy(ats_t *ui);
C_API void ats_cancel(ats_wnd self);
C_API void ats_callback_set(ats_wnd on, _platform_cb action, void *with);
C_API void ats_clipboard_bind(ats_wnd w);

/* Set global clipboard string, and make X11 CLIPBOARD the `PRIMARY` owner */
C_API void ats_clipboard_set_text(const char *text, Boolean make_primary);
C_API void ats_clipboard_set_html(const char *html, const char *plain_fallback);

C_API ats_wnd ats_field_set(ats_t *ui, ats_wnd on, ats_wnd alignto, char *initial, int x, int y, int width,
	field_types kind, _platform_cb activate);
C_API ats_wnd ats_field_reset(ats_wnd field, size_t bgColor, char *initial, int width, bool is_secret);
C_API void ats_alignfield(ats_wnd self, ats_wnd to, bool is_vert);
C_API ats_wnd ats_textfield_set(ats_wnd on, char *initial, int x, int y,
	int width, int height);

C_API int ats_dialog(ats_t *ui, const char *title, Form *fill, int numFields, ats_form_cb verify);
C_API int ats_dialog_box(ats_t *ui, const char *title, Form *fill, int numFields, ats_form_cb verify);

C_API ats_wnd ats_richtext_set(ats_wnd on, int width, int height);
C_API char *ats_richtext_export_markdown(ats_wnd rt);
C_API char *ats_richtext_export_html(ats_wnd rt);
C_API void ats_richtext_import_markdown(ats_wnd rt, const char *md);
C_API void ats_richtext_import_html(ats_wnd rt, const char *html);

C_API ats_wnd ats_ruler_set(ats_wnd on, int width, int height);
C_API ats_wnd ats_slider_set(ats_wnd on, int width, int thumb, _platform_cb cb, void *data);
C_API ats_wnd ats_vslider_set(ats_wnd on, int height, int thumb, _platform_cb cb, void *data);
C_API ats_wnd ats_animator_set(ats_wnd on, MwAniObject *cast, const char *gradient);
C_API ats_wnd ats_spinner_set(ats_wnd on, int min, int max, int step,
	int initial_value, _platform_cb handler, void *data);
C_API ats_wnd ats_combo_set(ats_wnd on, char **data, int datasize,
	_platform_cb handler, void *cb_data);

/* Pops up a modal window box having, `title`, `message`, struct `Button`, holding `numButtons` of labels.
 * Return ~index~ `> 0` number of `button` pressed, or `-1` if `setup error`. */
C_API int ats_message_box(const char *title, const char *message, Button *buttons, int numButtons);
C_API int ats_message_xpm(char **xpm_data, const char *title, const char *message, Button *buttons, int numButtons);
C_API void ats_about_box(char *pixmap, char *message);
C_API void ats_about_xpm(char **xpm_data, char *message);
C_API void ats_about_athena(void);
C_API void ats_center(ats_wnd on);

/* Set up window xpm `icon`, will execute `on_close` on `WM_DELETE_WINDOW` event.
 * - Set `on` to `_NET_WM_STATE_ABOVE`, always top window.
 *
 * returns `WMProtocol` id.  */
C_API Atom ats_display_wm(Display *dpy, Window on, char **icon, ats_t *ui, void (*on_close)(void));

/* Set hover tool `tip` help text to `on` window handle. */
C_API ats_wnd ats_tooltip_set(ats_t *ui, ats_wnd on, char *tip);

/* Create `button` command, show `image`, with tool `tip` help string, for window `on` handle.
 * - MUST Call `ats_navigation_set` first to initialize `on`.
 *
 * returns `button`, `commandWidgetClass` handle. */
C_API ats_wnd ats_toolbar_set(ats_t *ui, ats_wnd on, _platform_cb button,
	char *imagefile, char *tip, bool showtip);

/* Setup `on` for a window navigation bar placed at ~row~ for image buttons.
 * - Call `ats_toolbar_set` to setup buttons.
 *
 * returns `positioned`, `boxWidgetClass` handle, managed by `on`. */
C_API ats_wnd ats_navigation_set(ats_wnd on, int row);

/* Setup window `on` into single `x` column taking up `100%`. */
C_API ats_wnd ats_grid_set(ats_wnd on);

/* Setup window `on` into `2` columns constrainted.
 *
 * - First `0` ~column~ constrainted to `leftwidth` size.
 * - Second `1` ~column~ taking up `100%` of remainder.
 */
C_API ats_wnd ats_gridtwo_set(ats_wnd on, int leftwidth);

/* Setup window `on` into `3` row constrainted.
 *
 * - First `0` ~row~ constrainted to `topheight` size.
 * - Second `1` ~row~ taking up `100%` of remainder.
 * - Third `2` ~row~ constrainted to `bottomheight` size.
 */
C_API ats_wnd ats_gridthree_set(ats_wnd on, int topheight, int bottomheight);

/* Setup window `on` into `4` columns constrainted.
 *
 * - First `0` ~column~ constrainted to `leftwidth` size.
 * - Second `1` ~column~ taking up `50%` of remainder.
 * - Third `2` ~column~ taking up `50%` of remainder.
 * - Fourth `3` ~column~ constrainted to `rightwidth` size.
 */
C_API ats_wnd ats_gridfour_set(ats_wnd on, int leftwidth, int rightwidth);

/* Setup window `on` into `2` rows constrainted.
 *
 * - First `0` ~column~ taking up `100%` of remainder.
 * - Third `1` ~column~ constrainted to `bottomheight` size.
 */
C_API ats_wnd ats_gridfull_set(ats_wnd on, int bottomheight);

/* Setup window `on` into a single `row` constrainted to dimensions,
 * and custom `xLayout` string.
 */
C_API ats_wnd ats_gridbar_set(ats_wnd on, int width, int height, const char *xLayout);

/* Setup window `on` positioned to `x` ~column~, and `y` ~row~.
 * Then further constrainted to custom `xLayout` and `yLayout` string.
 */
C_API ats_wnd ats_gridlayout_set(ats_wnd on, int x, int y, const char *xLayout, const char *yLayout);

/* Setup handler `on` for `StructureNotifyMask` event,
~action~ handles `ConfigureNotify` for `XEvent`. */
C_API ats_wnd ats_canvas_set(ats_wnd on, int width, int height, XtEventHandler action, void *data);

/* Setup handler `on` for `ExposureMask` event,
~action~ handles `Expose` for `XEvent`. */
C_API void ats_exposure_set(ats_wnd on, XtEventHandler action, void *data);

/* Setup handler `on` for `LeaveWindowMask | PointerMotionMask` events,
~action~ handles `MotionNotify` and `LeaveNotify` for `XEvent`. */
C_API void ats_motion_set(ats_wnd on, XtEventHandler action, void *data);

/* Setup handler `on` for `KeyPressMask | ButtonPressMask` events,
~action~ handles `KeyPress` and `ButtonPress` for `XEvent`. */
C_API void ats_keybutton_set(ats_wnd on, XtEventHandler action, void *data);

C_API ats_wnd ats_statusline_set(ats_wnd on, ats_wnd alignto, const char *initial, int x, int y, int width);
C_API ats_wnd ats_status_set(ats_wnd on, const char *initial, int row, int width, int height);
C_API ats_wnd ats_viewport_set(ats_wnd on, int row, bool force_bars, bool allow_horizontal);
C_API ats_wnd ats_viewportfull_set(const char *tag, ats_wnd on, ats_wnd alignto, int width,
	int height, bool force_bars, bool allowHoriz, bool alignVert);
C_API ats_wnd ats_mainarea_set(ats_t *ui, ats_wnd on, int row);

C_API ats_wnd ats_frame_set(ats_wnd on, XtShadowType shadowType, int shadowWidth);
C_API void ats_frame_style_set(ats_wnd frame, XtShadowType shadowType, int shadowWidth);
C_API void ats_frame_shadow_set(ats_wnd frame, XtShadowType shadowType);
C_API void ats_frame_width_set(ats_wnd frame, int shadowWidth);
C_API void ats_frame_set_radius(ats_wnd frame, double cornerRadius);

C_API ats_wnd ats_label_set(ats_wnd on, char *label);
C_API ats_wnd ats_labelalign_set(ats_wnd on, char *label, chain_type left, chain_type right);
C_API ats_wnd ats_labelfull_set(char *tag, ats_wnd on, ats_wnd alignto,
	char *label, int x, int y, bool is_vert);
C_API ats_wnd ats_checkradio_set(ats_wnd on, char *label, bool is_radio);
C_API void ats_combofield_set(ats_wnd on, char *text);

C_API ats_wnd ats_tabwindow_set(ats_wnd on, char *tabmessage, _platform_cb tabfunc);
C_API void ats_tabinsert(ats_wnd tab, char *title, int slot);

C_API void ats_draw_image(ats_wnd on, Drawable d, GC gc, int x, int y,
	unsigned char *_image, int width, int height);
C_API ats_wnd ats_image_set(ats_wnd on, char *pixmap);
C_API ats_wnd ats_xpmdata_set(ats_wnd on, char **xpm_data);
C_API Pixmap ats_image_get(ats_wnd alpha, Display *dpy, const char *filename,
	unsigned char *memoryimage, int imagelen);
C_API ats_wnd ats_anyimage_set(ats_t *ui, ats_wnd on, char *path);

C_API int ats_webvideo_set(ats_t *ui, ats_wnd on, const char *url, const ats_video_opts *opts);
C_API void ats_video_shutdown(ats_video_info *ctx);
C_API void ats_video_assign(ats_t *av, ats_t *to);
C_API int ats_video_set(ats_t *ui, ats_wnd on, char *path);
C_API ats_wnd ats_videobox_set(ats_wnd on, ats_wnd vertTo, ats_wnd horizTo);
C_API ats_wnd ats_videocanvas_set(ats_video_info *av, ats_wnd on, int width, int height, XtEventHandler action);

/* Render `XImage` onto `on` window handle, adding positioned `x, y` formated `fmt`
text overlay afterwards, if not `NULL`. */
C_API int ats_render_image(ats_wnd on, GC gc, XImage *img, int width, int height,
	int overlay_x, int overlay_y, unsigned long overlay_fg_color, char *fmt, ...);

C_API void ats_background_set(ats_wnd on, char *to_color);
C_API void ats_foreground_set(ats_wnd on, char *to_color);

C_API ats_wnd ats_listfull_set(const char *tag, ats_wnd on, char **itemlist, int nlists, int columns,
	int columnsSpacing, int rowSpacing, bool columnForced, bool listVert, _platform_cb action, void *data);
C_API ats_wnd ats_list_set(const char *tag, ats_wnd on, _platform_cb action, void *data);

C_API ats_wnd ats_buttonfull_set(const char *tag, ats_wnd on, ats_wnd alignVert,
	ats_wnd alignHoriz, const char *label, _platform_cb action, void *data);
C_API ats_wnd ats_button_set(ats_t *ui, ats_wnd on, ats_wnd alignto, const char *label,
	_platform_cb action, int is_vert);
C_API ats_wnd ats_buttons_set(ats_t *ui, ats_wnd on, ats_wnd alignto, const char *label,
	_platform_cb action, int is_vert, int number, int y);

/* Create window with `title`, `dimensions`, and `icon` in `ui->use_icon`, set various `ats_t` fields, and `WM_DELETE_WINDOW`.
 * - if `alloc_buffer` = `1`, `ui->buf` is allocated to `dimensions * sizeof(uint32_t)` , and window `resizeable`,
 * `XCreateImage` is called for `ui->buf`, filling `ui->img`, setting `ui->gc`, thereafter `ats_graphics_loop` should be use.
 * - if `alloc_buffer` = `-1`, created `window` not resizeable.
 * - if `alloc_buffer` = `0`, created `window` resizeable.
 *
 * MUST call `ats_handler` or `ats_active` to have `events` handled,
 * and `ats_close` or `ats_destroy` to `clean up`.
 */
C_API int ats_window(ats_t *ui, const char *title, int width, int height, int alloc_buffer);
C_API int ats_window_ex(ats_t *ui, const char *title, int width, int height, int alloc_buffer,
	String *resources, XtActionList add_actions, Cardinal num_actions, bool catch_err, bool bypass);
C_API ats_wnd ats_dialogwindow_set(ats_wnd on, const char *tag, unsigned long bg_color, const char *label, char *value);
C_API ats_wnd ats_modalwindow_set(ats_wnd on, const char *tagtitle);
C_API void ats_display_top(ats_wnd on, ats_wnd top, ats_wnd sync, bool remove);

/* Setup `window` in `ui` into `3` row constraint grid.
 *
 * This is first `0` ~row~ having dropdown `menubar` for number of `menu names`.
 * - Call `ats_font_set` to set `menu` font.
 * - Call `ats_menu_set` to create the `menu` items.
 *
 * Second `1` ~row~ main content area.
 * - Call `ats_mainarea_set` to further config.
 *
 * Third `2` ~row~ for window status line.
 * - Call `ats_statusline_set or ats_status_set` to further config.
 */
C_API int ats_menubar_set(ats_t *ui, int numof_menus);
C_API int ats_font_set(ats_t *ui, const char *font);
C_API int ats_menu_set(ats_t *ui, int num_menu, menuitem_t *items, int numof_items, int menu_id, char *name);

/* Drop-target & Drag-source API */
/* Callback invoked on drop to supply payload bytes;
return dynamically allocated or static buffer */
typedef const char *(*_platform_drag_data_cb)(ats_wnd w, void *client_data,
	const char *mime, unsigned long *out_len);

typedef struct {
	const char *label;
	Pixmap icon;
	Pixmap icon_mask;
	int icon_width;
	int icon_height;
} xr_drag_preview_t;

C_API void ats_dragdrop_get(ats_wnd w, int *dnd_type, Atom *xdnd_type,
	char **data, unsigned long *size);
C_API void ats_drag_source_set(ats_wnd w, const char **mimes, int num_mimes,
	_platform_drag_data_cb data_cb, void *client_data,
	const xr_drag_preview_t *preview);
C_API void ats_drag_source_update_preview(ats_wnd w, const xr_drag_preview_t *preview);
C_API bool ats_drag_begin(ats_wnd w, const char **mimes, int num_mimes,
	const void *payload, unsigned long payload_len,
	const xr_drag_preview_t *preview, Time event_time);
C_API void ats_drag_source_clear(ats_wnd w);
C_API void ats_dragdrop_set(ats_t *ui, const char *mime, int slot,
	_platform_cb dropfunc, _platform_cb dragfunc);
C_API void ats_dragdrop_update(ats_t *ui, const char *mime, int slot);


C_API void ats_icon_set(ats_t *ui, const char *filepath);
C_API ats_wnd ats_windowgrid_set(ats_t *ui, int menuheight, int topheight, int bottomheight);
C_API ats_wnd ats_tabs_set(ats_t *ui, int row);
C_API ats_wnd ats_tabsbox_set(char *title, ats_wnd on);
C_API ats_wnd ats_tabsgrid_set(char *title, ats_wnd on, const char *yLayout);

/* Set and return `boxWidgetClass` layout handle for `on` onto `row`. All window/widgets assigned
 * will be automatically be left aligned when box/layout resized. */
C_API ats_wnd ats_boxwindow_set(ats_wnd on, int row);
C_API ats_wnd ats_boxspace_set(ats_wnd on, int vertical, int horizontal);

C_API ats_wnd ats_ascii_set(ats_wnd on, ats_str tagtitle, char *buffer, ats_editmode mode,
	ats_texttype type, int width, int height);
C_API ats_wnd ats_console(ats_wnd on, ats_str title, char *buffer, int width, int height);

/* Set and return `formWidgetClass` layout handle for `on` onto `row`. All window/widgets assigned
 * can be aligned to each other, will automatically be resized to match/fit window dimensions. */
C_API ats_wnd ats_formwindow_set(ats_wnd on, int row);
C_API int ats_graphics_loop(ats_t *ui);
C_API int ats_handler(ats_t *ui);
C_API void ats_close(ats_t *ui);

C_API void ats_editfile(ats_wnd, XtPointer, XtPointer);
C_API void ats_save_dialog(app_t *, _platform_cb open_handler);
C_API void ats_open_dialog(app_t *, _platform_cb save_handler);

C_API void ats_sleep(int64_t ms);
C_API int64_t ats_time(void);
C_API void ats_debug(const char *format, ...);

C_API size_t str_length(ats_form field);
C_API bool str_field_valid(ats_form field, ats_dialog_t form);
C_API bool str_is_regex(const char *pattern, ats_str match);
C_API bool is_ValidUrl(ats_str text);
C_API bool is_ValidEmail(ats_str text);
C_API bool is_ValidPassword(ats_form field);

unsigned char *read_file(const char *filename, int *len);

unsigned char *read_stbi(const char *filename, int *x, int *y);
unsigned char *read_nsvg(const char *filename, int *x, int *y);
unsigned char *read_tiff(const char *filename, int *x, int *y);
unsigned char *read_avif(const char *filename, int *x, int *y);

unsigned char *memory_stbi(const unsigned char *buffer, size_t len, int *x, int *y);
unsigned char *memory_nsvg(const unsigned char *buffer, size_t len, int *x, int *y);
unsigned char *memory_tiff(const unsigned char *buffer, size_t len, int *x, int *y);
unsigned char *memory_avif(const unsigned char *buffer, size_t len, int *x, int *y);
unsigned char *memory_webp(const unsigned char *buffer, size_t len, int *x, int *y);

#define ats_pixel(w, x, y) ((w)->buf[(((y) >= 0 && (y) < ((w)->buf_h ? (w)->buf_h \
: (w)->height) && (x) >= 0 && (x) < ((w)->buf_w ? (w)->buf_w \
: (w)->width)) ? ((y) * ((w)->buf_w ? (w)->buf_w : (w)->width) + (x)) : 0)])


C_API int ats_webview(ats_t *ui, const char *title, const char *url,
	int width, int height, bool showtoolbar);
C_API void ats_webactive(ats_t *ui);
C_API void ats_webdestroy(ats_t *ui);

C_API void bow_window(bow_t web, const char *url, char *secondary_url);
C_API char *bow_tag(bowview_t ctx, char *anchor);
C_API void bow_set_title(bowview_t ctx, const char *name);
C_API bow_t bow_create(ats_t *ui);

C_API bool qjs_init(bow_t web);
C_API void qjs_exec(bow_t web, ats_str script, bool is_file);
C_API void qjs_free(bow_t web);

C_API bool qjs_func(bow_t web, void *func, const char *name, int args);
C_API bool qjs_func_set(bow_t web, const char *namespace);
C_API char *qjs_get_file(const char *path_url);

C_API bool qjs_hook(bow_t web, JSValue this, void *func, const char *name, int args);
C_API bool qjs_hook_set(bow_t web, JSValue this, const char *namespace);

C_API char *qjs_get_script(bow_t web, unsigned long *size);
C_API void qjs_set_script(bow_t web, char *data, unsigned long size);
C_API void qjs_append_script(bow_t web, const char *text, size_t text_len);
C_API void qjs_free_script(bow_t web);

/*
 * Return pointer to current buffer contents in `console.log()`,
 * - `console.log()` appends output to internal buffer.
 * - Use `qjs_free_console()` to reset/release.
 * - An additional `1kb` is added on buffer resizing.
 *
 * This always return `NULL` in `DEBUG` builds, `console.log()` goes to `stdout`.
 */
C_API char *qjs_console_buf(bow_t web, unsigned long *size);

/* Reset/free current `console.log()` buffer contents */
C_API void qjs_free_console(bow_t web);
C_API bool qjs_is_running(bow_t web);
C_API bool qjs_is_module(const char *filepath);
C_API HtmlDom_t *qjs_parse(bow_t web, const char *html);
C_API HtmlDom_t *qjs_htmldom_get(const char *id);
C_API void qjs_run_script(bow_t web, HtmlDom_t *parsed, const char *js, bool is_module);
C_API void qjs_mouse_event(Widget w, XtPointer data, XEvent *ev);
C_API void qjs_exit(void);

C_API bow_t bow_alloc(void);
C_API void bow_free(bow_t web);

/* Bridge wrappers for custom drawing & BDF fonts */
C_API ats_wnd ats_xrcanvas_set(ats_wnd on, int width, int height, _platform_cb expose_cb, void *data);
C_API ats_xrfont ats_xrfont_load(ats_wnd on, const char *bdf_path);
C_API void ats_xrfont_set(ats_wnd canvas, ats_xrfont font);
C_API void ats_xrfont_free(ats_xrfont font);
C_API XRenderFont *ats_xrfont_default(void);
C_API void ats_xrfont_set_default(ats_xrfont font);
C_API ats_xrfont ats_xrfont_load_named(ats_wnd on, const char *font_spec);

/* Immediate-mode vector/text helpers callable inside an expose callback */
C_API void ats_xr_clear(ats_wnd canvas, int x, int y, int w, int h);
C_API void ats_xr_rect(ats_wnd canvas, int x, int y, int w, int h, uint32_t rgba, bool fill);
C_API void ats_xr_roundrect(ats_wnd canvas, double x, double y,
	double w, double h, double radius, uint32_t rgba, bool fill);
C_API void ats_xr_text(ats_wnd canvas, int x, int y, const char *text, uint32_t rgba);
C_API void ats_xr_gradient_fill(ats_wnd canvas, int x, int y,
	int w, int h, const char *grad_spec);

/* Opaque offscreen XRender ARGB32 sprite / Picture handle for 2D games & canvases */
typedef struct _ats_xrsprite *ats_xrsprite;

/* Sprite batch item & tilemap helpers for fast 2D level rendering */
enum {
	ATS_SPRITE_FLIP_NONE = 0,
	ATS_SPRITE_FLIP_H = 1 << 0,
	ATS_SPRITE_FLIP_V = 1 << 1
};

typedef struct {
	int src_x, src_y, src_w, src_h;
	int dst_x, dst_y, dst_w, dst_h;
	double angle_deg;
	uint8_t alpha;
	uint8_t flags; /* ATS_SPRITE_FLIP_H | ATS_SPRITE_FLIP_V */
} ats_xrsprite_item;

/* Sprite creation & destruction (works with xrCanvas widgets or NULL -> default display) */

C_API ats_xrsprite ats_xrsprite_from_rgba(ats_wnd on, const unsigned char *rgba, int width, int height);
C_API ats_xrsprite ats_xrsprite_from_xpm(ats_wnd on, char **xpm_data);
C_API ats_xrsprite ats_xrsprite_load(ats_wnd on, const char *filename);
C_API ats_xrsprite ats_xrsprite_load_memory(ats_wnd on, const unsigned char *buffer, size_t len);
C_API void ats_xrsprite_size(ats_xrsprite sprite, int *width, int *height);
C_API void ats_xrsprite_set_filter(ats_xrsprite sprite, bool smooth);
C_API void ats_xrsprite_free(ats_xrsprite sprite);

/* Offscreen render-to-texture target creation & cached layer compositing */
C_API ats_xrsprite ats_xrsprite_create_target(ats_wnd on, int width, int height, uint32_t clear_rgba);
C_API void ats_xrsprite_clear(ats_xrsprite target, uint32_t clear_rgba);
C_API void ats_xrsprite_rect_to(ats_xrsprite target, int x, int y, int w, int h, uint32_t rgba);
C_API void ats_xrsprite_text_to(ats_xrsprite target, ats_xrfont font, int x, int y, const char *text, uint32_t rgba);
C_API void ats_xrsprite_draw_to(ats_xrsprite target, ats_xrsprite sprite,
	int src_x, int src_y, int src_w, int src_h,
	int dst_x, int dst_y, int dst_w, int dst_h,
	double angle_deg, uint8_t alpha);
C_API void ats_xrsprite_draw_batch_to(ats_xrsprite target, ats_xrsprite atlas,
	const ats_xrsprite_item *items, int count);
C_API void ats_xrsprite_draw_tilemap_to(ats_xrsprite target, ats_xrsprite tileset,
	int tile_w, int tile_h, int dst_tile_w, int dst_tile_h,
	const int *map, int map_cols, int map_rows,
	int cam_x, int cam_y, int view_x, int view_y, int view_w, int view_h);

/* Drawing onto an xrCanvas widget inside its expose callback */
C_API void ats_xrsprite_draw(ats_wnd canvas, ats_xrsprite sprite, int dst_x, int dst_y);
C_API void ats_xrsprite_draw_ex(ats_wnd canvas, ats_xrsprite sprite,
	int src_x, int src_y, int src_w, int src_h,
	int dst_x, int dst_y, int dst_w, int dst_h,
	double angle_deg, uint8_t alpha);

/* Drawing directly onto an ats_t GPU XRender framebuffer (ats_graphics_loop) */
C_API void ats_win_sprite_draw(ats_t *ui, ats_xrsprite sprite, int dst_x, int dst_y);
C_API void ats_win_sprite_draw_ex(ats_t *ui, ats_xrsprite sprite,
	int src_x, int src_y, int src_w, int src_h,
	int dst_x, int dst_y, int dst_w, int dst_h,
	double angle_deg, uint8_t alpha);

/* Batch-draw an array of sprites from one atlas/tileset in a single pass */
C_API void ats_xrsprite_draw_batch(ats_wnd canvas, ats_xrsprite atlas,
	const ats_xrsprite_item *items, int count);
C_API void ats_win_sprite_draw_batch(ats_t *ui, ats_xrsprite atlas,
	const ats_xrsprite_item *items, int count);

/* Render a 2D tilemap grid (1-based tile IDs; <= 0 = empty/transparent) with camera culling */
C_API void ats_xrsprite_draw_tilemap(ats_wnd canvas, ats_xrsprite tileset,
	int tile_w, int tile_h, int dst_tile_w, int dst_tile_h,
	const int *map, int map_cols, int map_rows,
	int cam_x, int cam_y, int view_x, int view_y, int view_w, int view_h);
C_API void ats_win_sprite_draw_tilemap(ats_t *ui, ats_xrsprite tileset,
	int tile_w, int tile_h, int dst_tile_w, int dst_tile_h,
	const int *map, int map_cols, int map_rows,
	int cam_x, int cam_y, int view_x, int view_y, int view_w, int view_h);

/* Direct GPU XRender text & HUD overlay rendering on ats_t (renders on top of sprites) */
C_API void ats_win_xr_rect(ats_t *ui, int x, int y, int w, int h, uint32_t rgba);
C_API void ats_win_xr_text(ats_t *ui, ats_xrfont font, int x, int y, const char *text, uint32_t rgba);
C_API int  ats_win_xr_text_width(ats_xrfont font, const char *text);

C_API ats_wnd ats_xr_window(const char *tag, ats_wnd on, int width, int height);
C_API void ats_xr_config(ats_wnd xr, char *label, bool state, bool togglemode,
	Widget radiogroup, void *radiodata, XtCallbackProc xr_handler, XtPointer data);
C_API void ats_xr_color(ats_wnd xr, char *accent, int len_accent,
	int cornerradius, int borderwidth, unsigned long bordercolor,
	unsigned long hovercolor, unsigned long surfacecolor);


C_API void xr_combo_set_text(ats_wnd combo, const char *text);
C_API ats_wnd xr_create_ruler(ats_wnd on, int width, int height);
C_API void xr_frame_set_style(ats_wnd frame, XtShadowType shadow_type, int shadow_width);
C_API void xr_frame_set_shadow(ats_wnd frame, XtShadowType shadow_type);
C_API void xr_frame_set_width(ats_wnd frame, int shadow_width);
C_API void xr_frame_set_radius(ats_wnd frame, double corner_radius);
C_API Pixel xr_alloc_color(Widget w, const char *name);
C_API ats_wnd xr_create_combo(ats_wnd on, char **data, int datasize,
	_platform_cb handler, void *cb_data);
C_API ats_wnd xr_create_spinner(ats_wnd on, int min, int max, int step,
	int initial_value, _platform_cb handler, void *data);
C_API ats_wnd xr_create_richtext(ats_wnd on, int width, int height);
C_API ats_wnd xr_create_checkradio(ats_wnd on, const char *label, Widget radio_leader, bool is_radio);

C_API void xr_dragdrop_set(ats_wnd top, const char *mime, int slot,
	_platform_cb dropfunc, _platform_cb dragfunc);
C_API void xr_dragdrop_update(ats_wnd top, const char *mime, int slot);
C_API void xr_dragdrop_get_data(ats_wnd top, int *dnd_type, Atom *xdnd_type,
	char **data, unsigned long *size);

C_API ats_wnd xr_tooltip_create(Widget parent);
C_API void xr_tooltip_add(Widget tooltip_shell, Widget target, const char *tip);
C_API ats_wnd xr_create_frame(ats_wnd on, XtShadowType shadow_type, int shadow_width);
C_API void xr_frame_set_shadow(ats_wnd frame, XtShadowType shadow_type);
C_API ats_wnd xr_create_slider(ats_wnd on, int width, int height, bool vertical,
	_platform_cb cb, void *data);
C_API ats_wnd xr_create_animator(ats_wnd on, MwAniObject *cast, const char *gradient);
C_API ats_wnd xr_create_tabs(Widget parent, int row);
C_API void xr_tabs_register_page(ats_wnd tabs_container, char *title, Widget page);
C_API ats_wnd xr_create_tabstrip(ats_wnd on, _platform_cb select_cb, void *data);
C_API void xr_tabstrip_insert(ats_wnd tabbar, char *title, int slot);
C_API char *xr_tabstrip_pos_to_text(ats_wnd tabbar, int pos);
C_API void xr_combo_set_text(ats_wnd combo, const char *text);
C_API ats_wnd xr_create_menubar(ats_wnd parent);
C_API ats_wnd xr_create_menubutton(ats_wnd menubar, const char *label,
	const char *menu_name, Widget *out_shell);
C_API ats_wnd xr_create_pixmap_widget(ats_wnd on, const char *name, Pixmap pm, Pixmap mask);

#define _(p) p

#define DEFAULT_URL                                                            \
  "data:text/"                                                                 \
  "html,%3C%21DOCTYPE%20html%3E%0A%3Chtml%20lang=%22en%22%3E%0A%3Chead%3E%"    \
  "3Cmeta%20charset=%22utf-8%22%3E%3Cmeta%20http-equiv=%22X-UA-Compatible%22%" \
  "20content=%22IE=edge%22%3E%3C%2Fhead%3E%0A%3Cbody%3E%3Cdiv%20id=%22app%22%" \
  "3E%3C%2Fdiv%3E%3Cscript%20type=%22text%2Fjavascript%22%3E%3C%2Fscript%3E%"  \
  "3C%2Fbody%3E%0A%3C%2Fhtml%3E"

#define CSS_INJECT_FUNCTION                                                    \
  "(function(e){var "                                                          \
  "t=document.createElement('style'),d=document.head||document."               \
  "getElementsByTagName('head')[0];t.setAttribute('type','text/"               \
  "css'),t.styleSheet?t.styleSheet.cssText=e:t.appendChild(document."          \
  "createTextNode(e)),d.appendChild(t)})"
#define WEBVIEW_API C_API

#define webview_debug	 ats_debug

/*
 * MIT License
 *
 * For https://github.com/zserge/webview
 *
 * Copyright (c) 2017 Serge Zaitsev
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
enum webview_dialog_type {
	WEBVIEW_DIALOG_TYPE_OPEN = 0,
	WEBVIEW_DIALOG_TYPE_SAVE = 1,
	WEBVIEW_DIALOG_TYPE_ALERT = 2
};

enum webview_dialog_flag {
	WEBVIEW_DIALOG_FLAG_FILE = (0 << 0),
	WEBVIEW_DIALOG_FLAG_DIRECTORY = (1 << 0),

	WEBVIEW_DIALOG_FLAG_INFO = (1 << 1),
	WEBVIEW_DIALOG_FLAG_WARNING = (2 << 1),
	WEBVIEW_DIALOG_FLAG_ERROR = (3 << 1),
	WEBVIEW_DIALOG_FLAG_ALERT_MASK = (3 << 1),
};

enum {
	WEBVIEW_ID_ATS_BACK = ID_ATS_RESET + 1,
	WEBVIEW_ID_ATS_FORWARD,
	WEBVIEW_ID_ATS_HOME,
	WEBVIEW_ID_ATS_GOTO,
	WEBVIEW_ID_ATS_FIELD,
	WEBVIEW_ID_ATS_RELOAD,
};

typedef void (*webview_dispatch_fn)(webview_t *w, void *arg);
typedef struct webview_dispatch_arg webview_dispatch_arg;

struct webview_dispatch_arg {
	webview_dispatch_fn fn;
	webview_t *w;
	void *arg;
};

WEBVIEW_API int webview_run(const char *title, const char *url, int width, int height);

WEBVIEW_API int webview_loop(webview_t *w, int blocking);
WEBVIEW_API int webview_eval(webview_t *w, const char *js);
WEBVIEW_API int webview_inject_css(webview_t *w, const char *css);
WEBVIEW_API void webview_dialog(webview_t *w,
	enum webview_dialog_type dlgtype, int flags,
	const char *title, const char *arg,
	char *result, size_t resultsz);
WEBVIEW_API void webview_dispatch(webview_t *w, webview_dispatch_fn fn,
	void *arg);
WEBVIEW_API void webview_destroy(webview_t *w);

WEBVIEW_API int webview_create(ats_t *ui, webview_t *w);
WEBVIEW_API void webview_loadfile(webview_t *w, const char *resourcefile, const char *type);

/* Returns a native window handle pointer. */
WEBVIEW_API ats_wnd webview_get_window(webview_t *w);

/* Updates the title of the native window. Must be called from the UI thread. */
WEBVIEW_API void webview_set_title(webview_t *w, const char *title);

// Window size hints
#define WEBVIEW_HINT_NONE 0  // Width and height are default size
#define WEBVIEW_HINT_MIN 1   // Width and height are minimum bounds
#define WEBVIEW_HINT_MAX 2   // Width and height are maximum bounds
#define WEBVIEW_HINT_FIXED 3 // Window size can not be changed by a user

/* Updates native window size. See WEBVIEW_HINT constants. */
WEBVIEW_API void webview_set_size(webview_t *w, int width, int height, int hints);

/* Navigates webview to the given URL. URL may be a properly encoded data URI.
 *
 * Examples:
 * `webview_navigate(w, "https://github.com/webview/webview");`
 * `webview_navigate(w, "data:text/html,%3Ch1%3EHello%3C%2Fh1%3E");`
 * `webview_navigate(w, "data:text/html;base64,PGgxPkhlbGxvPC9oMT4=");` */
WEBVIEW_API void webview_navigate(webview_t *w, const char *url);

/* Set webview HTML directly.
 *
 * Example: `webview_set_html(w, "<h1>Hello</h1>");` */
WEBVIEW_API void webview_set_html(webview_t *w, const char *url);

WEBVIEW_API void webview_go_to(__ATS_WEBVIEW__);

// Go home
WEBVIEW_API void webview_home(__ATS_WEBVIEW__);

// Go back
WEBVIEW_API void webview_go_back(__ATS_WEBVIEW__);

// Go forward
WEBVIEW_API void webview_go_forward(__ATS_WEBVIEW__);

// Reload page
WEBVIEW_API void webview_reload(__ATS_WEBVIEW__);

// Stop loading page
WEBVIEW_API void webview_stop(__ATS_WEBVIEW__);

// Get current page title
WEBVIEW_API char *webview_get_title(webview_t *w);

// Get current page URL
WEBVIEW_API char *webview_get_url(webview_t *w);

#ifdef __cplusplus
}
#endif
#endif /* __linux__ */

#include <tls.h>
#endif /* _ATHENA_H */