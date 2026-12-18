/*
 * form.c
 *
 * libhtml5 - HTML->X renderer
 */

#include "../../../src/athenaP.h"

#include "html.h"
#include "WWW.h"

typedef struct InputStateP InputState;
typedef struct FormStateP FormState;
typedef struct FieldsetStateP FieldsetState;
typedef struct IndicatorStateP IndicatorState;
typedef struct RadioStateP RadioState;
typedef struct OptionStateP OptionState;

struct OptionStateP {
	char *value;
	bool   selected;
	char *text;
	Widget sme;
};

typedef enum {
	INPUT_TEXT,
	INPUT_PASSWORD,
	INPUT_CHECKBOX,
	INPUT_RADIO,
	INPUT_SUBMIT,
	INPUT_RESET,
	INPUT_RANGE,
	INPUT_AUDIO,
	INPUT_FILE,
	INPUT_SCRIBBLE,
	INPUT_HIDDEN,
	INPUT_IMAGE,
	INPUT_TEXTAREA,
	INPUT_SELECT,
	INPUT_BUTTON
} InputType;

struct InputStateP {
  /* generic stuff */
	InputType   id;
	Widget      w;                    /* the widget */
	MLElement   p;                    /* input tag */
	FormState *fs;
	HTMLBox     box;
	char *name;

	/* for image input */
	HTMLInline  img;

	/* select stuff */
	bool        multi;                /* multi-select? */
	GList       oplist;
	BowTimeOut iot;
	int         x, y, button;         /* coordinates if image clicked */
};

struct FieldsetStateP {
	MLElement p;
	HTMLBox   start_box;
	HTMLBox   end_box;
	HTMLBox   legend_start;
	HTMLBox   legend_end;
	HTMLEnv   first_legend_env;
	bool      has_legend;
	bool      disabled;
};

typedef enum {
	INDICATOR_PROGRESS,
	INDICATOR_METER
} IndicatorKind;

struct IndicatorStateP {
	IndicatorKind kind;
	double        fraction;           /* clamped 0.0 .. 1.0 */
	bool          indeterminate;      /* true when <progress> lacks value attr */
	int           zone;               /* 0=green (optimal), 1=yellow (suboptimal), 2=red */
};

struct FormStateP {
	MLElement p;                      /* form tag info */
	GList     rslist;                 /* radio list */
	GList     islist;
	GList     oplist;                 /* building option list */
	HTMLInfo  li;
	char *action;
};

/*
 *
 * Private function prototypes
 *
 */

static InputState *CreateInputState(FormState *, MLElement, InputType);
static HTMLBox CreateInputBox(HTMLInfo, HTMLEnv, InputState *, unsigned int, unsigned int);

static void DestroyInput(HTMLInfo, HTMLBox);
static void CreateHidden(FormState *, HTMLEnv, MLElement);
static void CreateText(FormState *, HTMLEnv, MLElement, InputType);
static void CreateCheckbox(FormState *, HTMLEnv, MLElement);
static void CreateRadio(FormState *, HTMLEnv, MLElement);
static void CreateImage(FormState *, HTMLEnv, MLElement);
static void CreateCommand(FormState *, HTMLEnv, MLElement, InputType);

static char *NameValueToURLEncoded(MemPool, char **, char **, int);

static void MakeSelectWidget(HTMLInfo, FormState *, HTMLEnv);
static char *GetAsciiText(Widget);
static XFontStruct *GetFont(Widget);
static void SetupInput(HTMLInfo, HTMLBox);

static bool FormImageSelectCallback(void *, int, int, char *);
bool FormImageMotionCallback(void *, int, int);

static void SubmitCallback(Widget, XtPointer, XtPointer);
static void HandleSubmit(HTMLInfo, FormState *, InputState *, char *);

static FormState *HTMLCreateFormState(HTMLInfo li, HTMLEnv env, MLElement p, char *type) {
	FormState *fs = (FormState *)MPCGet(li->mp, sizeof(FormState));
	fs->p = p;
	fs->li = li;
	fs->islist = GListCreateX(li->mp);
	fs->rslist = GListCreateX(li->mp);
	if (type)
		fs->action = MLFindAttribute(p, type);

	if (env != NULL)
		env->closure = fs;
	return fs;
}

/*
 * IsControlDisabled
 * Checks whether the control itself has `disabled` or is a descendant of a
 * `<fieldset disabled>` (excluding descendants of that fieldset's first `<legend>`).
 */
static bool IsControlDisabled(HTMLEnv env, MLElement p) {
	HTMLEnv cur;
	HTMLEnv legend_env = NULL;

	if (p != NULL && MLFindAttribute(p, "disabled") != NULL)
		return true;

	for (cur = env; cur != NULL; cur = cur->penv) {
		HTMLTagID tid = HTMLTagToID(cur->tag);
		if (tid == TAG_LEGEND && legend_env == NULL) {
			legend_env = cur;
		} else if (tid == TAG_FIELDSET) {
			FieldsetState *fss = (FieldsetState *)cur->closure;
			if (fss != NULL && fss->disabled) {
				/* HTML5 spec: controls inside the first <legend> of a disabled
				 * <fieldset> are NOT disabled by that fieldset. */
				if (legend_env != NULL && fss->first_legend_env == legend_env) {
					legend_env = NULL;
					continue;
				}
				return true;
			}
			legend_env = NULL;
		}
		if (tid == TAG_DOCUMENT)
			break;
	}

	return false;
}

/*
 * ResolveFormState
 * Looks up an enclosing <form> environment (or <document> fallback for
 * standalone radio/form controls outside <form>) so inputs share state
 * properly without crashing when placed outside a <form> tag.
 */
