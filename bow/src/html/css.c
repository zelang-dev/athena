/*
 * css.c
 */

#include <ctype.h>
#include <string.h>
#include "Bow.h"
#include "css.h"

struct CSSPropertyP {
	CSSRule cr;
	char *name;
	char *value;
	bool important;
};

struct CSSVarP {
	char *name;
	char *value;
};

typedef struct CSSVarP *CSSVar;

#define MAX_SELECTOR_CLASSES 8
#define MAX_SELECTOR_ATTRS   4

typedef struct {
	char *name;
	char op;     /* 0 = presence, '=' exact, '~' word, '*' substr, '^' prefix, '$' suffix */
	char *val;
} CSSAttrMatch;

typedef enum {
	COMB_DESCENDANT = 0, /* ' ' */
	COMB_CHILD,          /* '>' */
	COMB_ADJ_SIBLING,    /* '+' */
	COMB_GEN_SIBLING     /* '~' */
} CSSCombinator;

struct CSSSelectorP {
	char *tag;
	char *id;
	char *classes[MAX_SELECTOR_CLASSES];
	int   num_classes;
	char *pclass;
	char *raw_attrs;
	CSSAttrMatch attrs[MAX_SELECTOR_ATTRS];
	int   num_attrs;
	bool  unsupported_attr;
	CSSCombinator combinator;
};

struct CSSRuleP {
	GList selectors;
	GList properties;
	int   order;
};

struct CSSInputP {
	char *b;
	size_t blen;
	char *cp;
	char *ep;
};

struct CSSContextP {
	MemPool mp;
	BowContext cs;

	GList inputs;
	GList rules;
	GList props;
	GList vars;
	int   rule_seq;

	CSSProc proc;
	void *closure;
	BowTask task;
};

typedef struct CSSInputP *CSSInput;

static char *ParseSpace(char *, char *);
static CSSSelector ParseSelector2(MemPool, char *, size_t);
static GList ParseSelector1(MemPool, char *, size_t);
static GList ParseSelector(MemPool, char *, size_t);
static CSSProperty ParseProperty(MemPool, char *, size_t);
static GList ParseProperties(MemPool, char *, size_t);
static bool ParseRule(CSSContext, CSSInput);
static bool ParseAt(CSSContext, CSSInput);
static void ParseCSS(CSSContext);
static int scompare(char *, char *);
static bool SelectorListMatch(GList, GList);
static char *ParseToChar(char *, char *, int, bool);

static char *ParseToChar(char *cp, char *ep, int c, bool chkws) {
	bool sq = false, dq = false, esc = false;

	while (cp < ep) {
		if (esc) {
			esc = false;
		} else if (*cp == '\\') {
			esc = true;
		} else if (dq) {
			if (*cp == '"') dq = false;
		} else if (sq) {
			if (*cp == '\'') sq = false;
		} else if (*cp == '"') {
			dq = true;
		} else if (*cp == '\'') {
			sq = true;
		} else if (*cp == c) {
			return(cp);
		} else if (chkws && isspace8(*cp)) {
			return(cp);
		} else if (*cp == '{') {
			if ((cp = ParseToChar(cp + 1, ep, '}', false)) == NULL) return(NULL);
		} else if (*cp == '(') {
			if ((cp = ParseToChar(cp + 1, ep, ')', false)) == NULL) return(NULL);
		} else if (*cp == '[') {
			if ((cp = ParseToChar(cp + 1, ep, ']', false)) == NULL) return(NULL);
		}
		cp++;
	}

	return(NULL);
}

static bool MediaQueryMatchesDesktop(const char *prelude, size_t len) {
	char buf[512];
	size_t n = (len < sizeof(buf) - 1) ? len : sizeof(buf) - 1;
	size_t i;

	for (i = 0; i < n; i++)
		buf[i] = (char)tolower((unsigned char)prelude[i]);
	buf[n] = '\0';

	if (strstr(buf, "print") != NULL && strstr(buf, "screen") == NULL && strstr(buf, "all") == NULL)
		return false;

	const char *mw = strstr(buf, "max-width");
	if (mw != NULL) {
		const char *colon = strchr(mw, ':');
		if (colon != NULL) {
			int val = atoi(colon + 1);
			if (val > 0 && val < 720)
				return false;
		}
	}

	const char *minw = strstr(buf, "min-width");
	if (minw != NULL) {
		const char *colon = strchr(minw, ':');
		if (colon != NULL) {
			int val = atoi(colon + 1);
			if (val > 1280)
				return false;
		}
	}

	return true;
}

