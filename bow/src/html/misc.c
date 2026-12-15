/*
 * misc.c
 *
 * libhtml5 - HTML->X renderer
 */

#include <ctype.h>
#include "html.h"

static void RenderAnchor(HTMLInfo li, HTMLBox box, Region r) {
}
static const char *HTMLResolveCSSColorToken(const char *val, char *buf, size_t bufsz) {
	const char *p = val;
	const char *fb;

	if (p == NULL || *p == '\0' || buf == NULL || bufsz == 0)
		return(NULL);

	while (*p && isspace((unsigned char)*p))
		p++;
	if (*p == '\0')
		return(NULL);

	if (strncasecmp(p, "var(", 4) == 0) {
		/* Look for a fallback value after a top-level comma inside var(...) */
		int depth = 0;
		const char *q = p;
		fb = NULL;
		while (*q) {
			if (*q == '(') depth++;
			else if (*q == ')') {
				if (--depth <= 0) break;
			} else if (*q == ',' && depth == 1) {
				fb = q + 1;
			}
			q++;
		}
		if (fb == NULL)
			return(NULL);
		while (*fb && isspace((unsigned char)*fb))
			fb++;
		if (*fb == '\0' || strncasecmp(fb, "var(", 4) == 0)
			return(NULL);
		p = fb;
	}

	snprintf(buf, bufsz, "%s", p);
	/* Trim trailing ')' or whitespace */
	size_t len = strlen(buf);
	while (len > 0 && (buf[len - 1] == ')' || isspace((unsigned char)buf[len - 1])))
		buf[--len] = '\0';
	return(len > 0 ? buf : NULL);
}

void HTMLAnchorBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *value;
	HTMLBox box;

	if (env != NULL && env->penv != NULL && env->penv->is_flex_row) {
		HTMLEnvAddBox(li, env->penv, HTMLCreateTextBox(li, env->penv, " ", 1));
	}

	if ((value = MLFindAttribute(p, "name")) != NULL) {
		box = HTMLCreateBox(li, env);
		box->width = 2;
		box->height = 2;
		box->render = RenderAnchor;
		HTMLEnvAddBox(li, env, box);
		HTMLAddAnchor(li, box, value, NULL);
	}
	if (MLFindAttribute(p, "href") != NULL) env->anchor = p;
}

HTMLInsertStatus HTMLAnchorInsert(HTMLInfo li, HTMLEnv env, MLElement p) {
	if (MLFindAttribute(p, "href") == NULL) {
		if (MLFindAttribute(p, "name") != NULL) return(HTMLInsertEmpty);
		else return(HTMLInsertReject);
	}
	return(HTMLInsertOK);
}

static char *HTMLGetCSSProp(HTMLInfo li, MLElement p, const char *name) {
	char *style_attr;
	char *val;

	if (p != NULL && (style_attr = MLFindAttribute(p, "style")) != NULL) {
		val = CSSGetInlineProperty(style_attr, name);
		if (val != NULL)
			return(val);
	}

	if (li != NULL && li->css != NULL && li->selectors != NULL) {
		val = CSSFindProperty(li->css, li->selectors, (char *)name);
		if (val != NULL)
			return(val);
	}

	return(NULL);
}

bool HTMLIsHiddenElement(HTMLInfo li, MLElement p) {
	char *val;

	if (p != NULL && MLFindAttribute(p, "hidden") != NULL)
		return(true);

	val = HTMLGetCSSProp(li, p, "display");
	if (val != NULL && strcasecmp(val, "none") == 0)
		return(true);

	val = HTMLGetCSSProp(li, p, "visibility");
	if (val != NULL && strcasecmp(val, "hidden") == 0)
		return(true);

	return(false);
}