static FormState *ResolveFormState(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLEnv fenv;
	FormState *fs;

	/* First check if we are inside an explicit <form> */
	fenv = HTMLGetIDEnv(env, TAG_FORM);
	if (fenv != NULL) {
		fs = (FormState *)fenv->closure;
		if (!fs)
			fs = HTMLCreateFormState(li, env, p, "action");
		return fs;
	}

	/* Outside <form>: attach a shared fallback FormState to TAG_DOCUMENT
	 * so standalone radio buttons with the same name can group together
	 * and controls have a valid FormState lifecycle. */
	fenv = HTMLGetIDEnv(env, TAG_DOCUMENT);
	if (fenv != NULL) {
		fs = (FormState *)fenv->closure;
		if (!fs)
			fs = HTMLCreateFormState(li, fenv, p, NULL);
		return fs;
	}

	return NULL;
}

/*
 * Fieldset & Legend Rendering
 */
static void RenderFieldsetStart(HTMLInfo li, HTMLBox box, Region r) {
	(void)li;
	(void)box;
	(void)r;
}

static void RenderFieldsetEnd(HTMLInfo li, HTMLBox box, Region r) {
	FieldsetState *fss = (FieldsetState *)box->closure;
	int x1, y1, x2, y2;
	int gap_x1 = -1, gap_x2 = -1;

	(void)r;
	if (fss == NULL || fss->start_box == NULL || fss->end_box == NULL)
		return;
	if (li == NULL || li->dpy == NULL || li->win == None || li->gc == NULL)
		return;

	x1 = li->lmargin;
	x2 = (int)li->maxwidth - li->rmargin;
	if (x2 <= x1 + 4)
		return;

	y1 = fss->start_box->y + (int)(fss->start_box->height / 2);
	y2 = fss->end_box->y + (int)(fss->end_box->height / 2);
	if (y2 <= y1 + 4)
		return;

	if (fss->has_legend && fss->legend_start != NULL && fss->legend_end != NULL) {
		gap_x1 = fss->legend_start->x - 4;
		gap_x2 = fss->legend_end->x + (int)fss->legend_end->width + 4;
		if (gap_x1 < x1 + 6) gap_x1 = x1 + 6;
		if (gap_x2 > x2 - 6) gap_x2 = x2 - 6;
	}

	XSetForeground(li->dpy, li->gc, li->fg);

	/* Top border (split around first <legend> if present) */
	if (gap_x1 > x1 && gap_x2 > gap_x1) {
		XDrawLine(li->dpy, li->win, li->gc, x1, y1, gap_x1, y1);
		XDrawLine(li->dpy, li->win, li->gc, gap_x2, y1, x2, y1);
	} else {
		XDrawLine(li->dpy, li->win, li->gc, x1, y1, x2, y1);
	}

	/* Left, right, and bottom borders */
	XDrawLine(li->dpy, li->win, li->gc, x1, y1, x1, y2);
	XDrawLine(li->dpy, li->win, li->gc, x2, y1, x2, y2);
	XDrawLine(li->dpy, li->win, li->gc, x1, y2, x2, y2);
}

void HTMLFieldsetBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	FieldsetState *fss;
	HTMLBox box;

	env->ff = HTMLResolveAlignment(li, env, p, env->ff);
	HTMLAddLineBreak(li, env);

	fss = (FieldsetState *)MPCGet(li->mp, sizeof(FieldsetState));
	fss->p = p;
	fss->disabled = (p != NULL && MLFindAttribute(p, "disabled") != NULL);
	env->closure = fss;

	box = HTMLCreateBox(li, env);
	box->width = 8;
	box->height = 10;
	box->baseline = 10;
	box->render = RenderFieldsetStart;
	box->closure = fss;
	fss->start_box = box;

	HTMLEnvAddBox(li, env, box);
}

void HTMLFieldsetEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	FieldsetState *fss = (FieldsetState *)env->closure;
	HTMLBox box;

	(void)p;
	HTMLAddLineBreak(li, env);

	if (fss != NULL) {
		box = HTMLCreateBox(li, env);
		box->width = 2;
		box->height = 8;
		box->baseline = 8;
		box->render = RenderFieldsetEnd;
		box->closure = fss;
		fss->end_box = box;

		HTMLEnvAddBox(li, env, box);
	}

	HTMLAddLineBreak(li, env);
}

void HTMLLegendBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLEnv fsenv;
	FieldsetState *fss = NULL;
	HTMLBox marker;

	(void)p;
	fsenv = HTMLGetIDEnv(env, TAG_FIELDSET);
	if (fsenv != NULL)
		fss = (FieldsetState *)fsenv->closure;

	/* Bold legend text slightly to distinguish group caption */
	HTMLAddFontWeight(env->fi);

	if (fss != NULL && !fss->has_legend) {
		fss->has_legend = true;
		fss->first_legend_env = env;

		marker = HTMLCreateBox(li, env);
		marker->width = 4;
		marker->height = 2;
		marker->render = RenderFieldsetStart;
		fss->legend_start = marker;
		HTMLEnvAddBox(li, env, marker);
	} else {
		HTMLAddLineBreak(li, env);
	}
}

void HTMLLegendEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLEnv fsenv;
	FieldsetState *fss = NULL;
	HTMLBox marker;

	(void)p;
	fsenv = HTMLGetIDEnv(env, TAG_FIELDSET);
	if (fsenv != NULL)
		fss = (FieldsetState *)fsenv->closure;

	if (fss != NULL && fss->first_legend_env == env) {
		marker = HTMLCreateBox(li, env);
		marker->width = 4;
		marker->height = 2;
		marker->render = RenderFieldsetStart;
		fss->legend_end = marker;
		HTMLEnvAddBox(li, env, marker);
	}

	HTMLAddLineBreak(li, env);
}

/*
 * <progress> and <meter> Indicator Bars
 */
static bool ParseDoubleAttr(MLElement p, const char *name, double *out) {
	char *s;
	char *endptr;

	if (p == NULL || (s = MLFindAttribute(p, (char *)name)) == NULL)
		return false;

	*out = strtod(s, &endptr);
	return (endptr != s);
}

