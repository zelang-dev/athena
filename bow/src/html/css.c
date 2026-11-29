/*
 * css.c
 *
 * Copyright (c) 1998, John Kilburg <john@cs.unlv.edu>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 */

#include "Bow.h"
#include "css.h"

struct CSSPropertyP {
	CSSRule cr;
	char *name;
	char *value;
};

struct CSSSelectorP {
	char *tag;
	char *id;
	char *class;
	char *pclass;
};

struct CSSRuleP {
	GList selectors;      /* list of lists of CSSSelector's */
	GList properties;     /* list of CSSProperty's */
};

/*
 * Used to keep track of which buffer to take input from.  Since new
 * text can be inserted at any time have to be able to store and restore
 * buffer context.
 */
struct CSSInputP {
	char *b;
	size_t blen;
	char *cp;
	char *ep;
};

struct CSSContextP {
	MemPool mp;
	BowContext cs;

	/* parser bookkeeping */
	GList inputs;

	/* The Result: a list of rules and properties */
	GList rules;
	GList props;

	/* callback information */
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

/*
 * ParseToChar
 *
 * Search for an expected character.  Deals with escaped characters,
 * quoted strings, and pairs of braces/parens/brackets.
 */
static char *ParseToChar(char *cp, char *ep, int c, bool chkws) {
	bool sq, dq, esc;

	sq = false; /* in single quote? */
	dq = false; /* in double quote? */
	esc = false; /* escape mode? */

	while (cp < ep) {
		if (esc) esc = false;
		else if (*cp == '\\') esc = true;
		else if (dq && *cp != '"') dq = false;
		else if (sq && *cp != '\'') sq = false;
		else if (*cp == '"') dq = true;
		else if (*cp == '\'') sq = true;
		else if (*cp == c) return(cp);
		else if (chkws && isspace8(*cp)) return(cp);
		else if (*cp == '{') {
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

/*
 * ParseAt
 *
 * This is lame.  Handle @ statements later.
 *
 * Return false if @import occured.  Return true if not.
 */
static bool ParseAt(CSSContext css, CSSInput ci) {
	while (ci->cp < ci->ep) {
		if (*ci->cp == '{') {
			if ((ci->cp = ParseToChar(ci->cp + 1, ci->ep, '}', false)) == NULL) {
				ci->cp = ci->ep;
			}
			return(true);
		} else if (*ci->cp == ';') {
			ci->cp++;
			return(false);
		}
		ci->cp++;
	}

	return(true);
}

/*
 * ParseSpace
 *
 * Look for non-space and deal with comments.
 */
static char *ParseSpace(char *s, char *e) {
	bool sc, ec, ic;

	sc = false; /* possible start comment? */
	ec = false; /* possible end comment? */
	ic = false; /* in comment? */

	while (s < e) {
		if (ic) {
			if (ec && *s == '/') ic = false;
			else if (*s == '*') ec = true;
			else ec = false;
		} else if (sc && *s == '*') ic = true;
		else if (*s == '/') sc = true;
		else if (!isspace8(*s)) return(s);
		else sc = false;
		s++;
	}

	return(NULL);
}

static CSSProperty ParseProperty(MemPool mp, char *s, size_t slen) {
	char *ep, *colon, *x;
	CSSProperty prop;

	ep = s + slen;

	/* get rid of space in front of the declaration */
	if ((s = ParseSpace(s, ep)) == NULL) return(NULL);

	/* search for the required colon or white space */
	if ((colon = ParseToChar(s, ep, ':', true)) == NULL) return(NULL);

	prop = (CSSProperty)MPCGet(mp, sizeof(struct CSSPropertyP));

	prop->name = (char *)MPGet(mp, colon - s + 1);
	strncpy(prop->name, s, colon - s);
	prop->name[colon - s] = '\0';

	/* May have only reached white space before */
	if (*colon != ':') {
	  /* search for the required colon */
		if ((colon = ParseToChar(colon, ep, ':', false)) == NULL) return(NULL);
	}

	/* remove space in front of the value */
	if ((s = ParseSpace(colon + 1, ep)) == NULL) return(NULL);

	prop->value = (char *)MPGet(mp, ep - s + 1);

	/* Trim trailing whitespace while preserving multi-token values (e.g. "0 auto") */
	while (ep > s && isspace8(*(ep - 1))) ep--;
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

static CSSSelector ParseSelector2(MemPool mp, char *s, size_t slen) {
	CSSSelector cs;
	char *tag = NULL;
	char *id = NULL;
	char *class = NULL;
	char *pclass = NULL;
	char *ep;
	char *t;

	cs = (CSSSelector)MPCGet(mp, sizeof(struct CSSSelectorP));

	t = MPGet(mp, slen + 1);
	strncpy(t, s, slen);
	t[slen] = '\0';
	s = t;

	if (*s == '#') id = s + 1;
	else if (*s == '.') class = s + 1;
	else if (*s == ':') pclass = s + 1;
	else {
		tag = s;
		ep = s + slen;
		while (s < ep) {
			if (*s == '#') { id = s + 1; *s = '\0'; break; } else if (*s == '.') { class = s + 1; *s = '\0'; break; } else if (*s == ':') { pclass = s + 1; *s = '\0'; break; } else s++;
		}
	}

	cs->tag = tag;
	cs->id = id;
	cs->class = class;
	cs->pclass = pclass;

	return(cs);
}

static GList ParseSelector1(MemPool mp, char *s, size_t slen) {
	char *ep = s + slen;
	char *cp;
	char *last;
	CSSSelector cs;
	GList selectors;

	if ((s = ParseSpace(s, ep)) == NULL) return(NULL);

	selectors = GListCreateX(mp);

	last = s;
	cp = s;
	while (cp < ep) {
		if (isspace8(*cp)) {
			if ((cs = ParseSelector2(mp, last, cp - last)) != NULL) {
				GListAddTail(selectors, cs);
			}

			if ((cp = ParseSpace(cp, ep)) == NULL) break;
			last = cp;
		} else cp++;
	}

	if (last < cp) {
		if ((cs = ParseSelector2(mp, last, cp - last)) != NULL) {
			GListAddTail(selectors, cs);
		}
	}

	if (GListGetHead(selectors) == NULL) return(NULL);

	return(selectors);
}

/*
 * ParseSelector
 */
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

/*
 * scompare
 *
 * do the sort of string comparison that we need here
 */
static int scompare(char *s1, char *s2) {
	if (s1 == s2) return(0);
	if (s1 == NULL || s2 == NULL) return(-1);
	if (strlen(s1) != strlen(s2)) return(-1);
	return(strcasecmp(s1, s2));
}

/*
 * ParseRule
 *
 * Parse a single rule.  Return false if parsing error that leads to EOF.
 */
static bool ParseRule(CSSContext css, CSSInput ci) {
	char *last;
	GList slist;
	GList plist;
	CSSRule cr;

	slist = GListCreateX(css->mp);

	last = ci->cp;
	if ((ci->cp = ParseToChar(ci->cp, ci->ep, '{', false)) == NULL) {
		ci->cp = ci->ep;
		return(false);
	}

	slist = ParseSelector(css->mp, last, ci->cp - last);

	ci->cp++;    /* need to get past the '{' from above */
	last = ci->cp;
	if ((ci->cp = ParseToChar(ci->cp, ci->ep, '}', false)) == NULL) {
		ci->cp = ci->ep;
		return(false);
	}

	plist = ParseProperties(css->mp, last, ci->cp - last);

	ci->cp++;

	/*
	 * Return true because parse was successful.
	 */
	if (plist == NULL || GListGetHead(plist) == NULL ||
		slist == NULL || GListGetHead(slist) == NULL) return(true);

	cr = (CSSRule)MPCGet(css->mp, sizeof(struct CSSRuleP));
	cr->selectors = slist;
	cr->properties = plist;
	GListAddTail(css->rules, cr);

	CSSProperty p;
	for (p = (CSSProperty)GListGetHead(plist); p != NULL;
		p = (CSSProperty)GListGetNext(plist)) {
		p->cr = cr;
		GListAddTail(css->props, p);
	}

	return(true);
}

/*
 * ParseCSS
 *
 * Toplevel parser loop.
 */
static void ParseCSS(CSSContext css) {
	CSSInput ci = (CSSInput)GListGetHead(css->inputs);

	if (ci == NULL) {
		if (css->proc == NULL) return;

		/*
		 * Should call callback here because this means all CSS text including
		 * remote text has been parsed.  Callback must be made from a toplevel
		 * task so create a task first.
		 */
		return;
	}

	ci->cp = ParseSpace(ci->cp, ci->ep);
	while (ci->cp != NULL && ci->cp < ci->ep) {
		if (*ci->cp == '@') {
			if (!ParseAt(css, ci)) return;
		} else if (!ParseRule(css, ci)) return;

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

/*
 * CSSAppendBuffer
 *
 * Parse additional CSS rules into an existing CSSContext.
 */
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

/*
 * CSSDestroyContext
 */
void CSSDestroyContext(CSSContext css) {
	MPDestroy(css->mp);
}

static bool SelectorListMatch(GList slist1, GList slist2) {
	CSSSelector cs, ncs;
	if (slist1 == NULL || slist2 == NULL) return(false);

	/*
	 * slist1 is the selector chain from the CSS rule (e.g. "div" or ".center" or "div p")
	 * slist2 is the element selector stack
	 */
	for (cs = (CSSSelector)GListGetHead(slist1),
		ncs = (CSSSelector)GListGetHead(slist2);
		cs != NULL && ncs != NULL;
		cs = (CSSSelector)GListGetNext(slist1),
		ncs = (CSSSelector)GListGetNext(slist2)) {
		if (cs->tag != NULL && scompare(ncs->tag, cs->tag) != 0) return(false);
		if (cs->id != NULL && scompare(ncs->id, cs->id) != 0) return(false);
		if (cs->class != NULL) {
			if (ncs->class == NULL) return(false);
			if (scompare(ncs->class, cs->class) != 0 &&
				strstr(ncs->class, cs->class) == NULL) return(false);
		}
		if (cs->pclass != NULL && scompare(ncs->pclass, cs->pclass) != 0) return(false);
	}

	if (cs != NULL) return(false);

	return(true);
}

/*
 * CSSCreateSelector
 */
CSSSelector CSSCreateSelector(MemPool mp) {
	return((CSSSelector)MPCGet(mp, sizeof(struct CSSSelectorP)));
}

/*
 * CSSSetSelector
 */
void CSSSetSelector(CSSSelector cs, char *tag, char *id, char *class, char *pclass) {
	cs->tag = tag;
	cs->id = id;
	cs->class = class;
	cs->pclass = pclass;
}

/*
 * CSSFindProperty
 */
char *CSSFindProperty(CSSContext css, GList selectors, char *name) {
	CSSProperty p;
	GList slist, xlist;
	CSSSelector h;

	if (css == NULL || selectors == NULL || name == NULL) return(NULL);

	if ((h = GListGetHead(selectors)) != GListGetTail(selectors)) {
		slist = GListCreate();
		GListAddHead(slist, h);
	} else slist = NULL;

	for (p = (CSSProperty)GListGetHead(css->props); p != NULL;
		p = (CSSProperty)GListGetNext(css->props)) {
		if (scompare(p->name, name) == 0 && p->cr != NULL) {
			for (xlist = (GList)GListGetHead(p->cr->selectors); xlist != NULL;
				xlist = (GList)GListGetNext(p->cr->selectors)) {
				if ((slist != NULL && SelectorListMatch(xlist, slist)) ||
					SelectorListMatch(xlist, selectors)) {
					if (slist != NULL) GListDestroy(slist);
					return(p->value);
				}
			}
		}
	}

	if (slist != NULL) GListDestroy(slist);

	return(NULL);
}

/*
 * CSSGetInlineProperty
 *
 * Extract property value from an inline style string (e.g. "text-align: center; color: red")
 */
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
				val[i] = '\0';
				if (i > 0) return(val);
			}
		}
		while (*p != '\0' && *p != ';') p++;
		if (*p == ';') p++;
	}

	return(NULL);
}

/*
 * CSSPrintSelectorList
 */
void CSSPrintSelectorList(GList slist) {
	CSSSelector s;

	for (s = (CSSSelector)GListGetHead(slist); s != NULL;
		s = (CSSSelector)GListGetNext(slist)) {
		if (s->tag != NULL) fprintf(stderr, "%s ", s->tag);
		if (s->id != NULL) fprintf(stderr, "%s ", s->id);
		if (s->class != NULL) fprintf(stderr, "%s ", s->class);
		if (s->pclass != NULL) fprintf(stderr, "%s ", s->pclass);
		fprintf(stderr, "\n");
	}
}

/*
 * CSSPrint
 */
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
