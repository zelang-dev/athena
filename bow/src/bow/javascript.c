#ifndef _GNU_SOURCE
#	define _GNU_SOURCE
#endif

#include "javascriptP.h"

static Bow_QJS gl_ctx = {0};
static volatile bool g_run_pipeline = true;
static volatile bool g_run_pipeline_shutdown = false;
static jsMessage_cb g_js_msg_cb = NULL;
static void *g_js_msg_closure = NULL;

void qjs_clear_dom_root_if_matches(bow_t web, HtmlDom_t *dom) {
	Bow_QJS *q = (web && web->qjs) ? web->qjs : &gl_ctx;
	if (q && q->dom_root == dom) {
		q->dom_root = NULL;
	}
	if (gl_ctx.dom_root == dom) {
		gl_ctx.dom_root = NULL;
	}
}

/* Forward declarations */
typedef JSValue(*JSGetterFunc)(JSContext *ctx, JSValueConst this_val);
typedef JSValue(*JSSetterFunc)(JSContext *ctx, JSValueConst this_val, JSValueConst val);
static void define_accessor(JSContext *ctx, JSValue proto, const char *name, JSGetterFunc getter, JSSetterFunc setter);
static JSValue create_js_dom_wrapper(JSContext *ctx, HtmlDom_t *node);
static JSValue create_js_nodelist(JSContext *ctx, HtmlDom_t **items, size_t count);
static void notify_mutation(const char *type, HtmlDom_t *target);
static void execute_script_blocks(JSContext *ctx, HtmlDom_t *n);
static void run_javascript(JSContext *ctx, const char *script, int is_mod);
static void qjs_free_timers(JSContext *ctx);
static void js_free_dom(HtmlDom_t *node);
static void qjs_install_browser_env(JSContext *ctx, bow_t web);
static void qjs_sync_location(bow_t web, const char *url);
static JSValue js_canvas_get_context(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
static JSValue js_getBoundingRect(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
/* HTMLCanvasElement width & height getters/setters */
static JSValue js_canvas_get_width(JSContext *ctx, JSValueConst this_val);
static JSValue js_canvas_set_width(JSContext *ctx, JSValueConst this_val, JSValueConst val);
static JSValue js_canvas_get_height(JSContext *ctx, JSValueConst this_val);
static JSValue js_canvas_set_height(JSContext *ctx, JSValueConst this_val, JSValueConst val);
// Create CanvasRenderingContext2D object
static JSValue create_canvas_context(JSContext *ctx, JSValue obj);
static void dispatch_dom_event_internal(JSContext *ctx, HtmlDom_t *target, const char *type, JSValueConst event_obj);
static void dump_js_exception(JSContext *ctx, const char *prefix, JSValueConst v);

extern void HTMLCanvasResize(int w, int h);
extern void HTMLCanvasClearRect(int x, int y, int w, int h);
extern void HTMLCanvasStrokeSegments(XSegment *segs, int nsegs, const char *color_str);
extern void HTMLCanvasFlush(void);
extern void HTMLCanvasGetBounds(int *x, int *y, int *w, int *h);

/* HTMLVideoElement Bindings */

extern void anyvideo_play(ats_video_info *ctx);
extern void anyvideo_pause(ats_video_info *ctx);
extern void anyvideo_seek(ats_video_info *ctx, double seconds);
extern void anyvideo_set_volume(ats_video_info *ctx, float vol);
extern void anyvideo_set_muted(ats_video_info *ctx, bool muted);
extern double anyvideo_get_current_time(ats_video_info *ctx);
extern double anyvideo_get_duration(ats_video_info *ctx);

static void js_object_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mark_func) {
	(void)rt;
	(void)val;
	(void)mark_func;
}

static void js_object_finalizer(JSRuntime *rt, JSValue val) {
	(void)rt;
	(void)val;
}

static void canvas_finalizer(JSRuntime *rt, JSValue val) {
	(void)rt;
	(void)val;
}

static JSClassDef js_dom_obs_class = {"MutationObserver"};
static JSClassDef js_dom_node_class = {
	"HTMLHtmlElement",
	.finalizer = js_object_finalizer,
	.gc_mark = js_object_mark,
};

static JSClassDef js_dom_canvas_class = {
	"CanvasRenderingContext2D",
	.finalizer = canvas_finalizer
};

static JSClassDef js_dom_video_class = {
	"HTMLVideoElement",
	.finalizer = js_object_finalizer,
	.gc_mark = js_object_mark,
};
/*
static JSClassDef js_dom_audio_class = {
	"HTMLAudioElement",
	.finalizer = js_object_finalizer,
	.gc_mark = js_object_mark,
};
*/

static ats_video_info *get_video_info_from_node(HtmlDom_t *node) {
	if (!node || !node->box)
		return NULL;
	return HTMLVideoGetInfo(node->box);
}

/* Main-thread Xt callback invoked by anyvideo_emit_event() */
static void qjs_video_event_bridge(ats_video_info *vctx, void *userdata, const char *ev_name) {
	(void)vctx;
	HtmlDom_t *node = (HtmlDom_t *)userdata;
	JSContext *ctx = gl_ctx.ctx;
	if (!ctx || !node || !ev_name)
		return;

	JSValue target_js = create_js_dom_wrapper(ctx, node);
	JSValue ev_obj = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, ev_obj, "type", JS_NewString(ctx, ev_name));
	JS_SetPropertyStr(ctx, ev_obj, "bubbles", JS_FALSE);
	JS_SetPropertyStr(ctx, ev_obj, "cancelable", JS_FALSE);
	JS_SetPropertyStr(ctx, ev_obj, "target", JS_DupValue(ctx, target_js));
	JS_SetPropertyStr(ctx, ev_obj, "currentTarget", JS_DupValue(ctx, target_js));

	/* 1. Fire inline on<event> property (e.g. video.ontimeupdate = ...) */
	char prop_name[32];
	snprintf(prop_name, sizeof(prop_name), "on%s", ev_name);
	JSValue handler = JS_GetPropertyStr(ctx, target_js, prop_name);
	if (JS_IsFunction(ctx, handler)) {
		JSValue ret = JS_Call(ctx, handler, target_js, 1, &ev_obj);
		if (JS_IsException(ret))
			dump_js_exception(ctx, "Video Handler Exception", ret);
		JS_FreeValue(ctx, ret);
	}
	JS_FreeValue(ctx, handler);

	/* 2. Fire addEventListener(ev_name, ...) listeners */
	dispatch_dom_event_internal(ctx, node, ev_name, ev_obj);

	JS_FreeValue(ctx, ev_obj);
	JS_FreeValue(ctx, target_js);

	JSContext *pctx;
	while (JS_ExecutePendingJob(JS_GetRuntime(ctx), &pctx) > 0)
		;
}

static void qjs_on_video_loadedmetadata(ats_video_info *v, void *u) { qjs_video_event_bridge(v, u, "loadedmetadata"); }
static void qjs_on_video_timeupdate(ats_video_info *v, void *u) { qjs_video_event_bridge(v, u, "timeupdate"); }
static void qjs_on_video_play(ats_video_info *v, void *u) { qjs_video_event_bridge(v, u, "play"); }
static void qjs_on_video_pause(ats_video_info *v, void *u) { qjs_video_event_bridge(v, u, "pause"); }
static void qjs_on_video_ended(ats_video_info *v, void *u) { qjs_video_event_bridge(v, u, "ended"); }
static void qjs_on_video_volumechange(ats_video_info *v, void *u) { qjs_video_event_bridge(v, u, "volumechange"); }

void qjs_video_attach_node(HtmlDom_t *node) {
	if (!node || !node->box)
		return;
	HTMLVideoSetCallbacks(node->box, node,
		qjs_on_video_loadedmetadata,
		qjs_on_video_timeupdate,
		qjs_on_video_play,
		qjs_on_video_pause,
		qjs_on_video_ended,
		qjs_on_video_volumechange);
}

/* ============================================================================
 * HTMLVideoElement Methods: play(), pause(), load()
 * ============================================================================ */

static JSValue js_video_play(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)argc; (void)argv;
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	if (!node)
		return JS_UNDEFINED;

	ats_video_info *v = get_video_info_from_node(node);
	if (v) {
		anyvideo_play(v);
	} else {
		/* Called before layout: set autoplay attribute so HTMLVideoEnd starts playing */
		dom_set_attr(node, "autoplay", "true");
	}

	/* Return a resolved Promise per HTML5 HTMLMediaElement.play() spec */
	JSValue resolving[2];
	JSValue promise = JS_NewPromiseCapability(ctx, resolving);
	if (!JS_IsException(promise)) {
		JSValue undef = JS_UNDEFINED;
		JSValue r = JS_Call(ctx, resolving[0], JS_UNDEFINED, 1, &undef);
		JS_FreeValue(ctx, r);
		JS_FreeValue(ctx, resolving[0]);
		JS_FreeValue(ctx, resolving[1]);
	}
	return promise;
}

static JSValue js_video_pause(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)ctx; (void)argc; (void)argv;
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	if (!node)
		return JS_UNDEFINED;

	ats_video_info *v = get_video_info_from_node(node);
	if (v) {
		anyvideo_pause(v);
	} else {
		dom_remove_attr(node, "autoplay");
	}
	return JS_UNDEFINED;
}

static JSValue js_video_load(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)ctx; (void)argc; (void)argv;
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	if (!node)
		return JS_UNDEFINED;

	const char *src = dom_get_attr(node, "src");
	if (src && *src && node->box && gl_ctx.web && gl_ctx.web->active_html) {
		HTMLVideoReloadSrc((HTMLInfo)gl_ctx.web->active_html, node->box, src);
		qjs_video_attach_node(node);
	}
	return JS_UNDEFINED;
}

/* ============================================================================
 * HTMLVideoElement Properties (Getters & Setters)
 * ============================================================================ */

static JSValue js_video_get_src(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	if (!node)
		return JS_NewString(ctx, "");
	const char *val = dom_get_attr(node, "src");
	return JS_NewString(ctx, val ? val : "");
}

static JSValue js_video_set_src(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	if (!node)
		return JS_UNDEFINED;

	const char *str = JS_ToCString(ctx, val);
	if (str) {
		dom_set_attr(node, "src", str);
		if (node->box && gl_ctx.web && gl_ctx.web->active_html) {
			HTMLVideoReloadSrc((HTMLInfo)gl_ctx.web->active_html, node->box, str);
			qjs_video_attach_node(node);
		}
		JS_FreeCString(ctx, str);
		notify_mutation("attributes", node);
	}
	return JS_UNDEFINED;
}

static JSValue js_video_get_current_time(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	ats_video_info *v = get_video_info_from_node(node);
	return JS_NewFloat64(ctx, v ? anyvideo_get_current_time(v) : 0.0);
}

static JSValue js_video_set_current_time(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	double sec = 0.0;
	if (JS_ToFloat64(ctx, &sec, val) < 0)
		return JS_EXCEPTION;
	ats_video_info *v = get_video_info_from_node(node);
	if (v)
		anyvideo_seek(v, sec);
	return JS_UNDEFINED;
}

static JSValue js_video_get_duration(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	ats_video_info *v = get_video_info_from_node(node);
	return JS_NewFloat64(ctx, v ? anyvideo_get_duration(v) : 0.0);
}

static JSValue js_video_get_paused(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	ats_video_info *v = get_video_info_from_node(node);
	if (!v)
		return JS_NewBool(ctx, !dom_has_attr(node, "autoplay"));
	return JS_NewBool(ctx, v->state != STATE_PLAYING);
}

static JSValue js_video_get_ended(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	ats_video_info *v = get_video_info_from_node(node);
	if (!v)
		return JS_FALSE;
	double dur = anyvideo_get_duration(v);
	double cur = anyvideo_get_current_time(v);
	return JS_NewBool(ctx, v->state == STATE_STOPPED && dur > 0.0 && cur >= dur - 0.1);
}

static JSValue js_video_get_volume(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	ats_video_info *v = get_video_info_from_node(node);
	return JS_NewFloat64(ctx, v ? (double)v->volume : 0.5);
}

static JSValue js_video_set_volume(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	double vol = 0.5;
	if (JS_ToFloat64(ctx, &vol, val) < 0)
		return JS_EXCEPTION;
	if (vol < 0.0 || vol > 1.0)
		return JS_ThrowRangeError(ctx, "Volume must be between 0.0 and 1.0");
	ats_video_info *v = get_video_info_from_node(node);
	if (v)
		anyvideo_set_volume(v, (float)vol);
	return JS_UNDEFINED;
}

static JSValue js_video_get_muted(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	ats_video_info *v = get_video_info_from_node(node);
	return JS_NewBool(ctx, v ? v->muted : dom_has_attr(node, "muted"));
}

static JSValue js_video_set_muted(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	bool m = JS_ToBool(ctx, val);
	if (node) {
		if (m) dom_set_attr(node, "muted", "true");
		else dom_remove_attr(node, "muted");
	}
	ats_video_info *v = get_video_info_from_node(node);
	if (v)
		anyvideo_set_muted(v, m);
	return JS_UNDEFINED;
}

static JSValue js_video_get_loop(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	ats_video_info *v = get_video_info_from_node(node);
	return JS_NewBool(ctx, v ? v->loop : dom_has_attr(node, "loop"));
}

static JSValue js_video_set_loop(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	bool lp = JS_ToBool(ctx, val);
	if (node) {
		if (lp) dom_set_attr(node, "loop", "true");
		else dom_remove_attr(node, "loop");
	}
	ats_video_info *v = get_video_info_from_node(node);
	if (v) {
		pthread_mutex_lock(&v->media_mutex);
		v->loop = lp;
		pthread_mutex_unlock(&v->media_mutex);
	}
	return JS_UNDEFINED;
}

static JSValue js_video_get_controls(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	ats_video_info *v = get_video_info_from_node(node);
	return JS_NewBool(ctx, v ? v->show_controls : dom_has_attr(node, "controls"));
}

static JSValue js_video_set_controls(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	bool ctrl = JS_ToBool(ctx, val);
	if (node) {
		if (ctrl) dom_set_attr(node, "controls", "true");
		else dom_remove_attr(node, "controls");
	}

	ats_video_info *v = get_video_info_from_node(node);
	if (v) {
		pthread_mutex_lock(&v->media_mutex);
		v->show_controls = ctrl;
		v->controls_visible = ctrl ? 1 : 0;
		pthread_mutex_unlock(&v->media_mutex);
	}

	return JS_UNDEFINED;
}

static JSValue js_video_get_video_width(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	ats_video_info *v = get_video_info_from_node(node);
	return JS_NewInt32(ctx, v ? v->video_width : 0);
}

static JSValue js_video_get_video_height(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	ats_video_info *v = get_video_info_from_node(node);
	return JS_NewInt32(ctx, v ? v->video_height : 0);
}

static JSValue js_video_get_width(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	ats_video_info *v = get_video_info_from_node(node);
	if (v && v->canvas_w > 0)
		return JS_NewInt32(ctx, v->canvas_w);
	const char *w = node ? dom_get_attr(node, "width") : NULL;
	return JS_NewInt32(ctx, (w && atoi(w) > 0) ? atoi(w) : 300);
}

static JSValue js_video_set_width(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	int32_t w = 300;
	if (JS_ToInt32(ctx, &w, val) < 0)
		return JS_EXCEPTION;
	if (w > 0 && node) {
		char buf[32];
		snprintf(buf, sizeof(buf), "%d", w);
		dom_set_attr(node, "width", buf);
	}
	return JS_UNDEFINED;
}

static JSValue js_video_get_height(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	ats_video_info *v = get_video_info_from_node(node);
	if (v && v->canvas_h > 0)
		return JS_NewInt32(ctx, v->canvas_h);
	const char *h = node ? dom_get_attr(node, "height") : NULL;
	return JS_NewInt32(ctx, (h && atoi(h) > 0) ? atoi(h) : 150);
}

static JSValue js_video_set_height(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.video_class_id);
	int32_t h = 150;
	if (JS_ToInt32(ctx, &h, val) < 0)
		return JS_EXCEPTION;
	if (h > 0 && node) {
		char buf[32];
		snprintf(buf, sizeof(buf), "%d", h);
		dom_set_attr(node, "height", buf);
	}
	return JS_UNDEFINED;
}

static JSValue js_video_can_play_type(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	if (argc < 1)
		return JS_NewString(ctx, "");
	const char *mime = JS_ToCString(ctx, argv[0]);
	const char *res = "";
	if (mime) {
		if (strstr(mime, "video/mp4") || strstr(mime, "video/webm") ||
			strstr(mime, "video/ogg") || strstr(mime, "video/x-matroska") ||
			strstr(mime, "video/avi") || strstr(mime, "video/quicktime")) {
			res = "probably";
		} else if (strncmp(mime, "video/", 6) == 0) {
			res = "maybe";
		}
		JS_FreeCString(ctx, mime);
	}

	return JS_NewString(ctx, res);
}

void bow_jsMessage_set(jsMessage_cb cb, void *closure) {
	g_js_msg_cb = cb;
	g_js_msg_closure = closure;
}

static JSValue js_bow_post_message(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	const char *handler_name;
	const char *payload = NULL;
	JSValue json_val = JS_UNDEFINED;

	(void)this_val;
	if (argc < 1)
		return JS_ThrowTypeError(ctx, "bow.postMessage requires a handler name");

	handler_name = JS_ToCString(ctx, argv[0]);
	if (!handler_name)
		return JS_EXCEPTION;

	if (argc >= 2 && !JS_IsUndefined(argv[1]) && !JS_IsNull(argv[1])) {
		if (JS_IsString(argv[1])) {
			payload = JS_ToCString(ctx, argv[1]);
		} else {
			json_val = JS_JSONStringify(ctx, argv[1], JS_UNDEFINED, JS_UNDEFINED);
			if (!JS_IsException(json_val))
				payload = JS_ToCString(ctx, json_val);
		}
	}

	if (g_js_msg_cb != NULL) {
		g_js_msg_cb(handler_name, payload ? payload : "", g_js_msg_closure);
	}

	if (payload)
		JS_FreeCString(ctx, payload);
	if (!JS_IsUndefined(json_val))
		JS_FreeValue(ctx, json_val);
	JS_FreeCString(ctx, handler_name);

	return JS_UNDEFINED;
}

static void qjs_detach_dom_wrappers_recursive(JSContext *ctx, HtmlDom_t *node) {
	if (!node)
		return;
	if (ctx && node->js_object && !JS_IsUndefined(node->js_object)) {
		JS_SetOpaque(node->js_object, NULL);
		JS_FreeValue(ctx, node->js_object);
		node->js_object = JS_UNDEFINED;
	}
	HtmlDom_t *child;
	for (child = node->first_child; child; child = child->next_sibling) {
		qjs_detach_dom_wrappers_recursive(ctx, child);
	}
}

void qjs_replace_dom_root(bow_t web, HtmlDom_t *new_root) {
	Bow_QJS *q = (web && web->qjs) ? web->qjs : &gl_ctx;
	JSContext *ctx = q->ctx ? q->ctx : gl_ctx.ctx;
	HtmlDom_t *old_root = q->dom_root;

	if (old_root == new_root) {
		gl_ctx.dom_root = new_root;
		return;
	}

	/* Stop stale timers and clear per-page window listeners before swapping DOM */
	if (ctx) {
		qjs_free_timers(ctx);
		JSValue g = JS_GetGlobalObject(ctx);
		if (!JS_IsException(g)) {
			JSValue empty_map = JS_NewObject(ctx);
			if (!JS_IsException(empty_map))
				JS_SetPropertyStr(ctx, g, "_winListeners", empty_map);
			JSValue doc = JS_GetPropertyStr(ctx, g, "document");
			if (JS_IsObject(doc))
				JS_SetOpaque(doc, new_root);
			JS_FreeValue(ctx, doc);
			JS_FreeValue(ctx, g);
		}
	}

	q->dom_root = new_root;
	gl_ctx.dom_root = new_root;

	if (old_root) {
		/* Detach any JS wrappers holding raw pointers into old_root before freeing */
		qjs_detach_dom_wrappers_recursive(ctx, old_root);
		dom_free(old_root);
	}
}

/* Bind an externally parsed HtmlDom_t tree as the active document root */
void qjs_bind_dom(bow_t web, HtmlDom_t *dom) {
	const char *active_url = NULL;

	if (!web || !web->qjs || !web->qjs->ctx || !dom)
		return;

	if (web->qjs->dom_root && web->qjs->dom_root != dom) {
		js_free_dom(web->qjs->dom_root);
	}
	web->qjs->dom_root = dom;

	JSValue global = JS_GetGlobalObject(web->qjs->ctx);
	JSValue doc_obj = JS_GetPropertyStr(web->qjs->ctx, global, "document");
	if (JS_IsObject(doc_obj)) {
		JS_SetOpaque(doc_obj, dom);
	}

	JS_FreeValue(web->qjs->ctx, doc_obj);
	JS_FreeValue(web->qjs->ctx, global);

	if (web->active_html) {
		HTMLInfo hinfo = (HTMLInfo)web->active_html;
		active_url = hinfo->url ? hinfo->url : hinfo->burl;
	}
	qjs_sync_location(web, active_url);
}

static unsigned long long hash_dom_snapshot(bow_t web) {
	char *snap = bow_engine_get_dom_snapshot(web);
	unsigned long long h = 14695981039346656037ULL;
	size_t i;

	if (!snap)
		return 0;

	size_t len = strlen(snap);
	for (i = 0; i < len; i++) {
		h ^= (unsigned char)snap[i];
		h *= 1099511628211ULL;
	}
	free(snap);
	return h;
}

void bow_reEval_js(bow_t web, const char *script) {
	unsigned long long before_hash;
	unsigned long long after_hash;

	if (!web || !script || !*script)
		return;

	if (!qjs_is_running(web)) {
		if (!qjs_init(web))
			return;
	}

	before_hash = hash_dom_snapshot(web);
	run_javascript(web->qjs->ctx, script, 0);
	after_hash = hash_dom_snapshot(web);

	if (before_hash != 0 && after_hash != 0 && before_hash != after_hash) {
		if (web->active_html != NULL && !((HTMLInfo)web->active_html)->is_repainting) {
			HTMLScheduleRepaintFromDOM((HTMLInfo)web->active_html);
		}
	}
}