static void RenderIndicator(HTMLInfo li, HTMLBox box, Region r) {
	IndicatorState *is = (IndicatorState *)box->closure;
	int x, y, w, h;
	int inner_x, inner_y, inner_w, inner_h;
	int fill_w;
	Pixel track_bg, fill_fg;
	const char *fill_name;

	(void)r;
	if (is == NULL || li == NULL || li->dpy == NULL || li->win == None || li->gc == NULL)
		return;

	/* Inset slightly inside the HTMLBox to leave clean horizontal breathing room */
	x = box->x + 2;
	y = box->y + 2;
	w = (int)box->width - 4;
	h = (int)box->height - 4;
	if (w < 8 || h < 6)
		return;

	/* Resolve track background color */
	if (GUIGetNamedColor(li->wd, "#e0e0e0", &track_bg) != 0)
		track_bg = li->bg;

	/* Resolve fill color according to indicator type and HTML5 meter optimum zone */
	if (is->kind == INDICATOR_PROGRESS) {
		fill_name = "#2b7de9";
	} else if (is->zone == 0) {
		fill_name = "#2e9e44"; /* optimal: green */
	} else if (is->zone == 1) {
		fill_name = "#e0a800"; /* suboptimal: amber/yellow */
	} else {
		fill_name = "#d93025"; /* critical: red */
	}

	if (GUIGetNamedColor(li->wd, (char *)fill_name, &fill_fg) != 0)
		fill_fg = li->fg;

	/* Draw track background */
	XSetForeground(li->dpy, li->gc, track_bg);
	XFillRectangle(li->dpy, li->win, li->gc, x, y, (unsigned int)w, (unsigned int)h);

	/* Draw filled indicator bar */
	inner_x = x + 1;
	inner_y = y + 1;
	inner_w = w - 2;
	inner_h = h - 2;

	if (inner_w > 0 && inner_h > 0) {
		XSetForeground(li->dpy, li->gc, fill_fg);
		if (is->kind == INDICATOR_PROGRESS && is->indeterminate) {
			/* Indeterminate <progress>: centered 35% pulse segment */
			fill_w = inner_w / 3;
			if (fill_w < 6) fill_w = 6;
			if (fill_w > inner_w) fill_w = inner_w;
			XFillRectangle(li->dpy, li->win, li->gc,
				inner_x + (inner_w - fill_w) / 2, inner_y,
				(unsigned int)fill_w, (unsigned int)inner_h);
		} else {
			fill_w = (int)(inner_w * is->fraction + 0.5);
			if (fill_w > inner_w) fill_w = inner_w;
			if (fill_w > 0) {
				XFillRectangle(li->dpy, li->win, li->gc,
					inner_x, inner_y,
					(unsigned int)fill_w, (unsigned int)inner_h);
			}
		}
	}

	/* Draw 1px border outline */
	XSetForeground(li->dpy, li->gc, li->fg);
	XSetLineAttributes(li->dpy, li->gc, 1, LineSolid, CapButt, JoinMiter);
	XDrawRectangle(li->dpy, li->win, li->gc, x, y,
		(unsigned int)(w - 1), (unsigned int)(h - 1));
}

static void CreateIndicatorBox(HTMLInfo li, HTMLEnv env, IndicatorState *is) {
	HTMLBox box;
	XFontStruct *font;
	unsigned int width = 160;
	unsigned int height = 16;

	font = HTMLGetFont(li, env);
	if (font != NULL) {
		height = (unsigned int)(font->ascent + font->descent + 2);
		if (height < 14) height = 14;
	}

	box = HTMLCreateBox(li, env);
	box->width = width + 4;
	box->height = height + 4;
	box->baseline = (int)(height + 2);
	box->render = RenderIndicator;
	box->closure = is;

	HTMLEnvAddBox(li, env, box);
}

void HTMLProgressBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	IndicatorState *is;
	double val = 0.0, max_val = 1.0;
	bool has_val, has_max;

	env->is_inline = true;

	is = (IndicatorState *)MPCGet(li->mp, sizeof(IndicatorState));
	is->kind = INDICATOR_PROGRESS;

	has_val = ParseDoubleAttr(p, "value", &val);
	has_max = ParseDoubleAttr(p, "max", &max_val);

	if (!has_max || max_val <= 0.0)
		max_val = 1.0;

	if (!has_val) {
		is->indeterminate = true;
		is->fraction = 0.0;
	} else {
		is->indeterminate = false;
		if (val < 0.0) val = 0.0;
		if (val > max_val) val = max_val;
		is->fraction = val / max_val;
	}

	CreateIndicatorBox(li, env, is);
}

void HTMLProgressEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	(void)li;
	(void)env;
	(void)p;
}

void HTMLMeterBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	IndicatorState *is;
	double val = 0.0, min_val = 0.0, max_val = 1.0;
	double low_val, high_val, opt_val;
	bool has_low, has_high, has_opt;

	env->is_inline = true;

	is = (IndicatorState *)MPCGet(li->mp, sizeof(IndicatorState));
	is->kind = INDICATOR_METER;

	ParseDoubleAttr(p, "min", &min_val);
	if (!ParseDoubleAttr(p, "max", &max_val))
		max_val = 1.0;
	if (max_val < min_val)
		max_val = min_val;

	if (!ParseDoubleAttr(p, "value", &val))
		val = 0.0;
	if (val < min_val) val = min_val;
	if (val > max_val) val = max_val;

	if (max_val > min_val)
		is->fraction = (val - min_val) / (max_val - min_val);
	else
		is->fraction = 0.0;

	has_low = ParseDoubleAttr(p, "low", &low_val);
	if (!has_low || low_val < min_val) low_val = min_val;
	if (low_val > max_val) low_val = max_val;

	has_high = ParseDoubleAttr(p, "high", &high_val);
	if (!has_high || high_val > max_val) high_val = max_val;
	if (high_val < low_val) high_val = low_val;

	has_opt = ParseDoubleAttr(p, "optimum", &opt_val);
	if (!has_opt)
		opt_val = (min_val + max_val) * 0.5;
	if (opt_val < min_val) opt_val = min_val;
	if (opt_val > max_val) opt_val = max_val;

	/* HTML5 meter region rules:
	 * zone 0 = green (good), zone 1 = yellow (suboptimal), zone 2 = red (bad) */
	if (has_low && has_high) {
		if (opt_val < low_val) {
			/* Lower values are optimal */
			if (val <= low_val) is->zone = 0;
			else if (val <= high_val) is->zone = 1;
			else is->zone = 2;
		} else if (opt_val > high_val) {
			/* Higher values are optimal */
			if (val >= high_val) is->zone = 0;
			else if (val >= low_val) is->zone = 1;
			else is->zone = 2;
		} else {
			/* Middle [low, high] range is optimal */
			if (val >= low_val && val <= high_val) is->zone = 0;
			else is->zone = 1;
		}
	} else if (has_low) {
		if (opt_val < low_val)
			is->zone = (val <= low_val) ? 0 : 1;
		else
			is->zone = (val >= low_val) ? 0 : 1;
	} else if (has_high) {
		if (opt_val > high_val)
			is->zone = (val >= high_val) ? 0 : 1;
		else
			is->zone = (val <= high_val) ? 0 : 1;
	} else {
		is->zone = 0;
	}

	CreateIndicatorBox(li, env, is);
}

void HTMLMeterEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	(void)li;
	(void)env;
	(void)p;
}

/*
 * Functions
 */
static XFontStruct *GetFont(Widget w) {
	XFontStruct *font;
	XtVaGetValues(w, XtNfont, &font, NULL);
	return(font);
}

static char *GetAsciiText(Widget w) {
	char *s;

	XtVaGetValues(w, XtNstring, &s, NULL);
	return(s);
}

/*
 * NameValueToURLEncoded
 */
static char *NameValueToURLEncoded(MemPool mp, char **names, char **values, int count) {
	int i;
	char *finfo;
	char *sep;
	char *n, *v;
	size_t flen, alen;
	char *format = "%s%s=%s";
	char *nf;

	sep = "";
	finfo = "";
	flen = 0;
	for (i = 0; i < count; i++) {
		if (names[i] == NULL) continue;

		n = URLEscape(mp, names[i], 0);
		if (values[i] != NULL) v = URLEscape(mp, values[i], 1);
		else v = "";

		alen = flen + strlen(n) + strlen(v) + strlen(sep) + strlen(format) + 1;

		nf = (char *)MPGet(mp, alen);
		snprintf(nf, alen, "%s%s%s=%s", finfo, sep, n, v);
		finfo = nf;

		sep = "&";
		flen = strlen(finfo);
	}

	return(finfo);
}

/*
 * HandleSubmit
 */
static void HandleSubmit(HTMLInfo li, FormState *fs, InputState *ci, char *action) {
	InputState *xi;
	int i;
	char **names;
	char **values;
	char *n;
	Boolean checked;
	int count;
	OptionState *co;
	BowRequest *wr;

	if (fs == NULL || fs->action == NULL) return;

	wr = RequestCreate(li->cres, fs->action, li->burl);

	if ((wr->input_method = MLFindAttribute(fs->p, "method")) != NULL) {
		wr->input_method = MPStrDup(wr->mp, wr->input_method);
	}
	wr->input_type = MPStrDup(wr->mp, "application/x-www-form-urlencoded");

	count = 0;
	for (xi = (InputState *)GListGetHead(fs->islist); xi != NULL;
		xi = (InputState *)GListGetNext(fs->islist)) {
		count += 2;
		if (xi->id == INPUT_SELECT) {
			for (co = (OptionState *)GListGetHead(xi->oplist); co != NULL;
				co = (OptionState *)GListGetNext(xi->oplist)) {
				if (co->selected) count++;
			}
		}
	}

	if (count == 0) {
		fprintf(stderr, "SubmitCallback error.\n");
		return;
	}

	names = (char **)MPGet(wr->mp, sizeof(char **) * count);
	values = (char **)MPGet(wr->mp, sizeof(char **) * count);

	i = 0;
	for (xi = (InputState *)GListGetHead(fs->islist); xi != NULL;
		xi = (InputState *)GListGetNext(fs->islist)) {
		names[i] = NULL;
		values[i] = NULL;

		if ((n = MLFindAttribute(xi->p, "name")) == NULL) continue;

		if (xi->id == INPUT_TEXT || xi->id == INPUT_PASSWORD) {
			names[i] = n;
			values[i] = TextFieldGetString(xi->w);
			if (values[i] != NULL) values[i] = MPStrDup(wr->mp, values[i]);
			i++;
		} else if (xi->id == INPUT_TEXTAREA) {
			names[i] = n;
			values[i] = GetAsciiText(xi->w);
			if (values[i] != NULL) values[i] = MPStrDup(wr->mp, values[i]);
			i++;
		} else if (xi->id == INPUT_CHECKBOX || xi->id == INPUT_RADIO) {
			XtVaGetValues(xi->w, XtNstate, &checked, NULL);
			if (checked) {
				names[i] = n;
				values[i] = MLFindAttribute(xi->p, "value");
				i++;
			}
		} else if (xi->id == INPUT_HIDDEN) {
			names[i] = n;
			values[i] = MLFindAttribute(xi->p, "value");
			i++;
		} else if (xi->id == INPUT_SELECT) {
			for (co = (OptionState *)GListGetHead(xi->oplist); co != NULL;
				co = (OptionState *)GListGetNext(xi->oplist)) {
				if (co->selected) {
					names[i] = n;
					if (co->value != NULL) values[i] = co->value;
					else values[i] = co->text;
					i++;
				}
			}
		}
	}

	/*
	 * Add data from the submit button/image
	 */
	if (ci->id == INPUT_IMAGE) {
		if ((n = MLFindAttribute(ci->p, "name")) != NULL) {
			names[i] = (char *)MPGet(wr->mp, strlen(n) + strlen(".x") + 1);
			strcpy(names[i], n);
			strcat(names[i], ".x");
			values[i] = (char *)MPGet(wr->mp, 25);
			snprintf(values[i], 25, "%d", ci->x);
			i++;
			names[i] = (char *)MPGet(wr->mp, strlen(n) + strlen(".y") + 1);
			strcpy(names[i], n);
			strcat(names[i], ".y");
			values[i] = (char *)MPGet(wr->mp, 25);
			snprintf(values[i], 25, "%d", ci->y);
			i++;
		}
	} else if (ci->id == INPUT_SUBMIT) {
		if ((n = MLFindAttribute(ci->p, "name")) != NULL) {
			names[i] = n;
			values[i] = MLFindAttribute(ci->p, "value");
			i++;
		}
	} else {
		fprintf(stderr, "UNKNOWN SUBMIT INPUT\n");
		MPDestroy(wr->mp);
		return;
	}

	if (i > 0) {
		wr->input_data = NameValueToURLEncoded(wr->mp, names, values, i);
		wr->input_len = strlen((char *)wr->input_data);
	} else {
		wr->input_data = NULL;
		wr->input_len = 0;
	}

	RenderAction(li->wn, wr, action);

	return;
}
/*
 * SubmitCallback
 */