static bool ParseAt(CSSContext css, CSSInput ci) {
	char *start = ci->cp;
	char *brace = NULL;
	char *semi = NULL;

	while (ci->cp < ci->ep) {
		if (*ci->cp == '{') {
			brace = ci->cp;
			break;
		} else if (*ci->cp == ';') {
			semi = ci->cp;
			break;
		}
		ci->cp++;
	}

	if (semi != NULL) {
		ci->cp = semi + 1;
		return(true);
	}
	if (brace == NULL) {
		ci->cp = ci->ep;
		return(false);
	}

	char *end_brace = ParseToChar(brace + 1, ci->ep, '}', false);
	if (end_brace == NULL) {
		ci->cp = ci->ep;
		return(false);
	}

	size_t plen = (size_t)(brace - start);
	bool enter_block = false;
	if (plen >= 6 && strncasecmp(start, "@media", 6) == 0) {
		enter_block = MediaQueryMatchesDesktop(start + 6, plen - 6);
	} else if (plen >= 9 && strncasecmp(start, "@supports", 9) == 0) {
		enter_block = true;
	} else if (plen >= 6 && strncasecmp(start, "@layer", 6) == 0) {
		enter_block = true;
	}

	if (enter_block) {
		CSSInput sub = (CSSInput)MPCGet(css->mp, sizeof(struct CSSInputP));
		sub->b = brace + 1;
		sub->blen = (size_t)(end_brace - (brace + 1));
		sub->cp = sub->b;
		sub->ep = end_brace;
		GListAddHead(css->inputs, sub);
		ci->cp = end_brace + 1;
		ParseCSS(css);
		return(true);
	}

	ci->cp = end_brace + 1;
	return(true);
}

static char *ParseSpace(char *s, char *e) {
	bool sc = false, ec = false, ic = false;

	if (s == NULL || e == NULL || s >= e)
		return(NULL);

	while (s < e) {
		if (ic) {
			if (ec && *s == '/') ic = false;
			else if (*s == '*') ec = true;
			else ec = false;
		} else if (sc && *s == '*') {
			ic = true;
		} else if (*s == '/') {
			sc = true;
		} else if (!isspace8(*s)) {
			return(s);
		} else {
			sc = false;
		}
		s++;
	}

	return(NULL);
}

static CSSProperty ParseProperty(MemPool mp, char *s, size_t slen) {
	char *ep, *colon, *x;
	CSSProperty prop;

	ep = s + slen;

	if ((s = ParseSpace(s, ep)) == NULL) return(NULL);
	if ((colon = ParseToChar(s, ep, ':', true)) == NULL) return(NULL);

	prop = (CSSProperty)MPCGet(mp, sizeof(struct CSSPropertyP));
	prop->name = (char *)MPGet(mp, colon - s + 1);
	strncpy(prop->name, s, colon - s);
	prop->name[colon - s] = '\0';

	if (*colon != ':') {
		if ((colon = ParseToChar(colon, ep, ':', false)) == NULL) return(NULL);
	}

	if ((s = ParseSpace(colon + 1, ep)) == NULL) return(NULL);

	while (ep > s && isspace8(*(ep - 1))) ep--;

	if ((size_t)(ep - s) >= 10 && strncasecmp(ep - 10, "!important", 10) == 0) {
		prop->important = true;
		ep -= 10;
		while (ep > s && isspace8(*(ep - 1))) ep--;
	} else if ((size_t)(ep - s) >= 9 && strncasecmp(ep - 9, "important", 9) == 0) {
		char *bang = ep - 10;
		while (bang > s && isspace8(*bang)) bang--;
		if (bang >= s && *bang == '!') {
			prop->important = true;
			ep = bang;
			while (ep > s && isspace8(*(ep - 1))) ep--;
		}
	}

	prop->value = (char *)MPGet(mp, ep - s + 1);
	x = prop->value;
	while (s < ep) {
		*x++ = *s++;
	}
	*x = '\0';

	if (strlen(prop->name) == 0 || strlen(prop->value) == 0) return(NULL);

	return(prop);
}

static GList ParseProperties(MemPool mp, char *s, size_t slen) {
	char *last;
	char *ep;
	GList properties;
	CSSProperty prop;

	properties = GListCreateX(mp);

	ep = s + slen;
	while (s < ep) {
		last = s;
		s = ParseToChar(s, ep, ';', false);
		if (s == NULL) s = ep;

		if (last < s && (prop = ParseProperty(mp, last, s - last)) != NULL) {
			GListAddTail(properties, prop);
		}

		s++;
	}

	if (GListGetHead(properties) == NULL) return(NULL);

	return(properties);
}

static void ParseAttrSelector(MemPool mp, CSSSelector cs, char *buf, size_t len) {
	char *eq = NULL;
	size_t i;

	if (cs->num_attrs >= MAX_SELECTOR_ATTRS) {
		cs->unsupported_attr = true;
		return;
	}

	while (len > 0 && isspace8(*buf)) { buf++; len--; }
	while (len > 0 && isspace8(buf[len - 1])) len--;
	if (len == 0) return;

	for (i = 0; i < len; i++) {
		if (buf[i] == '=') {
			eq = buf + i;
			break;
		}
	}

	CSSAttrMatch *am = &cs->attrs[cs->num_attrs++];
	if (eq == NULL) {
		am->name = (char *)MPGet(mp, len + 1);
		memcpy(am->name, buf, len);
		am->name[len] = '\0';
		am->op = 0;
		am->val = NULL;
		return;
	}

	char op = '=';
	char *name_end = eq;
	if (eq > buf && (eq[-1] == '~' || eq[-1] == '*' || eq[-1] == '^' || eq[-1] == '$' || eq[-1] == '|')) {
		op = eq[-1];
		name_end = eq - 1;
	}
	while (name_end > buf && isspace8(*(name_end - 1))) name_end--;

	size_t nlen = (size_t)(name_end - buf);
	am->name = (char *)MPGet(mp, nlen + 1);
	memcpy(am->name, buf, nlen);
	am->name[nlen] = '\0';
	am->op = op;

	char *v = eq + 1;
	char *vend = buf + len;
	while (v < vend && isspace8(*v)) v++;
	while (vend > v && isspace8(*(vend - 1))) vend--;
	if (vend - v >= 2 && ((*v == '"' && vend[-1] == '"') || (*v == '\'' && vend[-1] == '\''))) {
		v++;
		vend--;
	}
	size_t vlen = (size_t)(vend - v);
	am->val = (char *)MPGet(mp, vlen + 1);
	memcpy(am->val, v, vlen);
	am->val[vlen] = '\0';
}