static void free_node_listeners(JSContext *ctx, HtmlDom_t *node) {
	if (!node)
		return;
	JS_Listener *el = node->listeners;
	while (el) {
		JS_Listener *tmp = el->next;
		free(el->type);
		free(el->id);
		if (ctx && !JS_IsUndefined(el->callback))
			JS_FreeValue(ctx, el->callback);
		free(el);
		el = tmp;
	}
	node->listeners = NULL;
	if (ctx && !JS_IsUndefined(node->js_onloadedmetadata)) {
		JS_FreeValue(ctx, node->js_onloadedmetadata);
		node->js_onloadedmetadata = JS_UNDEFINED;
	}
	if (ctx && !JS_IsUndefined(node->js_ontimeupdate)) {
		JS_FreeValue(ctx, node->js_ontimeupdate);
		node->js_ontimeupdate = JS_UNDEFINED;
	}
	if (ctx && !JS_IsUndefined(node->js_onplay)) {
		JS_FreeValue(ctx, node->js_onplay);
		node->js_onplay = JS_UNDEFINED;
	}
	if (ctx && !JS_IsUndefined(node->js_onpause)) {
		JS_FreeValue(ctx, node->js_onpause);
		node->js_onpause = JS_UNDEFINED;
	}
	if (ctx && !JS_IsUndefined(node->js_onended)) {
		JS_FreeValue(ctx, node->js_onended);
		node->js_onended = JS_UNDEFINED;
	}
	if (ctx && !JS_IsUndefined(node->js_onvolumechange)) {
		JS_FreeValue(ctx, node->js_onvolumechange);
		node->js_onvolumechange = JS_UNDEFINED;
	}
	if (ctx && !JS_IsUndefined(node->js_onclick)) {
		JS_FreeValue(ctx, node->js_onclick);
		node->js_onclick = JS_UNDEFINED;
	}
	if (ctx && !JS_IsUndefined(node->js_object)) {
		JS_SetOpaque(node->js_object, NULL);
		JS_FreeValue(ctx, node->js_object);
		node->js_object = JS_UNDEFINED;
	}
	if (gl_ctx.last_hover_node == node)
		gl_ctx.last_hover_node = NULL;
}

static void js_free_dom_recursive(JSContext *ctx, HtmlDom_t *node) {
	if (!node)
		return;
	HtmlDom_t *c = node->first_child;
	while (c) {
		HtmlDom_t *next = c->next_sibling;
		js_free_dom_recursive(ctx, c);
		c = next;
	}
	free_node_listeners(ctx, node);
}

static void js_free_children_listeners(JSContext *ctx, HtmlDom_t *parent) {
	if (!parent)
		return;
	HtmlDom_t *c = parent->first_child;
	while (c) {
		HtmlDom_t *next = c->next_sibling;
		js_free_dom_recursive(ctx, c);
		c = next;
	}
}

static void js_free_dom(HtmlDom_t *node) {
	if (!node)
		return;
	js_free_dom_recursive(gl_ctx.ctx, node);
	dom_free(node);
}

/* Break circular global references (window/self/top/parent/frames/document.defaultView)
 * so QuickJS reference counting reclaims globalThis before JS_FreeRuntime. */
static void qjs_break_global_cycles(JSContext *ctx) {
	if (!ctx)
		return;

	static const char *cleanup_js =
		"(function(g) {\n"
		"  try {\n"
		"    if (g.document) {\n"
		"      delete g.document.defaultView;\n"
		"      delete g.document.location;\n"
		"      delete g.document.activeElement;\n"
		"    }\n"
		"  if (g._winListeners) {\n"
		"    for (var k in g._winListeners) { g._winListeners[k] = []; }\n"
		"    delete g._winListeners;\n"
		"  }\n"
		"    delete g.window;\n"
		"    delete g.self;\n"
		"    delete g.top;\n"
		"    delete g.parent;\n"
		"    delete g.frames;\n"
		"    delete g.document;\n"
		"    delete g.location;\n"
		"    delete g.history;\n"
		"    delete g.navigator;\n"
		"    delete g.screen;\n"
		"    delete g.performance;\n"
		"    delete g.console;\n"
		"    delete g.bow;\n"
		"    delete g.sysConfig;\n"
		"  } catch (e) {}\n"
		"})(globalThis);\n";

	JSValue v = JS_Eval(ctx, cleanup_js, strlen(cleanup_js), "<cleanup>", JS_EVAL_TYPE_GLOBAL);
	if (JS_IsException(v)) {
		JSValue ex = JS_GetException(ctx);
		JS_FreeValue(ctx, ex);
	}
	JS_FreeValue(ctx, v);
}

void qjs_exit(void) {
	g_run_pipeline = false;
	/* Allow async threads to exit gracefully */
	while (!g_run_pipeline_shutdown)
		usleep(1000);

	if (gl_ctx.task_queue) {
		pthread_mutex_lock(&gl_ctx.task_mutex);
		JS_Task *task = gl_ctx.task_queue;
		while (task) {
			JS_Task *next = task->next;
			free(task->url);
			if (gl_ctx.ctx) {
				JS_FreeValue(gl_ctx.ctx, task->resolve);
				JS_FreeValue(gl_ctx.ctx, task->reject);
			}
			free(task);
			task = next;
		}
		gl_ctx.task_queue = NULL;
		pthread_mutex_unlock(&gl_ctx.task_mutex);
	}

	if (gl_ctx.observers) {
		JS_Observer *mo = gl_ctx.observers;
		while (mo) {
			JS_Observer *next = mo->next;
			if (gl_ctx.ctx)
				JS_FreeValue(gl_ctx.ctx, mo->callback);
			free(mo);
			mo = next;
		}
		gl_ctx.observers = NULL;
	}

	js_free_dom(gl_ctx.dom_root);
	gl_ctx.dom_root = NULL;

	if (gl_ctx.canvas) {
		if (gl_ctx.canvas->is_prelayout && gl_ctx.canvas->display) {
			if (gl_ctx.canvas->gc)
				XFreeGC(gl_ctx.canvas->display, gl_ctx.canvas->gc);
			if (gl_ctx.canvas->buffer != None)
				XFreePixmap(gl_ctx.canvas->display, gl_ctx.canvas->buffer);
		}
		if (gl_ctx.canvas->path_points)
			free(gl_ctx.canvas->path_points);
		if (gl_ctx.canvas->segments)
			free(gl_ctx.canvas->segments);

		js_free(gl_ctx.ctx, gl_ctx.canvas);
		gl_ctx.canvas = NULL;
	}

	if (gl_ctx.js_buf) {
		free(gl_ctx.js_buf);
		gl_ctx.js_buf = NULL;
		gl_ctx.js_buf_size = 0;
	}

	if (gl_ctx.js_script) {
		free(gl_ctx.js_script);
		gl_ctx.js_script = NULL;
		gl_ctx.js_script_size = 0;
	}

	if (gl_ctx.ctx) {
		qjs_free_timers(gl_ctx.ctx);
		qjs_break_global_cycles(gl_ctx.ctx);
		if (!JS_IsUndefined(gl_ctx.js_obs)) {
			JS_FreeValue(gl_ctx.ctx, gl_ctx.js_obs);
			gl_ctx.js_obs = JS_UNDEFINED;
		}
		if (!JS_IsUndefined(gl_ctx.js_this)) {
			JS_FreeValue(gl_ctx.ctx, gl_ctx.js_this);
			gl_ctx.js_this = JS_UNDEFINED;
		}
		js_std_free_handlers(gl_ctx.rt);
		JS_FreeContext(gl_ctx.ctx);
		JS_RunGC(gl_ctx.rt);
		JS_FreeRuntime(gl_ctx.rt);
		gl_ctx.ctx = NULL;
		gl_ctx.rt = NULL;
	}
}

static void notify_mutation(const char *type, HtmlDom_t *target) {
	if (!gl_ctx.ctx)
		return;

	JS_Observer *curr = gl_ctx.observers;
	while (curr) {
		if (!JS_IsUndefined(curr->callback) && !JS_IsNull(curr->callback) &&
			(curr->target == NULL || curr->target == target)) {
			JSValue records = JS_NewArray(gl_ctx.ctx);
			JSValue record = JS_NewObject(gl_ctx.ctx);
			JS_SetPropertyStr(gl_ctx.ctx, record, "type",
				JS_NewString(gl_ctx.ctx, type));
			if (target) {
				JS_SetPropertyStr(gl_ctx.ctx, record, "target",
					create_js_dom_wrapper(gl_ctx.ctx, target));
			}
			JS_SetPropertyUint32(gl_ctx.ctx, records, 0, record);
			JSValue ret = JS_Call(gl_ctx.ctx, curr->callback, JS_UNDEFINED, 1, &records);
			JS_FreeValue(gl_ctx.ctx, ret);
			JS_FreeValue(gl_ctx.ctx, records);
		}
		curr = curr->next;
	}
}

static char *qjs_readfile(const char *path) {
	FILE *f = fopen(path, "r");
	if (!f)
		return NULL;

	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	if (sz < 0) {
		fclose(f);
		return NULL;
	}
	fseek(f, 0, SEEK_SET);
	char *buf = malloc((size_t)sz + 1);
	if (buf) {
		size_t nread = fread(buf, 1, (size_t)sz, f);
		buf[nread] = '\0';
	}

	fclose(f);
	return buf;
}

static char *qjs_fetchfile(const char *url) {
	char host[256] = {0};
	char path[512] = {0};
	int port = 80;

	if (sscanf(url, "http://%255[^:/]:%d%511s", host, &port, path) < 2) {
		port = 80;
		if (sscanf(url, "http://%255[^/]%511s", host, path) < 1) {
			strncpy(host, url, sizeof(host) - 1);
			strcpy(path, "/");
		}
	}

	if (strlen(path) == 0)
		strcpy(path, "/");

	struct hostent *server = gethostbyname(host);
	if (!server)
		return NULL;

	int sockfd = socket(AF_INET, SOCK_STREAM, 0);
	if (sockfd < 0)
		return NULL;

	struct sockaddr_in serv_addr = {
		.sin_family = AF_INET,
		.sin_port = htons((uint16_t)port)
	};

	memcpy(&serv_addr.sin_addr.s_addr, server->h_addr, (size_t)server->h_length);
	if (connect(sockfd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
		close(sockfd);
		return NULL;
	}

	char req[1024] = {0};
	snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n",
		path, host);
	send(sockfd, req, strlen(req), 0);

	size_t cap = 8192, total = 0;
	ssize_t n;
	char *resp = malloc(cap);
	if (!resp) {
		close(sockfd);
		return NULL;
	}

	while ((n = recv(sockfd, resp + total, cap - total - 1, 0)) > 0) {
		total += (size_t)n;
		if (total >= cap - 1) {
			cap *= 2;
			char *tmp = realloc(resp, cap);
			if (!tmp) {
				free(resp);
				close(sockfd);
				return NULL;
			}
			resp = tmp;
		}
	}

	resp[total] = '\0';
	close(sockfd);
	char *start = strstr(resp, "\r\n\r\n");
	if (start) {
		char *b = strdup(start + 4);
		free(resp);
		return b;
	}

	return resp;
}

static void *js_async_pipeline(void *arg) {
	(void)arg;
	while (g_run_pipeline) {
		JS_Task *task = NULL;
		pthread_mutex_lock(&gl_ctx.task_mutex);
		if (gl_ctx.task_queue) {
			task = gl_ctx.task_queue;
			gl_ctx.task_queue = gl_ctx.task_queue->next;
		}
		pthread_mutex_unlock(&gl_ctx.task_mutex);

		if (task) {
			JSContext *ctx = gl_ctx.ctx;
			if (!ctx) {
				free(task->url);
				free(task);
				continue;
			}

			if (task->url) {
				char *payload = qjs_fetchfile(task->url);
				if (payload && task->type == TASK_FETCH) {
					JSValue res_obj = JS_NewObject(ctx);
					JS_SetPropertyStr(ctx, res_obj, "text", JS_NewString(ctx, payload));
					JSValue argv = res_obj;
					JSValue ret = JS_Call(ctx, task->resolve, JS_UNDEFINED, 1, &argv);
					JS_FreeValue(ctx, ret);
					JS_FreeValue(ctx, res_obj);
					JS_FreeValue(ctx, task->resolve);
					JS_FreeValue(ctx, task->reject);
					free(payload);
				} else if (payload && task->type == TASK_MODULE_IMPORT) {
					JSValue mod = JS_Eval(ctx, payload, strlen(payload), task->url,
						JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
					JSValue argv = mod;
					JSValue ret = JS_Call(ctx, task->resolve, JS_UNDEFINED, 1, &argv);
					JS_FreeValue(ctx, ret);
					JS_FreeValue(ctx, mod);
					JS_FreeValue(ctx, task->resolve);
					JS_FreeValue(ctx, task->reject);
					free(payload);
				} else {
					JSValue err = JS_NewError(ctx);
					JSValue ret = JS_Call(ctx, task->reject, JS_UNDEFINED, 1, &err);
					JS_FreeValue(ctx, ret);
					JS_FreeValue(ctx, err);
					JS_FreeValue(ctx, task->resolve);
					JS_FreeValue(ctx, task->reject);
				}
				free(task->url);
				free(task);
			}

			JSContext *pctx;
			while (JS_ExecutePendingJob(JS_GetRuntime(ctx), &pctx) > 0);
		} else {
			usleep(1000);
		}
	}

	g_run_pipeline_shutdown = true;
	return NULL;
}

static JSValue js_global_fetch(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	if (argc < 1)
		return JS_EXCEPTION;

	const char *url = JS_ToCString(ctx, argv[0]);
	if (!url)
		return JS_EXCEPTION;

	JSValue resolving_funcs[2];
	JSValue promise = JS_NewPromiseCapability(ctx, resolving_funcs);
	if (JS_IsException(promise)) {
		JS_FreeCString(ctx, url);
		return JS_EXCEPTION;
	}

	JS_Task *task = calloc(1, sizeof(JS_Task));
	task->type = TASK_FETCH;
	task->url = strdup(url);
	task->resolve = JS_DupValue(ctx, resolving_funcs[0]);
	task->reject = JS_DupValue(ctx, resolving_funcs[1]);

	JS_FreeValue(ctx, resolving_funcs[0]);
	JS_FreeValue(ctx, resolving_funcs[1]);

	pthread_mutex_lock(&gl_ctx.task_mutex);
	task->next = gl_ctx.task_queue;
	gl_ctx.task_queue = task;
	pthread_mutex_unlock(&gl_ctx.task_mutex);
	JS_FreeCString(ctx, url);
	return promise;
}

static JSModuleDef *js_async_module_loader(JSContext *ctx, const char *name, void *opaque) {
	(void)opaque;
	if (name && (strncmp(name, "http://", 7) == 0
		|| strncmp(name, "https://", 8) == 0)) {
		JSValue resolving_funcs[2];
		JSValue promise = JS_NewPromiseCapability(ctx, resolving_funcs);

		JS_Task *task = calloc(1, sizeof(JS_Task));
		task->type = TASK_MODULE_IMPORT;
		task->url = strdup(name);
		task->resolve = JS_DupValue(ctx, resolving_funcs[0]);
		task->reject = JS_DupValue(ctx, resolving_funcs[1]);

		JS_FreeValue(ctx, resolving_funcs[0]);
		JS_FreeValue(ctx, resolving_funcs[1]);

		pthread_mutex_lock(&gl_ctx.task_mutex);
		task->next = gl_ctx.task_queue;
		gl_ctx.task_queue = task;
		pthread_mutex_unlock(&gl_ctx.task_mutex);

		JSModuleDef *m = JS_NewCModule(ctx, name, NULL);
		JS_FreeValue(ctx, promise);
		return m;
	}

	return JS_NewCModule(ctx, name, NULL);
}

static void dump_js_exception(JSContext *ctx, const char *prefix, JSValueConst v) {
	JSValue ex = JS_IsException(v) ? JS_GetException(ctx) : JS_DupValue(ctx, v);
	const char *msg = JS_ToCString(ctx, ex);
	JSValue stack = JS_GetPropertyStr(ctx, ex, "stack");
	const char *s = (!JS_IsUndefined(stack) && !JS_IsNull(stack)) ? JS_ToCString(ctx, stack) : NULL;
	fprintf(stderr, "%s: %s\n%s\n", prefix, (msg ? msg : ""), (s ? s : ""));
	if (s)
		JS_FreeCString(ctx, s);
	if (msg)
		JS_FreeCString(ctx, msg);
	JS_FreeValue(ctx, stack);
	JS_FreeValue(ctx, ex);
}

static void run_javascript(JSContext *ctx, const char *script, int is_mod) {
	if (!ctx || !script)
		return;

	JSValue v = JS_Eval(ctx, script, strlen(script), "<script>",
		(is_mod ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL));
	js_std_loop(ctx);
	if (JS_IsException(v)) {
		dump_js_exception(ctx, JS_NAME " Exception", v);
	}

	JS_FreeValue(ctx, v);
}

static HtmlDom_t *find_clicked_node(HtmlDom_t *node, int mx, int my) {
	if (!node)
		return NULL;

	/* Hit-test children in reverse order (topmost z-order first) */
	HtmlDom_t *c = node->first_child;
	HtmlDom_t *hit = NULL;
	while (c) {
		HtmlDom_t *child_hit = find_clicked_node(c, mx, my);
		if (child_hit)
			hit = child_hit;
		c = c->next_sibling;
	}

	if (hit)
		return hit;

	if (node->box) {
		int ay = node->box->y - gl_ctx.scroll_offset_y;
		if (node->type == NODE_ELEMENT
			&& mx >= node->box->x
			&& mx <= node->box->x + node->box->width
			&& my >= ay
			&& my <= ay + node->box->height) {
			return node;
		}
	}

	return NULL;
}

static void dispatch_dom_event_internal(JSContext *ctx, HtmlDom_t *target, const char *type, JSValueConst event_obj) {
	if (!ctx || !target || !type)
		return;

	/* Bubble up the DOM tree */
	HtmlDom_t *curr_node = target;
	while (curr_node) {
		JSValue this_elem = create_js_dom_wrapper(ctx, curr_node);
		JS_Listener *curr = curr_node->listeners;
		while (curr) {
			JS_Listener *next = curr->next;
			if (curr->type && strcmp(curr->type, type) == 0) {
				JSValue arg = event_obj;
				JSValue ret = JS_Call(ctx, curr->callback, this_elem, 1, &arg);
				if (JS_IsException(ret)) {
					dump_js_exception(ctx, "Event Listener Exception", ret);
				}
				JS_FreeValue(ctx, ret);
			}
			curr = next;
		}

		if (strcmp(type, "click") == 0) {
			if (!JS_IsUndefined(curr_node->js_onclick) && !JS_IsNull(curr_node->js_onclick)) {
				JSValue arg = event_obj;
				JSValue ret = JS_Call(ctx, curr_node->js_onclick, this_elem, 1, &arg);
				if (JS_IsException(ret)) {
					dump_js_exception(ctx, "onclick Exception", ret);
				}
				JS_FreeValue(ctx, ret);
			} else {
				const char *attr_code = dom_get_attr(curr_node, "onclick");
				if (attr_code && *attr_code) {
					/* Wrap inline onclick attribute so `this` and `event` are bound properly */
					size_t code_len = strlen(attr_code);
					char *wrapped = malloc(code_len + 64);
					if (wrapped) {
						snprintf(wrapped, code_len + 64, "(function(event){%s})", attr_code);
						JSValue fn = JS_Eval(ctx, wrapped, strlen(wrapped), "<onclick>", JS_EVAL_TYPE_GLOBAL);
						free(wrapped);
						if (JS_IsFunction(ctx, fn)) {
							JSValue arg = event_obj;
							JSValue ret = JS_Call(ctx, fn, this_elem, 1, &arg);
							if (JS_IsException(ret)) {
								dump_js_exception(ctx, JS_NAME " Inline Exception", ret);
							}
							JS_FreeValue(ctx, ret);
						} else if (JS_IsException(fn)) {
							dump_js_exception(ctx, JS_NAME " Inline Compile Exception", fn);
						}
						JS_FreeValue(ctx, fn);
					}
				}
			}
		}

		JS_FreeValue(ctx, this_elem);
		curr_node = curr_node->parent;
	}
}

static JSValue js_event_prevent_default(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)ctx; (void)this_val; (void)argc; (void)argv;
	return JS_UNDEFINED;
}

static JSValue js_event_stop_propagation(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)ctx; (void)this_val; (void)argc; (void)argv;
	return JS_UNDEFINED;
}

static void dispatch_mouse_event(JSContext *ctx, HtmlDom_t *target, const char *type, int mx, int my, int button) {
	if (!ctx || !target || !type)
		return;

	JSValue target_js = create_js_dom_wrapper(ctx, target);
	JSValue ev_obj = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, ev_obj, "type", JS_NewString(ctx, type));
	JS_SetPropertyStr(ctx, ev_obj, "clientX", JS_NewInt32(ctx, mx));
	JS_SetPropertyStr(ctx, ev_obj, "clientY", JS_NewInt32(ctx, my));
	JS_SetPropertyStr(ctx, ev_obj, "pageX", JS_NewInt32(ctx, mx));
	JS_SetPropertyStr(ctx, ev_obj, "pageY", JS_NewInt32(ctx, my + gl_ctx.scroll_offset_y));
	JS_SetPropertyStr(ctx, ev_obj, "which", JS_NewInt32(ctx, button));
	JS_SetPropertyStr(ctx, ev_obj, "button", JS_NewInt32(ctx, button > 0 ? button - 1 : 0));
	JS_SetPropertyStr(ctx, ev_obj, "bubbles", JS_TRUE);
	JS_SetPropertyStr(ctx, ev_obj, "cancelable", JS_TRUE);
	JS_SetPropertyStr(ctx, ev_obj, "preventDefault",
		JS_NewCFunction(ctx, js_event_prevent_default, "preventDefault", 0));
	JS_SetPropertyStr(ctx, ev_obj, "stopPropagation",
		JS_NewCFunction(ctx, js_event_stop_propagation, "stopPropagation", 0));
	JS_SetPropertyStr(ctx, ev_obj, "stopImmediatePropagation",
		JS_NewCFunction(ctx, js_event_stop_propagation, "stopImmediatePropagation", 0));
	JS_SetPropertyStr(ctx, ev_obj, "target", JS_DupValue(ctx, target_js));
	JS_SetPropertyStr(ctx, ev_obj, "srcElement", JS_DupValue(ctx, target_js));
	JS_SetPropertyStr(ctx, ev_obj, "currentTarget", JS_DupValue(ctx, target_js));

	/* Invoke on<type> handler property (except onclick, handled in dispatch_dom_event_internal) */
	if (strcmp(type, "click") != 0) {
		char prop_name[32];
		snprintf(prop_name, sizeof(prop_name), "on%s", type);
		JSValue handler = JS_GetPropertyStr(ctx, target_js, prop_name);
		if (JS_IsFunction(ctx, handler)) {
			JSValue ret = JS_Call(ctx, handler, target_js, 1, &ev_obj);
			if (JS_IsException(ret)) {
				dump_js_exception(ctx, "Mouse Handler Exception", ret);
			}
			JS_FreeValue(ctx, ret);
		} else {
			const char *attr_code = dom_get_attr(target, prop_name);
			if (attr_code && *attr_code) {
				size_t code_len = strlen(attr_code);
				char *wrapped = malloc(code_len + 64);
				if (wrapped) {
					snprintf(wrapped, code_len + 64, "(function(event){%s})", attr_code);
					JSValue fn = JS_Eval(ctx, wrapped, strlen(wrapped), "<inline-mouse>", JS_EVAL_TYPE_GLOBAL);
					free(wrapped);
					if (JS_IsFunction(ctx, fn)) {
						JSValue ret = JS_Call(ctx, fn, target_js, 1, &ev_obj);
						if (JS_IsException(ret)) {
							dump_js_exception(ctx, "Inline Mouse Handler Exception", ret);
						}
						JS_FreeValue(ctx, ret);
					}
					JS_FreeValue(ctx, fn);
				}
			}
		}
		JS_FreeValue(ctx, handler);
	}
	JS_FreeValue(ctx, target_js);

	dispatch_dom_event_internal(ctx, target, type, ev_obj);
	JS_FreeValue(ctx, ev_obj);
}