void HTMLResolveColor(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *val;
	Pixel pixel;

	if (li == NULL || env == NULL || p == NULL)
		return;

	val = HTMLGetCSSProp(li, p, "color");
	if (val == NULL && env->tag != NULL && HTMLTagToID(env->tag) == TAG_FONT)
		val = MLFindAttribute(p, "color");

	char fg_buf[128];
	const char *fg_tok = HTMLResolveCSSColorToken(val, fg_buf, sizeof(fg_buf));
	if (fg_tok != NULL && GUIGetNamedColor(li->wd, (char *)fg_tok, &pixel) == 0) {
		env->has_fg = true;
		env->fg = pixel;
	}

	val = HTMLGetCSSProp(li, p, "background-color");
	if (val == NULL)
		val = HTMLGetCSSProp(li, p, "background");
	if (val == NULL)
		val = MLFindAttribute(p, "bgcolor");

	if (val != NULL && *val != '\0') {
		/* Extract first color token (e.g. "#333" from "#333 no-repeat") */
		char tok[64];
		size_t i = 0;
		while (*val == ' ' || *val == '\t')
			val++;
		if (strncasecmp(val, "rgb(", 4) == 0 || strncasecmp(val, "var(", 4) == 0) {
			int parens = 0;
			while (val[i] && i < sizeof(tok) - 2) {
				if (val[i] == '(') parens++;
				else if (val[i] == ')') {
					tok[i++] = ')';
					if (--parens <= 0) break;
					continue;
				}
				tok[i] = val[i];
				i++;
			}
		} else {
			while (val[i] && !isspace((unsigned char)val[i]) && i < sizeof(tok) - 1) {
				tok[i] = val[i];
				i++;
			}
		}

		tok[i] = '\0';
		char bg_buf[128];
		const char *bg_tok = HTMLResolveCSSColorToken(tok, bg_buf, sizeof(bg_buf));
		if (bg_tok != NULL && GUIGetNamedColor(li->wd, (char *)bg_tok, &pixel) == 0) {
			env->has_bg = true;
			env->bg = pixel;
			if (env->tag != NULL && HTMLTagToID(env->tag) == TAG_BODY) {
				li->bg = pixel;
				if (li->dpy != NULL && li->win != None)
					XSetWindowBackground(li->dpy, li->win, pixel);
			}
		}
	}

	/* text-decoration */
	val = HTMLGetCSSProp(li, p, "text-decoration");
	if (val != NULL) {
		if (strstr(val, "underline") != NULL) env->underline = true;
		if (strstr(val, "line-through") != NULL) env->strike = true;
		if (strcasecmp(val, "none") == 0) {
			env->underline = false;
			env->strike = false;
		}
	}

	/* CSS width in px */
	val = HTMLGetCSSProp(li, p, "width");
	if (val != NULL && strstr(val, "px") != NULL) {
		int w = atoi(val);
		if (w > 0) env->css_width = w;
	}

	/* CSS border: e.g. "1px dashed #999", "2px solid blue" */
	val = HTMLGetCSSProp(li, p, "border");
	if (val != NULL && *val != '\0' && strcasecmp(val, "none") != 0 && strcasecmp(val, "0") != 0) {
		int bw = 1;
		bool dashed = false;
		Pixel bcol = li->fg;
		char copy[128];
		snprintf(copy, sizeof(copy), "%s", val);
		char *sp = copy;
		while (*sp) {
			while (*sp && isspace((unsigned char)*sp)) sp++;
			if (!*sp) break;
			char *start = sp;
			while (*sp && !isspace((unsigned char)*sp)) sp++;
			if (*sp) *sp++ = '\0';
			if (isdigit((unsigned char)start[0])) {
				int v = atoi(start);
				if (v > 0) bw = v;
			} else if (strcasecmp(start, "dashed") == 0 || strcasecmp(start, "dotted") == 0) {
				dashed = true;
			} else if (strcasecmp(start, "solid") == 0) {
				dashed = false;
			} else if (strncasecmp(start, "var(", 4) != 0) {
				char b_buf[128];
				const char *b_tok = HTMLResolveCSSColorToken(start, b_buf, sizeof(b_buf));
				if (b_tok != NULL && GUIGetNamedColor(li->wd, (char *)b_tok, &pixel) == 0)
					bcol = pixel;
			}
		}
		env->has_border = true;
		env->border_dashed = dashed;
		env->border_width = bw;
		env->border_color = bcol;
	}
}