static void SubmitCallback(Widget w, XtPointer cldata, XtPointer cbdata) {
	InputState *ci = (InputState *)cldata;
	FormState *fs = ci->fs;
	HTMLInfo li = fs->li;

	HandleSubmit(li, fs, ci, "open");
}

/*
 * ResetCallback
 *
 * Do something about this later.
 */
static void ResetCallback(Widget w, XtPointer cldata, XtPointer cbdata) {
}

/*
 * OnClickCallback
 */
static void OnClickCallback(Widget w, XtPointer cldata, XtPointer cbdata) {
	FormState *fs = (FormState *)cldata;
	char *attr_code = MLFindAttribute(fs->p, "onclick");
	if (attr_code && *attr_code) {
		qjs_run_script(fs->li->cres, NULL, attr_code, false);
	}
}

/*
 * SmeCallback
 */
static void SmeCallback(Widget w, XtPointer cldata, XtPointer cbdata) {
	InputState *ci = (InputState *)cldata;
	String str;
	OptionState *co;

	for (co = (OptionState *)GListGetHead(ci->oplist); co != NULL;
		co = (OptionState *)GListGetNext(ci->oplist)) {
		if (co->sme == w) {
			if (co->selected) {
				if (ci->multi) co->selected = false;
			} else {
				co->selected = true;
				XtVaGetValues(w, XtNlabel, &str, NULL);
				XtVaSetValues(ci->w, XtNlabel, str, NULL);
			}
		} else if (!ci->multi) co->selected = false;
	}
}

/*
 * SetupInput
 */
static void SetupInput(HTMLInfo li, HTMLBox box) {
	InputState *ci = (InputState *)box->closure;

	if (ci->w != NULL) {
		XtConfigureWidget(ci->w, (Position)box->x, (Position)box->y,
			(Dimension)(box->width - 10),
			(Dimension)(box->height - 5),
			(Dimension)1);
		XtManageChild(ci->w);
	}
}

/*
 * CreateInputBox
 */
static HTMLBox CreateInputBox(HTMLInfo li, HTMLEnv env, InputState *ci,
	unsigned int width, unsigned int height) {
	HTMLBox box;

	box = HTMLCreateBox(li, env);
	box->setup = SetupInput;
	box->destroy = DestroyInput;
	box->width = width + 10;
	box->height = height + 5;
	box->baseline = height;
	box->closure = ci;
	HTMLEnvAddBox(li, env, box);
	return(box);
}

/*
 * CreateInputState
 */
static InputState *CreateInputState(FormState *fs, MLElement p, InputType type) {
	InputState *ci;
	ci = (InputState *)MPCGet(fs->li->mp, sizeof(InputState));
	ci->p = p;
	ci->id = type;
	ci->fs = fs;
	GListAddTail(fs->islist, ci);
	return(ci);
}

/*
 * DestroyInput
 */
static void DestroyInput(HTMLInfo li, HTMLBox box) {
	InputState *ci = (InputState *)box->closure;
	if (ci->id == INPUT_RADIO)
		GListRemoveItem(ci->fs->rslist, ci);

	GListRemoveItem(ci->fs->islist, ci);
	if (ci->w != NULL)
		XtDestroyWidget(ci->w);

	if (ci->img != NULL)
		HTMLInlineDestroy(ci->img);

	if (ci->iot != NULL)
		TimeOutDestroy(ci->iot);
}

/*
 * CreateHidden
 */
static void CreateHidden(FormState *fs, HTMLEnv env, MLElement p) {
	CreateInputState(fs, p, INPUT_HIDDEN);
}
static void InputFocusEH(Widget w, XtPointer closure, XEvent *event, Boolean *cont) {
	InputState *ci = (InputState *)closure;
	(void)event;
	(void)cont;

	if (ci != NULL && ci->fs != NULL && ci->fs->li != NULL) {
		ci->fs->li->focused_input = w;
		ci->fs->li->focused_is_textarea = (ci->id == INPUT_TEXTAREA);
	}
}

static void InputPasteAction(Widget w, XEvent *xe, String *params, Cardinal *num_params) {
	Widget parent = XtParent(w);
	(void)xe;
	(void)params;
	(void)num_params;

	/* Parent of form inputs is WWW's child widget; WWW is XtParent(XtParent(parent)) */
	if (parent != NULL && XtParent(parent) != NULL && XtParent(XtParent(parent)) != NULL) {
		Widget www = XtParent(XtParent(parent));
		if (XtClass(www) == wwwWidgetClass) {
			WWWRequestPaste(www);
		}
	}
}

/*
 * CreateText
 */