void qjs_mouse_event(Widget w, XtPointer data, XEvent *ev) {
	unsigned long long before_hash = 0;
	unsigned long long after_hash = 0;

	(void)w;
	(void)data;

	if (!gl_ctx.ctx || !gl_ctx.dom_root)
		return;

	if (ev->type == ButtonPress) {
		int mx = ev->xbutton.x, my = ev->xbutton.y;
		HtmlDom_t *target = find_clicked_node(gl_ctx.dom_root, mx, my);
		if (target) {
			dispatch_mouse_event(gl_ctx.ctx, target, "mousedown", mx, my, ev->xbutton.button);
			if (ev->xbutton.button == Button3)
				dispatch_mouse_event(gl_ctx.ctx, target, "contextmenu", mx, my, ev->xbutton.button);
		}
	} else if (ev->type == ButtonRelease) {
		int mx = ev->xbutton.x, my = ev->xbutton.y;
		HtmlDom_t *target = find_clicked_node(gl_ctx.dom_root, mx, my);
		if (target) {
			if (gl_ctx.web && gl_ctx.web->active_html)
				before_hash = hash_dom_snapshot(gl_ctx.web);
			dispatch_mouse_event(gl_ctx.ctx, target, "mouseup", mx, my, ev->xbutton.button);
			if (ev->xbutton.button == Button1)
				dispatch_mouse_event(gl_ctx.ctx, target, "click", mx, my, ev->xbutton.button);
			if (gl_ctx.web && gl_ctx.web->active_html && before_hash != 0) {
				after_hash = hash_dom_snapshot(gl_ctx.web);
				if (after_hash != 0 && after_hash != before_hash
					&& !((HTMLInfo)gl_ctx.web->active_html)->is_repainting)
					HTMLScheduleRepaintFromDOM((HTMLInfo)gl_ctx.web->active_html);
			}
		}
	} else if (ev->type == MotionNotify) {
		int mx = ev->xmotion.x, my = ev->xmotion.y;
		HtmlDom_t *target = find_clicked_node(gl_ctx.dom_root, mx, my);
		/* mouseover / mouseout — dispatch when hovered node changes */
		if (target != gl_ctx.last_hover_node) {
			if (gl_ctx.last_hover_node)
				dispatch_mouse_event(gl_ctx.ctx, gl_ctx.last_hover_node, "mouseout", mx, my, 0);
			if (target)
				dispatch_mouse_event(gl_ctx.ctx, target, "mouseover", mx, my, 0);
			gl_ctx.last_hover_node = target;
		}

		/* mousemove always fires on current target */
		if (target) {
			dispatch_mouse_event(gl_ctx.ctx, target, "mousemove", mx, my, 0);
		} else {
			/* Also bubble mousemove up to document listeners (registered on dom_root) */
			JSValue ev_obj = JS_NewObject(gl_ctx.ctx);
			JS_SetPropertyStr(gl_ctx.ctx, ev_obj, "type",    JS_NewString(gl_ctx.ctx, "mousemove"));
			JS_SetPropertyStr(gl_ctx.ctx, ev_obj, "clientX", JS_NewInt32(gl_ctx.ctx, mx));
			JS_SetPropertyStr(gl_ctx.ctx, ev_obj, "clientY", JS_NewInt32(gl_ctx.ctx, my));
			JS_SetPropertyStr(gl_ctx.ctx, ev_obj, "pageX",   JS_NewInt32(gl_ctx.ctx, mx));
			JS_SetPropertyStr(gl_ctx.ctx, ev_obj, "pageY",   JS_NewInt32(gl_ctx.ctx, my + gl_ctx.scroll_offset_y));
			JS_SetPropertyStr(gl_ctx.ctx, ev_obj, "bubbles", JS_TRUE);
			dispatch_dom_event_internal(gl_ctx.ctx, gl_ctx.dom_root, "mousemove", ev_obj);
			JS_FreeValue(gl_ctx.ctx, ev_obj);
		}
	}
}

struct QJSTimerData_S {
	bow_t         web;
	JSValue       callback;
	XtIntervalId  tid;
	unsigned long delay_ms;
	bool          active;
	bool          repeat;
	QJSTimerData *prev;
	QJSTimerData *next;
};

static void qjs_unlink_timer(QJSTimerData *td) {
	if (!td)
		return;
	if (td->prev)
		td->prev->next = td->next;
	else if (gl_ctx.timers == td)
		gl_ctx.timers = td->next;
	if (td->next)
		td->next->prev = td->prev;
	td->prev = NULL;
	td->next = NULL;
}

static void qjs_free_timers(JSContext *ctx) {
	QJSTimerData *curr = gl_ctx.timers;
	gl_ctx.timers = NULL;
	while (curr) {
		QJSTimerData *next = curr->next;
		if (curr->active && curr->tid) {
			XtRemoveTimeOut(curr->tid);
			curr->active = false;
		}
		if (ctx && !JS_IsUndefined(curr->callback)) {
			JS_FreeValue(ctx, curr->callback);
			curr->callback = JS_UNDEFINED;
		}
		free(curr);
		curr = next;
	}
}

static bool qjs_timer_html_ready(bow_t web) {
	if (!web || !web->qjs || !web->qjs->ctx || web->qjs != &gl_ctx)
		return false;
	if (!web->active_html)
		return false;
	/* Ensure active_html is readable; guard against NULL/stale struct fields */
	HTMLInfo hinfo = (HTMLInfo)web->active_html;
	return !hinfo->is_repainting;
}

static void qjs_xt_timeout_cb(XtPointer client_data, XtIntervalId *id) {
	QJSTimerData *td = (QJSTimerData *)client_data;
	JSContext *ctx;
	JSContext *pctx;

	(void)id;
	if (!td)
		return;

	bow_t tweb = td->web;
	td->active = false;

	if (tweb && tweb->qjs && tweb->qjs->ctx) {
		unsigned long long before_hash = 0;
		ctx = tweb->qjs->ctx;
		if (tweb->active_html && qjs_timer_html_ready(tweb))
			before_hash = hash_dom_snapshot(tweb);

		if (td->repeat && tweb->appcon) {
			JSValue cb_dup = JS_DupValue(ctx, td->callback);
			td->active = true;
			td->tid = XtAppAddTimeOut(tweb->appcon, td->delay_ms, qjs_xt_timeout_cb, td);

			if (!JS_IsUndefined(cb_dup) && !JS_IsNull(cb_dup)) {
				JSValue ret = JS_Call(ctx, cb_dup, JS_UNDEFINED, 0, NULL);
				if (JS_IsException(ret)) {
					dump_js_exception(ctx, "Timer Exception", ret);
				}
				JS_FreeValue(ctx, ret);
				JS_FreeValue(ctx, cb_dup);
			}
		} else {
			qjs_unlink_timer(td);
			JSValue cb = td->callback;
			td->callback = JS_UNDEFINED;
			free(td);

			if (!JS_IsUndefined(cb) && !JS_IsNull(cb)) {
				JSValue ret = JS_Call(ctx, cb, JS_UNDEFINED, 0, NULL);
				if (JS_IsException(ret)) {
					dump_js_exception(ctx, "Timer Exception", ret);
				}
				JS_FreeValue(ctx, ret);
				JS_FreeValue(ctx, cb);
			}
		}
		while (JS_ExecutePendingJob(JS_GetRuntime(ctx), &pctx) > 0)
			;

		if (tweb && tweb->active_html && before_hash != 0
			&& qjs_timer_html_ready(td->web)) {
			unsigned long long after_hash = hash_dom_snapshot(td->web);
			if (after_hash != 0 && after_hash != before_hash) {
				HTMLScheduleRepaintFromDOM((HTMLInfo)tweb->active_html);
			}
		}
	} else {
		qjs_unlink_timer(td);
		free(td);
	}
}

static JSValue js_schedule_timer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, bool repeat) {
	bow_t web = (bow_t)JS_GetContextOpaque(ctx);
	int32_t delay = 0;
	QJSTimerData *td;

	(void)this_val;
	if (argc < 1 || !JS_IsFunction(ctx, argv[0]) || !web || !web->appcon)
		return JS_NewInt32(ctx, 0);

	if (argc >= 2)
		JS_ToInt32(ctx, &delay, argv[1]);
	if (delay < 0)
		delay = 0;
	if (repeat && delay < 1)
		delay = 1;

	td = (QJSTimerData *)calloc(1, sizeof(QJSTimerData));
	if (!td)
		return JS_EXCEPTION;

	td->web = web;
	td->callback = JS_DupValue(ctx, argv[0]);
	td->delay_ms = (unsigned long)delay;
	td->active = true;
	td->repeat = repeat;
	td->next = gl_ctx.timers;
	if (gl_ctx.timers)
		gl_ctx.timers->prev = td;
	gl_ctx.timers = td;

	td->tid = XtAppAddTimeOut(web->appcon, td->delay_ms, qjs_xt_timeout_cb, td);
	return JS_NewInt64(ctx, (int64_t)td->tid);
}

static JSValue js_global_set_timeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	return js_schedule_timer(ctx, this_val, argc, argv, false);
}

static JSValue js_global_set_interval(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	return js_schedule_timer(ctx, this_val, argc, argv, true);
}

static JSValue js_global_clear_timer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	int64_t id = 0;
	QJSTimerData *curr;

	(void)this_val;
	if (argc < 1 || JS_IsUndefined(argv[0]) || JS_IsNull(argv[0]))
		return JS_UNDEFINED;

	if (JS_ToInt64(ctx, &id, argv[0]) < 0 || id == 0)
		return JS_UNDEFINED;

	curr = gl_ctx.timers;
	while (curr) {
		if ((int64_t)curr->tid == id) {
			if (curr->active && curr->tid) {
				XtRemoveTimeOut(curr->tid);
				curr->active = false;
			}
			qjs_unlink_timer(curr);
			if (!JS_IsUndefined(curr->callback)) {
				JS_FreeValue(ctx, curr->callback);
				curr->callback = JS_UNDEFINED;
			}
			free(curr);
			break;
		}
		curr = curr->next;
	}
	return JS_UNDEFINED;
}

void qjs_fire_onload(bow_t web) {
	JSContext *ctx;
	JSValue global, onload_fn, ret;
	JSContext *pctx;
	unsigned long long before_hash = hash_dom_snapshot(web);

	if (!web || !web->qjs || !web->qjs->ctx)
		return;

	ctx = web->qjs->ctx;
	global = JS_GetGlobalObject(ctx);

	/* 1. Fire DOMContentLoaded on document */
	{
		JSValue doc_obj = JS_GetPropertyStr(ctx, global, "document");
		if (JS_IsObject(doc_obj)) {
			HtmlDom_t *doc_node = (HtmlDom_t *)JS_GetOpaque(doc_obj, gl_ctx.js_class_id);
			if (doc_node) {
				JSValue dce_obj = JS_NewObject(ctx);
				JS_SetPropertyStr(ctx, dce_obj, "type",      JS_NewString(ctx, "DOMContentLoaded"));
				JS_SetPropertyStr(ctx, dce_obj, "bubbles",   JS_TRUE);
				JS_SetPropertyStr(ctx, dce_obj, "cancelable",JS_FALSE);
				JS_SetPropertyStr(ctx, dce_obj, "target",    JS_DupValue(ctx, doc_obj));
				dispatch_dom_event_internal(ctx, doc_node, "DOMContentLoaded", dce_obj);
				JS_FreeValue(ctx, dce_obj);
			}
		}
		JS_FreeValue(ctx, doc_obj);
	}

	/* 2. Fire window.onload */
	onload_fn = JS_GetPropertyStr(ctx, global, "onload");
	if (JS_IsFunction(ctx, onload_fn)) {
		ret = JS_Call(ctx, onload_fn, global, 0, NULL);
		if (JS_IsException(ret)) {
			dump_js_exception(ctx, "window.onload Exception", ret);
		}
		JS_FreeValue(ctx, ret);
	}
	JS_FreeValue(ctx, onload_fn);

	/* 3. Fire window addEventListener("load") listeners */
	{
		JSValue win_listeners_js = JS_GetPropertyStr(ctx, global, "_winListeners");
		if (JS_IsObject(win_listeners_js)) {
			JSValue load_list = JS_GetPropertyStr(ctx, win_listeners_js, "load");
#if defined(USE_QUICKJS_NG) || defined(QUICKJS_NG)
			if (JS_IsArray(load_list))
#else
			if (JS_IsArray(ctx, load_list))
#endif
 			{
				JSValue len_val = JS_GetPropertyStr(ctx, load_list, "length");
				uint32_t len = 0;
				JS_ToUint32(ctx, &len, len_val);
				JS_FreeValue(ctx, len_val);
				uint32_t i;
				for (i = 0; i < len; i++) {
					JSValue fn = JS_GetPropertyUint32(ctx, load_list, i);
					if (JS_IsFunction(ctx, fn)) {
						JSValue r2 = JS_Call(ctx, fn, global, 0, NULL);
						if (JS_IsException(r2))
							dump_js_exception(ctx, "window load listener", r2);
						JS_FreeValue(ctx, r2);
					}
					JS_FreeValue(ctx, fn);
				}
			}
			JS_FreeValue(ctx, load_list);
		}
		JS_FreeValue(ctx, win_listeners_js);
	}

	JS_FreeValue(ctx, global);

	while (JS_ExecutePendingJob(JS_GetRuntime(ctx), &pctx) > 0)
		;

	if (web && web->active_html && before_hash != 0 && !((HTMLInfo)web->active_html)->is_repainting) {
		unsigned long long after_hash = hash_dom_snapshot(web);
		if (after_hash != 0 && after_hash != before_hash) {
			HTMLScheduleRepaintFromDOM((HTMLInfo)web->active_html);
		}
	}
}

#if defined(USE_QUICKJS_NG) || defined(QUICKJS_NG)
static FORCEINLINE void *my_malloc(void *opaque, size_t size) {
	(void)opaque;
	return malloc(size);
}

static FORCEINLINE void my_free(void *opaque, void *ptr) {
	(void)opaque;
	free(ptr);
}

static FORCEINLINE void *my_realloc(void *opaque, void *ptr, size_t size) {
	(void)opaque;
	return realloc(ptr, size);
}

static FORCEINLINE void *my_calloc(void *opaque, size_t count, size_t size) {
	(void)opaque;
	return calloc(count, size);
}

static FORCEINLINE size_t my_malloc_usable_size(const void *ptr) {
	return malloc_usable_size((void *)ptr);
}

static JSMallocFunctions mf = {
	.js_calloc = my_calloc,
	.js_malloc = my_malloc,
	.js_free = my_free,
	.js_realloc = my_realloc,
	.js_malloc_usable_size = my_malloc_usable_size
};
#else
static FORCEINLINE void *my_malloc(JSMallocState *opaque, size_t size) {
	(void)opaque;
	return malloc(size);
}

static FORCEINLINE void my_free(JSMallocState *opaque, void *ptr) {
	(void)opaque;
	free(ptr);
}

static FORCEINLINE void *my_realloc(JSMallocState *opaque, void *ptr, size_t size) {
	(void)opaque;
	return realloc(ptr, size);
}

static FORCEINLINE size_t my_malloc_usable_size(const void *ptr) {
	return malloc_usable_size((void *)ptr);
}

static JSMallocFunctions mf = {
	.js_malloc = my_malloc,
	.js_free = my_free,
	.js_realloc = my_realloc,
	.js_malloc_usable_size = my_malloc_usable_size
};

FORCEINLINE int JS_ToBigUint64(JSContext *ctx, size_t *pbyte_length, JSValueConst obj) {
	return JS_ToBigInt64(ctx, (int64_t *)pbyte_length, obj);
}

uint8_t *JS_GetUint8Array(JSContext *ctx, size_t *pbyte_length, JSValueConst obj) {
	size_t byte_offset = 0;
	size_t byte_length = 0;
	size_t bytes_per_element = 0;
	JSValue abuf = JS_GetTypedArrayBuffer(ctx, obj, &byte_offset, &byte_length, &bytes_per_element);

	if (JS_IsException(abuf)) {
		if (JS_IsArrayBuffer(obj)) {
			abuf = JS_DupValue(ctx, obj);
			byte_offset = 0;
		} else {
			return NULL;
		}
	}

	size_t abuf_len = 0;
	uint8_t *ptr = JS_GetArrayBuffer(ctx, &abuf_len, abuf);
	JS_FreeValue(ctx, abuf);

	if (!ptr) return NULL;
	if (pbyte_length) *pbyte_length = byte_length;
	return ptr + byte_offset;
}
#endif

static void push_log(bow_t web, const char *text) {
	if (!web || !web->qjs || !text)
		return;

	size_t text_len = strlen(text);
	size_t current_len = !web->qjs->js_buf ? 0 : strlen(web->qjs->js_buf);

	if (!web->qjs->js_buf || current_len + text_len + 1 >= web->qjs->js_buf_size) {
		size_t new_size = web->qjs->js_buf_size + text_len + 1024;
		char *nbuf = realloc(web->qjs->js_buf, new_size);
		if (!nbuf)
			return;
		if (!web->qjs->js_buf)
			nbuf[0] = '\0';
		web->qjs->js_buf = nbuf;
		web->qjs->js_buf_size = new_size;
	}

	strcat(web->qjs->js_buf, text);
}

/* pipe JS console output to buffer */
static JSValue qjs_console_hook(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	bow_t web = (bow_t)JS_GetContextOpaque(ctx);
	if (!web)
		return JS_UNDEFINED;

	int i;
	for (i = 0; i < argc; i++) {
		size_t len;
		const char *str = JS_ToCStringLen(ctx, &len, argv[i]);
		if (str) {
			push_log(web, str);
			if (i != argc - 1)
				push_log(web, " ");
			JS_FreeCString(ctx, str);
		}
	}
	push_log(web, "\n");
	return JS_UNDEFINED;
}

static JSValue js_observer_observe(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)ctx;
	if (argc < 1)
		return JS_EXCEPTION;

	JS_Observer *obs = JS_GetOpaque(this_val, gl_ctx.observer_class_id);
	HtmlDom_t *target = JS_GetOpaque(argv[0], gl_ctx.js_class_id);
	if (obs && target) {
		obs->target = target;
	}

	return JS_UNDEFINED;
}

static JSValue js_mutation_observer_ctor(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	if (argc < 1)
		return JS_EXCEPTION;

	JSValue js_obj = JS_NewObjectClass(ctx, gl_ctx.observer_class_id);
	JS_SetPrototype(ctx, js_obj, gl_ctx.js_obs);
	JS_Observer *obs = calloc(1, sizeof(JS_Observer));
	obs->callback = JS_DupValue(ctx, argv[0]);
	obs->target = NULL;
	obs->next = gl_ctx.observers;
	gl_ctx.observers = obs;
	JS_SetOpaque(js_obj, obs);
	return js_obj;
}

FORCEINLINE bool qjs_is_running(bow_t web) {
	return web && web->qjs && web->qjs->ctx;
}

FORCEINLINE char *qjs_console_buf(bow_t web, unsigned long *size) {
	*size = web->qjs->js_buf_size;
	return web->qjs->js_buf;
}

FORCEINLINE void qjs_free_console(bow_t web) {
	if (web && web->qjs && web->qjs->js_buf) {
		free(web->qjs->js_buf);
		web->qjs->js_buf_size = 0;
		web->qjs->js_buf = NULL;
	}
}

FORCEINLINE char *qjs_get_script(bow_t web, unsigned long *size) {
	*size = web->qjs->js_script_size;
	return web->qjs->js_script;
}

FORCEINLINE void qjs_set_script(bow_t web, char *data, unsigned long size) {
	if (web && web->qjs) {
		web->qjs->js_script_size = size;
		web->qjs->js_script = data;
	}
}

void qjs_append_script(bow_t web, const char *text, size_t text_len) {
	unsigned long js_buf_size = 0;
	char *js_buf = qjs_get_script(web, &js_buf_size);
	size_t current_len = !js_buf ? 0 : strlen(js_buf);

	if (current_len + text_len >= js_buf_size) {
		js_buf_size += text_len + (1024 * 1024);
		js_buf = realloc(js_buf, js_buf_size);
	}

	qjs_set_script(web, strcat(js_buf, text), js_buf_size);
}

FORCEINLINE void qjs_free_script(bow_t web) {
	if (web && web->qjs && web->qjs->js_script) {
		free(web->qjs->js_script);
		web->qjs->js_script_size = 0;
		web->qjs->js_script = NULL;
	}
}