HTMLFlowAlign HTMLResolveAlignment(HTMLInfo li, HTMLEnv env, MLElement p, HTMLFlowAlign default_align) {
	char *val;
	HTMLAttribID aid;

	(void)env;

	/* 1. Check inline style and CSS rules for text-align */
	val = HTMLGetCSSProp(li, p, "text-align");
	if (val != NULL) {
		if (strcasecmp(val, "center") == 0) return(FLOW_CENTER_JUSTIFY);
		if (strcasecmp(val, "right") == 0) return(FLOW_RIGHT_JUSTIFY);
		if (strcasecmp(val, "left") == 0) return(FLOW_LEFT_JUSTIFY);
	}

	/* 2. Check flexbox direction + justify-content / align-items */
	val = HTMLGetCSSProp(li, p, "display");
	if (val != NULL && (strcasecmp(val, "flex") == 0 || strcasecmp(val, "inline-flex") == 0)) {
		char *fdir = HTMLGetCSSProp(li, p, "flex-direction");
		char *fflow = HTMLGetCSSProp(li, p, "flex-flow");
		bool is_col = (fdir != NULL && strncasecmp(fdir, "column", 6) == 0) ||
			(fflow != NULL && strstr(fflow, "column") != NULL);
		if (is_col) {
			char *aitems = HTMLGetCSSProp(li, p, "align-items");
			if (aitems != NULL && strcasecmp(aitems, "center") == 0)
				return(FLOW_CENTER_JUSTIFY);
		} else {
			val = HTMLGetCSSProp(li, p, "justify-content");
			if (val != NULL) {
				if (strcasecmp(val, "flex-end") == 0 || strcasecmp(val, "end") == 0 ||
					strcasecmp(val, "right") == 0)
					return(FLOW_RIGHT_JUSTIFY);
				if (strcasecmp(val, "center") == 0)
					return(FLOW_CENTER_JUSTIFY);
				if (strcasecmp(val, "flex-start") == 0 || strcasecmp(val, "start") == 0 ||
					strcasecmp(val, "left") == 0)
					return(FLOW_LEFT_JUSTIFY);
			}
		}
	}

	/* 3. Check CSS margin: 0 auto / margin-left: auto */
	char *ml = HTMLGetCSSProp(li, p, "margin-left");
	char *mr = HTMLGetCSSProp(li, p, "margin-right");
	char *mg = HTMLGetCSSProp(li, p, "margin");
	if ((ml && strcasecmp(ml, "auto") == 0 && mr && strcasecmp(mr, "auto") == 0) ||
		(mg && strstr(mg, "auto") != NULL)) {
		return(FLOW_CENTER_JUSTIFY);
	}
	if (ml && strcasecmp(ml, "auto") == 0) {
		return(FLOW_RIGHT_JUSTIFY);
	}

	/* 4. Check float */
	val = HTMLGetCSSProp(li, p, "float");
	if (val != NULL) {
		if (strcasecmp(val, "right") == 0) return(FLOW_RIGHT_JUSTIFY);
		if (strcasecmp(val, "left") == 0) return(FLOW_LEFT_JUSTIFY);
	}

	/* 5. Check legacy HTML align attribute */
	if (p != NULL) {
		aid = HTMLAttributeToID(p, "align");
		if (aid == ATTRIB_CENTER) return(FLOW_CENTER_JUSTIFY);
		if (aid == ATTRIB_RIGHT) return(FLOW_RIGHT_JUSTIFY);
		if (aid == ATTRIB_LEFT) return(FLOW_LEFT_JUSTIFY);
	}

	/* 6. Check class attribute for "center" */
	if (p != NULL && (val = MLFindAttribute(p, "class")) != NULL) {
		if (strcasecmp(val, "center") == 0 || strstr(val, "center") != NULL) {
			return(FLOW_CENTER_JUSTIFY);
		}
	}

	return(default_align);
}

void HTMLHxBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLTagID tagid;

	tagid = HTMLTagToID(env->tag);

	if (tagid == TAG_H1) HTMLSetFontScale(env->fi, 5);
	else if (tagid == TAG_H2) HTMLSetFontScale(env->fi, 4);
	else if (tagid == TAG_H3) HTMLSetFontScale(env->fi, 3);
	else if (tagid == TAG_H4) HTMLSetFontScale(env->fi, 2);
	else if (tagid == TAG_H5) HTMLSetFontScale(env->fi, 1);
	else if (tagid == TAG_H6) HTMLSetFontScale(env->fi, 0);

	env->is_inline = false;
	env->ff = HTMLResolveAlignment(li, env, p, env->ff);
}

void HTMLHxEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
}

void HTMLFontBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLTagID tagid = HTMLTagToID(env->tag);

	if (tagid == TAG_EM || tagid == TAG_CITE || tagid == TAG_I || tagid == TAG_DFN) {
		HTMLAddFontSlant(env->fi);
	} else if (tagid == TAG_B || tagid == TAG_STRONG) {
		HTMLAddFontWeight(env->fi);
	} else if (tagid == TAG_TT || tagid == TAG_CODE || tagid == TAG_SAMP ||
		tagid == TAG_KBD || tagid == TAG_VAR) {
		HTMLSetFontFixed(env->fi);
	} else if (tagid == TAG_SMALL || tagid == TAG_SUB || tagid == TAG_SUP) {
		HTMLSetFontScale(env->fi, 0);
	} else if (tagid == TAG_BIG) {
		HTMLSetFontScale(env->fi, 3);
	}
}

void HTMLParaBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	env->ff = HTMLResolveAlignment(li, env, p, env->ff);
}

void HTMLParaEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
}

HTMLInsertStatus HTMLParaInsert(HTMLInfo li, HTMLEnv env, MLElement p) {
  /*
   * If the current environment is <p> then terminate the environment
   * before starting the new one.
   */
	if (HTMLTagToID(env->tag) == TAG_P)
		HTMLEndEnv(li, TAG_P);
	return(HTMLInsertOK);
}

/*
 * HTMLBreak
 */
void HTMLBreak(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLAttribID aid;
	HTMLBox box;

	box = HTMLCreateBox(li, env);

	aid = HTMLAttributeToID(p, "clear");
	if (aid == ATTRIB_LEFT) HTMLSetB(box, BOX_CLEAR_LEFT);
	else if (aid == ATTRIB_RIGHT) HTMLSetB(box, BOX_CLEAR_RIGHT);
	else if (aid == ATTRIB_ALL) HTMLSetB(box, BOX_CLEAR_RIGHT | BOX_CLEAR_LEFT);
	else HTMLSetB(box, BOX_LINEBREAK);

	HTMLEnvAddBox(li, env, box);
}

void HTMLAddressBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLAddFontSlant(env->fi);
	HTMLAddBlankLine(li, env);
}

void HTMLAddressEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLAddBlankLine(li, env);
}

void HTMLBQBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLAddLineBreak(li, env);
}

void HTMLBQEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLAddLineBreak(li, env);
}

void HTMLCenterBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	env->ff = FLOW_CENTER_JUSTIFY;

	HTMLAddLineBreak(li, env);
}

void HTMLCenterEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLAddLineBreak(li, env);
}

typedef struct {
	HTMLBox flow_box;
	bool    is_floated;
	bool    is_full_width;
	int     pad;
} HTMLDivFloatState;

void HTMLDivAddBox(HTMLInfo li, HTMLEnv env, HTMLBox box) {
	HTMLDivFloatState *dfs = (HTMLDivFloatState *)env->closure;
	if (dfs != NULL && dfs->flow_box != NULL) {
		HTMLLayoutBox(li, dfs->flow_box, box);
		return;
	}
	if (env->penv != NULL) {
		HTMLEnvAddBox(li, env->penv, box);
	}
}

static void HTMLApplyContainerLayout(HTMLInfo li, HTMLEnv env, MLElement p) {
	CSSLayoutMetrics m;
	char *style_attr = (p != NULL) ? MLFindAttribute(p, "style") : NULL;
	unsigned int avail = HTMLGetMaxWidth(li, env->penv);

	CSSResolveLayoutMetrics(li->css, li->selectors, style_attr, avail, &m);

	if (m.width_px > 0)
		env->css_width = m.width_px;
	else if (m.width_pct > 0 && avail > 0)
		env->css_width = (int)((avail * (unsigned int)m.width_pct) / 100);

	bool self_flex_row =
		((m.display == CSS_DISPLAY_FLEX || m.display == CSS_DISPLAY_INLINE_FLEX) &&
			(m.flex_direction == CSS_FLEX_ROW || m.flex_direction == CSS_FLEX_ROW_REVERSE)) ||
		((m.display == CSS_DISPLAY_GRID || m.display == CSS_DISPLAY_INLINE_GRID) &&
			m.grid_cols > 1);

	bool parent_flex_row = (env->penv != NULL && env->penv->is_flex_row);
	env->is_flex_row = self_flex_row ||
		(parent_flex_row && m.display != CSS_DISPLAY_BLOCK &&
			m.display != CSS_DISPLAY_FLEX && m.display != CSS_DISPLAY_GRID);

	env->is_inline = (m.display == CSS_DISPLAY_INLINE ||
		m.display == CSS_DISPLAY_INLINE_BLOCK ||
		m.display == CSS_DISPLAY_INLINE_FLEX ||
		m.display == CSS_DISPLAY_INLINE_GRID ||
		parent_flex_row);

	if (parent_flex_row && m.flex_grow == 0 && m.width_px <= 0) {
		char *pstyle = NULL;
		CSSLayoutMetrics pm;
		/* Check if parent is flex-row with space-between */
		CSSResolveLayoutMetrics(li->css, li->selectors, pstyle, avail, &pm);
		if (m.justify_content == CSS_JUSTIFY_END) {
			env->ff = FLOW_RIGHT_JUSTIFY;
		}
	}
}

void HTMLDivBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *cfloat = HTMLGetCSSProp(li, p, "float");
	char *dclass = (p != NULL) ? MLFindAttribute(p, "class") : NULL;
	char *did = (p != NULL) ? MLFindAttribute(p, "id") : NULL;
	HTMLTagID tid = (env->tag != NULL) ? HTMLTagToID(env->tag) : TAG_DIV;
	int float_dir = 0; /* 1 = left, 2 = right */

	/* Apply <body> CSS margin/padding so li->firstbox->width has proper page margins */
	if (tid == TAG_BODY && li != NULL && li->firstbox != NULL) {
		int page_pad = 0;
		char *bp = HTMLGetCSSProp(li, p, "padding");
		char *bm = HTMLGetCSSProp(li, p, "margin");
		if (bp != NULL && atoi(bp) > page_pad) page_pad = atoi(bp);
		if (bm != NULL && atoi(bm) > page_pad) page_pad = atoi(bm);
		if (page_pad > 0 && page_pad < 80) {
			li->lmargin = page_pad;
			li->rmargin = page_pad;
			li->tmargin = page_pad;
			li->bmargin = page_pad;
			li->firstbox->x = li->lmargin;
			li->firstbox->y = li->tmargin;
		}
	}

	env->ff = HTMLResolveAlignment(li, env, p, env->ff);

	CSSLayoutMetrics m;
	char *style_attr = (p != NULL) ? MLFindAttribute(p, "style") : NULL;
	unsigned int avail = HTMLGetMaxWidth(li, env->penv);
	CSSResolveLayoutMetrics(li->css, li->selectors, style_attr, avail, &m);

	if (m.width_px > 0)
		env->css_width = m.width_px;
	else if (m.width_pct > 0 && avail > 0)
		env->css_width = (int)((avail * (unsigned int)m.width_pct) / 100);

	bool is_block_disp = (m.display == CSS_DISPLAY_BLOCK ||
		m.display == CSS_DISPLAY_FLEX ||
		m.display == CSS_DISPLAY_GRID);

	bool self_flex_row =
		((m.display == CSS_DISPLAY_FLEX || m.display == CSS_DISPLAY_INLINE_FLEX) &&
			(m.flex_direction == CSS_FLEX_ROW || m.flex_direction == CSS_FLEX_ROW_REVERSE)) ||
		((m.display == CSS_DISPLAY_GRID || m.display == CSS_DISPLAY_INLINE_GRID) &&
			m.grid_cols > 1);

	bool parent_flex_row = (env->penv != NULL && env->penv->is_flex_row);
	env->is_flex_row = self_flex_row || (parent_flex_row && !is_block_disp);
	env->is_inline = (m.display == CSS_DISPLAY_INLINE ||
		m.display == CSS_DISPLAY_INLINE_BLOCK ||
		m.display == CSS_DISPLAY_INLINE_FLEX ||
		m.display == CSS_DISPLAY_INLINE_GRID ||
		parent_flex_row);

	if (m.justify_content == CSS_JUSTIFY_END)
		env->ff = FLOW_RIGHT_JUSTIFY;
	else if (m.justify_content == CSS_JUSTIFY_CENTER)
		env->ff = FLOW_CENTER_JUSTIFY;

	if (dclass != NULL && strstr(dclass, "LLD4me") != NULL) {
		HTMLAddBlankLine(li, env);
		env->ff = FLOW_CENTER_JUSTIFY;
	}

	if (dclass != NULL && (strstr(dclass, "k1zIA") != NULL || strstr(dclass, "ikrT4e") != NULL ||
		strstr(dclass, "FPdoLc") != NULL)) {
		env->ff = FLOW_CENTER_JUSTIFY;
		if (strstr(dclass, "FPdoLc") != NULL) {
			env->is_flex_row = true;
		}
	}

	if (dclass != NULL && strstr(dclass, "Ne6nSd") != NULL) {
		env->is_flex_row = true;
		env->ff = FLOW_RIGHT_JUSTIFY;
	}

	if (dclass != NULL) {
		if (strstr(dclass, "vector-header-end") != NULL ||
			strstr(dclass, "vector-user-links") != NULL ||
			strstr(dclass, "vector-page-toolbar") != NULL ||
			strstr(dclass, "vector-variants") != NULL ||
			strstr(dclass, "hlist") != NULL ||
			strstr(dclass, "vector-menu-content-list") != NULL) {
			env->is_flex_row = true;
		}
	}

	if (tid == TAG_NAV && env->penv != NULL &&
		(env->penv->is_flex_row || HTMLTagToID(env->penv->tag) == TAG_HEADER)) {
		env->is_flex_row = true;
	}

	if (did != NULL && (strcmp(did, "footer-places") == 0 || strcmp(did, "footer-info") == 0)) {
		env->is_flex_row = true;
	}

	/* Do not float Google's top-right #gb bar as a narrow 260px side-column */
	bool is_google_gb = (did != NULL && strcmp(did, "gb") == 0) ||
		(dclass != NULL && strstr(dclass, "gb_") != NULL);

	if (!is_google_gb && ((cfloat && strcasecmp(cfloat, "right") == 0) ||
		(dclass && (strstr(dclass, "tright") != NULL ||
			strstr(dclass, "mw-halign-right") != NULL ||
			strstr(dclass, "floatright") != NULL ||
			strstr(dclass, "vector-user-links") != NULL)))) {
		float_dir = 2;
	} else if (!is_google_gb && ((cfloat && strcasecmp(cfloat, "left") == 0) ||
		(dclass && (strstr(dclass, "tleft") != NULL ||
			strstr(dclass, "mw-halign-left") != NULL ||
			strstr(dclass, "floatleft") != NULL ||
			strstr(dclass, "vector-header-start") != NULL ||
			strstr(dclass, "vector-column-start") != NULL)))) {
		float_dir = 1;
	}

	bool is_main_col = (tid == TAG_MAIN ||
		(did != NULL && strcmp(did, "content") == 0) ||
		(dclass != NULL && strstr(dclass, "mw-body") != NULL &&
			strstr(dclass, "mw-body-content") == NULL &&
			strstr(dclass, "mw-body-header") == NULL));

	if (float_dir != 0) {
		unsigned int maxw = HTMLGetMaxWidth(li, env->penv);
		unsigned int fwidth;
		if (dclass && strstr(dclass, "vector-header-start") != NULL)
			fwidth = 240;
		else if (dclass && strstr(dclass, "vector-column-start") != NULL)
			fwidth = 190;
		else if (dclass && strstr(dclass, "vector-user-links") != NULL)
			fwidth = 240;
		else if (m.width_px > 0)
			fwidth = (unsigned int)m.width_px;
		else
			fwidth = (maxw > 300) ? 260 : maxw / 2;

		if (fwidth < 120) fwidth = 120;

		HTMLDivFloatState *dfs = (HTMLDivFloatState *)MPCGet(li->mp, sizeof(HTMLDivFloatState));
		dfs->flow_box = HTMLCreateFlowBox(li, env, fwidth);
		dfs->is_floated = true;
		dfs->is_full_width = false;
		dfs->pad = 4;
		HTMLSetB(dfs->flow_box, (float_dir == 2) ? BOX_FLOAT_RIGHT : BOX_FLOAT_LEFT);
		env->closure = dfs;
		env->ff = (float_dir == 2) ? FLOW_RIGHT_JUSTIFY : FLOW_LEFT_JUSTIFY;
	} else if (is_main_col) {
		unsigned int avail_col = HTMLGetMaxWidth(li, env->penv);
		if (avail_col > 24) avail_col -= 16;
		unsigned int col_w = (avail_col > 960) ? 960 : avail_col;
		if (col_w < 260 && avail_col >= 260) col_w = avail_col;

		HTMLDivFloatState *dfs = (HTMLDivFloatState *)MPCGet(li->mp, sizeof(HTMLDivFloatState));
		dfs->flow_box = HTMLCreateFlowBox(li, env, col_w);
		dfs->is_floated = false;
		dfs->is_full_width = true;
		dfs->pad = 0;
		env->closure = dfs;
		env->ff = FLOW_LEFT_JUSTIFY;
	} else if (!env->is_inline) {
		HTMLAddLineBreak(li, env);
	}

	if (env->closure != NULL) {
		HTMLDivFloatState *dfs = (HTMLDivFloatState *)env->closure;
		if (dfs->flow_box != NULL)
			dom_tagged(p, dfs->flow_box, "id");
	}
}

void HTMLDivEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLDivFloatState *dfs = (HTMLDivFloatState *)env->closure;
	(void)p;

	if (dfs != NULL && dfs->flow_box != NULL) {
		HTMLFinishFlowBox(li, dfs->flow_box);
		if (dfs->pad > 0) {
			dfs->flow_box->width += (unsigned int)(dfs->pad * 2);
			dfs->flow_box->height += (unsigned int)(dfs->pad * 2);
		}

		if (dfs->is_full_width) {
			unsigned int avail = HTMLGetMaxWidth(li, env->penv);
			unsigned int target_w = (env->css_width > 0 && (unsigned int)env->css_width < avail)
				? (unsigned int)env->css_width
				: (avail > 4 ? avail - 2 : avail);
			if (target_w > dfs->flow_box->width) {
				dfs->flow_box->width = target_w - 20;
			}
		}

		env->closure = NULL;
		if (env->penv != NULL) {
			HTMLEnvAddBox(li, env->penv, dfs->flow_box);
		}
		if (!dfs->is_floated && !env->is_inline) {
			HTMLAddLineBreak(li, env);
		}
		return;
	}

	if (!env->is_inline)
		HTMLAddLineBreak(li, env);
}

void HTMLSpanBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLTagID tid = env->tag ? HTMLTagToID(env->tag) : 0;
	if (tid == TAG_U || tid == TAG_INS)
		env->underline = true;
	else if (tid == TAG_S || tid == TAG_STRIKE || tid == TAG_DEL)
		env->strike = true;

	env->ff = HTMLResolveAlignment(li, env, p, env->ff);
	CSSLayoutMetrics m;
	char *style_attr = (p != NULL) ? MLFindAttribute(p, "style") : NULL;
	unsigned int avail = HTMLGetMaxWidth(li, env->penv);
	CSSResolveLayoutMetrics(li->css, li->selectors, style_attr, avail, &m);

	bool is_block_disp = (m.display == CSS_DISPLAY_BLOCK ||
		m.display == CSS_DISPLAY_FLEX ||
		m.display == CSS_DISPLAY_GRID);

	env->is_flex_row =
		((m.display == CSS_DISPLAY_FLEX || m.display == CSS_DISPLAY_INLINE_FLEX) &&
			(m.flex_direction == CSS_FLEX_ROW || m.flex_direction == CSS_FLEX_ROW_REVERSE)) ||
		((m.display == CSS_DISPLAY_GRID || m.display == CSS_DISPLAY_INLINE_GRID) &&
			m.grid_cols > 1);

	if (is_block_disp && !(env->penv != NULL && env->penv->is_flex_row)) {
		env->is_inline = false;
		HTMLAddLineBreak(li, env);
	} else {
		env->is_inline = true;
	}
}

void HTMLSpanEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	(void)p;
	if (!env->is_inline)
		HTMLAddLineBreak(li, env);
}

/*
 * <details> and <summary> Interactive Disclosure Support
 */
#define MAX_DETAILS_TRACKED 64

typedef struct {
	int       index;
	bool      is_open;
	bool      has_summary;
	HTMLEnv   first_summary_env;
} HTMLDetailsState;

typedef struct {
	HTMLInfo li;
	int      details_index;
	bool     is_open;
} HTMLSummaryMarker;

/* Per-HTMLInfo toggle bitmask across HTMLRepaintFromDOM cycles */
static HTMLInfo     g_details_owner = NULL;
static int          g_details_counter = 0;
static unsigned int g_details_toggled_mask = 0;

static void RenderSummaryTriangle(HTMLInfo li, HTMLBox box, Region r) {
	HTMLSummaryMarker *sm = (HTMLSummaryMarker *)box->closure;
	XPoint pts[3];
	int cx, cy, sz;

	(void)r;
	if (sm == NULL || li == NULL || li->dpy == NULL || li->win == None || li->gc == NULL)
		return;

	cx = box->x + (int)(box->width / 2);
	cy = box->y + (int)(box->height / 2);
	sz = 4;

	if (sm->is_open) {
		/* Downward-pointing triangle (▼) */
		pts[0].x = (short)(cx - sz); pts[0].y = (short)(cy - sz / 2);
		pts[1].x = (short)(cx + sz); pts[1].y = (short)(cy - sz / 2);
		pts[2].x = (short)cx;          pts[2].y = (short)(cy + sz);
	} else {
		/* Right-pointing triangle (▶) */
		pts[0].x = (short)(cx - sz / 2); pts[0].y = (short)(cy - sz);
		pts[1].x = (short)(cx + sz);     pts[1].y = (short)cy;
		pts[2].x = (short)(cx - sz / 2); pts[2].y = (short)(cy + sz);
	}

	XSetForeground(li->dpy, li->gc, li->fg);
	XFillPolygon(li->dpy, li->win, li->gc, pts, 3, Convex, CoordModeOrigin);
}