static CSSSelector ParseSelector2(MemPool mp, char *s, size_t slen) {
	CSSSelector cs;
	char *tag = NULL;
	char *id = NULL;
	char *pclass = NULL;
	char *ep;
	char *t;

	cs = (CSSSelector)MPCGet(mp, sizeof(struct CSSSelectorP));

	t = MPGet(mp, slen + 1);
	strncpy(t, s, slen);
	t[slen] = '\0';
	s = t;
	ep = s + slen;

	if (*s != '#' && *s != '.' && *s != ':' && *s != '[') {
		if (*s != '*')
			tag = s;
		while (s < ep && *s != '#' && *s != '.' && *s != ':' && *s != '[')
			s++;
	}

	while (s < ep) {
		char kind = *s;
		*s++ = '\0';
		if (kind == '[') {
			char *astart = s;
			while (s < ep && *s != ']') s++;
			ParseAttrSelector(mp, cs, astart, (size_t)(s - astart));
			if (s < ep) *s++ = '\0';
			continue;
		}

		char *val = s;
		int parens = 0;
		while (s < ep) {
			if (*s == '(') parens++;
			else if (*s == ')' && parens > 0) parens--;
			else if (parens == 0 && (*s == '#' || *s == '.' || *s == ':' || *s == '['))
				break;
			s++;
		}
		if (kind == '#') id = val;
		else if (kind == '.' && cs->num_classes < MAX_SELECTOR_CLASSES)
			cs->classes[cs->num_classes++] = val;
		else if (kind == ':') pclass = val;
	}

	cs->tag = tag;
	cs->id = id;
	cs->pclass = pclass;

	return(cs);
}

static bool class_token_match(const char *attr_classes, const char *target_class) {
	size_t tlen;
	const char *p;
	if (!attr_classes || !target_class || !*target_class)
		return false;
	tlen = strlen(target_class);
	p = attr_classes;
	while (*p) {
		while (*p && isspace8(*p)) p++;
		if (!*p) break;
		const char *end = p;
		while (*end && !isspace8(*end)) end++;
		if ((size_t)(end - p) == tlen && strncasecmp(p, target_class, tlen) == 0)
			return true;
		p = end;
	}
	return false;
}

static bool AttrSelectorMatch(const CSSAttrMatch *am, const char *raw_attrs) {
	if (!raw_attrs || !*raw_attrs || !am->name)
		return false;

	size_t nlen = strlen(am->name);
	const char *p = raw_attrs;
	while (*p) {
		const char *line_end = strchr(p, '\n');
		if (!line_end) line_end = p + strlen(p);
		const char *eq = memchr(p, '=', (size_t)(line_end - p));
		size_t klen = eq ? (size_t)(eq - p) : (size_t)(line_end - p);
		if (klen == nlen && strncasecmp(p, am->name, nlen) == 0) {
			if (am->op == 0) return true;
			if (!eq || !am->val) return false;
			const char *v = eq + 1;
			size_t vlen = (size_t)(line_end - v);
			size_t tlen = strlen(am->val);
			if (am->op == '=')
				return (vlen == tlen && strncasecmp(v, am->val, tlen) == 0);
			if (am->op == '*' && tlen > 0) {
				char tmp[256];
				size_t cpy = vlen < sizeof(tmp) - 1 ? vlen : sizeof(tmp) - 1;
				memcpy(tmp, v, cpy);
				tmp[cpy] = '\0';
				return (strstr(tmp, am->val) != NULL);
			}
			if (am->op == '~') {
				char tmp[256];
				size_t cpy = vlen < sizeof(tmp) - 1 ? vlen : sizeof(tmp) - 1;
				memcpy(tmp, v, cpy);
				tmp[cpy] = '\0';
				return class_token_match(tmp, am->val);
			}
			return true;
		}
		p = (*line_end == '\n') ? line_end + 1 : line_end;
	}
	return false;
}