static JSValue create_js_dom_wrapper(JSContext *ctx, HtmlDom_t *node) {
	if (!node)
		return JS_NULL;

	JSValue obj;
	if (node->tag_id == TAG_CANVAS) {
		obj = JS_NewObjectClass(ctx, gl_ctx.canvas_class_id);
		if (JS_IsException(obj))
			return obj;

		JS_SetOpaque(obj, node);
		define_accessor(ctx, obj, "width", js_canvas_get_width, js_canvas_set_width);
		define_accessor(ctx, obj, "height", js_canvas_get_height, js_canvas_set_height);
		JS_SetPropertyStr(ctx, obj, "getContext",
			JS_NewCFunction(ctx, js_canvas_get_context, "getContext", 1));
		JS_SetPropertyStr(ctx, obj, "getBoundingClientRect",
			JS_NewCFunction(ctx, js_getBoundingRect, "getBoundingClientRect", 0));
	} else if (node->tag_id == TAG_VIDEO) {
		obj = JS_NewObjectClass(ctx, gl_ctx.video_class_id);
		if (JS_IsException(obj))
			return obj;

		JS_SetOpaque(obj, node);
		define_accessor(ctx, obj, "src", js_video_get_src, js_video_set_src);
		define_accessor(ctx, obj, "currentTime", js_video_get_current_time, js_video_set_current_time);
		define_accessor(ctx, obj, "duration", js_video_get_duration, NULL);
		define_accessor(ctx, obj, "paused", js_video_get_paused, NULL);
		define_accessor(ctx, obj, "ended", js_video_get_ended, NULL);
		define_accessor(ctx, obj, "volume", js_video_get_volume, js_video_set_volume);
		define_accessor(ctx, obj, "muted", js_video_get_muted, js_video_set_muted);
		define_accessor(ctx, obj, "loop", js_video_get_loop, js_video_set_loop);
		define_accessor(ctx, obj, "controls", js_video_get_controls, js_video_set_controls);
		define_accessor(ctx, obj, "videoWidth", js_video_get_video_width, NULL);
		define_accessor(ctx, obj, "videoHeight", js_video_get_video_height, NULL);
		define_accessor(ctx, obj, "width", js_video_get_width, js_video_set_width);
		define_accessor(ctx, obj, "height", js_video_get_height, js_video_set_height);
		JS_SetPropertyStr(ctx, obj, "play",
			JS_NewCFunction(ctx, js_video_play, "play", 0));
		JS_SetPropertyStr(ctx, obj, "pause",
			JS_NewCFunction(ctx, js_video_pause, "pause", 0));
		JS_SetPropertyStr(ctx, obj, "load",
			JS_NewCFunction(ctx, js_video_load, "load", 0));
		JS_SetPropertyStr(ctx, obj, "canPlayType",
			JS_NewCFunction(ctx, js_video_can_play_type, "canPlayType", 1));
	} else {
		obj = JS_NewObjectClass(ctx, gl_ctx.js_class_id);
		if (JS_IsException(obj))
			return obj;
		JS_SetOpaque(obj, node);
	}

	return obj;
}

static JSValue create_js_nodelist(JSContext *ctx, HtmlDom_t **items, size_t count) {
	JSValue arr = JS_NewArray(ctx);
	size_t i;
	for (i = 0; i < count; i++) {
		JS_SetPropertyUint32(ctx, arr, (uint32_t)i, create_js_dom_wrapper(ctx, items[i]));
	}
	return arr;
}

/* ============================================================================
 * DOM Traversal & Query Helpers
 * ============================================================================ */

static HtmlDom_t *find_dom_by_id(HtmlDom_t *root, const char *id) {
	if (!root || !id)
		return NULL;

	if (root->type == NODE_ELEMENT) {
		const char *val = dom_get_attr(root, "id");
		if (val && strcmp(val, id) == 0)
			return root;
	}

	HtmlDom_t *c = root->first_child;
	while (c) {
		HtmlDom_t *res = find_dom_by_id(c, id);
		if (res)
			return res;
		c = c->next_sibling;
	}

	return NULL;
}

static void find_dom_by_class_rec(HtmlDom_t *node, const char *cls, HtmlDom_t ***items, size_t *count, size_t *cap) {
	if (!node || !cls)
		return;

	if (node->type == NODE_ELEMENT) {
		const char *val = dom_get_attr(node, "class");
		if (val) {
			size_t clen = strlen(cls);
			const char *p = val;
			while (*p) {
				while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
					p++;
				if (!*p)
					break;
				const char *start = p;
				while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r')
					p++;
				if ((size_t)(p - start) == clen && strncmp(start, cls, clen) == 0) {
					if (*count == *cap) {
						*cap = (*cap == 0) ? 16 : (*cap * 2);
						*items = realloc(*items, sizeof(HtmlDom_t *) * (*cap));
					}
					(*items)[(*count)++] = node;
					break;
				}
			}
		}
	}

	HtmlDom_t *c = node->first_child;
	while (c) {
		find_dom_by_class_rec(c, cls, items, count, cap);
		c = c->next_sibling;
	}
}

static void find_dom_by_name_rec(HtmlDom_t *node, const char *name, HtmlDom_t ***items, size_t *count, size_t *cap) {
	if (!node || !name)
		return;

	if (node->type == NODE_ELEMENT) {
		const char *val = dom_get_attr(node, "name");
		if (val && strcmp(val, name) == 0) {
			if (*count == *cap) {
				*cap = (*cap == 0) ? 16 : (*cap * 2);
				*items = realloc(*items, sizeof(HtmlDom_t *) * (*cap));
			}
			(*items)[(*count)++] = node;
		}
	}

	HtmlDom_t *c = node->first_child;
	while (c) {
		find_dom_by_name_rec(c, name, items, count, cap);
		c = c->next_sibling;
	}
}

/* ============================================================================
 * DOM Element / Node Properties (Getters & Setters)
 * ============================================================================ */

static JSValue js_dom_get_tag_name(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_UNDEFINED;

	if (node->type == NODE_ELEMENT && node->tag_name) {
		char *upper = strdup(node->tag_name);
		size_t i;
		for (i = 0; upper[i]; i++)
			upper[i] = (char)toupper((unsigned char)upper[i]);
		JSValue res = JS_NewString(ctx, upper);
		free(upper);
		return res;
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_get_node_name(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_UNDEFINED;

	if (node->type == NODE_ELEMENT)
		return js_dom_get_tag_name(ctx, this_val);
	if (node->type == NODE_TEXT)
		return JS_NewString(ctx, "#text");
	if (node->type == NODE_COMMENT)
		return JS_NewString(ctx, "#comment");
	if (node->type == NODE_DOCUMENT)
		return JS_NewString(ctx, "#document");
	return JS_UNDEFINED;
}

static JSValue js_dom_get_node_type(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NewInt32(ctx, 9);

	/* Standard W3C DOM nodeType constants */
	switch (node->type) {
		case NODE_ELEMENT:  return JS_NewInt32(ctx, 1); /* ELEMENT_NODE */
		case NODE_TEXT:     return JS_NewInt32(ctx, 3); /* TEXT_NODE */
		case NODE_COMMENT:  return JS_NewInt32(ctx, 8); /* COMMENT_NODE */
		case NODE_DOCUMENT: return JS_NewInt32(ctx, 9); /* DOCUMENT_NODE */
		default:            return JS_NewInt32(ctx, 9);
	}
}

static JSValue js_dom_get_id(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_NewString(ctx, "");

	const char *val = dom_get_attr(node, "id");
	return JS_NewString(ctx, val ? val : "");
}

static JSValue js_dom_set_id(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_UNDEFINED;

	const char *str = JS_ToCString(ctx, val);
	if (str) {
		dom_set_attr(node, "id", str);
		JS_FreeCString(ctx, str);
		notify_mutation("attributes", node);
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_get_class_name(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_NewString(ctx, "");

	const char *val = dom_get_attr(node, "class");
	return JS_NewString(ctx, val ? val : "");
}

static JSValue js_dom_set_class_name(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_UNDEFINED;

	const char *str = JS_ToCString(ctx, val);
	if (str) {
		dom_set_attr(node, "class", str);
		JS_FreeCString(ctx, str);
		notify_mutation("attributes", node);
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_get_value(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_NewString(ctx, "");

	if (node->tag_id == TAG_TEXTAREA) {
		char *txt = dom_get_text_content(node);
		JSValue res = JS_NewString(ctx, txt ? txt : "");
		free(txt);
		return res;
	}

	if (node->tag_id == TAG_SELECT) {
		const char *val = dom_get_attr(node, "value");
		if (val && *val)
			return JS_NewString(ctx, val);
		HtmlDom_t *opt = dom_query_selector(node, "option[selected]");
		if (!opt)
			opt = dom_query_selector(node, "option");
		if (opt) {
			const char *oval = dom_get_attr(opt, "value");
			if (oval)
				return JS_NewString(ctx, oval);
			char *otxt = dom_get_text_content(opt);
			JSValue res = JS_NewString(ctx, otxt ? otxt : "");
			free(otxt);
			return res;
		}
		return JS_NewString(ctx, "");
	}

	const char *val = dom_get_attr(node, "value");
	return JS_NewString(ctx, val ? val : "");
}

static JSValue js_dom_set_value(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_UNDEFINED;

	const char *str = JS_ToCString(ctx, val);
	if (str) {
		if (node->tag_id == TAG_TEXTAREA) {
			dom_set_text_content(node, str);
		} else {
			dom_set_attr(node, "value", str);
		}
		JS_FreeCString(ctx, str);
		notify_mutation("attributes", node);
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_get_href(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_NewString(ctx, "");

	const char *val = dom_get_attr(node, "href");
	return JS_NewString(ctx, val ? val : "");
}

static JSValue js_dom_set_href(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_UNDEFINED;

	const char *str = JS_ToCString(ctx, val);
	if (str) {
		dom_set_attr(node, "href", str);
		JS_FreeCString(ctx, str);
		notify_mutation("attributes", node);
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_get_src(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_NewString(ctx, "");

	const char *val = dom_get_attr(node, "src");
	return JS_NewString(ctx, val ? val : "");
}

static JSValue js_dom_set_src(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_UNDEFINED;

	const char *str = JS_ToCString(ctx, val);
	if (str) {
		dom_set_attr(node, "src", str);
		JS_FreeCString(ctx, str);
		notify_mutation("attributes", node);
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_get_type(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_NewString(ctx, "");

	const char *val = dom_get_attr(node, "type");
	return JS_NewString(ctx, val ? val : "");
}

static JSValue js_dom_set_type(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_UNDEFINED;

	const char *str = JS_ToCString(ctx, val);
	if (str) {
		dom_set_attr(node, "type", str);
		JS_FreeCString(ctx, str);
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_get_name(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_NewString(ctx, "");

	const char *val = dom_get_attr(node, "name");
	return JS_NewString(ctx, val ? val : "");
}

static JSValue js_dom_set_name(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_UNDEFINED;

	const char *str = JS_ToCString(ctx, val);
	if (str) {
		dom_set_attr(node, "name", str);
		JS_FreeCString(ctx, str);
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_get_text_content(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NULL;

	char *txt = dom_get_text_content(node);
	JSValue res = JS_NewString(ctx, txt ? txt : "");
	free(txt);
	return res;
}

static JSValue js_dom_set_text_content(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_UNDEFINED;

	const char *str = JS_ToCString(ctx, val);
	if (str) {
		dom_set_text_content(node, str);
		JS_FreeCString(ctx, str);
		notify_mutation("childList", node);
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_get_inner_html(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NewString(ctx, "");

	char *html = dom_get_inner_html(node, false);
	JSValue res = JS_NewString(ctx, html ? html : "");
	free(html);
	return res;
}

static JSValue js_dom_set_inner_html(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_UNDEFINED;

	const char *str = JS_ToCString(ctx, val);
	if (str) {
		js_free_children_listeners(ctx, node);
		dom_set_inner_html(node, str);
		JS_FreeCString(ctx, str);
		notify_mutation("childList", node);
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_get_outer_html(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NewString(ctx, "");

	char *html = dom_serialize(node, false);
	JSValue res = JS_NewString(ctx, html ? html : "");
	free(html);
	return res;
}

static JSValue js_dom_set_outer_html(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || !node->parent)
		return JS_UNDEFINED;

	HtmlDom_t *parent = node->parent;
	const char *str = JS_ToCString(ctx, val);
	if (str) {
		JS_SetOpaque((JSValue)this_val, NULL);
		js_free_dom_recursive(ctx, node);
		dom_set_outer_html(node, str);
		JS_FreeCString(ctx, str);
		notify_mutation("childList", parent);
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_get_parent_node(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || !node->parent)
		return JS_NULL;
	return create_js_dom_wrapper(ctx, node->parent);
}

static JSValue js_dom_get_first_child(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || !node->first_child)
		return JS_NULL;
	return create_js_dom_wrapper(ctx, node->first_child);
}

static JSValue js_dom_get_last_child(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || !node->last_child)
		return JS_NULL;
	return create_js_dom_wrapper(ctx, node->last_child);
}

static JSValue js_dom_get_next_sibling(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || !node->next_sibling)
		return JS_NULL;
	return create_js_dom_wrapper(ctx, node->next_sibling);
}

static JSValue js_dom_get_previous_sibling(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NULL;
	HtmlDom_t *prev = dom_previous_sibling(node);
	if (!prev)
		return JS_NULL;
	return create_js_dom_wrapper(ctx, prev);
}

static JSValue js_dom_get_first_element_child(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NULL;
	HtmlDom_t *c = node->first_child;
	while (c) {
		if (c->type == NODE_ELEMENT)
			return create_js_dom_wrapper(ctx, c);
		c = c->next_sibling;
	}
	return JS_NULL;
}

static JSValue js_dom_get_last_element_child(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NULL;
	HtmlDom_t *last_elem = NULL;
	HtmlDom_t *c = node->first_child;
	while (c) {
		if (c->type == NODE_ELEMENT)
			last_elem = c;
		c = c->next_sibling;
	}
	return last_elem ? create_js_dom_wrapper(ctx, last_elem) : JS_NULL;
}

static JSValue js_dom_get_next_element_sibling(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NULL;
	HtmlDom_t *s = node->next_sibling;
	while (s) {
		if (s->type == NODE_ELEMENT)
			return create_js_dom_wrapper(ctx, s);
		s = s->next_sibling;
	}
	return JS_NULL;
}

static JSValue js_dom_get_previous_element_sibling(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NULL;
	HtmlDom_t *s = dom_previous_sibling(node);
	while (s) {
		if (s->type == NODE_ELEMENT)
			return create_js_dom_wrapper(ctx, s);
		s = dom_previous_sibling(s);
	}
	return JS_NULL;
}

static JSValue js_dom_get_child_nodes(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	JSValue arr = JS_NewArray(ctx);
	if (!node)
		return arr;

	uint32_t idx = 0;
	HtmlDom_t *c = node->first_child;
	while (c) {
		JS_SetPropertyUint32(ctx, arr, idx++, create_js_dom_wrapper(ctx, c));
		c = c->next_sibling;
	}
	return arr;
}

static JSValue js_dom_get_children(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	JSValue arr = JS_NewArray(ctx);
	if (!node)
		return arr;

	uint32_t idx = 0;
	HtmlDom_t *c = node->first_child;
	while (c) {
		if (c->type == NODE_ELEMENT) {
			JS_SetPropertyUint32(ctx, arr, idx++, create_js_dom_wrapper(ctx, c));
		}
		c = c->next_sibling;
	}
	return arr;
}

static JSValue js_dom_get_length(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NewInt32(ctx, 0);

	if (node->type == NODE_TEXT || node->type == NODE_COMMENT) {
		return JS_NewInt32(ctx, node->text ? (int32_t)strlen(node->text) : 0);
	}

	int32_t count = 0;
	HtmlDom_t *c = node->first_child;
	while (c) {
		count++;
		c = c->next_sibling;
	}
	return JS_NewInt32(ctx, count);
}

static JSValue js_dom_get_child_element_count(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NewInt32(ctx, 0);

	int32_t count = 0;
	HtmlDom_t *c = node->first_child;
	while (c) {
		if (c->type == NODE_ELEMENT)
			count++;
		c = c->next_sibling;
	}
	return JS_NewInt32(ctx, count);
}

static JSValue js_dom_get_onclick(JSContext *ctx, JSValueConst this_val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NULL;
	return JS_IsUndefined(node->js_onclick) ? JS_NULL : JS_DupValue(ctx, node->js_onclick);
}

static JSValue js_dom_set_onclick(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_UNDEFINED;
	if (!JS_IsUndefined(node->js_onclick))
		JS_FreeValue(ctx, node->js_onclick);
	node->js_onclick = JS_IsFunction(ctx, val) ? JS_DupValue(ctx, val) : JS_UNDEFINED;
	return JS_UNDEFINED;
}

/* ============================================================================
 * DOM Mutation & Manipulation Methods
 * ============================================================================ */

static JSValue js_dom_append_child(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 1)
		return JS_EXCEPTION;

	HtmlDom_t *parent = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	HtmlDom_t *child = JS_GetOpaque(argv[0], gl_ctx.js_class_id);
	if (!parent || !child)
		return JS_ThrowTypeError(ctx, "appendChild requires valid DOM nodes");

	dom_append_child(parent, child);
	notify_mutation("childList", parent);
	return JS_DupValue(ctx, argv[0]);
}

static JSValue js_dom_insert_before(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 2)
		return JS_EXCEPTION;

	HtmlDom_t *parent = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	HtmlDom_t *new_node = JS_GetOpaque(argv[0], gl_ctx.js_class_id);
	HtmlDom_t *ref_node = JS_IsNull(argv[1]) || JS_IsUndefined(argv[1])
		? NULL : JS_GetOpaque(argv[1], gl_ctx.js_class_id);

	if (!parent || !new_node)
		return JS_ThrowTypeError(ctx, "insertBefore requires valid DOM nodes");

	dom_insert_before(parent, new_node, ref_node);
	notify_mutation("childList", parent);
	return JS_DupValue(ctx, argv[0]);
}

static JSValue js_dom_remove_child(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 1)
		return JS_EXCEPTION;

	HtmlDom_t *parent = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	HtmlDom_t *child = JS_GetOpaque(argv[0], gl_ctx.js_class_id);
	if (!parent || !child)
		return JS_ThrowTypeError(ctx, "removeChild requires valid DOM nodes");

	HtmlDom_t *removed = dom_remove_child(parent, child);
	if (!removed)
		return JS_ThrowRangeError(ctx, "Node to be removed is not a child of this node");

	notify_mutation("childList", parent);
	return JS_DupValue(ctx, argv[0]);
}

static JSValue js_dom_replace_child(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 2)
		return JS_EXCEPTION;

	HtmlDom_t *parent = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	HtmlDom_t *new_child = JS_GetOpaque(argv[0], gl_ctx.js_class_id);
	HtmlDom_t *old_child = JS_GetOpaque(argv[1], gl_ctx.js_class_id);
	if (!parent || !new_child || !old_child)
		return JS_ThrowTypeError(ctx, "replaceChild requires valid DOM nodes");

	HtmlDom_t *replaced = dom_replace_child(parent, new_child, old_child);
	if (!replaced)
		return JS_ThrowRangeError(ctx, "Failed to replace child node");

	notify_mutation("childList", parent);
	return JS_DupValue(ctx, argv[1]);
}

static JSValue js_dom_remove(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)ctx;
	(void)argc;
	(void)argv;
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (node && node->parent) {
		HtmlDom_t *parent = node->parent;
		dom_remove_child(parent, node);
		notify_mutation("childList", parent);
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_clone_node(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_NULL;

	bool deep = (argc >= 1) ? JS_ToBool(ctx, argv[0]) : false;
	HtmlDom_t *cloned = dom_clone_node(node, deep);
	return create_js_dom_wrapper(ctx, cloned);
}

static JSValue js_dom_has_child_nodes(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)ctx;
	(void)argc;
	(void)argv;
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	return JS_NewBool(ctx, node && node->first_child != NULL);
}

/* ============================================================================
 * Attribute Methods
 * ============================================================================ */

static JSValue js_dom_set_attribute(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 2)
		return JS_EXCEPTION;

	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_UNDEFINED;

	const char *name = JS_ToCString(ctx, argv[0]);
	const char *val = JS_ToCString(ctx, argv[1]);
	if (name && val) {
		dom_set_attr(node, name, val);
		notify_mutation("attributes", node);
	}
	if (name)
		JS_FreeCString(ctx, name);
	if (val)
		JS_FreeCString(ctx, val);
	return JS_UNDEFINED;
}

static JSValue js_dom_get_attribute(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 1)
		return JS_EXCEPTION;

	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_NULL;

	const char *name = JS_ToCString(ctx, argv[0]);
	if (!name)
		return JS_NULL;

	const char *val = dom_get_attr(node, name);
	JS_FreeCString(ctx, name);
	return val ? JS_NewString(ctx, val) : JS_NULL;
}

static JSValue js_dom_has_attribute(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 1)
		return JS_EXCEPTION;

	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_FALSE;

	const char *name = JS_ToCString(ctx, argv[0]);
	if (!name)
		return JS_FALSE;

	bool has = dom_has_attr(node, name);
	JS_FreeCString(ctx, name);
	return JS_NewBool(ctx, has);
}

static JSValue js_dom_remove_attribute(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 1)
		return JS_EXCEPTION;

	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || node->type != NODE_ELEMENT)
		return JS_UNDEFINED;

	const char *name = JS_ToCString(ctx, argv[0]);
	if (name) {
		if (dom_remove_attr(node, name)) {
			notify_mutation("attributes", node);
		}
		JS_FreeCString(ctx, name);
	}
	return JS_UNDEFINED;
}

/* ============================================================================
 * Selector & Element Query Methods (Element & Document)
 * ============================================================================ */

static JSValue js_dom_query_selector(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 1)
		return JS_EXCEPTION;

	HtmlDom_t *root = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!root)
		root = gl_ctx.dom_root;

	const char *sel = JS_ToCString(ctx, argv[0]);
	if (!sel)
		return JS_NULL;

	HtmlDom_t *found = dom_query_selector(root, sel);
	JS_FreeCString(ctx, sel);
	return found ? create_js_dom_wrapper(ctx, found) : JS_NULL;
}

static JSValue js_dom_query_selector_all(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 1)
		return JS_EXCEPTION;

	HtmlDom_t *root = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!root)
		root = gl_ctx.dom_root;

	const char *sel = JS_ToCString(ctx, argv[0]);
	if (!sel)
		return JS_NewArray(ctx);

	HtmlNodeList *list = dom_query_selector_all(root, sel);
	JS_FreeCString(ctx, sel);
	if (!list)
		return JS_NewArray(ctx);

	JSValue arr = create_js_nodelist(ctx, list->items, list->count);
	dom_node_list_free(list);
	return arr;
}

static JSValue js_dom_get_elements_by_tag_name(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 1)
		return JS_EXCEPTION;

	HtmlDom_t *root = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!root)
		root = gl_ctx.dom_root;

	const char *tag = JS_ToCString(ctx, argv[0]);
	if (!tag)
		return JS_NewArray(ctx);

	HtmlNodeList *list = dom_get_elements_by_tag_name(root, tag);
	JS_FreeCString(ctx, tag);
	if (!list)
		return JS_NewArray(ctx);

	JSValue arr = create_js_nodelist(ctx, list->items, list->count);
	dom_node_list_free(list);
	return arr;
}

static JSValue js_dom_get_elements_by_class_name(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 1)
		return JS_EXCEPTION;

	HtmlDom_t *root = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!root)
		root = gl_ctx.dom_root;

	const char *cls = JS_ToCString(ctx, argv[0]);
	if (!cls)
		return JS_NewArray(ctx);

	HtmlDom_t **items = NULL;
	size_t count = 0, cap = 0;
	find_dom_by_class_rec(root, cls, &items, &count, &cap);
	JS_FreeCString(ctx, cls);

	JSValue arr = create_js_nodelist(ctx, items, count);
	free(items);
	return arr;
}