static void CreateText(FormState *fs, HTMLEnv env, MLElement p, InputType type) {
	Widget w;
	int width, height;
	XFontStruct *font;
	char *value;
	HTMLBox box;
	InputState *ci;
	Boolean echo;
	Boolean sensitive;
	char *name;

	if (type == INPUT_PASSWORD) {
		name = "password";
		echo = False;
	} else {
		name = "text";
		echo = True;
	}

	sensitive = IsControlDisabled(env, p) ? False : True;
	w = XtVaCreateManagedWidget(name,
		textfieldWidgetClass, fs->li->widget,
		XtNecho, echo,
		XtNsensitive, sensitive,
		XtNlength, 500,
		XtNborderColor, ATHENA_COLOR,
		XtNbackground, 0xffffff,
		NULL);

	if ((value = MLFindAttribute(p, "value")) != NULL) {
		value = MPStrDup(fs->li->mp, value);
		HTMLStringSpacify(value, strlen(value));
		TextFieldSetString(w, value);
	} else {
		TextFieldSetString(w, "");
	}

	if ((font = GetFont(w)) == NULL)
		height = 20;
	else
		height = font->ascent + font->descent + 5;
	if ((width = MLAttributeToInt(p, "size")) > 0) {
		if (width > 200)
			width = 200;
	} else
		width = 25;
	if (font == NULL)
		width = width * 8;
	else
		width = width * XTextWidth(font, "0", 1);

	ci = CreateInputState(fs, p, type);
	box = CreateInputBox(fs->li, env, ci, width, height);
	ci->w = w;
	if (sensitive) {
		TextFieldAutoFocus(w);
		fs->li->focused_input = w;
		fs->li->focused_is_textarea = false;
	}

	ats_clipboard_bind(w);
}

/*
 * CreateCheckbox
 */
static void CreateCheckbox(FormState *fs, HTMLEnv env, MLElement p) {
	Widget w;
	Boolean state;
	Boolean sensitive;
	HTMLBox box;
	InputState *ci;

	if (MLFindAttribute(p, "checked") != NULL)
		state = True;
	else
		state = False;

	sensitive = IsControlDisabled(env, p) ? False : True;

	w = XtVaCreateWidget("checkbox",
		toggleWidgetClass, fs->li->widget,
		XtNstate, state,
		XtNsensitive, sensitive,
		XtNlabel, " ",
		NULL);

	ci = CreateInputState(fs, p, INPUT_CHECKBOX);
	box = CreateInputBox(fs->li, env, ci, 15, 15);
	ci->w = w;
}

/*
 * CreateRadio
 */
static void CreateRadio(FormState *fs, HTMLEnv env, MLElement p) {
	Widget w;
	Boolean state;
	Boolean sensitive;
	char *name;
	InputState *ci, *peer;
	HTMLBox box;

	if (MLFindAttribute(p, "checked") != NULL)
		state = True;
	else
		state = False;

	sensitive = IsControlDisabled(env, p) ? False : True;
	if ((name = MLFindAttribute(p, "name")) == NULL)
		name = "bozo";

	for (peer = (InputState *)GListGetHead(fs->rslist);
		peer != NULL;
		peer = (InputState *)GListGetNext(fs->rslist)) {
		if (strlen(name) == strlen(peer->name)
			&& strcasecmp(name, peer->name) == 0)
			break;
	}

	w = XtVaCreateWidget("radio",
		toggleWidgetClass, fs->li->widget,
		XtNstate, state,
		XtNsensitive, sensitive,
		XtNlabel, " ",
		NULL);

	ci = CreateInputState(fs, p, INPUT_RADIO);
	box = CreateInputBox(fs->li, env, ci, 15, 15);
	ci->w = w;
	ci->name = (char *)MPStrDup(fs->li->mp, name);

	if (peer == NULL) {
		GListAddHead(fs->rslist, ci);
		if (state)
			XtVaSetValues(w, XtNstate, True, NULL);
	} else
		XtVaSetValues(w, XtNradioGroup, peer->w, NULL);
}

/*
 * CreateCommand
 */
static void CreateCommand(FormState *fs, HTMLEnv env, MLElement p, InputType type) {
	Arg args[10];
	int argcnt;
	int width, height;
	char *value;
	XFontStruct *font;
	Widget w;
	InputState *ci;
	char *name;
	HTMLBox box;
	Boolean sensitive;

	argcnt = 0;
	name = type == INPUT_BUTTON ? "button" : (type == INPUT_SUBMIT ? "submit" : "reset");
	sensitive = IsControlDisabled(env, p) ? False : True;
	XtSetArg(args[argcnt], XtNsensitive, sensitive); argcnt++;
	if ((value = MLFindAttribute(p, "value")) != NULL) {
		value = MPStrDup(fs->li->mp, value);
		HTMLStringSpacify(value, strlen(value));
		XtSetArg(args[argcnt], XtNlabel, value); argcnt++;
	}

	w = XtCreateWidget(name,
		commandWidgetClass, fs->li->widget,
		args, argcnt);

	XtVaGetValues(w, XtNlabel, &value, NULL);
	XtVaGetValues(w, XtNfont, &font, NULL);
	if (font == NULL) {
		width = 50;
		height = 20;
	} else {
		width = XTextWidth(font, value, strlen(value)) + 10;
		height = font->ascent + font->descent + 3;
	}

	ci = CreateInputState(fs, p, type);
	box = CreateInputBox(fs->li, env, ci, width, height);
	ci->w = w;

	if (type == INPUT_SUBMIT) {
		XtAddCallback(w, XtNcallback, SubmitCallback, (XtPointer)ci);
	} else if (type == INPUT_RESET) {
		XtAddCallback(w, XtNcallback, ResetCallback, (XtPointer)ci);
	} else if (type == INPUT_BUTTON) {
		env->closure = box;
		if ((value = MLFindAttribute(p, "onclick")) != NULL)
			XtAddCallback(w, XtNcallback, OnClickCallback, (XtPointer)fs);
	}
}