static bool SelectorSingleMatch(CSSSelector rule_sel, CSSSelector elem_sel) {
	int i;
	if (!rule_sel || !elem_sel)
		return false;
	if (rule_sel->unsupported_attr)
		return false;
	if (rule_sel->tag != NULL && scompare(elem_sel->tag, rule_sel->tag) != 0)
		return false;
	if (rule_sel->id != NULL && scompare(elem_sel->id, rule_sel->id) != 0)
		return false;

	for (i = 0; i < rule_sel->num_classes; i++) {
		bool matched = false;
		int j;
		for (j = 0; j < elem_sel->num_classes; j++) {
			if (class_token_match(elem_sel->classes[j], rule_sel->classes[i])) {
				matched = true;
				break;
			}
		}
		if (!matched)
			return false;
	}

	for (i = 0; i < rule_sel->num_attrs; i++) {
		if (!AttrSelectorMatch(&rule_sel->attrs[i], elem_sel->raw_attrs))
			return false;
	}

	if (rule_sel->pclass != NULL) {
		if (strcasecmp(rule_sel->pclass, "hover") == 0 ||
			strcasecmp(rule_sel->pclass, "focus") == 0 ||
			strcasecmp(rule_sel->pclass, "active") == 0 ||
			strcasecmp(rule_sel->pclass, "before") == 0 ||
			strcasecmp(rule_sel->pclass, "after") == 0 ||
			strcasecmp(rule_sel->pclass, "visited") == 0)
			return false;
	}
	return true;
}

static bool SelectorListMatch(GList slist1, GList slist2) {
	CSSSelector r_tail, e_head;
	if (slist1 == NULL || slist2 == NULL)
		return false;

	r_tail = (CSSSelector)GListGetTail(slist1);
	e_head = (CSSSelector)GListGetHead(slist2);
	if (!SelectorSingleMatch(r_tail, e_head))
		return false;

	CSSCombinator pending_comb = r_tail->combinator;
	CSSSelector r_cur = (CSSSelector)GListGetPrev(slist1);
	CSSSelector e_cur = (CSSSelector)GListGetNext(slist2);

	while (r_cur != NULL) {
		if (pending_comb == COMB_CHILD) {
			if (e_cur == NULL || !SelectorSingleMatch(r_cur, e_cur))
				return false;
			pending_comb = r_cur->combinator;
			e_cur = (CSSSelector)GListGetNext(slist2);
		} else {
			bool found = false;
			while (e_cur != NULL) {
				if (SelectorSingleMatch(r_cur, e_cur)) {
					found = true;
					pending_comb = r_cur->combinator;
					e_cur = (CSSSelector)GListGetNext(slist2);
					break;
				}
				e_cur = (CSSSelector)GListGetNext(slist2);
			}
			if (!found)
				return false;
		}
		r_cur = (CSSSelector)GListGetPrev(slist1);
	}

	return true;
}

static int SelectorListSpecificity(GList slist) {
	CSSSelector cs;
	int score = 0;
	for (cs = (CSSSelector)GListGetHead(slist); cs != NULL;
		cs = (CSSSelector)GListGetNext(slist)) {
		if (cs->id != NULL) score += 100;
		score += cs->num_classes * 10;
		score += cs->num_attrs * 10;
		if (cs->pclass != NULL) score += 10;
		if (cs->tag != NULL) score += 1;
	}
	return score;
}

static void CSSStoreVar(CSSContext css, const char *name, const char *val) {
	CSSVar v;
	for (v = (CSSVar)GListGetHead(css->vars); v != NULL;
		v = (CSSVar)GListGetNext(css->vars)) {
		if (strcmp(v->name, name) == 0) {
			v->value = (char *)MPGet(css->mp, strlen(val) + 1);
			strcpy(v->value, val);
			return;
		}
	}
	v = (CSSVar)MPCGet(css->mp, sizeof(struct CSSVarP));
	v->name = (char *)MPGet(css->mp, strlen(name) + 1);
	strcpy(v->name, name);
	v->value = (char *)MPGet(css->mp, strlen(val) + 1);
	strcpy(v->value, val);
	GListAddTail(css->vars, v);
}

static char *CSSResolveVarValue(CSSContext css, char *val, int depth) {
	if (!css || !val || depth > 6)
		return val;
	if (strncasecmp(val, "var(", 4) != 0)
		return val;

	const char *p = val + 4;
	while (*p && isspace8(*p)) p++;
	const char *name_start = p;
	while (*p && *p != ',' && *p != ')' && !isspace8(*p)) p++;
	size_t nlen = (size_t)(p - name_start);
	if (nlen > 0 && nlen < 128) {
		char vname[128];
		memcpy(vname, name_start, nlen);
		vname[nlen] = '\0';
		CSSVar v;
		for (v = (CSSVar)GListGetHead(css->vars); v != NULL;
			v = (CSSVar)GListGetNext(css->vars)) {
			if (strcmp(v->name, vname) == 0 && v->value && *v->value) {
				return CSSResolveVarValue(css, v->value, depth + 1);
			}
		}
	}

	int parens = 1;
	p = val + 4;
	const char *fb = NULL;
	while (*p) {
		if (*p == '(') parens++;
		else if (*p == ')') {
			if (--parens <= 0) break;
		} else if (*p == ',' && parens == 1 && fb == NULL) {
			fb = p + 1;
		}
		p++;
	}
	if (fb != NULL) {
		while (*fb && isspace8(*fb)) fb++;
		size_t flen = (size_t)(p - fb);
		while (flen > 0 && isspace8(fb[flen - 1])) flen--;
		if (flen > 0) {
			char *out = (char *)MPGet(css->mp, flen + 1);
			memcpy(out, fb, flen);
			out[flen] = '\0';
			return CSSResolveVarValue(css, out, depth + 1);
		}
	}
	return val;
}

