/*
 * text.c
 *
 * libhtml5 - HTML->X renderer
 */

#include "html.h"

#define TAB_EXPANSION 4

typedef struct TextStateP {
	char *s;
	size_t len;
} TextState;

/*
 *
 * Private functions
 *
 */
static void RenderText(HTMLInfo, HTMLBox, Region);
static char *ExpandTabs(HTMLInfo, char *, size_t, size_t);
static void LineMode(HTMLInfo, HTMLEnv, MLElement);
static void HTMLPreformatted(HTMLInfo, HTMLEnv, char *, size_t);

static bool BoxIsSelected(HTMLInfo li, HTMLBox box) {
	if (!li->has_selection)
		return false;

	int top_y = li->sel_y1 < li->sel_y2 ? li->sel_y1 : li->sel_y2;
	int bot_y = li->sel_y1 < li->sel_y2 ? li->sel_y2 : li->sel_y1;
	int start_x = (li->sel_y1 < li->sel_y2 || (li->sel_y1 == li->sel_y2 && li->sel_x1 <= li->sel_x2))
		? li->sel_x1 : li->sel_x2;
	int end_x = (li->sel_y1 < li->sel_y2 || (li->sel_y1 == li->sel_y2 && li->sel_x1 <= li->sel_x2))
		? li->sel_x2 : li->sel_x1;

	int box_top = box->y;
	int box_bot = box->y + (int)box->height;
	int box_left = box->x;
	int box_right = box->x + (int)box->width;

	if (box_bot < top_y || box_top > bot_y)
		return false;

	/* Single-line selection */
	if (top_y >= box_top && bot_y <= box_bot)
		return (box_right >= start_x && box_left <= end_x);

	/* First line of multi-line selection */
	if (top_y >= box_top && top_y <= box_bot)
		return (box_right >= start_x);

	/* Last line of multi-line selection */
	if (bot_y >= box_top && bot_y <= box_bot)
		return (box_left <= end_x);

	/* Middle lines */
	return true;
}

/*
 * RenderText
 */
static void RenderText(HTMLInfo li, HTMLBox box, Region r) {
	TextState *ts = (TextState *)box->closure;
	int x, y;
	bool selected;
	(void)r;

	if (ts == NULL || ts->s == NULL || ts->len == 0)
		return;

	XFontStruct *font = HTMLGetFont(li, box->env);
	XSetFont(li->dpy, li->gc, font->fid);

	y = box->y + font->ascent;
	x = box->x;
	selected = BoxIsSelected(li, box);

	if (selected) {
		XSetForeground(li->dpy, li->gc, li->fg);
		XFillRectangle(li->dpy, li->win, li->gc, x, box->y,
			box->width, (unsigned int)(font->ascent + font->descent));
		XSetForeground(li->dpy, li->gc, li->bg);
		XDrawString(li->dpy, li->win, li->gc, x, y, ts->s, (int)ts->len);
		XSetForeground(li->dpy, li->gc, li->fg);
		return;
	}

	if (box->env->anchor != NULL) {
		if (HTMLTestB(box, BOX_SELECT)) {
			XSetForeground(li->dpy, li->gc, li->anchor_select_color);
		} else {
			XSetForeground(li->dpy, li->gc, li->anchor_color);
		}

		XDrawString(li->dpy, li->win, li->gc, x, y, ts->s, (int)ts->len);
		XDrawLine(li->dpy, li->win, li->gc, x, y + font->descent - 1,
			x + box->width, y + font->descent - 1);

		XSetForeground(li->dpy, li->gc, li->fg);
	} else {
		if (box->env->has_fg)
			XSetForeground(li->dpy, li->gc, box->env->fg);
		XDrawString(li->dpy, li->win, li->gc, x, y, ts->s, (int)ts->len);
		if (box->env->underline) {
			XDrawLine(li->dpy, li->win, li->gc, x, y + 1,
				x + box->width, y + 1);
		}
		if (box->env->strike) {
			int sy = y - (font->ascent / 3);
			XDrawLine(li->dpy, li->win, li->gc, x, sy,
				x + box->width, sy);
		}
		if (box->env->has_fg)
			XSetForeground(li->dpy, li->gc, li->fg);
	}
}

/*
 * Decode UTF-8 bytes into ISO-8859-1 for X11 core fonts (XDrawString).
 * Output length is always <= slen.
 */