static JSValue js_dom_get_elements_by_name(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	if (argc < 1)
		return JS_NewArray(ctx);

	const char *name = JS_ToCString(ctx, argv[0]);
	if (!name)
		return JS_NewArray(ctx);

	HtmlDom_t **items = NULL;
	size_t count = 0, cap = 0;
	find_dom_by_name_rec(gl_ctx.dom_root, name, &items, &count, &cap);
	JS_FreeCString(ctx, name);

	JSValue arr = create_js_nodelist(ctx, items, count);
	free(items);
	return arr;
}

FORCEINLINE HtmlDom_t *qjs_htmldom_get(const char *id) {
	return find_dom_by_id(gl_ctx.dom_root, id);
}

static JSValue js_dom_get_element_by_id(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	if (argc < 1)
		return JS_EXCEPTION;

	const char *id = JS_ToCString(ctx, argv[0]);
	if (!id)
		return JS_NULL;

	HtmlDom_t *found = qjs_htmldom_get(id);
	JS_FreeCString(ctx, id);
	if (!found)
		return JS_NULL;

	return create_js_dom_wrapper(ctx, found);
}

static void ensure_path_capacity(JS_Canvas *cctx, int needed) {
	if (cctx->path_capacity < needed) {
		cctx->path_capacity = needed * 2;
		cctx->path_points = realloc(cctx->path_points,
			sizeof(XPoint) * cctx->path_capacity);
	}
}

static void ensure_seg_capacity(JS_Canvas *cctx, int needed) {
	if (cctx->seg_capacity < needed) {
		cctx->seg_capacity = needed * 2 + 64;
		cctx->segments = realloc(cctx->segments, sizeof(XSegment) * (size_t)cctx->seg_capacity);
	}
}

static JSValue js_beginPath(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val; (void)argc; (void)argv;
	JS_Canvas *cctx = gl_ctx.canvas;
	if (!cctx)
		return JS_ThrowTypeError(ctx, "Invalid Canvas context");

	cctx->path_count = 0;
	cctx->seg_count = 0;
	cctx->has_pen = false;
	return JS_UNDEFINED;
}

static JSValue js_moveTo(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	JS_Canvas *cctx = gl_ctx.canvas;
	if (!cctx)
		return JS_ThrowTypeError(ctx, "Invalid Canvas context");

	double dx, dy;
	if (argc < 2 || JS_ToFloat64(ctx, &dx, argv[0]) || JS_ToFloat64(ctx, &dy, argv[1]))
		return JS_ThrowTypeError(ctx, "moveTo expects 2 numbers");

	int x = (int)dx;
	int y = (int)dy;
	cctx->pen_x = x;
	cctx->pen_y = y;
	cctx->has_pen = true;

	ensure_path_capacity(cctx, cctx->path_count + 1);
	cctx->path_points[cctx->path_count].x = (short)x;
	cctx->path_points[cctx->path_count].y = (short)y;
	cctx->path_count++;
	return JS_UNDEFINED;
}

static JSValue js_lineTo(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	JS_Canvas *cctx = gl_ctx.canvas;
	if (!cctx)
		return JS_ThrowTypeError(ctx, "Invalid Canvas context");

	double dx, dy;
	if (argc < 2 || JS_ToFloat64(ctx, &dx, argv[0]) || JS_ToFloat64(ctx, &dy, argv[1]))
		return JS_ThrowTypeError(ctx, "lineTo expects 2 numbers");

	int x = (int)dx;
	int y = (int)dy;
	if (!cctx->has_pen) {
		cctx->pen_x = x;
		cctx->pen_y = y;
		cctx->has_pen = true;
	} else {
		ensure_seg_capacity(cctx, cctx->seg_count + 1);
		cctx->segments[cctx->seg_count].x1 = (short)cctx->pen_x;
		cctx->segments[cctx->seg_count].y1 = (short)cctx->pen_y;
		cctx->segments[cctx->seg_count].x2 = (short)x;
		cctx->segments[cctx->seg_count].y2 = (short)y;
		cctx->seg_count++;
		cctx->pen_x = x;
		cctx->pen_y = y;
	}

	ensure_path_capacity(cctx, cctx->path_count + 1);
	cctx->path_points[cctx->path_count].x = (short)x;
	cctx->path_points[cctx->path_count].y = (short)y;
	cctx->path_count++;
	return JS_UNDEFINED;
}

static JSValue js_stroke(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val; (void)argc; (void)argv;
	JS_Canvas *cctx = gl_ctx.canvas;
	if (!cctx)
		return JS_ThrowTypeError(ctx, "Invalid Canvas context");

	if (cctx->seg_count > 0) {
		const char *color = cctx->stroke_style[0] ? cctx->stroke_style : "#000000";
		HTMLCanvasStrokeSegments(cctx->segments, cctx->seg_count, color);
		HTMLCanvasFlush();
	}
	return JS_UNDEFINED;
}

static JSValue js_fill(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val; (void)argc; (void)argv;
	JS_Canvas *cctx = gl_ctx.canvas;
	if (!cctx)
		return JS_ThrowTypeError(ctx, "Invalid Canvas context");

	if (cctx->path_count > 2) {
		const char *color = cctx->fill_style[0] ? cctx->fill_style : "#000000";
		HTMLCanvasFillPolygon(cctx->path_points, cctx->path_count, color);
		HTMLCanvasFlush();
	}
	return JS_UNDEFINED;
}

static JSValue js_getBoundingRect(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val; (void)argc; (void)argv;
	int x, y, w, h;
	HTMLCanvasGetBounds(&x, &y, &w, &h);

	JSValue rect = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, rect, "left", JS_NewInt32(ctx, x));
	JS_SetPropertyStr(ctx, rect, "top", JS_NewInt32(ctx, y));
	JS_SetPropertyStr(ctx, rect, "right", JS_NewInt32(ctx, x + w));
	JS_SetPropertyStr(ctx, rect, "bottom", JS_NewInt32(ctx, y + h));
	JS_SetPropertyStr(ctx, rect, "width", JS_NewInt32(ctx, w));
	JS_SetPropertyStr(ctx, rect, "height", JS_NewInt32(ctx, h));
	JS_SetPropertyStr(ctx, rect, "x", JS_NewInt32(ctx, x));
	JS_SetPropertyStr(ctx, rect, "y", JS_NewInt32(ctx, y));
	return rect;
}

static JSValue js_ctx_get_stroke_style(JSContext *ctx, JSValueConst this_val) {
	(void)this_val;
	JS_Canvas *cctx = gl_ctx.canvas;
	return JS_NewString(ctx, (cctx && cctx->stroke_style[0]) ? cctx->stroke_style : "#000000");
}

static JSValue js_ctx_set_stroke_style(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	(void)this_val;
	JS_Canvas *cctx = gl_ctx.canvas;
	if (cctx) {
		const char *s = JS_ToCString(ctx, val);
		if (s) {
			snprintf(cctx->stroke_style, sizeof(cctx->stroke_style), "%s", s);
			JS_FreeCString(ctx, s);
		}
	}
	return JS_UNDEFINED;
}

static JSValue js_ctx_get_fill_style(JSContext *ctx, JSValueConst this_val) {
	(void)this_val;
	JS_Canvas *cctx = gl_ctx.canvas;
	return JS_NewString(ctx, (cctx && cctx->fill_style[0]) ? cctx->fill_style : "#000000");
}

static JSValue js_ctx_set_fill_style(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	(void)this_val;
	JS_Canvas *cctx = gl_ctx.canvas;
	if (cctx) {
		const char *s = JS_ToCString(ctx, val);
		if (s) {
			snprintf(cctx->fill_style, sizeof(cctx->fill_style), "%s", s);
			JS_FreeCString(ctx, s);
		}
	}
	return JS_UNDEFINED;
}

static JSValue js_canvas_get_width(JSContext *ctx, JSValueConst this_val) {
	(void)this_val;
	int x, y, w, h;
	HTMLCanvasGetBounds(&x, &y, &w, &h);
	return JS_NewInt32(ctx, w);
}

static JSValue js_canvas_set_width(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.canvas_class_id);
	int32_t w = 300;
	if (JS_ToInt32(ctx, &w, val) < 0)
		return JS_EXCEPTION;
	if (w <= 0)
		w = 300;

	if (node) {
		char buf[32];
		snprintf(buf, sizeof(buf), "%d", w);
		dom_set_attr(node, "width", buf);
	}
	int x, y, cur_w, cur_h;
	HTMLCanvasGetBounds(&x, &y, &cur_w, &cur_h);
	HTMLCanvasResize(w, cur_h);
	return JS_UNDEFINED;
}

static JSValue js_canvas_get_height(JSContext *ctx, JSValueConst this_val) {
	(void)this_val;
	int x, y, w, h;
	HTMLCanvasGetBounds(&x, &y, &w, &h);
	return JS_NewInt32(ctx, h);
}

static JSValue js_canvas_set_height(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.canvas_class_id);
	int32_t h = 150;
	if (JS_ToInt32(ctx, &h, val) < 0)
		return JS_EXCEPTION;
	if (h <= 0)
		h = 150;

	if (node) {
		char buf[32];
		snprintf(buf, sizeof(buf), "%d", h);
		dom_set_attr(node, "height", buf);
	}
	int x, y, cur_w, cur_h;
	HTMLCanvasGetBounds(&x, &y, &cur_w, &cur_h);
	HTMLCanvasResize(cur_w, h);
	return JS_UNDEFINED;
}

static void qjs_canvas_handler(Widget w, XtPointer closure, XEvent *xe, Boolean *cont) {
	qjs_mouse_event(w, closure, xe);
}

static void qjs_canvas_free_prelayout(void) {
	JS_Canvas *cctx = gl_ctx.canvas;
	if (!cctx || !cctx->is_prelayout)
		return;
	if (cctx->display) {
		if (cctx->gc)
			XFreeGC(cctx->display, cctx->gc);
		if (cctx->buffer != None)
			XFreePixmap(cctx->display, cctx->buffer);
	}
	cctx->gc = NULL;
	cctx->buffer = None;
	cctx->is_prelayout = false;
}

void qjs_canvas_consume_prelayout(Display *dpy, Pixmap dst_pixmap, GC dst_gc, unsigned int w, unsigned int h) {
	JS_Canvas *cctx = gl_ctx.canvas;
	if (!cctx || !cctx->is_prelayout || cctx->buffer == None)
		return;
	if (dpy && dst_pixmap != None && dst_gc &&
		cctx->canvas_w == (int)w && cctx->canvas_h == (int)h) {
		XCopyArea(dpy, cctx->buffer, dst_pixmap, dst_gc, 0, 0, w, h, 0, 0);
	}
	qjs_canvas_free_prelayout();
}

void qjs_canvas_set(Display *dpy, Window win, Pixmap pixmap, Widget w, GC gc, int width, int height) {
	if (gl_ctx.canvas) {
		qjs_canvas_free_prelayout();
		gl_ctx.canvas->display = dpy;
		gl_ctx.canvas->window = win;
		/* Never alias buffer/gc to the main window or page GC when pixmap is 0 */
		gl_ctx.canvas->buffer = pixmap;
		gl_ctx.canvas->gc = pixmap ? gc : NULL;
		gl_ctx.canvas->is_prelayout = false;
		if (!gl_ctx.canvas->canvas) {
			gl_ctx.canvas->canvas = w;
			ats_keybutton_set(w, qjs_canvas_handler, NULL);
			ats_exposure_set(w, qjs_canvas_handler, NULL);
			ats_motion_set(w, qjs_canvas_handler, NULL);
		}

		gl_ctx.canvas->canvas_h = height;
		gl_ctx.canvas->canvas_w = width;
	}
}

static JSValue js_fillRect(JSContext *ctx, JSValueConst this_val,
	int argc, JSValueConst *argv) {
	(void)this_val;
	JS_Canvas *cctx = gl_ctx.canvas;
	if (!cctx)
		return JS_ThrowTypeError(ctx, "Invalid Canvas context");
	if (!cctx->display || cctx->buffer == None || !cctx->gc)
		return JS_UNDEFINED;

	int x, y, w, h;
	if (argc < 4 ||
		JS_ToInt32(ctx, &x, argv[0]) ||
		JS_ToInt32(ctx, &y, argv[1]) ||
		JS_ToInt32(ctx, &w, argv[2]) ||
		JS_ToInt32(ctx, &h, argv[3])) {
		return JS_ThrowTypeError(ctx, "fillRect expects 4 integers");
	}

	if (cctx->fill_style[0]) {
		XColor sxc, exc;
		if (XAllocNamedColor(cctx->display,
			DefaultColormap(cctx->display, DefaultScreen(cctx->display)),
			cctx->fill_style, &sxc, &exc)) {
			XSetForeground(cctx->display, cctx->gc, sxc.pixel);
		}
	}

	XFillRectangle(cctx->display, cctx->buffer, cctx->gc, x, y, w, h);
	HTMLCanvasFlush();
	return JS_UNDEFINED;
}

static JSValue js_clearRect(JSContext *ctx, JSValueConst this_val,
	int argc, JSValueConst *argv) {
	JS_Canvas *cctx = gl_ctx.canvas;
	if (!cctx)
		return JS_ThrowTypeError(ctx, "Invalid Canvas context");

	int x, y, w, h;
	if (argc == 1) {
		JS_SetPropertyStr(ctx, this_val, "width", JS_NewInt32(ctx, cctx->canvas_w));
		JS_SetPropertyStr(ctx, this_val, "height", JS_NewInt32(ctx, cctx->canvas_h));
		return JS_UNDEFINED;
	}

	if (argc < 4 ||
		JS_ToInt32(ctx, &x, argv[0]) ||
		JS_ToInt32(ctx, &y, argv[1]) ||
		JS_ToInt32(ctx, &w, argv[2]) ||
		JS_ToInt32(ctx, &h, argv[3])) {
		return JS_ThrowTypeError(ctx, "clearRect expects 4 integers");
	}

	HTMLCanvasClearRect(x, y, w, h);
	return JS_UNDEFINED;
}

static JSValue js_strokeRect(JSContext *ctx, JSValueConst this_val,
	int argc, JSValueConst *argv) {
	(void)this_val;
	JS_Canvas *cctx = gl_ctx.canvas;
	if (!cctx)
		return JS_ThrowTypeError(ctx, "Invalid Canvas context");

	int x, y, w, h;
	if (argc < 4 ||
		JS_ToInt32(ctx, &x, argv[0]) ||
		JS_ToInt32(ctx, &y, argv[1]) ||
		JS_ToInt32(ctx, &w, argv[2]) ||
		JS_ToInt32(ctx, &h, argv[3])) {
		return JS_ThrowTypeError(ctx, "strokeRect expects 4 integers");
	}

	XDrawRectangle(cctx->display, cctx->buffer, cctx->gc, x, y, w, h);
	HTMLCanvasFlush();
	return JS_UNDEFINED;
}

static JSValue create_canvas_context(JSContext *ctx, JSValue obj) {
	define_accessor(ctx, obj, "strokeStyle", js_ctx_get_stroke_style, js_ctx_set_stroke_style);
	define_accessor(ctx, obj, "fillStyle", js_ctx_get_fill_style, js_ctx_set_fill_style);
	JS_SetPropertyStr(ctx, obj, "beginPath",
		JS_NewCFunction(ctx, js_beginPath, "beginPath", 0));
	JS_SetPropertyStr(ctx, obj, "moveTo",
		JS_NewCFunction(ctx, js_moveTo, "moveTo", 2));
	JS_SetPropertyStr(ctx, obj, "lineTo",
		JS_NewCFunction(ctx, js_lineTo, "lineTo", 2));
	JS_SetPropertyStr(ctx, obj, "stroke",
		JS_NewCFunction(ctx, js_stroke, "stroke", 0));
	JS_SetPropertyStr(ctx, obj, "fill",
		JS_NewCFunction(ctx, js_fill, "fill", 0));
	JS_SetPropertyStr(ctx, obj, "fillRect",
		JS_NewCFunction(ctx, js_fillRect, "fillRect", 4));
	JS_SetPropertyStr(ctx, obj, "clearRect",
		JS_NewCFunction(ctx, js_clearRect, "clearRect", 4));
	JS_SetPropertyStr(ctx, obj, "strokeRect",
		JS_NewCFunction(ctx, js_strokeRect, "strokeRect", 4));
	return obj;
}

static JSValue js_canvas_get_context(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)argc; (void)argv;
	JS_Canvas *cctx = gl_ctx.canvas;
	if (cctx && cctx->buffer == None && cctx->display && cctx->window != None) {
		HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.canvas_class_id);
		int cw = 300, ch = 150;
		if (node) {
			const char *ws = dom_get_attr(node, "width");
			const char *hs = dom_get_attr(node, "height");
			if (ws && atoi(ws) > 0) cw = atoi(ws);
			if (hs && atoi(hs) > 0) ch = atoi(hs);
		}
		int screen = DefaultScreen(cctx->display);
		cctx->buffer = XCreatePixmap(cctx->display, cctx->window,
			(unsigned int)cw, (unsigned int)ch,
			(unsigned int)DefaultDepth(cctx->display, screen));
		cctx->gc = XCreateGC(cctx->display, cctx->buffer, 0, NULL);
		XSetForeground(cctx->display, cctx->gc, WhitePixel(cctx->display, screen));
		XFillRectangle(cctx->display, cctx->buffer, cctx->gc, 0, 0,
			(unsigned int)cw, (unsigned int)ch);
		cctx->canvas_w = cw;
		cctx->canvas_h = ch;
		cctx->is_prelayout = true;
	}
	JSValue ctx_obj = JS_NewObject(ctx);
	create_canvas_context(ctx, ctx_obj);
	JS_SetPropertyStr(ctx, ctx_obj, "canvas", JS_DupValue(ctx, this_val));
	return ctx_obj;
}

/* ============================================================================
 * Event Listeners & Event Dispatching
 * ============================================================================ */

static const char *normalize_event_type(const char *type) {
	if (!type)
		return NULL;
	if (strcmp(type, "onclick") == 0 ||
		strcmp(type, "onmousemove") == 0 ||
		strcmp(type, "onmouseover") == 0 ||
		strcmp(type, "onmouseout") == 0 ||
		strcmp(type, "onmousedown") == 0 ||
		strcmp(type, "onmouseup") == 0 ||
		strcmp(type, "onkeydown") == 0 ||
		strcmp(type, "onkeyup") == 0 ||
		strcmp(type, "onload") == 0)
		return type + 2;
	return type;
}

static JSValue js_dom_add_eventlistener(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 2)
		return JS_EXCEPTION;

	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node || !JS_IsFunction(ctx, argv[1]))
		return JS_UNDEFINED;

	const char *raw_type = JS_ToCString(ctx, argv[0]);
	if (raw_type) {
		const char *type = normalize_event_type(raw_type);
		const char *id_val = dom_get_attr(node, "id");
		JS_Listener *listener = calloc(1, sizeof(JS_Listener));
		listener->type = strdup(type);
		listener->id = id_val ? strdup(id_val) : NULL;
		listener->callback = JS_DupValue(ctx, argv[1]);
		listener->next = node->listeners;
		node->listeners = listener;

		JS_FreeCString(ctx, raw_type);
	}

	return JS_UNDEFINED;
}

static JSValue js_dom_remove_eventlistener(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	if (argc < 2)
		return JS_EXCEPTION;

	HtmlDom_t *node = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!node)
		return JS_UNDEFINED;

	const char *raw_type = JS_ToCString(ctx, argv[0]);
	if (raw_type) {
		const char *type = normalize_event_type(raw_type);
		JS_Listener *prev = NULL;
		JS_Listener *curr = node->listeners;
		while (curr) {
			if (curr->type && strcmp(curr->type, type) == 0 &&
				JS_VALUE_GET_PTR(curr->callback) == JS_VALUE_GET_PTR(argv[1])) {
				if (prev)
					prev->next = curr->next;
				else
					node->listeners = curr->next;
				free(curr->type);
				free(curr->id);
				JS_FreeValue(ctx, curr->callback);
				free(curr);
				break;
			}
			prev = curr;
			curr = curr->next;
		}
		JS_FreeCString(ctx, raw_type);
	}
	return JS_UNDEFINED;
}

static JSValue js_dom_dispatch_event(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	HtmlDom_t *n = JS_GetOpaque(this_val, gl_ctx.js_class_id);
	if (!n || argc < 1)
		return JS_FALSE;

	/* 1. Standard W3C: el.dispatchEvent(new Event('click')) */
	if (JS_IsObject(argv[0])) {
		JSValue type_val = JS_GetPropertyStr(ctx, argv[0], "type");
		const char *ev_type = JS_ToCString(ctx, type_val);
		if (ev_type) {
			JS_SetPropertyStr(ctx, (JSValue)argv[0], "target", JS_DupValue(ctx, this_val));
			dispatch_dom_event_internal(ctx, n, ev_type, argv[0]);
			JS_FreeCString(ctx, ev_type);
		}
		JS_FreeValue(ctx, type_val);
	}

	/* 2. String shorthand: el.dispatchEvent('click') OR el.dispatchEvent('id', 'click') */
	else if (JS_IsString(argv[0])) {
		JSValue type_arg = (argc >= 2 && JS_IsString(argv[1])) ? argv[1] : argv[0];
		const char *ev_type = JS_ToCString(ctx, type_arg);
		if (ev_type) {
			JSValue ev_obj = JS_NewObject(ctx);
			JS_SetPropertyStr(ctx, ev_obj, "type", JS_NewString(ctx, ev_type));
			JS_SetPropertyStr(ctx, ev_obj, "target", JS_DupValue(ctx, this_val));
			dispatch_dom_event_internal(ctx, n, ev_type, ev_obj);
			JS_FreeValue(ctx, ev_obj);
			JS_FreeCString(ctx, ev_type);
		}
	}

	return JS_TRUE;
}

