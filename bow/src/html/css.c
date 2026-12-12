/*
 * css.c
 */

#include "Bow.h"
#include "css.h"

struct CSSPropertyP {
	CSSRule cr;
	char *name;
	char *value;
};

#define MAX_SELECTOR_CLASSES 4

struct CSSSelectorP {
	char *tag;
	char *id;
	char *classes[MAX_SELECTOR_CLASSES];
	int   num_classes;
	char *pclass;
	bool  has_attr;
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
 * ParseAt: parse rules inside @media screen / @media all / @media (min-width: ...),
 * while skipping @media print, @keyframes, @font-face, etc.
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

	if (s == NULL || e == NULL || s >= e)
		return(NULL);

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
			cs->has_attr = true;
			while (s < ep && *s != ']') s++;
			if (s < ep) *s++ = '\0';
			continue;
		}

		char *val = s;
		while (s < ep && *s != '#' && *s != '.' && *s != ':' && *s != '[')
			s++;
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

static bool SelectorSingleMatch(CSSSelector rule_sel, CSSSelector elem_sel) {
	int i;
	if (!rule_sel || !elem_sel)
		return false;
	if (rule_sel->has_attr)
		return false;
	if (rule_sel->tag != NULL && scompare(elem_sel->tag, rule_sel->tag) != 0)
		return false;
	if (rule_sel->id != NULL && scompare(elem_sel->id, rule_sel->id) != 0)
		return false;
	for (i = 0; i < rule_sel->num_classes; i++) {
		const char *elem_cls = (elem_sel->num_classes > 0) ? elem_sel->classes[0] : NULL;
		if (!class_token_match(elem_cls, rule_sel->classes[i]))
			return false;
	}
	if (rule_sel->pclass != NULL) {
		if (strcasecmp(rule_sel->pclass, "hover") == 0 ||
			strcasecmp(rule_sel->pclass, "focus") == 0 ||
			strcasecmp(rule_sel->pclass, "active") == 0 ||
			strcasecmp(rule_sel->pclass, "before") == 0 ||
			strcasecmp(rule_sel->pclass, "after") == 0)
			return false;
	}
	return true;
}

/*
 * slist1: rule selector chain (outermost ancestor at head -> target element at tail)
 * slist2: li->selectors stack (target element at head -> outermost ancestor at tail)
 */
static bool SelectorListMatch(GList slist1, GList slist2) {
	CSSSelector r_tail, e_head;
	if (slist1 == NULL || slist2 == NULL)
		return false;

	r_tail = (CSSSelector)GListGetTail(slist1);
	e_head = (CSSSelector)GListGetHead(slist2);
	if (!SelectorSingleMatch(r_tail, e_head))
		return false;

	/* Walk backwards through remaining rule ancestors and match against ancestor stack */
	CSSSelector r_cur = (CSSSelector)GListGetPrev(slist1);
	CSSSelector e_cur = (CSSSelector)GListGetNext(slist2);
	while (r_cur != NULL) {
		bool found = false;
		while (e_cur != NULL) {
			if (SelectorSingleMatch(r_cur, e_cur)) {
				found = true;
				e_cur = (CSSSelector)GListGetNext(slist2);
				break;
			}
			e_cur = (CSSSelector)GListGetNext(slist2);
		}
		if (!found)
			return false;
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
		if (cs->pclass != NULL) score += 10;
		if (cs->tag != NULL) score += 1;
	}
	return score;
}

/*
 * CSSFindProperty: evaluate cascade so later matching rules override earlier ones.
 */
char *CSSFindProperty(CSSContext css, GList selectors, char *name) {
	CSSProperty p;
	GList xlist;
	char *best_val = NULL;
	int best_spec = -1;

	if (css == NULL || selectors == NULL || name == NULL)
		return NULL;

	for (p = (CSSProperty)GListGetHead(css->props); p != NULL;
		p = (CSSProperty)GListGetNext(css->props)) {
		if (scompare(p->name, name) == 0 && p->cr != NULL) {
			for (xlist = (GList)GListGetHead(p->cr->selectors); xlist != NULL;
				xlist = (GList)GListGetNext(p->cr->selectors)) {
				if (SelectorListMatch(xlist, selectors)) {
					int spec = SelectorListSpecificity(xlist);
					if (spec >= best_spec) {
						best_spec = spec;
						best_val = p->value;
					}
					break;
				}
			}
		}
	}

	return best_val;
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