char *CSSFindProperty(CSSContext css, GList selectors, char *name) {
	CSSProperty p;
	GList xlist;
	char *best_val = NULL;
	int best_spec = -1;
	int best_order = -1;

	if (css == NULL || selectors == NULL || name == NULL)
		return NULL;

	for (p = (CSSProperty)GListGetHead(css->props); p != NULL;
		p = (CSSProperty)GListGetNext(css->props)) {
		if (scompare(p->name, name) == 0 && p->cr != NULL) {
			for (xlist = (GList)GListGetHead(p->cr->selectors); xlist != NULL;
				xlist = (GList)GListGetNext(p->cr->selectors)) {
				if (SelectorListMatch(xlist, selectors)) {
					int spec = SelectorListSpecificity(xlist) + (p->important ? 10000 : 0);
					if (spec > best_spec || (spec == best_spec && p->cr->order >= best_order)) {
						best_spec = spec;
						best_order = p->cr->order;
						best_val = p->value;
					}
					break;
				}
			}
		}
	}

	return CSSResolveVarValue(css, best_val, 0);
}

static GList ParseSelector1(MemPool mp, char *s, size_t slen) {
	char *ep = s + slen;
	char *cp;
	char *last;
	CSSSelector cs;
	GList selectors;
	CSSCombinator next_comb = COMB_DESCENDANT;

	if ((s = ParseSpace(s, ep)) == NULL) return(NULL);

	selectors = GListCreateX(mp);

	last = s;
	cp = s;
	while (cp < ep) {
		if (isspace8(*cp) || *cp == '>' || *cp == '+' || *cp == '~') {
			if (last < cp) {
				if ((cs = ParseSelector2(mp, last, cp - last)) != NULL) {
					cs->combinator = next_comb;
					GListAddTail(selectors, cs);
					next_comb = COMB_DESCENDANT;
				}
			}
			while (cp < ep && (isspace8(*cp) || *cp == '>' || *cp == '+' || *cp == '~')) {
				if (*cp == '>') next_comb = COMB_CHILD;
				else if (*cp == '+') next_comb = COMB_ADJ_SIBLING;
				else if (*cp == '~') next_comb = COMB_GEN_SIBLING;
				cp++;
			}
			last = cp;
		} else {
			if (*cp == '[') {
				char *endb = ParseToChar(cp + 1, ep, ']', false);
				cp = endb ? endb + 1 : ep;
			} else if (*cp == '(') {
				char *endp = ParseToChar(cp + 1, ep, ')', false);
				cp = endp ? endp + 1 : ep;
			} else {
				cp++;
			}
		}
	}

	if (last < cp) {
		if ((cs = ParseSelector2(mp, last, cp - last)) != NULL) {
			cs->combinator = next_comb;
			GListAddTail(selectors, cs);
		}
	}

	if (GListGetHead(selectors) == NULL) return(NULL);

	return(selectors);
}

static GList ParseSelector(MemPool mp, char *s, size_t slen) {
	GList slist, xlist;
	char *ep;
	char *last;

	slist = GListCreateX(mp);

	ep = s + slen;
	while (s < ep) {
		last = s;
		s = ParseToChar(s, ep, ',', false);
		if (s == NULL) s = ep;

		if (last < s && (xlist = ParseSelector1(mp, last, s - last)) != NULL) {
			GListAddTail(slist, xlist);
		}
		s++;
	}

	if (GListGetHead(slist) == NULL) return(NULL);

	return(slist);
}

static int scompare(char *s1, char *s2) {
	if (s1 == s2) return(0);
	if (s1 == NULL || s2 == NULL) return(-1);
	if (strlen(s1) != strlen(s2)) return(-1);
	return(strcasecmp(s1, s2));
}

static bool ParseRule(CSSContext css, CSSInput ci) {
	char *last;
	GList slist;
	GList plist;
	CSSRule cr;

	last = ci->cp;
	if ((ci->cp = ParseToChar(ci->cp, ci->ep, '{', false)) == NULL) {
		ci->cp = ci->ep;
		return(false);
	}

	slist = ParseSelector(css->mp, last, ci->cp - last);

	ci->cp++;
	last = ci->cp;
	if ((ci->cp = ParseToChar(ci->cp, ci->ep, '}', false)) == NULL) {
		ci->cp = ci->ep;
		return(false);
	}

	plist = ParseProperties(css->mp, last, ci->cp - last);
	ci->cp++;

	if (plist == NULL || GListGetHead(plist) == NULL ||
		slist == NULL || GListGetHead(slist) == NULL) return(true);

	cr = (CSSRule)MPCGet(css->mp, sizeof(struct CSSRuleP));
	cr->selectors = slist;
	cr->properties = plist;
	cr->order = css->rule_seq++;
	GListAddTail(css->rules, cr);

	CSSProperty p;
	for (p = (CSSProperty)GListGetHead(plist); p != NULL;
		p = (CSSProperty)GListGetNext(plist)) {
		if (strncmp(p->name, "--", 2) == 0) {
			CSSStoreVar(css, p->name, p->value);
		}
		p->cr = cr;
		GListAddTail(css->props, p);
	}

	return(true);
}