/*
 *
 * Public functions
 *
 */

/*
 * HandleFormEnd
 */
void HTMLFormEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLAddLineBreak(li, env);
}

/*
 * HandleFormBegin
 */
void HTMLFormBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLAddLineBreak(li, env);
	HTMLCreateFormState(li, env, p, "action");
}

/*
 * HTMLButton
 */
void HTMLButton(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *type;
	HTMLEnv fenv;
	FormState *fs;

	if ((fenv = HTMLGetIDEnv(env, TAG_BUTTON)) == NULL)
		return;

	fs = HTMLCreateFormState(li, env, p, NULL);
	if (!fs)
		return;
	type = MLFindAttribute(p, "type");
	if (type == NULL || strcasecmp(type, "button") == 0) {
		CreateCommand(fs, env, p, INPUT_BUTTON);
	} else if (strcasecmp(type, "reset") == 0) {
		CreateCommand(fs, env, p, INPUT_RESET);
	} else if (strcasecmp(type, "submit") == 0) {
		CreateCommand(fs, env, p, INPUT_SUBMIT);
	}
}
/*
 * HTMLButtonEnd
 */
void HTMLButtonEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLEnv fenv;
	XFontStruct *font;
	if ((fenv = HTMLGetIDEnv(env, TAG_BUTTON)) == NULL)
		return;

	char *btext = HTMLGetEnvText(li->mp, env);
	if (btext && env->closure) {
		HTMLBox box = (HTMLBox)env->closure;
		InputState *ci = (InputState *)box->closure;
		XtVaSetValues(ci->w, XtNlabel, btext, NULL);
		XtVaGetValues(ci->w, XtNfont, &font, NULL);
		if (font != NULL)
			box->width = XTextWidth(font, btext, strlen(btext)) + 20;
	}
}

/*
 * HTMLInput
 */
void HTMLInput(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *type;
	FormState *fs;

	fs = ResolveFormState(li, env, p);
	if (!fs)
		return;

	type = MLFindAttribute(p, "type");
	if (type == NULL || strcasecmp(type, "text") == 0) {
		CreateText(fs, env, p, INPUT_TEXT);
	} else if (strcasecmp(type, "checkbox") == 0) CreateCheckbox(fs, env, p);
	else if (strcasecmp(type, "hidden") == 0) CreateHidden(fs, env, p);
	else if (strcasecmp(type, "image") == 0) CreateImage(fs, env, p);
	else if (strcasecmp(type, "password") == 0) {
		CreateText(fs, env, p, INPUT_PASSWORD);
	} else if (strcasecmp(type, "radio") == 0) CreateRadio(fs, env, p);
	else if (strcasecmp(type, "reset") == 0) {
		CreateCommand(fs, env, p, INPUT_RESET);
	} else if (strcasecmp(type, "submit") == 0) {
		CreateCommand(fs, env, p, INPUT_SUBMIT);
	} else if (strcasecmp(type, "button") == 0) {
		CreateCommand(fs, env, p, INPUT_BUTTON);
	} else {
		/* HTML5 fallback (e.g., color, range, email, number, search, url, date)
		* render as standard text input when specialized Athena widgets are absent */
		CreateText(fs, env, p, INPUT_TEXT);
	}
}

/*
 * HTMLTextareaEnd
 */
void HTMLTextareaEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	FormState *fs;
	char *tatext;
	InputState *ci;
	int width, height;
	XFontStruct *font;
	int rows, cols;
	Widget w;
	HTMLBox box;
	HTMLObject obj;
	MLElement elem;
	Boolean sensitive;

	fs = ResolveFormState(li, env, p);
	if (!fs)
		return;

	if ((tatext = HTMLGetEnvText(li->mp, env)) == NULL)
		tatext = "";

	obj = (HTMLObject)GListGetHead(env->slist);
	elem = (obj != NULL) ? obj->o.p : p;
	sensitive = IsControlDisabled(env, elem) ? False : True;
	w = XtVaCreateWidget("textarea",
		asciiTextWidgetClass, li->widget,
		XtNeditType, XtEtextEdit,
		XtNecho, True,
		XtNdisplayCaret, True,
		XtNsensitive, sensitive,
		XtNstring, tatext,
		NULL);

	font = GetFont(w);
	if (font == NULL) {
		height = 20;
		width = 8;
	} else {
		height = font->ascent + font->descent + 2;
		width = XTextWidth(font, "X", 1);
	}

	if ((rows = MLAttributeToInt(elem, "rows")) <= 0)
		rows = 5;

	height *= rows;
	if ((cols = MLAttributeToInt(elem, "cols")) <= 0)
		cols = 20;

	width *= cols;
	ci = CreateInputState(fs, elem, INPUT_TEXTAREA);
	box = CreateInputBox(fs->li, env, ci, width, height);
	ci->w = w;
	if (sensitive) {
		li->focused_input = w;
		li->focused_is_textarea = true;
	}

	ats_clipboard_bind(w);
}

/*
 *
 * SELECT input
 *
 */

/*
 * MakeSelectWidget
 */