/* ============================================================================
 * Document Factory Methods & Properties
 * ============================================================================ */

static JSValue js_dom_create_element(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	if (argc < 1)
		return JS_EXCEPTION;

	const char *tag = JS_ToCString(ctx, argv[0]);
	if (!tag)
		return JS_EXCEPTION;

	HtmlDom_t *native = dom_create_element(tag);
	JS_FreeCString(ctx, tag);
	return create_js_dom_wrapper(ctx, native);
}

static JSValue js_dom_create_text_node(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	const char *text = (argc >= 1) ? JS_ToCString(ctx, argv[0]) : NULL;
	HtmlDom_t *native = dom_create_text(text ? text : "");
	if (text)
		JS_FreeCString(ctx, text);
	return create_js_dom_wrapper(ctx, native);
}

static JSValue js_dom_create_comment(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	const char *text = (argc >= 1) ? JS_ToCString(ctx, argv[0]) : NULL;
	HtmlDom_t *native = dom_create_comment(text ? text : "");
	if (text)
		JS_FreeCString(ctx, text);
	return create_js_dom_wrapper(ctx, native);
}

static JSValue js_dom_create_document_fragment(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	(void)argc;
	(void)argv;
	HtmlDom_t *frag = dom_create_element("#document-fragment");
	return create_js_dom_wrapper(ctx, frag);
}

static JSValue js_event_ctor(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	(void)this_val;
	if (argc < 1)
		return JS_EXCEPTION;

	JSValue ev = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, ev, "type", JS_DupValue(ctx, argv[0]));
	JS_SetPropertyStr(ctx, ev, "bubbles", JS_TRUE);
	JS_SetPropertyStr(ctx, ev, "cancelable", JS_TRUE);
	JS_SetPropertyStr(ctx, ev, "preventDefault",
		JS_NewCFunction(ctx, js_event_prevent_default, "preventDefault", 0));
	JS_SetPropertyStr(ctx, ev, "stopPropagation",
		JS_NewCFunction(ctx, js_event_stop_propagation, "stopPropagation", 0));
	if (argc >= 2 && JS_IsObject(argv[1])) {
		JSValue detail = JS_GetPropertyStr(ctx, argv[1], "detail");
		if (!JS_IsUndefined(detail))
			JS_SetPropertyStr(ctx, ev, "detail", detail);
		else
			JS_FreeValue(ctx, detail);
	}
	return ev;
}

/* ============================================================================
 * Prototype & Global Interface Registration
 * ============================================================================ */

static void define_accessor(JSContext *ctx, JSValue proto, const char *name,
	JSGetterFunc getter, JSSetterFunc setter) {
	JSAtom atom = JS_NewAtom(ctx, name);
	JSValue get_fn = getter ? JS_NewCFunction2(ctx, (JSCFunction *)getter, name, 0, JS_CFUNC_getter, 0) : JS_UNDEFINED;
	JSValue set_fn = setter ? JS_NewCFunction2(ctx, (JSCFunction *)setter, name, 1, JS_CFUNC_setter, 0) : JS_UNDEFINED;
	int flags = JS_PROP_CONFIGURABLE | JS_PROP_ENUMERABLE;
	if (getter)
		flags |= JS_PROP_HAS_GET;
	if (setter)
		flags |= JS_PROP_HAS_SET;
	JS_DefineProperty(ctx, proto, atom, JS_UNDEFINED, get_fn, set_fn, flags);
	JS_FreeValue(ctx, get_fn);
	JS_FreeValue(ctx, set_fn);
	JS_FreeAtom(ctx, atom);
}

static JSValue js_doc_get_body(JSContext *ctx, JSValueConst this_val) {
	(void)this_val;
	if (!gl_ctx.dom_root)
		return JS_NULL;
	HtmlDom_t *body = dom_query_selector(gl_ctx.dom_root, "body");
	return create_js_dom_wrapper(ctx, body ? body : gl_ctx.dom_root);
}

static JSValue js_doc_get_head(JSContext *ctx, JSValueConst this_val) {
	(void)this_val;
	if (!gl_ctx.dom_root)
		return JS_NULL;
	HtmlDom_t *head = dom_query_selector(gl_ctx.dom_root, "head");
	return head ? create_js_dom_wrapper(ctx, head) : JS_NULL;
}

static JSValue js_doc_get_document_element(JSContext *ctx, JSValueConst this_val) {
	(void)this_val;
	if (!gl_ctx.dom_root)
		return JS_NULL;
	HtmlDom_t *html = dom_query_selector(gl_ctx.dom_root, "html");
	return create_js_dom_wrapper(ctx, html ? html : gl_ctx.dom_root);
}

/* ============================================================================
 * Browser Environment Shim & Location Synchronization
 * ============================================================================ */

static void qjs_sync_location(bow_t web, const char *url) {
	JSContext *ctx;
	JSValue global, loc_obj, doc_obj;
	const char *u = (url && *url) ? url : "about:blank";
	char protocol[32] = "about:";
	char host[256] = "";
	char hostname[256] = "";
	char port[16] = "";
	char pathname[512] = "/";
	char search[512] = "";
	char hash[256] = "";
	char origin[320] = "null";
	const char *p, *auth_start, *auth_end, *colon, *qmark, *hmark;
	size_t len;

	if (!web || !web->qjs || !web->qjs->ctx)
		return;

	ctx = web->qjs->ctx;
	p = strstr(u, "://");
	if (p) {
		len = (size_t)(p - u) + 1;
		if (len >= sizeof(protocol))
			len = sizeof(protocol) - 1;
		memcpy(protocol, u, len);
		protocol[len] = '\0';

		auth_start = p + 3;
		auth_end = strpbrk(auth_start, "/?#");
		if (!auth_end)
			auth_end = auth_start + strlen(auth_start);

		len = (size_t)(auth_end - auth_start);
		if (len >= sizeof(host))
			len = sizeof(host) - 1;
		memcpy(host, auth_start, len);
		host[len] = '\0';

		colon = strchr(host, ':');
		if (colon) {
			size_t hlen = (size_t)(colon - host);
			if (hlen >= sizeof(hostname))
				hlen = sizeof(hostname) - 1;
			memcpy(hostname, host, hlen);
			hostname[hlen] = '\0';
			snprintf(port, sizeof(port), "%s", colon + 1);
		} else {
			snprintf(hostname, sizeof(hostname), "%s", host);
		}

		if (host[0])
			snprintf(origin, sizeof(origin), "%s//%s", protocol, host);

		hmark = strchr(auth_end, '#');
		if (hmark)
			snprintf(hash, sizeof(hash), "%s", hmark);

		qmark = strchr(auth_end, '?');
		if (qmark && (!hmark || qmark < hmark)) {
			size_t slen = hmark ? (size_t)(hmark - qmark) : strlen(qmark);
			if (slen >= sizeof(search))
				slen = sizeof(search) - 1;
			memcpy(search, qmark, slen);
			search[slen] = '\0';
		}

		if (*auth_end == '/') {
			const char *path_end = qmark ? qmark : (hmark ? hmark : auth_end + strlen(auth_end));
			size_t plen = (size_t)(path_end - auth_end);
			if (plen >= sizeof(pathname))
				plen = sizeof(pathname) - 1;
			memcpy(pathname, auth_end, plen);
			pathname[plen] = '\0';
		}
	} else {
		const char *c = strchr(u, ':');
		if (c) {
			len = (size_t)(c - u) + 1;
			if (len >= sizeof(protocol))
				len = sizeof(protocol) - 1;
			memcpy(protocol, u, len);
			protocol[len] = '\0';
			snprintf(pathname, sizeof(pathname), "%s", c + 1);
		} else {
			snprintf(pathname, sizeof(pathname), "%s", u);
		}
	}

	global = JS_GetGlobalObject(ctx);
	loc_obj = JS_GetPropertyStr(ctx, global, "location");
	if (JS_IsObject(loc_obj)) {
		JS_SetPropertyStr(ctx, loc_obj, "href", JS_NewString(ctx, u));
		JS_SetPropertyStr(ctx, loc_obj, "protocol", JS_NewString(ctx, protocol));
		JS_SetPropertyStr(ctx, loc_obj, "host", JS_NewString(ctx, host));
		JS_SetPropertyStr(ctx, loc_obj, "hostname", JS_NewString(ctx, hostname));
		JS_SetPropertyStr(ctx, loc_obj, "port", JS_NewString(ctx, port));
		JS_SetPropertyStr(ctx, loc_obj, "pathname", JS_NewString(ctx, pathname));
		JS_SetPropertyStr(ctx, loc_obj, "search", JS_NewString(ctx, search));
		JS_SetPropertyStr(ctx, loc_obj, "hash", JS_NewString(ctx, hash));
		JS_SetPropertyStr(ctx, loc_obj, "origin", JS_NewString(ctx, origin));
	}
	JS_FreeValue(ctx, loc_obj);

	doc_obj = JS_GetPropertyStr(ctx, global, "document");
	if (JS_IsObject(doc_obj)) {
		JS_SetPropertyStr(ctx, doc_obj, "URL", JS_NewString(ctx, u));
		JS_SetPropertyStr(ctx, doc_obj, "documentURI", JS_NewString(ctx, u));
		JS_SetPropertyStr(ctx, doc_obj, "domain", JS_NewString(ctx, hostname));
	}
	JS_FreeValue(ctx, doc_obj);
	JS_FreeValue(ctx, global);
}

static JSValue js_location_navigate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	bow_t web = (bow_t)JS_GetContextOpaque(ctx);
	const char *url;
	(void)this_val;

	if (argc < 1 || !web)
		return JS_UNDEFINED;

	url = JS_ToCString(ctx, argv[0]);
	if (url && *url && strcmp(url, "about:blank") != 0) {
		bow_engine_load_url(web, url);
	}

	if (url)
		JS_FreeCString(ctx, url);

	return JS_UNDEFINED;
}