static void ParseCSS(CSSContext css) {
	CSSInput ci = (CSSInput)GListGetHead(css->inputs);

	if (ci == NULL) {
		if (css->proc == NULL) return;
		return;
	}

	ci->cp = ParseSpace(ci->cp, ci->ep);
	while (ci->cp != NULL && ci->cp < ci->ep) {
		if (*ci->cp == '@') {
			if (!ParseAt(css, ci)) return;
		} else if (!ParseRule(css, ci)) {
			return;
		}

		ci->cp = ParseSpace(ci->cp, ci->ep);
	}

	GListPop(css->inputs);
	ParseCSS(css);
}

CSSContext CSSParseBuffer(BowContext cs, char *b, size_t blen, CSSProc proc, void *closure) {
	CSSContext css;
	MemPool mp;
	CSSInput ci;

	mp = MPCreate();
	css = (CSSContext)MPCGet(mp, sizeof(struct CSSContextP));
	css->mp = mp;
	css->cs = cs;
	css->rules = GListCreateX(mp);
	css->props = GListCreateX(mp);
	css->vars = GListCreateX(mp);
	css->inputs = GListCreateX(mp);
	css->proc = proc;
	css->closure = closure;

	ci = (CSSInput)MPCGet(mp, sizeof(struct CSSInputP));
	ci->b = b;
	ci->blen = blen;
	ci->cp = b;
	ci->ep = b + blen;
	GListAddHead(css->inputs, ci);

	ParseCSS(css);

	return(css);
}

void CSSAppendBuffer(CSSContext css, char *b, size_t blen) {
	CSSInput ci;

	if (css == NULL || b == NULL || blen == 0)
		return;

	ci = (CSSInput)MPCGet(css->mp, sizeof(struct CSSInputP));
	ci->b = b;
	ci->blen = blen;
	ci->cp = b;
	ci->ep = b + blen;
	GListAddHead(css->inputs, ci);

	ParseCSS(css);
}

void CSSDestroyContext(CSSContext css) {
	MPDestroy(css->mp);
}

CSSSelector CSSCreateSelector(MemPool mp) {
	return((CSSSelector)MPCGet(mp, sizeof(struct CSSSelectorP)));
}

void CSSSetSelector(CSSSelector cs, char *tag, char *id, char *class, char *pclass) {
	cs->tag = tag;
	cs->id = id;
	cs->num_classes = 0;
	if (class != NULL && *class != '\0') {
		cs->classes[cs->num_classes++] = class;
	}
	cs->pclass = pclass;
}

void CSSSetSelectorAttrs(CSSSelector cs, const char *raw_attrs) {
	if (cs != NULL)
		cs->raw_attrs = (char *)raw_attrs;
}

char *CSSGetInlineProperty(const char *style, const char *name) {
	size_t nlen;
	const char *p;

	if (style == NULL || name == NULL) return(NULL);

	nlen = strlen(name);
	p = style;
	while (*p != '\0') {
		while (*p != '\0' && isspace8(*p)) p++;
		if (strncasecmp(p, name, nlen) == 0) {
			const char *q = p + nlen;
			while (*q != '\0' && isspace8(*q)) q++;
			if (*q == ':') {
				q++;
				while (*q != '\0' && isspace8(*q)) q++;
				static char val[128];
				size_t i = 0;
				while (*q != '\0' && *q != ';' && i < sizeof(val) - 1) {
					val[i++] = *q++;
				}
				while (i > 0 && isspace8(val[i - 1])) i--;
				if (i >= 10 && strncasecmp(val + i - 10, "!important", 10) == 0) {
					i -= 10;
					while (i > 0 && isspace8(val[i - 1])) i--;
				}
				val[i] = '\0';
				if (i > 0) return(val);
			}
		}
		while (*p != '\0' && *p != ';') p++;
		if (*p == ';') p++;
	}

	return(NULL);
}

static char *LookupProp(CSSContext css, GList selectors, const char *inline_style, const char *name) {
	char *v = NULL;
	if (inline_style != NULL)
		v = CSSGetInlineProperty(inline_style, name);
	if (v == NULL && css != NULL && selectors != NULL)
		v = CSSFindProperty(css, selectors, (char *)name);
	if (v != NULL && css != NULL)
		v = CSSResolveVarValue(css, v, 0);
	return v;
}