static void MakeSelectWidget(HTMLInfo li, FormState *fs, HTMLEnv env) {
	InputState *ci;
	int width, twidth;
	XFontStruct *font;
	Widget w, smw;
	HTMLBox box;
	OptionState *c;
	GList oplist = fs->oplist;
	HTMLObject obj;
	MLElement elem;
	Boolean sensitive;

	fs->oplist = NULL;
	if (oplist == NULL || GListEmpty(oplist)) return;

	for (c = (OptionState *)GListGetHead(oplist);
		c != NULL;
		c = (OptionState *)GListGetNext(oplist)) {
		if (c->selected)
			break;
	}
	if (c == NULL) {
		c = (OptionState *)GListGetHead(oplist);
		c->selected = true;
	}

	obj = (HTMLObject)GListGetHead(env->slist);
	elem = (obj != NULL) ? obj->o.p : fs->p;
	sensitive = IsControlDisabled(env, elem) ? False : True;
	w = XtVaCreateWidget("menubutton",
		menuButtonWidgetClass, li->widget,
		XtNmenuName, "simplemenu",
		XtNlabel, c->text,
		XtNsensitive, sensitive,
		NULL);

	smw = XtVaCreatePopupShell("simplemenu",
		simpleMenuWidgetClass, w,
		XtNwidth, 0,
		XtNheight, 0,
		NULL);
	XtVaGetValues(w, XtNfont, &font, NULL);
	width = 0;
	for (c = (OptionState *)GListGetHead(oplist);
		c != NULL;
		c = (OptionState *)GListGetNext(oplist)) {
		c->sme = XtVaCreateManagedWidget(c->text,
			smeBSBObjectClass, smw,
			NULL);

		if (font != NULL) {
			twidth = XTextWidth(font, c->text, strlen(c->text));
			if (width < twidth)
				width = twidth;
		}
	}
	if (font == NULL && width == 0)
		width = 80;
	ci = CreateInputState(fs, elem, INPUT_SELECT);
	box = CreateInputBox(fs->li, env, ci,
		width + 10, (font != NULL) ? (font->ascent + font->descent + 4) : 20);
	ci->w = w;
	ci->oplist = oplist;

	if (MLFindAttribute(elem, "multiple") != NULL)
		ci->multi = true;

	for (c = (OptionState *)GListGetHead(oplist); c != NULL;
		c = (OptionState *)GListGetNext(oplist)) {
		XtAddCallback(c->sme, XtNcallback, SmeCallback, (XtPointer)ci);
	}
}

/*
 * HTMLOptionEnd
 */
void HTMLOptionEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLEnv senv;
	FormState *formstate;
	OptionState *n;
	HTMLObject obj;
	MLElement elem;

	/* Look up the enclosing <select> tag first, as <option> belongs to <select> */
	senv = HTMLGetIDEnv(env, TAG_SELECT);
	if (senv != NULL) {
		formstate = (FormState *)senv->closure;
	} else {
		formstate = ResolveFormState(li, env, p);
	}

	if (!formstate)
		return;

	/* Ensure oplist is always initialized before appending */
	if (formstate->oplist == NULL)
		formstate->oplist = GListCreateX(li->mp);

	obj = (HTMLObject)GListGetHead(env->slist);
	elem = (obj != NULL) ? obj->o.p : p;
	n = (OptionState *)MPCGet(li->mp, sizeof(OptionState));
	if ((n->text = HTMLGetEnvText(li->mp, env)) == NULL)
		n->text = "";

	n->value = MLFindAttribute(elem, "value");
	if (MLFindAttribute(elem, "selected") != NULL)
		n->selected = true;

	GListAddTail(formstate->oplist, n);
}

/*
 * HTMLSelectBegin
 */
void HTMLSelectBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	FormState *fs;
	fs = ResolveFormState(li, env, p);
	if (!fs)
		return;

	if (fs->oplist == NULL)
		fs->oplist = GListCreateX(li->mp);

	/* Store FormState directly on the <select> environment so child <option>
	 * elements and HTMLSelectEnd always share the exact same oplist */
	env->closure = fs;
	return;
}

/*
 * HTMLSelectEnd
 */
void HTMLSelectEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	FormState *fs = (FormState *)env->closure;
	if (!fs)
		fs = ResolveFormState(li, env, p);
	if (!fs)
		return;
	MakeSelectWidget(li, fs, env);
}

/*
 *
 * Image Input stuff
 *
 */

/*
 * FormImageSelectCallback
 */
static bool FormImageSelectCallback(void *closure, int x, int y, char *action) {
	InputState *ci = (InputState *)closure;

	ci->x = x;
	ci->y = y;
	HandleSubmit(ci->fs->li, ci->fs, ci, action);
	return(true);
}
bool FormImageMotionCallback(void *closure, int x, int y) {
	InputState *ci = (InputState *)closure;
	HTMLInfo li = ci->fs->li;

	if (ci->fs->action != NULL)
		HTMLPrintURL(li, ci->fs->action);

	return(true);
}

/*
 * CreateImage
 */
void CreateImage(FormState *fs, HTMLEnv env, MLElement p) {
	char *url;
	HTMLInlineInfo ii;
	InputState *ci;
	BowRenderHooks orh;

	if ((url = MLFindAttribute(p, "src")) == NULL) return;

	ci = CreateInputState(fs, p, INPUT_IMAGE);
	memset(&ii, 0, sizeof(ii));
	ii.p = p;
	ii.closure = ci;
	memset(&orh, 0, sizeof(orh));
	orh.select = FormImageSelectCallback;
	orh.motion = FormImageMotionCallback;
	ci->img = HTMLCreateInline(fs->li, env, url, &ii, &orh, ci);
}

void HTMLPasteText(void *closure, const char *text) {
	HTMLInfo li = (HTMLInfo)closure;

	if (!li || !text || !*text || li->focused_input == NULL)
		return;

	if (li->focused_is_textarea) {
		XawTextBlock blk;
		XawTextPosition pos = XawTextGetInsertionPoint(li->focused_input);
		blk.firstPos = 0;
		blk.length = (int)strlen(text);
		blk.ptr = (char *)text;
		blk.format = FMT8BIT;
		XawTextReplace(li->focused_input, pos, pos, &blk);
		XawTextSetInsertionPoint(li->focused_input, pos + blk.length);
	} else {
		char *cur = TextFieldGetString(li->focused_input);
		size_t clen = cur ? strlen(cur) : 0;
		size_t tlen = strlen(text);
		char *joined = (char *)malloc(clen + tlen + 1);
		if (!joined)
			return;
		if (clen > 0)
			memcpy(joined, cur, clen);
		memcpy(joined + clen, text, tlen + 1);
		TextFieldSetString(li->focused_input, joined);
		free(joined);
	}
}