static char *utf8_to_latin1(MemPool mp, const char *s, size_t slen, size_t *out_len) {
	char *out = (char *)MPGet(mp, slen + 1);
	size_t i = 0, j = 0;

	while (i < slen) {
		unsigned char c = (unsigned char)s[i];
		if (c < 0x80) {
			out[j++] = (char)c;
			i++;
		} else if ((c & 0xE0) == 0xC0 && i + 1 < slen &&
			   ((unsigned char)s[i + 1] & 0xC0) == 0x80) {
			unsigned int cp = ((c & 0x1F) << 6) | ((unsigned char)s[i + 1] & 0x3F);
			out[j++] = (cp <= 0xFF) ? (char)(unsigned char)cp : '?';
			i += 2;
		} else if ((c & 0xF0) == 0xE0 && i + 2 < slen &&
			   ((unsigned char)s[i + 1] & 0xC0) == 0x80 &&
			   ((unsigned char)s[i + 2] & 0xC0) == 0x80) {
			unsigned int cp = ((c & 0x0F) << 12) |
				(((unsigned char)s[i + 1] & 0x3F) << 6) |
				((unsigned char)s[i + 2] & 0x3F);
			if (cp == 0x2013 || cp == 0x2014 || cp == 0x2212)
				out[j++] = '-';
			else if (cp == 0x2018 || cp == 0x2019)
				out[j++] = '\'';
			else if (cp == 0x201C || cp == 0x201D)
				out[j++] = '"';
			else if (cp == 0x2022)
				out[j++] = '*';
			else if (cp == 0x2026)
				out[j++] = '.';
			else
				out[j++] = '?';
			i += 3;
		} else if ((c & 0xF8) == 0xF0 && i + 3 < slen) {
			out[j++] = '?';
			i += 4;
		} else {
			out[j++] = (char)c;
			i++;
		}
	}
	out[j] = '\0';
	*out_len = j;
	return out;
}

/*
 * HTMLCreateTextBox
 */
HTMLBox HTMLCreateTextBox(HTMLInfo li, HTMLEnv env, char *s, size_t slen) {
	HTMLBox box;
	TextState *ts;
	HTMLBoxFlags bflags;
	XFontStruct *font = HTMLGetFont(li, env);

	if (s == NULL) {
		s = " ";
		slen = 1;
		bflags = BOX_SPACE;
	} else {
		s = utf8_to_latin1(li->mp, s, slen, &slen);
		bflags = BOX_NONE;
	}

	ts = (TextState *)MPCGet(li->mp, sizeof(TextState));
	ts->s = s;
	ts->len = slen;

	box = HTMLCreateBox(li, env);
	HTMLSetB(box, bflags);
	box->closure = ts;
	box->render = RenderText;
	box->width = XTextWidth(font, s, slen);
	box->height = font->ascent + font->descent + li->textLineSpace;
	box->baseline = font->ascent + li->textLineSpace;
	li->box = box;
	if (li->textboxes != NULL)
		GListAddTail(li->textboxes, box);

	return(box);
}

/*
 * HTMLPreformatted - basically, the guts of LineMode()
 */
static void HTMLPreformatted(HTMLInfo li, HTMLEnv env, char *text, size_t len) {
	char *cp, *lastcp, *start;
	size_t ptlen;
	char *s;
	bool tabbed;

	lastcp = text + len;
	tabbed = false;
	for (ptlen = 0, start = cp = text; cp < lastcp; cp++) {
		if (*cp == '\r') continue;
		else if (*cp == '\n') {
			if (tabbed) {
				s = ExpandTabs(li, start, cp - start, ptlen);
				HTMLEnvAddBox(li, env, HTMLCreateTextBox(li, env, s, ptlen));
			} else {
				HTMLEnvAddBox(li, env, HTMLCreateTextBox(li, env, start, ptlen));
			}

			HTMLAddLineBreak(li, env);

			ptlen = 0;
			start = cp + 1;
			tabbed = false;
		} else if (*cp == '\t') {
			ptlen += TAB_EXPANSION;
			tabbed = true;
		} else ptlen++;
	}

	if (tabbed) {
		s = ExpandTabs(li, start, cp - start, ptlen);
		HTMLEnvAddBox(li, env, HTMLCreateTextBox(li, env, s, ptlen));
	} else {
		HTMLEnvAddBox(li, env, HTMLCreateTextBox(li, env, start, ptlen));
	}
}