static int ParseLengthPx(const char *val, unsigned int avail_w) {
	if (!val || !*val) return 0;
	while (*val && isspace8(*val)) val++;
	if (strncasecmp(val, "auto", 4) == 0) return -1;
	double num = atof(val);
	if (num <= 0.0) return 0;
	if (strstr(val, "%") != NULL)
		return (int)((num / 100.0) * (double)avail_w);
	if (strstr(val, "rem") != NULL || strstr(val, "em") != NULL)
		return (int)(num * 16.0);
	return (int)num;
}

static void ParseGridColumns(const char *cols_str, unsigned int avail_w, CSSLayoutMetrics *out) {
	const char *p = cols_str;
	int idx = 0;

	if (!p || !*p) return;
	while (*p && idx < 16) {
		while (*p && isspace8(*p)) p++;
		if (!*p) break;

		if (strncasecmp(p, "repeat(", 7) == 0) {
			p += 7;
			int count = atoi(p);
			const char *comma = strchr(p, ',');
			const char *close = strchr(p, ')');
			if (count > 0 && comma && close && comma < close) {
				char track[64];
				size_t tlen = (size_t)(close - (comma + 1));
				if (tlen >= sizeof(track)) tlen = sizeof(track) - 1;
				memcpy(track, comma + 1, tlen);
				track[tlen] = '\0';
				int k;
				for (k = 0; k < count && idx < 16; k++) {
					if (strstr(track, "fr") != NULL) {
						int fr = atoi(track);
						out->col_widths[idx] = -1;
						out->col_fr[idx] = (fr > 0) ? fr : 1;
					} else if (strstr(track, "auto") != NULL || strstr(track, "minmax") != NULL) {
						out->col_widths[idx] = -1;
						out->col_fr[idx] = 1;
					} else {
						out->col_widths[idx] = ParseLengthPx(track, avail_w);
						out->col_fr[idx] = 0;
					}
					idx++;
				}
				p = close + 1;
				continue;
			}
		}

		const char *end = p;
		int parens = 0;
		while (*end) {
			if (*end == '(') parens++;
			else if (*end == ')' && parens > 0) parens--;
			else if (parens == 0 && isspace8(*end)) break;
			end++;
		}
		char tok[64];
		size_t tlen = (size_t)(end - p);
		if (tlen >= sizeof(tok)) tlen = sizeof(tok) - 1;
		memcpy(tok, p, tlen);
		tok[tlen] = '\0';

		if (strstr(tok, "fr") != NULL) {
			int fr = atoi(tok);
			out->col_widths[idx] = -1;
			out->col_fr[idx] = (fr > 0) ? fr : 1;
		} else if (strcasecmp(tok, "auto") == 0 || strcasecmp(tok, "min-content") == 0 ||
			strcasecmp(tok, "max-content") == 0 || strncasecmp(tok, "minmax(", 7) == 0) {
			out->col_widths[idx] = -1;
			out->col_fr[idx] = 1;
		} else {
			out->col_widths[idx] = ParseLengthPx(tok, avail_w);
			out->col_fr[idx] = 0;
		}
		idx++;
		p = end;
	}
	out->grid_cols = idx;
}

