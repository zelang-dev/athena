/*
 * misc.c
 *
 * libhtml5 - HTML->X renderer
 */


#include <ctype.h>
#include "html.h"

static void RenderAnchor(HTMLInfo, HTMLBox, Region);

/*
 * RenderAnchor
 */
static void RenderAnchor(HTMLInfo li, HTMLBox box, Region r) {
}

void HTMLAnchorBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *value;
	HTMLBox box;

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

static bool HTMLIsInlineDisplay(HTMLInfo li, MLElement p) {
	char *val = HTMLGetCSSProp(li, p, "display");
	if (val == NULL)
		return(false);
	return(strcasecmp(val, "inline") == 0 ||
		strcasecmp(val, "inline-block") == 0 ||
		strcasecmp(val, "inline-flex") == 0 ||
		strcasecmp(val, "inline-grid") == 0);
}

static bool HTMLIsBlockDisplay(HTMLInfo li, MLElement p) {
	char *val = HTMLGetCSSProp(li, p, "display");
	if (val == NULL)
		return(false);
	return(strcasecmp(val, "block") == 0 ||
		strcasecmp(val, "flex") == 0 ||
		strcasecmp(val, "grid") == 0);
}

static bool HTMLIsFlexRow(HTMLInfo li, MLElement p) {
	char *disp = HTMLGetCSSProp(li, p, "display");
	if (disp == NULL)
		return(false);
	if (strcasecmp(disp, "flex") != 0 && strcasecmp(disp, "inline-flex") != 0)
		return(false);
	char *fdir = HTMLGetCSSProp(li, p, "flex-direction");
	return(fdir == NULL || strcasecmp(fdir, "row") == 0 || strcasecmp(fdir, "row-reverse") == 0);
}

void HTMLResolveColor(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *val;
	Pixel pixel;

	if (li == NULL || env == NULL || p == NULL)
		return;

	val = HTMLGetCSSProp(li, p, "color");
	if (val == NULL && env->tag != NULL && HTMLTagToID(env->tag) == TAG_FONT)
		val = MLFindAttribute(p, "color");

	if (val != NULL && *val != '\0' && GUIGetNamedColor(li->wd, val, &pixel) == 0) {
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
		if (strncasecmp(val, "rgb(", 4) == 0) {
			while (val[i] && val[i] != ')' && i < sizeof(tok) - 2) {
				tok[i] = val[i];
				i++;
			}
			if (val[i] == ')')
				tok[i++] = ')';
		} else {
			while (val[i] && !isspace((unsigned char)val[i]) && i < sizeof(tok) - 1) {
				tok[i] = val[i];
				i++;
			}
		}
		tok[i] = '\0';
		if (tok[0] != '\0' && GUIGetNamedColor(li->wd, tok, &pixel) == 0) {
			env->has_bg = true;
			env->bg = pixel;
			if (env->tag != NULL && HTMLTagToID(env->tag) == TAG_BODY) {
				li->bg = pixel;
				if (li->dpy != NULL && li->win != None)
					XSetWindowBackground(li->dpy, li->win, pixel);
			}
		}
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

	/* 2. Check flexbox justify-content and float */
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

	val = HTMLGetCSSProp(li, p, "float");
	if (val != NULL) {
		if (strcasecmp(val, "right") == 0) return(FLOW_RIGHT_JUSTIFY);
		if (strcasecmp(val, "left") == 0) return(FLOW_LEFT_JUSTIFY);
	}

	/* 3. Check legacy HTML align attribute */
	if (p != NULL) {
		aid = HTMLAttributeToID(p, "align");
		if (aid == ATTRIB_CENTER) return(FLOW_CENTER_JUSTIFY);
		if (aid == ATTRIB_RIGHT) return(FLOW_RIGHT_JUSTIFY);
		if (aid == ATTRIB_LEFT) return(FLOW_LEFT_JUSTIFY);
	}

	/* 4. Check class attribute for "center" or class-based centering */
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

void HTMLDivBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	env->ff = HTMLResolveAlignment(li, env, p, env->ff);
	env->is_flex_row = HTMLIsFlexRow(li, p);
	env->is_inline = HTMLIsInlineDisplay(li, p) ||
		(env->penv != NULL && env->penv->is_flex_row);

	if (!env->is_inline)
		HTMLAddLineBreak(li, env);

	dom_tagged(p, li->box, "id");
}

void HTMLDivEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	(void)p;
	if (!env->is_inline)
		HTMLAddLineBreak(li, env);
}

void HTMLSpanBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	env->ff = HTMLResolveAlignment(li, env, p, env->ff);
	env->is_flex_row = HTMLIsFlexRow(li, p);
	if (HTMLIsBlockDisplay(li, p) && !(env->penv != NULL && env->penv->is_flex_row)) {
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

void HTMLNoop(HTMLInfo li, HTMLEnv env, MLElement p) {
	(void)li;
	(void)env;
	(void)p;
}