/*
 *
 * Public functions
 *
 */

/*
 * ExpandTabs
 */
static char *ExpandTabs(HTMLInfo li, char *t, size_t len, size_t tlen) {
	char *s, *cp, *lastcp, *xs;

	lastcp = t + len;
	s = (char *)MPGet(li->mp, tlen);
	for (cp = t, xs = s; cp < lastcp; cp++) {
		if (*cp == '\t') {
			memset(xs, ' ', TAB_EXPANSION);
			xs += TAB_EXPANSION;
		} else if (*cp != '\r') {
			*xs = *cp;
			xs++;
		}
	}

	return(s);
}

/*
 * LineMode
 */
static void LineMode(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *text;
	size_t len;

	MLGetText(p, &text, &len);
	if (text == NULL) return;

	HTMLPreformatted(li, env, text, len);
}

/*
 * HTMLPlainData
 */
void HTMLPlainData(HTMLInfo li, HTMLEnv env, MLElement p) {
	LineMode(li, env, p);
}

/*
 * HTMLPreData
 */
void HTMLPreData(HTMLInfo li, HTMLEnv env, MLElement p) {
	LineMode(li, env, p);
}

/*
 * HTMLFillData
 */
void HTMLFillData(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *s, *cp, *lastcp;
	bool found_space;
	char *text;
	size_t len;

	MLGetText(p, &text, &len);
	if (text == NULL) return;

	if (li->formatted) HTMLPreformatted(li, env, text, len);
	else {
		for (lastcp = text + len, cp = text; cp < lastcp; ) {
			for (found_space = false; cp < lastcp && isspace8(*cp); cp++) {
				found_space = true;
			}

			if (found_space) {
				HTMLEnvAddBox(li, env, HTMLCreateTextBox(li, env, NULL, 0));
			}
			if (cp == lastcp) break;

			for (s = cp; cp < lastcp && !isspace8(*cp); cp++)
				;

			HTMLBox text_box = HTMLCreateTextBox(li, env, s, cp - s);
			HTMLEnvAddBox(li, env, text_box);
		}
	}

	dom_tagged(p, li->box, "id");
}

void HTMLPreBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLSetFontFixed(env->fi);
	li->formatted = true;	/* would anyone actually nest PREs? - djhjr */
}

void HTMLPreEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	li->formatted = false;	/* nah... - djhjr */
}

void HTMLPlainEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
}

void HTMLPlainBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLSetFontFixed(env->fi);
}

void HTMLNoFrameBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
}

/*
 * HTMLNoFrameEnd
 */
void HTMLNoFrameEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
}

/*
 * HTMLGetText
 */
char *HTMLGetEnvText(MemPool mp, HTMLEnv env) {
	HTMLObject c, b, e;
	char *text, *str;
	size_t tlen = 0;
	size_t len;
	GList list = env->slist;

	if (GListEmpty(list)) return(NULL);

	e = (HTMLObject)GListGetTail(list);
	for (b = c = (HTMLObject)GListGetHead(list); c != NULL;
		c = (HTMLObject)GListGetNext(list)) {
		if (c != b && c != e) {
			if (c->type != HTML_ENV) {
				MLGetText(c->o.p, &str, &len);
				tlen += len;
			}
		}
	}

	text = MPGet(mp, tlen + 1);

	tlen = 0;
	for (c = (HTMLObject)GListGetHead(list); c != NULL;
		c = (HTMLObject)GListGetNext(list)) {
		if (c != b && c != e) {
			if (c->type != HTML_ENV) {
				MLGetText(c->o.p, &str, &len);
				strncpy(text + tlen, str, len);
				tlen += len;
			}
		}
	}
	text[tlen] = '\0';

	return(text);
}

/*
 * HTMLAddLineBreak
 */
void HTMLAddLineBreak(HTMLInfo li, HTMLEnv env) {
	HTMLBox box = HTMLCreateBox(li, env);
	li->box = box;
	HTMLSetB(box, BOX_LINEBREAK);
	HTMLEnvAddBox(li, env, box);
}

/*
 * HTMLAddBlankLine
 */