void CSSResolveLayoutMetrics(CSSContext css, GList selectors, const char *inline_style,
	unsigned int avail_w, CSSLayoutMetrics *out) {
	char *v;

	memset(out, 0, sizeof(*out));
	out->flex_shrink = 1;
	out->flex_basis_px = -1;

	v = LookupProp(css, selectors, inline_style, "display");
	if (v != NULL) {
		if (strcasecmp(v, "none") == 0) out->display = CSS_DISPLAY_NONE;
		else if (strcasecmp(v, "flex") == 0) out->display = CSS_DISPLAY_FLEX;
		else if (strcasecmp(v, "inline-flex") == 0) out->display = CSS_DISPLAY_INLINE_FLEX;
		else if (strcasecmp(v, "grid") == 0) out->display = CSS_DISPLAY_GRID;
		else if (strcasecmp(v, "inline-grid") == 0) out->display = CSS_DISPLAY_INLINE_GRID;
		else if (strcasecmp(v, "inline-block") == 0) out->display = CSS_DISPLAY_INLINE_BLOCK;
		else if (strcasecmp(v, "inline") == 0) out->display = CSS_DISPLAY_INLINE;
		else if (strcasecmp(v, "block") == 0) out->display = CSS_DISPLAY_BLOCK;
	}

	v = LookupProp(css, selectors, inline_style, "flex-flow");
	if (v != NULL) {
		if (strstr(v, "column-reverse") != NULL) out->flex_direction = CSS_FLEX_COLUMN_REVERSE;
		else if (strstr(v, "column") != NULL) out->flex_direction = CSS_FLEX_COLUMN;
		else if (strstr(v, "row-reverse") != NULL) out->flex_direction = CSS_FLEX_ROW_REVERSE;
		if (strstr(v, "wrap") != NULL && strstr(v, "nowrap") == NULL) out->flex_wrap = true;
	}
	v = LookupProp(css, selectors, inline_style, "flex-direction");
	if (v != NULL) {
		if (strcasecmp(v, "column-reverse") == 0) out->flex_direction = CSS_FLEX_COLUMN_REVERSE;
		else if (strcasecmp(v, "column") == 0) out->flex_direction = CSS_FLEX_COLUMN;
		else if (strcasecmp(v, "row-reverse") == 0) out->flex_direction = CSS_FLEX_ROW_REVERSE;
		else out->flex_direction = CSS_FLEX_ROW;
	}
	v = LookupProp(css, selectors, inline_style, "flex-wrap");
	if (v != NULL && (strcasecmp(v, "wrap") == 0 || strcasecmp(v, "wrap-reverse") == 0))
		out->flex_wrap = true;

	v = LookupProp(css, selectors, inline_style, "justify-content");
	if (v != NULL) {
		if (strcasecmp(v, "space-between") == 0) out->justify_content = CSS_JUSTIFY_SPACE_BETWEEN;
		else if (strcasecmp(v, "space-around") == 0) out->justify_content = CSS_JUSTIFY_SPACE_AROUND;
		else if (strcasecmp(v, "space-evenly") == 0) out->justify_content = CSS_JUSTIFY_SPACE_EVENLY;
		else if (strcasecmp(v, "center") == 0) out->justify_content = CSS_JUSTIFY_CENTER;
		else if (strcasecmp(v, "flex-end") == 0 || strcasecmp(v, "end") == 0 || strcasecmp(v, "right") == 0)
			out->justify_content = CSS_JUSTIFY_END;
	}

	v = LookupProp(css, selectors, inline_style, "flex");
	if (v != NULL) {
		if (strcasecmp(v, "none") == 0) {
			out->flex_grow = 0;
			out->flex_shrink = 0;
		} else if (strcasecmp(v, "auto") == 0) {
			out->flex_grow = 1;
			out->flex_shrink = 1;
		} else {
			out->flex_grow = atoi(v);
		}
	}
	v = LookupProp(css, selectors, inline_style, "flex-grow");
	if (v != NULL) out->flex_grow = atoi(v);

	v = LookupProp(css, selectors, inline_style, "column-gap");
	if (v == NULL) v = LookupProp(css, selectors, inline_style, "gap");
	if (v != NULL) out->gap_px = ParseLengthPx(v, avail_w);

	v = LookupProp(css, selectors, inline_style, "grid-template-columns");
	if (v != NULL) ParseGridColumns(v, avail_w, out);

	v = LookupProp(css, selectors, inline_style, "width");
	if (v != NULL) {
		if (strstr(v, "%") != NULL) out->width_pct = atoi(v);
		else out->width_px = ParseLengthPx(v, avail_w);
	}
	v = LookupProp(css, selectors, inline_style, "min-width");
	if (v != NULL) out->min_width_px = ParseLengthPx(v, avail_w);
	v = LookupProp(css, selectors, inline_style, "max-width");
	if (v != NULL) out->max_width_px = ParseLengthPx(v, avail_w);

	v = LookupProp(css, selectors, inline_style, "order");
	if (v != NULL) out->order = atoi(v);
}

void CSSPrintSelectorList(GList slist) {
	CSSSelector s;

	for (s = (CSSSelector)GListGetHead(slist); s != NULL;
		s = (CSSSelector)GListGetNext(slist)) {
		if (s->tag != NULL) fprintf(stderr, "%s ", s->tag);
		if (s->id != NULL) fprintf(stderr, "%s ", s->id);
		if (s && s->classes[0] != NULL) fprintf(stderr, "%s ", s->classes[0]);
		if (s && s->classes[1] != NULL) fprintf(stderr, "%s ", s->classes[1]);
		if (s && s->classes[2] != NULL) fprintf(stderr, "%s ", s->classes[2]);
		if (s && s->classes[3] != NULL) fprintf(stderr, "%s ", s->classes[3]);
		if (s && s->classes[4] != NULL) fprintf(stderr, "%s ", s->classes[4]);
		if (s && s->classes[5] != NULL) fprintf(stderr, "%s ", s->classes[5]);
		if (s && s->classes[6] != NULL) fprintf(stderr, "%s ", s->classes[6]);
		if (s && s->classes[7] != NULL) fprintf(stderr, "%s ", s->classes[7]);
		if (s->pclass != NULL) fprintf(stderr, "%s ", s->pclass);
		fprintf(stderr, "\n");
	}
}

void CSSPrint(CSSContext css) {
	CSSRule cr;
	CSSSelector cs;
	GList slist;
	CSSProperty prop;

	for (cr = (CSSRule)GListGetHead(css->rules); cr != NULL;
		cr = (CSSRule)GListGetNext(css->rules)) {
		for (slist = (GList)GListGetHead(cr->selectors); slist != NULL;
			slist = (GList)GListGetNext(cr->selectors)) {
			for (cs = (CSSSelector)GListGetHead(slist); cs != NULL;
				cs = (CSSSelector)GListGetNext(slist)) {
				printf("%s ", cs->tag);
			}
			printf(", ");
		}

		printf("{\n");
		for (prop = (CSSProperty)GListGetHead(cr->properties); prop != NULL;
			prop = (CSSProperty)GListGetNext(cr->properties)) {
			printf("\t%s : %s;\n", prop->name, prop->value);
		}
		printf("}\n");
	}
}