bool HTMLDetailsIsClosedEnv(HTMLEnv env) {
	HTMLEnv cur;
	HTMLEnv summary_env = NULL;

	for (cur = env; cur != NULL; cur = cur->penv) {
		HTMLTagID tid = HTMLTagToID(cur->tag);
		if (tid == TAG_SUMMARY && summary_env == NULL) {
			summary_env = cur;
		} else if (tid == TAG_DETAILS) {
			HTMLDetailsState *ds = (HTMLDetailsState *)cur->closure;
			if (ds != NULL && !ds->is_open) {
				/* Keep the first <summary> visible even when <details> is closed */
				if (summary_env != NULL &&
					(!ds->has_summary || ds->first_summary_env == summary_env)) {
					summary_env = NULL;
					continue;
				}
				return true;
			}
			summary_env = NULL;
		}
		if (tid == TAG_DOCUMENT)
			break;
	}

	return false;
}

void HTMLDetailsToggle(HTMLInfo li, int details_index) {
	if (li == NULL || details_index < 0 || details_index >= MAX_DETAILS_TRACKED)
		return;

	if (g_details_owner != li) {
		g_details_owner = li;
		g_details_toggled_mask = 0;
	}

	g_details_toggled_mask ^= (1U << (unsigned int)details_index);

	if (!li->is_repainting) {
		if (li->dpy != NULL && li->win != None) {
			XClearWindow(li->dpy, li->win);
		}
		HTMLRepaintFromDOM(li);
	}
}

void HTMLDetailsBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLDetailsState *ds;
	bool attr_open;
	int idx;

	if (g_details_owner != li) {
		g_details_owner = li;
		g_details_toggled_mask = 0;
		g_details_counter = 0;
	}

	if (env->penv != NULL && HTMLTagToID(env->penv->tag) == TAG_DOCUMENT) {
		/* Reset counter at the start of a fresh pass if needed */
	}

	idx = g_details_counter++;
	attr_open = (p != NULL && MLFindAttribute(p, "open") != NULL);
	if (idx >= 0 && idx < MAX_DETAILS_TRACKED &&
		(g_details_toggled_mask & (1U << (unsigned int)idx)) != 0) {
		attr_open = !attr_open;
	}

	ds = (HTMLDetailsState *)MPCGet(li->mp, sizeof(HTMLDetailsState));
	ds->index = idx;
	ds->is_open = attr_open;
	env->closure = ds;

	HTMLAddLineBreak(li, env);
}

void HTMLDetailsEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	(void)p;
	if (env != NULL && env->penv != NULL &&
		HTMLTagToID(env->penv->tag) == TAG_DOCUMENT) {
		g_details_counter = 0;
	}
	HTMLAddLineBreak(li, env);
}

void HTMLDetailsData(HTMLInfo li, HTMLEnv env, MLElement p) {
	if (HTMLDetailsIsClosedEnv(env))
		return;
	HTMLFillData(li, env, p);
}

void HTMLSummaryBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLEnv denv;
	HTMLDetailsState *ds = NULL;
	HTMLSummaryMarker *sm;
	HTMLBox box;
	XFontStruct *font;
	unsigned int h = 14;
	char *toggle_href;

	(void)p;
	denv = HTMLGetIDEnv(env, TAG_DETAILS);
	if (denv != NULL)
		ds = (HTMLDetailsState *)denv->closure;

	if (ds != NULL && !ds->has_summary) {
		ds->has_summary = true;
		ds->first_summary_env = env;
	}

	HTMLAddLineBreak(li, env);
	HTMLAddFontWeight(env->fi);

	font = HTMLGetFont(li, env);
	if (font != NULL)
		h = (unsigned int)(font->ascent + font->descent);

	sm = (HTMLSummaryMarker *)MPCGet(li->mp, sizeof(HTMLSummaryMarker));
	sm->li = li;
	sm->details_index = (ds != NULL) ? ds->index : 0;
	sm->is_open = (ds != NULL) ? ds->is_open : false;

	box = HTMLCreateBox(li, env);
	box->width = 16;
	box->height = h;
	box->baseline = (font != NULL) ? font->ascent : (int)h;
	box->render = RenderSummaryTriangle;
	box->closure = sm;
	HTMLEnvAddBox(li, env, box);

	/* Make both the disclosure triangle and summary text clickable via anchor routing */
	toggle_href = (char *)MPGet(li->mp, 48);
	snprintf(toggle_href, 48, "<a href=\"details-toggle:%d\">", sm->details_index);
	env->anchor = MLCreateTag(li->hs, toggle_href, strlen(toggle_href));
	HTMLAddAnchor(li, box, NULL, env->anchor);
}

void HTMLSummaryEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	(void)p;
	env->anchor = NULL;
	HTMLAddLineBreak(li, env);
}

void HTMLNoop(HTMLInfo li, HTMLEnv env, MLElement p) {
	(void)li;
	(void)env;
	(void)p;
}