void HTMLAddBlankLine(HTMLInfo li, HTMLEnv env) {
	HTMLBox box;

	HTMLAddLineBreak(li, env);

	box = HTMLCreateBox(li, env);
	box->height = 6;
	box->width = 0;            /* really really want this to be zero */
	HTMLEnvAddBox(li, env, box);

	HTMLAddLineBreak(li, env);
}

/*
 * HTMLStringSpacify
 *
 * Turns all whitespace to spaces
 */
void HTMLStringSpacify(char *s, size_t len) {
	char *cp, *lastcp = s + len;

	for (cp = s; cp < lastcp; cp++) {
		if (isspace8(*cp)) *cp = ' ';
	}
}

typedef struct {
	char *buf;
	size_t len;
	size_t cap;
	int    last_y;
	bool   has_prev;
} SelBuf;

static void sel_append(SelBuf *sb, const char *s, size_t n) {
	if (!s || n == 0)
		return;
	if (sb->len + n + 2 > sb->cap) {
		size_t new_cap = sb->cap ? sb->cap * 2 : 512;
		while (new_cap < sb->len + n + 2)
			new_cap *= 2;
		char *nb = (char *)realloc(sb->buf, new_cap);
		if (!nb)
			return;
		sb->buf = nb;
		sb->cap = new_cap;
	}
	memcpy(sb->buf + sb->len, s, n);
	sb->len += n;
	sb->buf[sb->len] = '\0';
}

static void collect_env_text(HTMLInfo li, HTMLBox box, bool select_all, SelBuf *sb) {
	if (!box)
		return;

	if (box->render == RenderText) {
		TextState *ts = (TextState *)box->closure;
		if (ts && ts->s && ts->len > 0 && (select_all || BoxIsSelected(li, box))) {
			if (sb->has_prev) {
				if (box->y > sb->last_y + 3)
					sel_append(sb, "\n", 1);
				else if (sb->len > 0 && sb->buf[sb->len - 1] != ' ' && sb->buf[sb->len - 1] != '\n')
					sel_append(sb, " ", 1);
			}
			sel_append(sb, ts->s, ts->len);
			sb->last_y = box->y;
			sb->has_prev = true;
		}
		return;
	}

	if (box->env->blist != NULL) {
		HTMLBox child;
		for (child = (HTMLBox)GListGetHead(box->env->blist); child != NULL;
			child = (HTMLBox)GListGetNext(box->env->blist)) {
			collect_env_text(li, child, select_all, sb);
		}
	}
}

char *HTMLGetTextRange(void *closure, int x1, int y1, int x2, int y2, bool select_all) {
	HTMLInfo li = (HTMLInfo)closure;
	SelBuf sb = {NULL, 0, 0, 0, false};

	if (!li)
		return NULL;

	if (select_all) {
		li->has_selection = true;
		li->sel_x1 = 0;
		li->sel_y1 = 0;
		li->sel_x2 = 1000000;
		li->sel_y2 = 1000000;
	} else if (x1 == x2 && y1 == y2) {
		li->has_selection = false;
	} else {
		li->has_selection = true;
		li->sel_x1 = x1;
		li->sel_y1 = y1;
		li->sel_x2 = x2;
		li->sel_y2 = y2;
	}

	if (li->textboxes != NULL && (li->has_selection || select_all)) {
		HTMLBox box;
		for (box = (HTMLBox)GListGetHead(li->textboxes); box != NULL;
			box = (HTMLBox)GListGetNext(li->textboxes)) {
			if (box->render != RenderText)
				continue;
			TextState *ts = (TextState *)box->closure;
			if (ts && ts->s && ts->len > 0 && (select_all || BoxIsSelected(li, box))) {
				if (sb.has_prev) {
					if (box->y > sb.last_y + 3)
						sel_append(&sb, "\n", 1);
					else if (sb.len > 0 && sb.buf[sb.len - 1] != ' ' && sb.buf[sb.len - 1] != '\n')
						sel_append(&sb, " ", 1);
				}
				sel_append(&sb, ts->s, ts->len);
				sb.last_y = box->y;
				sb.has_prev = true;
			}
		}
	}

	if (li->dpy != NULL && li->win != None) {
		XClearArea(li->dpy, li->win, 0, 0, 0, 0, True);
	}

	return sb.buf;
}