static void qjs_install_browser_env(JSContext *ctx, bow_t web) {
	static const char *bootstrap_js =
		"(function(g) {\n"
		"  g.self = g;\n"
		"  g.window = g;\n"
		"  g.top = g;\n"
		"  g.parent = g;\n"
		"  g.frames = g;\n"
		"  if (typeof g.innerWidth !== 'number') g.innerWidth = 1024;\n"
		"  if (typeof g.innerHeight !== 'number') g.innerHeight = 768;\n"
		"  if (typeof g.outerWidth !== 'number') g.outerWidth = 1024;\n"
		"  if (typeof g.outerHeight !== 'number') g.outerHeight = 768;\n"
		"  if (typeof g.devicePixelRatio !== 'number') g.devicePixelRatio = 1;\n"
		"  if (typeof g.scrollX !== 'number') g.scrollX = 0;\n"
		"  if (typeof g.scrollY !== 'number') g.scrollY = 0;\n"
		"  if (typeof g.pageXOffset !== 'number') g.pageXOffset = 0;\n"
		"  if (typeof g.pageYOffset !== 'number') g.pageYOffset = 0;\n"
		"  if (typeof g.scrollTo !== 'function') g.scrollTo = function(x, y) { if (typeof x === 'object' && x) { g.scrollX = g.pageXOffset = Number(x.left || 0); g.scrollY = g.pageYOffset = Number(x.top || 0); } else { if (typeof x === 'number') g.scrollX = g.pageXOffset = x; if (typeof y === 'number') g.scrollY = g.pageYOffset = y; } };\n"
		"  if (typeof g.scroll !== 'function') g.scroll = g.scrollTo;\n"
		"  if (typeof g.scrollBy !== 'function') g.scrollBy = function(x, y) { if (typeof x === 'object' && x) { g.scrollTo(g.scrollX + Number(x.left || 0), g.scrollY + Number(x.top || 0)); } else { g.scrollTo(g.scrollX + Number(x || 0), g.scrollY + Number(y || 0)); } };\n"
		"  if (typeof g.focus !== 'function') g.focus = function() {};\n"
		"  if (typeof g.blur !== 'function') g.blur = function() {};\n"
		"  if (typeof g.postMessage !== 'function') g.postMessage = function() {};\n"
		"  if (!g.navigator) {\n"
		"    g.navigator = {\n"
		"      userAgent: 'Bow/"BOW_VERSION" (X11; "USE_PLATFORM_ARH") Mozilla/5.0 AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36',\n"
		"      appName: 'Netscape',\n"
		"      appVersion: '5.0 (X11)',\n"
		"      platform: '"USE_PLATFORM_ARH"',\n"
		"      language: 'en-US',\n"
		"      languages: ['en-US', 'en'],\n"
		"      cookieEnabled: true,\n"
		"      webdriver: false,\n"
		"      onLine: true,\n"
		"      vendor: 'Bow',\n"
		"      product: 'Gecko',\n"
		"      hardwareConcurrency: 4,\n"
		"      maxTouchPoints: 0,\n"
		"      plugins: [],\n"
		"      mimeTypes: [],\n"
		"      javaEnabled: function() { return false; },\n"
		"      sendBeacon: function() { return true; }\n"
		"    };\n"
		"  }\n"
		"  if (!g.location) {\n"
		"    var _locState = {\n"
		"      href: 'about:blank',\n"
		"      protocol: 'about:',\n"
		"      host: '',\n"
		"      hostname: '',\n"
		"      port: '',\n"
		"      pathname: 'blank',\n"
		"      search: '',\n"
		"      hash: '',\n"
		"      origin: 'null'\n"
		"    };\n"
		"    function _navTo(u) {\n"
		"      var target = String(u || '');\n"
		"      if (!target || target === _locState.href) return;\n"
		"      if (target[0] === '/' && _locState.origin && _locState.origin !== 'null') {\n"
		"        target = _locState.origin + target;\n"
		"      }\n"
		"      _locState.href = target;\n"
		"      if (typeof g._bowNavigate === 'function') g._bowNavigate(target);\n"
		"    }\n"
		"    g.location = new Proxy(_locState, {\n"
		"      set: function(t, k, v) {\n"
		"        if (k === 'href') { _navTo(v); return true; }\n"
		"        t[k] = String(v);\n"
		"        return true;\n"
		"      },\n"
		"      get: function(t, k) {\n"
		"        if (k === 'assign' || k === 'replace') return function(u) { _navTo(u); };\n"
		"        if (k === 'reload') return function() { if (typeof g._bowNavigate === 'function') g._bowNavigate(t.href); };\n"
		"        if (k === 'toString' || k === 'valueOf') return function() { return t.href; };\n"
		"        return t[k];\n"
		"      }\n"
		"    });\n"
		"  }\n"
		"  function _makeStorage() {\n"
		"    var _store = Object.create(null);\n"
		"    return new Proxy({}, {\n"
		"      get: function(_, prop) {\n"
		"        if (prop === 'length') return Object.keys(_store).length;\n"
		"        if (prop === 'key') return function(i) { var ks = Object.keys(_store); return i >= 0 && i < ks.length ? ks[i] : null; };\n"
		"        if (prop === 'getItem') return function(k) { var key = String(k); return Object.prototype.hasOwnProperty.call(_store, key) ? _store[key] : null; };\n"
		"        if (prop === 'setItem') return function(k, v) { _store[String(k)] = String(v); };\n"
		"        if (prop === 'removeItem') return function(k) { delete _store[String(k)]; };\n"
		"        if (prop === 'clear') return function() { _store = Object.create(null); };\n"
		"        return Object.prototype.hasOwnProperty.call(_store, prop) ? _store[prop] : undefined;\n"
		"      },\n"
		"      set: function(_, prop, val) {\n"
		"        _store[String(prop)] = String(val);\n"
		"        return true;\n"
		"      },\n"
		"      deleteProperty: function(_, prop) {\n"
		"        delete _store[String(prop)];\n"
		"        return true;\n"
		"      }\n"
		"    });\n"
		"  }\n"
		"  if (!g.localStorage) g.localStorage = _makeStorage();\n"
		"  if (!g.sessionStorage) g.sessionStorage = _makeStorage();\n"
		"  if (!g.crypto) {\n"
		"    g.crypto = {\n"
		"      getRandomValues: function(typedArr) {\n"
		"        if (!typedArr || typeof typedArr.length !== 'number') return typedArr;\n"
		"        for (var i = 0; i < typedArr.length; i++) {\n"
		"          typedArr[i] = Math.floor(Math.random() * 256);\n"
		"        }\n"
		"        return typedArr;\n"
		"      },\n"
		"      randomUUID: function() {\n"
		"        return 'xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx'.replace(/[xy]/g, function(c) {\n"
		"          var r = (Math.random() * 16) | 0;\n"
		"          var v = c === 'x' ? r : ((r & 0x3) | 0x8);\n"
		"          return v.toString(16);\n"
		"        });\n"
		"      }\n"
		"    };\n"
		"  }\n"
		"  if (!g.URLSearchParams) {\n"
		"    g.URLSearchParams = function(init) {\n"
		"      this._entries = [];\n"
		"      var s = '';\n"
		"      if (typeof init === 'string') {\n"
		"        s = init.charAt(0) === '?' ? init.slice(1) : init;\n"
		"      } else if (init && typeof init.toString === 'function') {\n"
		"        var str = init.toString();\n"
		"        s = str.charAt(0) === '?' ? str.slice(1) : str;\n"
		"      }\n"
		"      if (s) {\n"
		"        var parts = s.split('&');\n"
		"        for (var i = 0; i < parts.length; i++) {\n"
		"          if (!parts[i]) continue;\n"
		"          var eq = parts[i].indexOf('=');\n"
		"          var k = decodeURIComponent((eq >= 0 ? parts[i].slice(0, eq) : parts[i]).replace(/\\+/g, ' '));\n"
		"          var v = decodeURIComponent((eq >= 0 ? parts[i].slice(eq + 1) : '').replace(/\\+/g, ' '));\n"
		"          this._entries.push([k, v]);\n"
		"        }\n"
		"      }\n"
		"      this.get = function(k) { for (var i = 0; i < this._entries.length; i++) if (this._entries[i][0] === String(k)) return this._entries[i][1]; return null; };\n"
		"      this.getAll = function(k) { var out = []; for (var i = 0; i < this._entries.length; i++) if (this._entries[i][0] === String(k)) out.push(this._entries[i][1]); return out; };\n"
		"      this.has = function(k) { return this.get(k) !== null; };\n"
		"      this.set = function(k, v) { var key = String(k), val = String(v), found = false; for (var i = 0; i < this._entries.length; i++) { if (this._entries[i][0] === key) { if (!found) { this._entries[i][1] = val; found = true; } else { this._entries.splice(i, 1); i--; } } } if (!found) this._entries.push([key, val]); };\n"
		"      this.append = function(k, v) { this._entries.push([String(k), String(v)]); };\n"
		"      this.delete = function(k) { var key = String(k); for (var i = 0; i < this._entries.length; i++) if (this._entries[i][0] === key) { this._entries.splice(i, 1); i--; } };\n"
		"      this.toString = function() { var out = []; for (var i = 0; i < this._entries.length; i++) out.push(encodeURIComponent(this._entries[i][0]) + '=' + encodeURIComponent(this._entries[i][1])); return out.join('&'); };\n"
		"    };\n"
		"  }\n"
		"  if (!g.URL) {\n"
		"    g.URL = function(input, base) {\n"
		"      var raw = String(input || '');\n"
		"      if (base && raw.indexOf('://') < 0 && raw.indexOf('data:') !== 0 && raw.indexOf('blob:') !== 0) {\n"
		"        var bstr = String(base);\n"
		"        var slash = bstr.lastIndexOf('/');\n"
		"        var bdir = slash > 7 ? bstr.slice(0, slash + 1) : bstr + '/';\n"
		"        if (raw.charAt(0) === '/') {\n"
		"          var schemeIdx = bstr.indexOf('://');\n"
		"          var hostStart = schemeIdx >= 0 ? schemeIdx + 3 : 0;\n"
		"          var pathStart = bstr.indexOf('/', hostStart);\n"
		"          raw = (pathStart >= 0 ? bstr.slice(0, pathStart) : bstr) + raw;\n"
		"        } else {\n"
		"          raw = bdir + raw;\n"
		"        }\n"
		"      }\n"
		"      this.href = raw;\n"
		"      this.protocol = '';\n"
		"      this.host = '';\n"
		"      this.hostname = '';\n"
		"      this.port = '';\n"
		"      this.pathname = '/';\n"
		"      this.search = '';\n"
		"      this.hash = '';\n"
		"      this.origin = 'null';\n"
		"      var m = raw.match(/^([a-zA-Z][a-zA-Z0-9+.-]*:)\\/\\/([^\\/?#]+)([^?#]*)(\\?[^#]*)?(#.*)?$/);\n"
		"      if (m) {\n"
		"        this.protocol = m[1].toLowerCase();\n"
		"        this.host = m[2];\n"
		"        var c = m[2].indexOf(':');\n"
		"        this.hostname = c >= 0 ? m[2].slice(0, c) : m[2];\n"
		"        this.port = c >= 0 ? m[2].slice(c + 1) : '';\n"
		"        this.pathname = m[3] || '/';\n"
		"        this.search = m[4] || '';\n"
		"        this.hash = m[5] || '';\n"
		"        this.origin = this.protocol + '//' + this.host;\n"
		"      }\n"
		"      this.searchParams = new g.URLSearchParams(this.search);\n"
		"      this.toString = function() { return this.href; };\n"
		"    };\n"
		"  }\n"
		"  if (!g.AbortController) {\n"
		"    g.AbortController = function() {\n"
		"      this.signal = { aborted: false, reason: undefined, addEventListener: function() {}, removeEventListener: function() {}, dispatchEvent: function() { return false; } };\n"
		"      var sig = this.signal;\n"
		"      this.abort = function(r) { if (!sig.aborted) { sig.aborted = true; sig.reason = r; } };\n"
		"    };\n"
		"  }\n"
		"  if (!g.ResizeObserver) {\n"
		"    g.ResizeObserver = function() { this.observe = function() {}; this.unobserve = function() {}; this.disconnect = function() {}; };\n"
		"  }\n"
		"  if (!g.IntersectionObserver) {\n"
		"    g.IntersectionObserver = function() { this.observe = function() {}; this.unobserve = function() {}; this.disconnect = function() {}; this.takeRecords = function() { return []; }; };\n"
		"  }\n"
		"  if (!g.trustedTypes) {\n"
		"    g.trustedTypes = {\n"
		"      emptyHTML: '',\n"
		"      emptyScript: '',\n"
		"      createPolicy: function(name, rules) {\n"
		"        return {\n"
		"          name: String(name || 'default'),\n"
		"          createHTML: function(s) { return rules && rules.createHTML ? rules.createHTML(s) : String(s); },\n"
		"          createScript: function(s) { return rules && rules.createScript ? rules.createScript(s) : String(s); },\n"
		"          createScriptURL: function(s) { return rules && rules.createScriptURL ? rules.createScriptURL(s) : String(s); }\n"
		"        };\n"
		"      }\n"
		"    };\n"
		"  }\n"
		"  if (!g.getSelection) {\n"
		"    g.getSelection = function() {\n"
		"      return { rangeCount: 0, isCollapsed: true, removeAllRanges: function() {}, addRange: function() {}, toString: function() { return ''; } };\n"
		"    };\n"
		"  }\n"
		"  if (!g.history) {\n"
		"    g.history = {\n"
		"      length: 1,\n"
		"      state: null,\n"
		"      scrollRestoration: 'auto',\n"
		"      back: function() {},\n"
		"      forward: function() {},\n"
		"      go: function() {},\n"
		"      pushState: function(s, t, u) { this.state = s; if (u) g.location.href = String(u); },\n"
		"      replaceState: function(s, t, u) { this.state = s; if (u) g.location.href = String(u); }\n"
		"    };\n"
		"  }\n"
		"  if (!g.screen) {\n"
		"    g.screen = {\n"
		"      width: 1024, height: 768,\n"
		"      availWidth: 1024, availHeight: 768,\n"
		"      colorDepth: 24, pixelDepth: 24,\n"
		"      orientation: { type: 'landscape-primary', angle: 0 }\n"
		"    };\n"
		"  }\n"
		"  if (!g.performance) {\n"
		"    var _t0 = Date.now();\n"
		"    g.performance = {\n"
		"      timeOrigin: _t0,\n"
		"      now: function() { return Date.now() - _t0; },\n"
		"      mark: function() {},\n"
		"      measure: function() {},\n"
		"      clearMarks: function() {},\n"
		"      clearMeasures: function() {},\n"
		"      getEntries: function() { return []; },\n"
		"      getEntriesByType: function() { return []; },\n"
		"      getEntriesByName: function() { return []; },\n"
		"      timing: { navigationStart: _t0 }\n"
		"    };\n"
		"  }\n"
		"  if (!g.requestAnimationFrame) {\n"
		"    g.requestAnimationFrame = function(cb) {\n"
		"      if (typeof cb !== 'function') return 0;\n"
		"      return g.setTimeout(function() { cb(g.performance.now()); }, 16);\n"
		"    };\n"
		"  }\n"
		"  if (!g.cancelAnimationFrame) {\n"
		"    g.cancelAnimationFrame = function(id) { g.clearTimeout(id); };\n"
		"  }\n"
		"  if (!g.matchMedia) {\n"
		"    g.matchMedia = function(q) {\n"
		"      return {\n"
		"        matches: false,\n"
		"        media: String(q || ''),\n"
		"        onchange: null,\n"
		"        addListener: function() {},\n"
		"        removeListener: function() {},\n"
		"        addEventListener: function() {},\n"
		"        removeEventListener: function() {},\n"
		"        dispatchEvent: function() { return false; }\n"
		"      };\n"
		"    };\n"
		"  }\n"
		"  if (!g.getComputedStyle) {\n"
		"    g.getComputedStyle = function(el) {\n"
		"      var s = (el && el.style) ? el.style : {};\n"
		"      return new Proxy(s, {\n"
		"        get: function(t, p) {\n"
		"          if (p === 'getPropertyValue') return function(k) { return t[k] || ''; };\n"
		"          return (p in t) ? t[p] : '';\n"
		"        }\n"
		"      });\n"
		"    };\n"
		"  }\n"
		"  if (!g.Image) {\n"
		"    g.Image = function(w, h) {\n"
		"      var img = g.document.createElement('img');\n"
		"      if (w !== undefined) img.width = w;\n"
		"      if (h !== undefined) img.height = h;\n"
		"      return img;\n"
		"    };\n"
		"  }\n"
		"  var _winListeners = Object.create(null);\n"
		"  g._winListeners = _winListeners;\n"
		"  if (typeof g.addEventListener !== 'function') {\n"
		"    g.addEventListener = function(type, fn) {\n"
		"      if (typeof fn !== 'function') return;\n"
		"      var t = String(type || '');\n"
		"      if (!_winListeners[t]) _winListeners[t] = [];\n"
		"      if (_winListeners[t].indexOf(fn) < 0) _winListeners[t].push(fn);\n"
		"    };\n"
		"  }\n"
		"  if (typeof g.removeEventListener !== 'function') {\n"
		"    g.removeEventListener = function(type, fn) {\n"
		"      var list = _winListeners[String(type || '')];\n"
		"      if (!list) return;\n"
		"      var idx = list.indexOf(fn);\n"
		"      if (idx >= 0) list.splice(idx, 1);\n"
		"    };\n"
		"  }\n"
		"  if (typeof g.dispatchEvent !== 'function') {\n"
		"    g.dispatchEvent = function(ev) {\n"
		"      if (!ev || !ev.type) return false;\n"
		"      var list = _winListeners[String(ev.type)] || [];\n"
		"      for (var i = 0; i < list.length; i++) {\n"
		"        if (typeof list[i] === 'function') list[i].call(g, ev);\n"
		"      }\n"
		"      return true;\n"
		"    };\n"
		"  }\n"
		"  var doc = g.document;\n"
		"  if (doc) {\n"
		"    if (typeof doc.cookie !== 'string') doc.cookie = '';\n"
		"    if (typeof doc.referrer !== 'string') doc.referrer = '';\n"
		"    if (typeof doc.URL !== 'string') doc.URL = g.location.href;\n"
		"    if (typeof doc.documentURI !== 'string') doc.documentURI = g.location.href;\n"
		"    if (typeof doc.domain !== 'string') doc.domain = g.location.hostname;\n"
		"    if (typeof doc.title !== 'string') doc.title = '';\n"
		"    if (typeof doc.readyState !== 'string') doc.readyState = 'complete';\n"
		"    if (typeof doc.compatMode !== 'string') doc.compatMode = 'CSS1Compat';\n"
		"    if (typeof doc.characterSet !== 'string') doc.characterSet = 'UTF-8';\n"
		"    if (!doc.defaultView) doc.defaultView = g;\n"
		"    if (!doc.location) doc.location = g.location;\n"
		"    if (typeof doc.createEvent !== 'function') {\n"
		"      doc.createEvent = function(type) {\n"
		"        var ev = new g.Event(type || 'Event');\n"
		"        ev.initEvent = function(t, b, c) { ev.type = t; ev.bubbles = !!b; ev.cancelable = !!c; };\n"
		"        return ev;\n"
		"      };\n"
		"    }\n"
		"    if (typeof doc.createElementNS !== 'function') {\n"
		"      doc.createElementNS = function(ns, tag) {\n"
		"        var el = doc.createElement(tag || 'div');\n"
		"        if (el && ns && el.setAttribute) el.setAttribute('xmlns', String(ns));\n"
		"        return el;\n"
		"      };\n"
		"    }\n"
		"    if (typeof doc.hasFocus !== 'function') doc.hasFocus = function() { return true; };\n"
		"    if (typeof doc.write !== 'function') doc.write = function() {};\n"
		"    if (typeof doc.writeln !== 'function') doc.writeln = function() {};\n"
		"    if (!doc.forms) doc.forms = [];\n"
		"    if (!doc.images) doc.images = [];\n"
		"    if (!doc.links) doc.links = [];\n"
		"    if (!doc.scripts) doc.scripts = [];\n"
		"    if (!doc.styleSheets) doc.styleSheets = [];\n"
		"    var proto = Object.getPrototypeOf(doc);\n"
		"    if (proto) {\n"
		"      if (!Object.getOwnPropertyDescriptor(proto, 'style')) {\n"
		"        Object.defineProperty(proto, 'style', {\n"
		"          configurable: true,\n"
		"          get: function() {\n"
		"            if (!this._styleObj) {\n"
		"              var selfEl = this;\n"
		"              this._styleObj = new Proxy({}, {\n"
		"                get: function(t, k) {\n"
		"                  if (k === 'setProperty') return function(n, v) { var key = String(n).replace(/-([a-z])/g, function(_, c) { return c.toUpperCase(); }); t[key] = String(v); if (selfEl.setAttribute) selfEl.setAttribute('style', t.cssText || ''); };\n"
		"                  if (k === 'getPropertyValue') return function(n) { var key = String(n).replace(/-([a-z])/g, function(_, c) { return c.toUpperCase(); }); return t[key] || ''; };\n"
		"                  if (k === 'removeProperty') return function(n) { var key = String(n).replace(/-([a-z])/g, function(_, c) { return c.toUpperCase(); }); var old = t[key] || ''; delete t[key]; return old; };\n"
		"                  return t[k] || '';\n"
		"                },\n"
		"                set: function(t, k, v) {\n"
		"                  t[k] = String(v);\n"
		"                  if (k === 'cssText' && selfEl.setAttribute) {\n"
		"                    selfEl.setAttribute('style', String(v));\n"
		"                  } else if (selfEl.setAttribute) {\n"
		"                    var pairs = [];\n"
		"                    for (var prop in t) {\n"
		"                      if (prop !== 'cssText' && t[prop]) {\n"
		"                        var cssProp = prop.replace(/[A-Z]/g, function(m) { return '-' + m.toLowerCase(); });\n"
		"                        pairs.push(cssProp + ':' + t[prop]);\n"
		"                      }\n"
		"                    }\n"
		"                    var joined = pairs.join(';');\n"
		"                    t.cssText = joined;\n"
		"                    selfEl.setAttribute('style', joined);\n"
		"                  }\n"
		"                  return true;\n"
		"                }\n"
		"              });\n"
		"            }\n"
		"            return this._styleObj;\n"
		"          }\n"
		"        });\n"
		"      }\n"
		"      if (!Object.getOwnPropertyDescriptor(proto, 'dataset')) {\n"
		"        Object.defineProperty(proto, 'dataset', {\n"
		"          configurable: true,\n"
		"          get: function() {\n"
		"            var selfEl = this;\n"
		"            return new Proxy({}, {\n"
		"              get: function(_, k) {\n"
		"                var attr = 'data-' + String(k).replace(/[A-Z]/g, function(m) { return '-' + m.toLowerCase(); });\n"
		"                var v = selfEl.getAttribute ? selfEl.getAttribute(attr) : null;\n"
		"                return v === null ? undefined : v;\n"
		"              },\n"
		"              set: function(_, k, v) {\n"
		"                var attr = 'data-' + String(k).replace(/[A-Z]/g, function(m) { return '-' + m.toLowerCase(); });\n"
		"                if (selfEl.setAttribute) selfEl.setAttribute(attr, String(v));\n"
		"                return true;\n"
		"              }\n"
		"            });\n"
		"          }\n"
		"        });\n"
		"      }\n"
		"      if (!Object.getOwnPropertyDescriptor(proto, 'classList')) {\n"
		"        Object.defineProperty(proto, 'classList', {\n"
		"          configurable: true,\n"
		"          get: function() {\n"
		"            var selfEl = this;\n"
		"            function parts() {\n"
		"              var cn = (typeof selfEl.className === 'string') ? selfEl.className : '';\n"
		"              return cn ? cn.trim().split(/\\s+/) : [];\n"
		"            }\n"
		"            return {\n"
		"              add: function() {\n"
		"                var list = parts();\n"
		"                for (var i = 0; i < arguments.length; i++) {\n"
		"                  if (list.indexOf(arguments[i]) < 0) list.push(arguments[i]);\n"
		"                }\n"
		"                if (typeof selfEl.className === 'string') selfEl.className = list.join(' ');\n"
		"              },\n"
		"              remove: function() {\n"
		"                var list = parts();\n"
		"                for (var i = 0; i < arguments.length; i++) {\n"
		"                  var idx = list.indexOf(arguments[i]);\n"
		"                  if (idx >= 0) list.splice(idx, 1);\n"
		"                }\n"
		"                if (typeof selfEl.className === 'string') selfEl.className = list.join(' ');\n"
		"              },\n"
		"              toggle: function(cls, force) {\n"
		"                var has = this.contains(cls);\n"
		"                if (force === true || (!has && force !== false)) { this.add(cls); return true; }\n"
		"                this.remove(cls); return false;\n"
		"              },\n"
		"              contains: function(cls) { return parts().indexOf(cls) >= 0; },\n"
		"              item: function(i) { return parts()[i] || null; },\n"
		"              toString: function() { return (typeof selfEl.className === 'string') ? selfEl.className : ''; }\n"
		"            };\n"
		"          }\n"
		"        });\n"
		"      }\n"
		"      if (typeof proto.focus !== 'function') proto.focus = function() { doc.activeElement = this; };\n"
		"      if (typeof proto.blur !== 'function') proto.blur = function() { if (doc.activeElement === this) doc.activeElement = doc.body; };\n"
		"      if (typeof proto.click !== 'function') proto.click = function() { if (this.dispatchEvent) this.dispatchEvent('click'); };\n"
		"      if (typeof proto.getBoundingClientRect !== 'function') {\n"
		"        proto.getBoundingClientRect = function() {\n"
		"          return { x: 0, y: 0, top: 0, left: 0, right: 0, bottom: 0, width: 0, height: 0 };\n"
		"        };\n"
		"      }\n"
		"      if (typeof proto.contains !== 'function') {\n"
		"        proto.contains = function(other) {\n"
		"          var cur = other;\n"
		"          while (cur) { if (cur === this) return true; cur = cur.parentNode; }\n"
		"          return false;\n"
		"        };\n"
		"      }\n"
		"      if (typeof proto.matches !== 'function') {\n"
		"        proto.matches = function(sel) {\n"
		"          if (!sel || !this.tagName || this.nodeType !== 1) return false;\n"
		"          var s = String(sel).trim();\n"
		"          if (!s) return false;\n"
		"          if (s.indexOf(',') >= 0) {\n"
		"            var parts = s.split(',');\n"
		"            for (var i = 0; i < parts.length; i++) if (this.matches(parts[i])) return true;\n"
		"            return false;\n"
		"          }\n"
		"          if (s[0] === '#') return this.id === s.slice(1);\n"
		"          if (s[0] === '.') return this.classList.contains(s.slice(1));\n"
		"          return this.tagName.toLowerCase() === s.toLowerCase();\n"
		"        };\n"
		"      }\n"
		"      if (typeof proto.closest !== 'function') {\n"
		"        proto.closest = function(sel) {\n"
		"          var cur = this;\n"
		"          while (cur && cur.nodeType === 1) {\n"
		"            if (cur.matches && cur.matches(sel)) return cur;\n"
		"            cur = cur.parentNode;\n"
		"          }\n"
		"          return null;\n"
		"        };\n"
		"      }\n"
		"      if (!Object.getOwnPropertyDescriptor(proto, 'elements')) {\n"
		"        Object.defineProperty(proto, 'elements', {\n"
		"          configurable: true,\n"
		"          get: function() {\n"
		"            return this.querySelectorAll ? this.querySelectorAll('input,select,textarea,button') : [];\n"
		"          }\n"
		"        });\n"
		"      }\n"
		"      if (typeof proto.submit !== 'function') proto.submit = function() {};\n"
		"      if (typeof proto.reset !== 'function') proto.reset = function() {};\n"
		"    }\n"
		"  }\n"
		"})(globalThis);\n";
	const char *active_url = NULL;

	if (!ctx)
		return;

	JSValue global = JS_GetGlobalObject(ctx);
	JS_SetPropertyStr(ctx, global, "_bowNavigate",
		JS_NewCFunction(ctx, js_location_navigate, "_bowNavigate", 1));
	JS_SetPropertyStr(ctx, global, "clearTimeout",
		JS_NewCFunction(ctx, js_global_clear_timer, "clearTimeout", 1));
	JS_SetPropertyStr(ctx, global, "setInterval",
		JS_NewCFunction(ctx, js_global_set_interval, "setInterval", 2));
	JS_SetPropertyStr(ctx, global, "clearInterval",
		JS_NewCFunction(ctx, js_global_clear_timer, "clearInterval", 1));
	JS_FreeValue(ctx, global);

	JSValue res = JS_Eval(ctx, bootstrap_js, strlen(bootstrap_js), "<browser-env>", JS_EVAL_TYPE_GLOBAL);
	if (JS_IsException(res)) {
		dump_js_exception(ctx, "Browser Env Bootstrap Exception", res);
	}
	JS_FreeValue(ctx, res);

	if (web && web->active_html) {
		HTMLInfo hinfo = (HTMLInfo)web->active_html;
		active_url = hinfo->url ? hinfo->url : hinfo->burl;
	}
	qjs_sync_location(web, active_url);
}

static void qjs_proto_init(JSContext *ctx, JSRuntime *rt) {
#if defined(USE_QUICKJS_NG) || defined(QUICKJS_NG)
	JS_NewClassID(rt, &gl_ctx.js_class_id);
	JS_NewClassID(rt, &gl_ctx.observer_class_id);
	JS_NewClassID(rt, &gl_ctx.canvas_class_id);
	JS_NewClassID(rt, &gl_ctx.video_class_id);
#else
	JS_NewClassID(&gl_ctx.js_class_id);
	JS_NewClassID(&gl_ctx.observer_class_id);
	JS_NewClassID(&gl_ctx.canvas_class_id);
	JS_NewClassID(&gl_ctx.video_class_id);
#endif
	JS_NewClass(rt, gl_ctx.js_class_id, &js_dom_node_class);
	JS_NewClass(rt, gl_ctx.observer_class_id, &js_dom_obs_class);
	JS_NewClass(rt, gl_ctx.canvas_class_id, &js_dom_canvas_class);
	JS_NewClass(rt, gl_ctx.video_class_id, &js_dom_video_class);

	JSValue proto = JS_NewObject(ctx);

	/* Standard DOM Node/Element Properties */
	define_accessor(ctx, proto, "tagName", js_dom_get_tag_name, NULL);
	define_accessor(ctx, proto, "nodeName", js_dom_get_node_name, NULL);
	define_accessor(ctx, proto, "nodeType", js_dom_get_node_type, NULL);
	define_accessor(ctx, proto, "id", js_dom_get_id, js_dom_set_id);
	define_accessor(ctx, proto, "className", js_dom_get_class_name, js_dom_set_class_name);
	define_accessor(ctx, proto, "value", js_dom_get_value, js_dom_set_value);
	define_accessor(ctx, proto, "href", js_dom_get_href, js_dom_set_href);
	define_accessor(ctx, proto, "src", js_dom_get_src, js_dom_set_src);
	define_accessor(ctx, proto, "type", js_dom_get_type, js_dom_set_type);
	define_accessor(ctx, proto, "name", js_dom_get_name, js_dom_set_name);
	define_accessor(ctx, proto, "textContent", js_dom_get_text_content, js_dom_set_text_content);
	define_accessor(ctx, proto, "innerText", js_dom_get_text_content, js_dom_set_text_content);
	define_accessor(ctx, proto, "innerHTML", js_dom_get_inner_html, js_dom_set_inner_html);
	define_accessor(ctx, proto, "outerHTML", js_dom_get_outer_html, js_dom_set_outer_html);
	define_accessor(ctx, proto, "parentNode", js_dom_get_parent_node, NULL);
	define_accessor(ctx, proto, "parentElement", js_dom_get_parent_node, NULL);
	define_accessor(ctx, proto, "childNodes", js_dom_get_child_nodes, NULL);
	define_accessor(ctx, proto, "children", js_dom_get_children, NULL);
	define_accessor(ctx, proto, "firstChild", js_dom_get_first_child, NULL);
	define_accessor(ctx, proto, "lastChild", js_dom_get_last_child, NULL);
	define_accessor(ctx, proto, "nextSibling", js_dom_get_next_sibling, NULL);
	define_accessor(ctx, proto, "previousSibling", js_dom_get_previous_sibling, NULL);
	define_accessor(ctx, proto, "firstElementChild", js_dom_get_first_element_child, NULL);
	define_accessor(ctx, proto, "lastElementChild", js_dom_get_last_element_child, NULL);
	define_accessor(ctx, proto, "nextElementSibling", js_dom_get_next_element_sibling, NULL);
	define_accessor(ctx, proto, "previousElementSibling", js_dom_get_previous_element_sibling, NULL);
	define_accessor(ctx, proto, "length", js_dom_get_length, NULL);
	define_accessor(ctx, proto, "childElementCount", js_dom_get_child_element_count, NULL);
	define_accessor(ctx, proto, "onclick", js_dom_get_onclick, js_dom_set_onclick);

	/* Standard W3C Node Type Constants on Node prototype */
	JS_SetPropertyStr(ctx, proto, "ELEMENT_NODE", JS_NewInt32(ctx, 1));
	JS_SetPropertyStr(ctx, proto, "TEXT_NODE", JS_NewInt32(ctx, 3));
	JS_SetPropertyStr(ctx, proto, "COMMENT_NODE", JS_NewInt32(ctx, 8));
	JS_SetPropertyStr(ctx, proto, "DOCUMENT_NODE", JS_NewInt32(ctx, 9));

	/* DOM Mutation & Manipulation Methods */
	JS_SetPropertyStr(ctx, proto, "appendChild",
		JS_NewCFunction(ctx, js_dom_append_child, "appendChild", 1));
	JS_SetPropertyStr(ctx, proto, "insertBefore",
		JS_NewCFunction(ctx, js_dom_insert_before, "insertBefore", 2));
	JS_SetPropertyStr(ctx, proto, "removeChild",
		JS_NewCFunction(ctx, js_dom_remove_child, "removeChild", 1));
	JS_SetPropertyStr(ctx, proto, "replaceChild",
		JS_NewCFunction(ctx, js_dom_replace_child, "replaceChild", 2));
	JS_SetPropertyStr(ctx, proto, "remove",
		JS_NewCFunction(ctx, js_dom_remove, "remove", 0));
	JS_SetPropertyStr(ctx, proto, "cloneNode",
		JS_NewCFunction(ctx, js_dom_clone_node, "cloneNode", 1));
	JS_SetPropertyStr(ctx, proto, "hasChildNodes",
		JS_NewCFunction(ctx, js_dom_has_child_nodes, "hasChildNodes", 0));

	/* Attribute Methods */
	JS_SetPropertyStr(ctx, proto, "setAttribute",
		JS_NewCFunction(ctx, js_dom_set_attribute, "setAttribute", 2));
	JS_SetPropertyStr(ctx, proto, "getAttribute",
		JS_NewCFunction(ctx, js_dom_get_attribute, "getAttribute", 1));
	JS_SetPropertyStr(ctx, proto, "hasAttribute",
		JS_NewCFunction(ctx, js_dom_has_attribute, "hasAttribute", 1));
	JS_SetPropertyStr(ctx, proto, "removeAttribute",
		JS_NewCFunction(ctx, js_dom_remove_attribute, "removeAttribute", 1));

	/* Query Methods on Elements */
	JS_SetPropertyStr(ctx, proto, "querySelector",
		JS_NewCFunction(ctx, js_dom_query_selector, "querySelector", 1));
	JS_SetPropertyStr(ctx, proto, "querySelectorAll",
		JS_NewCFunction(ctx, js_dom_query_selector_all, "querySelectorAll", 1));
	JS_SetPropertyStr(ctx, proto, "getElementsByTagName",
		JS_NewCFunction(ctx, js_dom_get_elements_by_tag_name, "getElementsByTagName", 1));
	JS_SetPropertyStr(ctx, proto, "getElementsByClassName",
		JS_NewCFunction(ctx, js_dom_get_elements_by_class_name, "getElementsByClassName", 1));

	/* Event Methods */
	JS_DefinePropertyValueStr(ctx, proto, "addEventListener",
		JS_NewCFunction(ctx, js_dom_add_eventlistener, "addEventListener", 2),
		JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
	JS_DefinePropertyValueStr(ctx, proto, "removeEventListener",
		JS_NewCFunction(ctx, js_dom_remove_eventlistener, "removeEventListener", 2),
		JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
	JS_SetPropertyStr(ctx, proto, "dispatchEvent",
		JS_NewCFunction(ctx, js_dom_dispatch_event, "dispatchEvent", 1));

	JS_SetClassProto(ctx, gl_ctx.video_class_id, JS_DupValue(ctx, proto));
	JS_SetClassProto(ctx, gl_ctx.canvas_class_id, JS_DupValue(ctx, proto));
	JS_SetClassProto(ctx, gl_ctx.js_class_id, proto);
}

/*
 * document.write() / document.writeln()
 * Appends HTML text into the document body and schedules a repaint.
 * All arguments are coerced to string and concatenated.
 */
static JSValue js_document_write(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	bow_t web = (bow_t)JS_GetContextOpaque(ctx);
	size_t total = 0;
	int i;

	(void)this_val;

	for (i = 0; i < argc; i++) {
		size_t len = 0;
		const char *s = JS_ToCStringLen(ctx, &len, argv[i]);
		if (s) {
			total += len + 1;
			JS_FreeCString(ctx, s);
		}
	}

	if (total == 0)
		return JS_UNDEFINED;

	char *buf = (char *)malloc(total + 2);
	if (!buf)
		return JS_EXCEPTION;
	buf[0] = '\0';

	for (i = 0; i < argc; i++) {
		const char *s = JS_ToCString(ctx, argv[i]);
		if (s) {
			strcat(buf, s);
			JS_FreeCString(ctx, s);
		}
		if (i < argc - 1)
			strcat(buf, " ");
	}

	/* Find the body node in the live DOM and append parsed HTML */
	HtmlDom_t *body = NULL;
	if (gl_ctx.dom_root) {
		HtmlNodeList *bodies = dom_get_elements_by_tag_id(gl_ctx.dom_root, TAG_BODY);
		if (bodies && bodies->count > 0)
			body = bodies->items[0];
		if (bodies)
			dom_node_list_free(bodies);
	}
	if (!body)
		body = gl_ctx.dom_root;

	if (body) {
		HtmlDom_t *parsed = html_parse(buf);
		if (parsed) {
			HtmlDom_t *src = parsed;
			HtmlNodeList *pbodies = dom_get_elements_by_tag_id(parsed, TAG_BODY);
			if (pbodies && pbodies->count > 0)
				src = pbodies->items[0];
			if (pbodies)
				dom_node_list_free(pbodies);
			while (src->first_child) {
				HtmlDom_t *c = dom_remove_child(src, src->first_child);
				if (c)
					dom_append_child(body, c);
				else
					break;
			}
			dom_free(parsed);
		}
	}

	free(buf);

	/* Schedule repaint so visible output updates
	(skip during initial script pass before MLEndData) */
	if (!gl_ctx.in_initial_scripts && web && web->active_html
		&& !((HTMLInfo)web->active_html)->is_repainting)
		HTMLScheduleRepaintFromDOM((HTMLInfo)web->active_html);

	return JS_UNDEFINED;
}

static JSValue js_document_writeln(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
	JSValue r = js_document_write(ctx, this_val, argc, argv);
	if (!JS_IsException(r))
		JS_FreeValue(ctx, r);
	/* Append a line break */
	JSValue br = JS_NewString(ctx, "<br>");
	JSValue brs[1] = { br };
	r = js_document_write(ctx, this_val, 1, brs);
	JS_FreeValue(ctx, br);
	return r;
}

static void qjs_interfaces_set(JSContext *ctx, HtmlDom_t *root) {
	bow_t web = (bow_t)JS_GetContextOpaque(ctx);
	JSValue global = JS_GetGlobalObject(ctx);

	/* Document object backed by dom_root */
	JSValue doc_obj = create_js_dom_wrapper(ctx, root);
	define_accessor(ctx, doc_obj, "body", js_doc_get_body, NULL);
	define_accessor(ctx, doc_obj, "head", js_doc_get_head, NULL);
	define_accessor(ctx, doc_obj, "documentElement", js_doc_get_document_element, NULL);

	JS_SetPropertyStr(ctx, doc_obj, "getElementById",
		JS_NewCFunction(ctx, js_dom_get_element_by_id, "getElementById", 1));
	JS_SetPropertyStr(ctx, doc_obj, "getElementsByTagName",
		JS_NewCFunction(ctx, js_dom_get_elements_by_tag_name, "getElementsByTagName", 1));
	JS_SetPropertyStr(ctx, doc_obj, "getElementsByClassName",
		JS_NewCFunction(ctx, js_dom_get_elements_by_class_name, "getElementsByClassName", 1));
	JS_SetPropertyStr(ctx, doc_obj, "getElementsByName",
		JS_NewCFunction(ctx, js_dom_get_elements_by_name, "getElementsByName", 1));
	JS_SetPropertyStr(ctx, doc_obj, "querySelector",
		JS_NewCFunction(ctx, js_dom_query_selector, "querySelector", 1));
	JS_SetPropertyStr(ctx, doc_obj, "querySelectorAll",
		JS_NewCFunction(ctx, js_dom_query_selector_all, "querySelectorAll", 1));
	JS_SetPropertyStr(ctx, doc_obj, "createElement",
		JS_NewCFunction(ctx, js_dom_create_element, "createElement", 1));
	JS_SetPropertyStr(ctx, doc_obj, "createTextNode",
		JS_NewCFunction(ctx, js_dom_create_text_node, "createTextNode", 1));
	JS_SetPropertyStr(ctx, doc_obj, "createComment",
		JS_NewCFunction(ctx, js_dom_create_comment, "createComment", 1));
	JS_SetPropertyStr(ctx, doc_obj, "createDocumentFragment",
		JS_NewCFunction(ctx, js_dom_create_document_fragment, "createDocumentFragment", 0));

	/* document.write / document.writeln — real HTML injection */
	JS_SetPropertyStr(ctx, doc_obj, "write",
		JS_NewCFunction(ctx, js_document_write, "write", 1));
	JS_SetPropertyStr(ctx, doc_obj, "writeln",
		JS_NewCFunction(ctx, js_document_writeln, "writeln", 1));

	JS_SetPropertyStr(ctx, global, "document", doc_obj);
	JS_SetPropertyStr(ctx, global, "window", JS_DupValue(ctx, global));

	/* Event & CustomEvent constructors */
	JSValue event_ctor = JS_NewCFunction2(ctx, js_event_ctor, "Event", 2, JS_CFUNC_constructor, 0);
	JS_SetPropertyStr(ctx, global, "Event", JS_DupValue(ctx, event_ctor));
	JS_SetPropertyStr(ctx, global, "CustomEvent", event_ctor);

#ifndef USE_DEBUG
	/* Console hook to capture output into js_buf */
	JSValue console_obj = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, console_obj, "log",
		JS_NewCFunction(ctx, qjs_console_hook, "log", 1));
	JS_SetPropertyStr(ctx, console_obj, "warn",
		JS_NewCFunction(ctx, qjs_console_hook, "warn", 1));
	JS_SetPropertyStr(ctx, console_obj, "error",
		JS_NewCFunction(ctx, qjs_console_hook, "error", 1));
	JS_SetPropertyStr(ctx, console_obj, "info",
		JS_NewCFunction(ctx, qjs_console_hook, "info", 1));
	JS_SetPropertyStr(ctx, global, "console", console_obj);
#endif

	JS_SetPropertyStr(ctx, global, "fetch",
		JS_NewCFunction(ctx, js_global_fetch, "fetch", 1));

	JS_SetPropertyStr(ctx, global, "setTimeout",
		JS_NewCFunction(ctx, js_global_set_timeout, "setTimeout", 2));

	JSValue obs_proto = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, obs_proto, "observe",
		JS_NewCFunction(ctx, js_observer_observe, "observe", 2));

	JSValue obs_ctor = JS_NewCFunction2(ctx, js_mutation_observer_ctor,
		"MutationObserver", 1, JS_CFUNC_constructor, 0);
	JS_SetConstructor(ctx, obs_ctor, obs_proto);
	JS_SetPropertyStr(ctx, global, "MutationObserver", obs_ctor);

	JSValue extra_config = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, extra_config, "engine", JS_NewString(ctx, "Bow "BOW_VERSION"-"JS_NAME));
	JS_SetPropertyStr(ctx, global, "sysConfig", extra_config);
	gl_ctx.js_obs = obs_proto;

	JSValue bridge_obj = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, bridge_obj, "postMessage",
		JS_NewCFunction(ctx, js_bow_post_message, "postMessage", 2));
	JS_SetPropertyStr(ctx, global, "bow", bridge_obj);

	JS_FreeValue(ctx, global);
	qjs_install_browser_env(ctx, web);
}

/* Create QuickJS interpreter state */
bool qjs_init(bow_t web) {
	if (!web)
		return false;

	if (web->qjs && web->qjs->ctx)
		qjs_free(web);

	if (!web->qjs) {
		gl_ctx.web = web;
		web->qjs = &gl_ctx;
		if (!web->ats) {
			XInitThreads();
			XtToolkitThreadInitialize();
			XrmInitialize();
		}

		g_run_pipeline = true;
		pthread_t thread;
		pthread_mutex_init(&gl_ctx.task_mutex, NULL);
		pthread_create(&thread, NULL, js_async_pipeline, NULL);
		pthread_detach(thread);
	}

	web->qjs->rt = JS_NewRuntime();
	if (!web->qjs->rt) {
		g_run_pipeline = false;
		webview_debug("%s", "Failed to create "JS_NAME" runtime.");
		web->qjs = NULL;
		return false;
	}

	js_std_init_handlers(web->qjs->rt);
	JS_SetModuleLoaderFunc(web->qjs->rt, NULL, (JSModuleLoaderFunc *)&js_async_module_loader, NULL);

	web->qjs->ctx = JS_NewContext(web->qjs->rt);
	if (!web->qjs->ctx) {
		js_std_free_handlers(web->qjs->rt);
		JS_FreeRuntime(web->qjs->rt);
		web->qjs->rt = NULL;
		web->qjs = NULL;
		g_run_pipeline = false;
		webview_debug("%s", "Failed to create "JS_NAME" context.");
		return false;
	}

	JS_Canvas *cctx = js_mallocz(web->qjs->ctx, sizeof(JS_Canvas));
	if (!cctx) {
		js_std_free_handlers(web->qjs->rt);
		JS_FreeContext(web->qjs->ctx);
		JS_FreeRuntime(web->qjs->rt);
		web->qjs->rt = NULL;
		web->qjs = NULL;
		g_run_pipeline = false;
		webview_debug("%s", "Failed to create `JS_Canvas` context.");
		return false;
	}

	if (gl_ctx.canvas) {
		js_free(web->qjs->ctx, gl_ctx.canvas);
	}

	gl_ctx.canvas = cctx;
	js_init_module_std(web->qjs->ctx, "std");
	js_init_module_os(web->qjs->ctx, "os");
	js_std_add_helpers(web->qjs->ctx, 0, NULL);

	/* Add `bow_t` instance */
	JS_SetContextOpaque(web->qjs->ctx, web);
	web->qjs->js_obs = JS_UNDEFINED;
	web->qjs->js_this = JS_NewObject(web->qjs->ctx);
	if (JS_IsException(web->qjs->js_this)) {
		js_std_free_handlers(web->qjs->rt);
		JS_FreeContext(web->qjs->ctx);
		JS_FreeRuntime(web->qjs->rt);
		js_free(web->qjs->ctx, gl_ctx.canvas);
		gl_ctx.canvas = NULL;
		web->qjs->rt = NULL;
		web->qjs->ctx = NULL;
		web->qjs = NULL;
		g_run_pipeline = false;
		return false;
	}

	if (gl_ctx.dom_root) {
		js_free_dom(gl_ctx.dom_root);
	}
	gl_ctx.dom_root = dom_create_element("body");
	qjs_proto_init(web->qjs->ctx, web->qjs->rt);
	qjs_interfaces_set(web->qjs->ctx, gl_ctx.dom_root);
	return true;
}

bool qjs_hook(bow_t web, JSValue this, void *func, const char *name, int args) {
	JSValue v_func = JS_NewCFunction(web->qjs->ctx, (JSCFunction *)func, name, args);
	if (JS_IsException(v_func)
		|| JS_SetPropertyStr(web->qjs->ctx, this, name, v_func) < 0) {
		JS_FreeValue(web->qjs->ctx, v_func);
		return false;
	}

	return true;
}

bool qjs_hook_set(bow_t web, JSValue this, const char *namespace) {
	JSValue gl = JS_GetGlobalObject(web->qjs->ctx);
	bool status = true;
	if (JS_SetPropertyStr(web->qjs->ctx, gl, namespace, this) < 0)
		status = false;

	JS_FreeValue(web->qjs->ctx, gl);
	return status;
}

FORCEINLINE bool qjs_func(bow_t web, void *func, const char *name, int args) {
	return qjs_hook(web, web->qjs->js_this, func, name, args);
}

FORCEINLINE bool qjs_func_set(bow_t web, const char *namespace) {
	bool r = qjs_hook_set(web, web->qjs->js_this, namespace);
	web->qjs->js_this = JS_UNDEFINED;
	return r;
}

static const char *strip_file_url_prefix(const char *u) {
	if (!u)
		return NULL;
	if (strncmp(u, "file://", 7) == 0) {
		u += 7;
		/* Strip optional host (e.g. "localhost") before the leading '/' */
		if (strncmp(u, "localhost/", 10) == 0)
			u += 9; /* keep leading '/' */
	} else if (strncmp(u, "file:", 5) == 0) {
		u += 5;
	}
	return u;
}

static void resolve_script_path(bow_t web, const char *src, char *out, size_t out_sz) {
	const char *burl = NULL;
	const char *p, *slash;
	size_t dir_len;

	if (!src || !out || out_sz == 0)
		return;

	src = strip_file_url_prefix(src);

	/* Absolute filesystem path or remote URL — use directly */
	if (*src == '/' || strstr(src, "://") != NULL) {
		snprintf(out, out_sz, "%s", src);
		return;
	}

	/* Extract directory from active document base URL */
	if (web && web->active_html)
		burl = ((HTMLInfo)web->active_html)->burl;

	p = strip_file_url_prefix(burl);
	if (p) {
		slash = strrchr(p, '/');
		if (slash != NULL) {
			dir_len = (size_t)(slash - p + 1);
			if (dir_len + strlen(src) + 1 < out_sz) {
				memcpy(out, p, dir_len);
				snprintf(out + dir_len, out_sz - dir_len, "%s", src);
				return;
			}
		}
	}

	snprintf(out, out_sz, "%s", src);
}

FORCEINLINE char *qjs_get_file(const char *path_url) {
	if (!path_url || strlen(path_url) == 0)
		return NULL;

	char f[PATH_MAX] = {0};
	resolve_script_path(gl_ctx.web, path_url, f, PATH_MAX);
	return (strncmp(path_url, "http", 4) == 0) ? qjs_fetchfile(path_url) : qjs_readfile(f);
}

HtmlDom_t *qjs_parse(bow_t web, const char *html) {
	const char *active_url = NULL;

	if (!web || !html)
		return NULL;

	if (!web->qjs || !web->qjs->ctx) {
		if (!qjs_init(web))
			return NULL;
	}

	HtmlDom_t *parsed = html_parse(html);
	if (!parsed)
		return NULL;

	/* Replace previous DOM root cleanly instead of nesting a NODE_DOCUMENT inside <body> */
	if (web->qjs->dom_root) {
		js_free_dom(web->qjs->dom_root);
	}
	web->qjs->dom_root = parsed;

	/* Re-bind document wrapper to the newly parsed DOM root */
	JSValue global = JS_GetGlobalObject(web->qjs->ctx);
	JSValue doc_obj = JS_GetPropertyStr(web->qjs->ctx, global, "document");
	if (JS_IsObject(doc_obj)) {
		JS_SetOpaque(doc_obj, parsed);
	}
	JS_FreeValue(web->qjs->ctx, doc_obj);
	JS_FreeValue(web->qjs->ctx, global);

	if (web->active_html) {
		HTMLInfo hinfo = (HTMLInfo)web->active_html;
		active_url = hinfo->url ? hinfo->url : hinfo->burl;
	}
	qjs_sync_location(web, active_url);

	if (web->js_data && web->js_data != (void *)html) {
		free(web->js_data);
	}
	web->js_data = strdup(html);

	return parsed;
}

static void execute_script_blocks(JSContext *ctx, HtmlDom_t *n) {
	if (!ctx || !n)
		return;

	HtmlNodeList *scripts = dom_get_elements_by_tag_id(n, TAG_SCRIPT);
	if (!scripts)
		return;

	size_t i;
	for (i = 0; i < scripts->count; i++) {
		HtmlDom_t *script_elem = scripts->items[i];
		const char *type_attr = dom_get_attr(script_elem, "type");
		const char *src_attr = dom_get_attr(script_elem, "src");
		bool is_mod = (type_attr && strcasecmp(type_attr, "module") == 0);

		/* Skip non-JS script types like application/ld+json */
		if (type_attr && !is_mod &&
			strcasecmp(type_attr, "text/javascript") != 0 &&
			strcasecmp(type_attr, "application/javascript") != 0 &&
			strcasecmp(type_attr, "application/ecmascript") != 0 &&
			strcasecmp(type_attr, "text/ecmascript") != 0) {
			continue;
		}

		if (src_attr && *src_attr) {
			char *ext_code = qjs_get_file(src_attr);
			if (ext_code) {
				run_javascript(ctx, ext_code, is_mod || qjs_is_module(src_attr));
				free(ext_code);
			}
		} else {
			char *inline_code = dom_get_raw_content(script_elem);
			if (inline_code && *inline_code) {
				run_javascript(ctx, inline_code, is_mod);
			}
			free(inline_code);
		}
	}

	dom_node_list_free(scripts);
}

bool qjs_is_module(const char *filepath) {
	size_t len = filepath ? strlen(filepath) : 0;
	bool is_mod = false;
	if (len == 0 || len <= 3)
		return is_mod;

	if (len >= 4 && strcmp(&filepath[len - 4], ".mjs") == 0)
		is_mod = true;

	return is_mod;
}

FORCEINLINE void qjs_run_script(bow_t web, HtmlDom_t *parsed, const char *js, bool is_module) {
	if (!web || !web->qjs || !web->qjs->ctx)
		return;

	if (!parsed && js) {
		run_javascript(web->qjs->ctx, js, is_module);
	} else if (parsed) {
		execute_script_blocks(web->qjs->ctx, parsed);
	}
}

/* Destroy QuickJS interpreter state */
void qjs_free(bow_t web) {
	if (!web || !web->qjs || !web->qjs->ctx)
		return;

	js_free_dom(web->qjs->dom_root);
	web->qjs->dom_root = NULL;

	qjs_free_timers(web->qjs->ctx);
	qjs_break_global_cycles(web->qjs->ctx);
	if (!JS_IsUndefined(web->qjs->js_obs)) {
		JS_FreeValue(web->qjs->ctx, web->qjs->js_obs);
		web->qjs->js_obs = JS_UNDEFINED;
	}

	if (!JS_IsUndefined(web->qjs->js_this)) {
		JS_FreeValue(web->qjs->ctx, web->qjs->js_this);
		web->qjs->js_this = JS_UNDEFINED;
	}

	js_std_free_handlers(web->qjs->rt);
	JS_FreeContext(web->qjs->ctx);
	JS_RunGC(web->qjs->rt);
	JS_FreeRuntime(web->qjs->rt);
	web->qjs->ctx = NULL;
	web->qjs->rt = NULL;
}

void qjs_exec(bow_t web, ats_str script, bool is_file) {
	if (!qjs_init(web))
		return;

	ats_str file = is_file ? qjs_get_file(script) : script;
	if (file) {
		int r = 0;
		bool is_mod = is_file && qjs_is_module(script);
		JSValue result = JS_Eval(web->qjs->ctx, file, strlen(file),
			is_file ? script : "<input>",
			is_mod ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL);
#if defined(USE_QUICKJS_NG) || defined(QUICKJS_NG)
		r = js_std_loop(web->qjs->ctx);
#else
		js_std_loop(web->qjs->ctx);
#endif
		if (JS_IsException(result) || r) {
			js_std_dump_error(web->qjs->ctx);
		}
#ifdef USE_DEBUG
		JSMemoryUsage stats;
		JS_ComputeMemoryUsage(web->qjs->rt, &stats);
		JS_DumpMemoryUsage(stdout, &stats, web->qjs->rt);
#endif
		if (is_file)
			free(file);
		JS_FreeValue(web->qjs->ctx, result);
	}

	qjs_free(web);
}
