/*
 * ml.c
 */

#include <stdio.h>
#include <ctype.h>

#include <string.h>

#include "common.h"
#include "ml.h"

typedef enum {
	MLS_TAG,                    /* inside tag */
	MLS_AVS,                    /* inside attribute value (single quote) */
	MLS_AVD,                    /* inside attribute value (double quote) */
	MLS_PSCOMMENT,              /* possible start comment */
	MLS_PECOMMENT,              /* possible end comment */
	MLS_COMMENT,                /* inside comment */
	MLS_RAW_SCRIPT,             /* raw text inside <script>...</script> */
	MLS_RAW_STYLE,              /* raw text inside <style>...</style> */
	MLS_RAW_SVG,                /* raw XML inside <svg>...</svg> */
	MLS_DATA,                   /* between tags */
	MLS_START                   /* start state */
} MLStateID;

#define IN_STATE(a, b) ((a)->plist->state == (b))

struct MLAttributeP {
	char *name;
	char *value;
	struct MLAttributeP *next;
};

struct MLElementP {
	MLElementType type;
	char *ptext;                 /* processed text */
	size_t plen;                 /* processed text length */
	MLAttribute ta;              /* attribute list */
};

struct PState {
	MLStateID state;
	size_t off;
	struct PState *next;
};

struct MLStateP {
	MemPool tmp;                 /* temporary memory pool */
	MemPool mp;                  /* memory pool descriptor */
	char *data;                  /* address of HTML buffer */
	size_t len;                  /* length of HTML buffer */
	size_t off;                  /* offset of parse */
	MLElementHandler func;       /* called when part created */
	void *closure;               /* state info for callback */
	MLElement head, tail;        /* element list */
	MLElement curr;              /* next unprocessed element */
	struct PState *plist;        /* parser state stack */
	int count;                   /* call count */
};

static MLAttribute hs_parse_tag(MLState, char *, size_t);
static void hs_add_element(MLState, MLElement);
static MLElement hs_create_element(MLState, char *, size_t);
static MLElement hs_create_text(MLState, char *, size_t);
static MLElement hs_create_tag(MLState, char *, size_t);
static char *hs_condense(MLState, char *, size_t, size_t *);
static MLAttribute hs_create_attribute(MLState, char *, size_t);
static void hs_push(MLState, int);
static size_t hs_pop(MLState);
static void hs_handle_data(MLState, char *, size_t, bool);

/*
 * hs_push
 */
static void hs_push(MLState hs, int state) {
	struct PState *ps;
	if (!hs)
		return;

	ps = (struct PState *)MPCGet(hs->tmp, sizeof(struct PState));
	ps->off = hs->off;
	ps->state = state;
	ps->next = hs->plist;
	hs->plist = ps;
	return;
}

/*
 * hs_pop
 */
static size_t hs_pop(MLState hs) {
	size_t off;
	if (!hs || hs->plist == NULL)
		abort();

	off = hs->plist->off;
	hs->plist = hs->plist->next;
	return(off);
}

/*
 * hs_create_attribute
 */
static MLAttribute hs_create_attribute(MLState hs, char *text, size_t len) {
	MLAttribute ta;

	ta = (MLAttribute)MPCGet(hs->mp, sizeof(struct MLAttributeP));

	ta->name = (char *)MPGet(hs->mp, len + 1);
	strncpy(ta->name, text, len);
	ta->name[len] = '\0';

	return(ta);
}

struct entity {
	char *text;
	int len;
	unsigned char c;
} clist[] =
{
  {"amp", 3, '&'},
  {"lt", 2, '<'},
  {"gt", 2, '>'},
  {"copy", 4, 169},
  {"AElig", 5, 198},
  {"Aacute", 6, 193},
  {"Acirc", 5, 194},
  {"Agrave", 6, 192},
  {"Aring", 5, 197},
  {"Atilde", 6, 195},
  {"Auml", 4, 196},
  {"Ccedil", 6, 199},
  {"ETH", 3, 208},
  {"Eacute", 6, 201},
  {"Ecirc", 5, 202},
  {"Egrave", 6, 200},
  {"Euml", 4, 203},
  {"Iacute", 6, 205},
  {"Icirc", 5, 206},
  {"Igrave", 6, 204},
  {"Iuml", 4, 207},
  {"Ntilde", 6, 209},
  {"Oacute", 6, 211},
  {"Ocirc", 5, 212},
  {"Ograve", 6, 210},
  {"Oslash", 6, 216},
  {"Otilde", 6, 213},
  {"Ouml", 4, 214},
  {"THORN", 5, 222},
  {"Uacute", 6, 218},
  {"Ucirc", 5, 219},
  {"Ugrave", 6, 217},
  {"Uuml", 4, 220},
  {"Yacute", 6, 221},
  {"aacute", 6, 225},
  {"acirc", 5, 226},
  {"aelig", 5, 230},
  {"agrave", 6, 224},
  {"aring", 5, 229},
  {"atilde", 6, 227},
  {"auml", 4, 228},
  {"ccedil", 6, 231},
  {"eacute", 6, 233},
  {"ecirc", 5, 234},
  {"egrave", 6, 232},
  {"eth", 3, 240},
  {"euml", 4, 235},
  {"iacute", 6, 237},
  {"icirc", 5, 238},
  {"igrave", 6, 236},
  {"iuml", 4, 239},
  {"ntilde", 6, 241},
  {"oacute", 6, 243},
  {"ocirc", 5, 244},
  {"ograve", 6, 242},
  {"oslash", 6, 248},
  {"otilde", 6, 245},
  {"ouml", 4, 246},
  {"szlig", 5, 223},
  {"thorn", 5, 254},
  {"uacute", 6, 250},
  {"ucirc", 5, 251},
  {"ugrave", 6, 249},
  {"uuml", 4, 252},
  {"yacute", 6, 253},
  {"yuml", 4, 255},
  {"reg", 3, 174},
  {"comma", 5, 44},
  {"colon", 5, 58},
  {"quot", 4, '\"'},
  {"nbsp", 4, ' '},
  {NULL, 0, '\0'},
};

/*
 * Decode a Unicode codepoint into ISO-8859-1 (0x00..0xFF) or readable ASCII fallback
 * so 8-bit X11 fonts render clean text instead of multi-byte UTF-8 garbage.
 */
static size_t encode_latin1_fallback(unsigned int cp, char *out) {
	if (cp <= 0xFF) {
		/* Control range 0x80..0x9F in Windows-1252 / Unicode punctuation */
		switch (cp) {
			case 0x80: out[0] = 'E'; out[1] = 'U'; out[2] = 'R'; return 3;
			case 0x85: out[0] = '.'; out[1] = '.'; out[2] = '.'; return 3;
			case 0x91:
			case 0x92: out[0] = '\''; return 1;
			case 0x93:
			case 0x94: out[0] = '"'; return 1;
			case 0x95: out[0] = '*'; return 1;
			case 0x96: out[0] = '-'; return 1;
			case 0x97: out[0] = '-'; out[1] = '-'; return 2;
			case 0x99: out[0] = '('; out[1] = 'T'; out[2] = 'M'; out[3] = ')'; return 4;
			default:
				if (cp >= 0x80 && cp <= 0x9F) {
					out[0] = ' ';
					return 1;
				}
				out[0] = (char)cp;
				return 1;
		}
	}

	switch (cp) {
		case 0x2010:
		case 0x2011:
		case 0x2012:
		case 0x2013: /* en-dash */
			out[0] = '-'; return 1;
		case 0x2014:
		case 0x2015: /* em-dash */
			out[0] = '-'; out[1] = '-'; return 2;
		case 0x2018:
		case 0x2019:
		case 0x201A: /* single quotes */
			out[0] = '\''; return 1;
		case 0x201C:
		case 0x201D:
		case 0x201E: /* double quotes */
			out[0] = '"'; return 1;
		case 0x2022:
		case 0x2023:
		case 0x25AA:
		case 0x25CF: /* bullets */
			out[0] = '*'; return 1;
		case 0x2026: /* ellipsis */
			out[0] = '.'; out[1] = '.'; out[2] = '.'; return 3;
		case 0x20AC: /* euro */
			out[0] = 'E'; out[1] = 'U'; out[2] = 'R'; return 3;
		case 0x2122: /* trademark */
			out[0] = '('; out[1] = 'T'; out[2] = 'M'; out[3] = ')'; return 4;
		case 0x2190: out[0] = '<'; out[1] = '-'; return 2;
		case 0x2191: out[0] = '^'; return 1;
		case 0x2192: out[0] = '-'; out[1] = '>'; return 2;
		case 0x2193: out[0] = 'v'; return 1;
		case 0x2212: out[0] = '-'; return 1;
		case 0x00A0:
		case 0x2002:
		case 0x2003:
		case 0x2009:
		case 0x200A:
		case 0x200B: /* spaces / zero-width space */
			out[0] = ' '; return 1;
		default:
			out[0] = '?';
			return 1;
	}
}

/*
 * hs_condense: decode HTML entities AND multi-byte UTF-8 sequences into 8-bit Latin-1/ASCII.
 */
static char *hs_condense(MLState hs, char *text, size_t len, size_t *newlen) {
	unsigned char *cp, *lastcp;
	size_t i;
	char *b, *bcp;
	unsigned char *x;

	if (!hs)
		return NULL;

	/* Worst-case expansion is 1 byte -> 4 chars (e.g. ™ -> (TM)) */
	b = (char *)MPGet(hs->mp, len * 4 + 1);
	bcp = b;

	for (cp = (unsigned char *)text, lastcp = (unsigned char *)text + len; cp < lastcp; cp++) {
		if (*cp == '&') {
			for (x = cp; x < lastcp && *x != ';' && !isspace8(*x); x++)
				;
			if (x < lastcp && *x == ';') {
				if (*(cp + 1) == '#') {
					unsigned int code = 0;
					if (*(cp + 2) == 'x' || *(cp + 2) == 'X')
						code = (unsigned int)strtoul((char *)(cp + 3), NULL, 16);
					else
						code = (unsigned int)strtoul((char *)(cp + 2), NULL, 10);
					bcp += encode_latin1_fallback(code, bcp);
					cp = x;
					continue;
				} else {
					char *crap = (char *)(cp + 1);
					size_t elen = (size_t)(x - (cp + 1));
					bool matched = false;
					for (i = 0; clist[i].text != NULL; i++) {
						if ((size_t)clist[i].len == elen &&
							strncmp(clist[i].text, crap, elen) == 0) {
							*bcp++ = (char)clist[i].c;
							cp = x;
							matched = true;
							break;
						}
					}
					if (!matched) {
						if (elen == 5 && strncmp("mdash", crap, 5) == 0) {
							bcp += encode_latin1_fallback(0x2014, bcp); cp = x; continue;
						} else if (elen == 5 && strncmp("ndash", crap, 5) == 0) {
							bcp += encode_latin1_fallback(0x2013, bcp); cp = x; continue;
						} else if (elen == 4 && strncmp("bull", crap, 4) == 0) {
							bcp += encode_latin1_fallback(0x2022, bcp); cp = x; continue;
						} else if (elen == 6 && strncmp("hellip", crap, 6) == 0) {
							bcp += encode_latin1_fallback(0x2026, bcp); cp = x; continue;
						} else if (elen == 5 && (strncmp("ldquo", crap, 5) == 0 || strncmp("rdquo", crap, 5) == 0)) {
							*bcp++ = '"'; cp = x; continue;
						} else if (elen == 5 && (strncmp("lsquo", crap, 5) == 0 || strncmp("rsquo", crap, 5) == 0)) {
							*bcp++ = '\''; cp = x; continue;
						} else if (elen == 4 && strncmp("apos", crap, 4) == 0) {
							*bcp++ = '\''; cp = x; continue;
						}
					} else {
						continue;
					}
				}
			}
			*bcp++ = (char)*cp;
		} else if (*cp >= 0x80) {
			/* Decode multi-byte UTF-8 sequence */
			unsigned int code = 0;
			size_t seq = 0;
			if ((*cp & 0xE0) == 0xC0 && cp + 1 < lastcp && (cp[1] & 0xC0) == 0x80) {
				code = ((cp[0] & 0x1F) << 6) | (cp[1] & 0x3F);
				seq = 1;
			} else if ((*cp & 0xF0) == 0xE0 && cp + 2 < lastcp &&
				(cp[1] & 0xC0) == 0x80 && (cp[2] & 0xC0) == 0x80) {
				code = ((cp[0] & 0x0F) << 12) | ((cp[1] & 0x3F) << 6) | (cp[2] & 0x3F);
				seq = 2;
			} else if ((*cp & 0xF8) == 0xF0 && cp + 3 < lastcp &&
				(cp[1] & 0xC0) == 0x80 && (cp[2] & 0xC0) == 0x80 && (cp[3] & 0xC0) == 0x80) {
				code = ((cp[0] & 0x07) << 18) | ((cp[1] & 0x3F) << 12) |
					((cp[2] & 0x3F) << 6) | (cp[3] & 0x3F);
				seq = 3;
			}
			if (seq > 0) {
				bcp += encode_latin1_fallback(code, bcp);
				cp += seq;
			} else {
				/* Already single-byte Latin-1 */
				*bcp++ = (char)*cp;
			}
		} else {
			*bcp++ = (char)*cp;
		}
	}

	*newlen = (size_t)(bcp - b);
	*bcp = '\0';

	return(b);
}

/*
 * hs_create_text
 */
static MLElement hs_create_text(MLState hs, char *text, size_t len) {
	char *cp;
	size_t newlen;
	size_t i;
	MLElement p;

	if (!hs)
		return NULL;

	/* Check for an entity or non-ASCII UTF-8 byte */
	for (cp = text, i = 0; i < len && *cp != '&' && (unsigned char)*cp < 0x80; cp++, i++)
		;

	if (i == len) p = hs_create_element(hs, text, len);
	else {
		cp = hs_condense(hs, text, len, &newlen);
		p = hs_create_element(hs, cp, newlen);
	}

	p->type = ML_DATA;

	return(p);
}

/*
 * hs_parse_tag
 */
MLAttribute hs_parse_tag(MLState hs, char *text, size_t len) {
	char *cp, *start, *lastcp;
	MLAttribute tahead, tatail, ta;
	size_t newlen;

	if (!hs)
		return NULL;

	tahead = NULL;
	tatail = NULL;
	lastcp = text + len;
	for (cp = text; cp < lastcp; ) {
	  /* Eat leading spaces */
		for (; cp < lastcp && isspace8(*cp); cp++)
			;
		if (cp == lastcp) break;

		/* Look for value */
		for (start = cp; cp < lastcp && !isspace8(*cp) && *cp != '='; cp++)
			;

		ta = hs_create_attribute(hs, start, cp - start);

		if (isspace8(*cp)) {
			for (; cp < lastcp && isspace8(*cp); cp++)
				;
		}

		/* Found value */
		if (cp < lastcp && *cp == '=') {
			cp++; /* past '=' */

			/* Eat leading spaces */
			for (; cp < lastcp && isspace8(*cp); cp++)
				;
			if (cp < lastcp) {
		  /* Quoted value */
				if (*cp == '"') {
					cp++; /* past '"' */

					for (start = cp; cp < lastcp && *cp != '"'; cp++)
						;
				} else if (*cp == '\'') /* single quoted value */
				{
					cp++; /* past ' */

					for (start = cp; cp < lastcp && *cp != '\''; cp++)
						;
				} else /* Unquoted value */
				{
					for (start = cp; cp < lastcp && !isspace8(*cp); cp++)
						;
				}

				ta->value = hs_condense(hs, start, cp - start, &newlen);
			}
		}

		if (tatail == NULL) tahead = ta;
		else tatail->next = ta;
		tatail = ta;
	}

	return(tahead);
}

/*
 * hs_add_element
 */
static void hs_add_element(MLState hs, MLElement p) {
	(hs->func)(hs->closure, p);
}

/*
 * hs_create_element
 */
static MLElement hs_create_element(MLState hs, char *ptext, size_t plen) {
	MLElement p;

	if (!hs)
		return NULL;

	p = (MLElement)MPCGet(hs->mp, sizeof(struct MLElementP));
	p->ptext = ptext;
	p->plen = plen;

	return(p);
}

/*
 * hs_create_tag
 */
static MLElement hs_create_tag(MLState hs, char *text, size_t len) {
	MLElement p;

	if (!hs)
		return NULL;

	p = hs_create_element(hs, text, len);
	p->ta = hs_parse_tag(hs, text + 1, len - 2);

	if (p->ta != NULL && p->ta->name != NULL && p->ta->name[0] == '/') {
		p->ta->name++;    /* this should be OK because it is not free'd */
		p->type = ML_ENDTAG;
	} else p->type = ML_BEGINTAG;

	return(p);
}

/*
 * MLInit
 */
MLState MLInit(MLElementHandler func, void *closure) {
	MLState hs;
	MemPool mp;

	mp = MPCreate();
	hs = (MLState)MPCGet(mp, sizeof(struct MLStateP));
	hs->mp = mp;
	hs->func = func;
	hs->closure = closure;

	hs->tmp = MPCreate();

	hs_push(hs, MLS_START);
	hs_push(hs, MLS_DATA);

	return(hs);
}

/*
 * MLDestroy
 */
void MLDestroy(MLState hs) {
	if (!hs)
		return;

	MPDestroy(hs->mp);
}

/*
 * hs_handle_data
 */
void hs_handle_data(MLState hs, char *data, size_t len, bool dend) {
	char *cp;
	size_t poff;
	MLElement n;

	if (!hs || data == NULL || len == 0) return;

	if (hs->off == 0 && len >= 4) {
		const unsigned char *u = (const unsigned char *)data;
		if ((u[0] == 0x89 && u[1] == 'P' && u[2] == 'N' && u[3] == 'G') ||
			(u[0] == 0x1F && u[1] == 0x8B) ||
			(u[0] == 0xFF && u[1] == 0xD8 && u[2] == 0xFF) ||
			(u[0] == 'G' && u[1] == 'I' && u[2] == 'F' && u[3] == '8') ||
			(u[0] == 'w' && u[1] == 'O' && u[2] == 'F' && (u[3] == 'F' || u[3] == '2'))) {
			hs->off = len;
			return;
		}
	}

	hs->data = data;
	hs->len = len;

	while (hs->off < len) {
		cp = data + hs->off;

		if (IN_STATE(hs, MLS_DATA)) {
			if (*cp == '<') {
				poff = hs_pop(hs);
				if (hs->off - poff > 0) {
					n = hs_create_text(hs, hs->data + poff, hs->off - poff);
					hs_add_element(hs, n);
				}
				hs_push(hs, MLS_TAG);
			}
			hs->off++;
		} else if (IN_STATE(hs, MLS_TAG)) {
			if (*cp == '<') hs->off++;
			else if (*cp == '>') {
				poff = hs_pop(hs);
				size_t tlen = hs->off - poff + 1;
				n = hs_create_tag(hs, hs->data + poff, tlen);
				hs_add_element(hs, n);
				hs->off++;
				if (n != NULL && n->type == ML_BEGINTAG &&
					n->ta != NULL && n->ta->name != NULL &&
					!(tlen >= 2 && hs->data[poff + tlen - 2] == '/')) {
					if (strcasecmp(n->ta->name, "script") == 0) {
						hs_push(hs, MLS_RAW_SCRIPT);
						continue;
					} else if (strcasecmp(n->ta->name, "style") == 0) {
						hs_push(hs, MLS_RAW_STYLE);
						continue;
					} else if (strcasecmp(n->ta->name, "svg") == 0) {
						hs_push(hs, MLS_RAW_SVG);
						hs->plist->off = poff; /* include "<svg ...>" */
						continue;
					}
				}
				hs_push(hs, MLS_DATA);
			} else if (*cp == '-') {
				hs_push(hs, MLS_PSCOMMENT);
				hs->off++;
			} else if (*cp == '"') {
				hs_push(hs, MLS_AVD);
				hs->off++;
			} else if (*cp == '\'') {
				hs_push(hs, MLS_AVS);
				hs->off++;
			} else hs->off++;
		} else if (IN_STATE(hs, MLS_RAW_SCRIPT) || IN_STATE(hs, MLS_RAW_STYLE) || IN_STATE(hs, MLS_RAW_SVG)) {
			bool is_svg = IN_STATE(hs, MLS_RAW_SVG);
			const char *endtag = IN_STATE(hs, MLS_RAW_SCRIPT) ? "</script" :
				IN_STATE(hs, MLS_RAW_STYLE) ? "</style" : "</svg";
			size_t elen = strlen(endtag);
			if (*cp == '<' && hs->off + elen < len &&
				strncasecmp(cp, endtag, elen) == 0 &&
				(cp[elen] == '>' || isspace((unsigned char)cp[elen]))) {
				poff = hs_pop(hs);
				if (is_svg) {
					/* Advance past "</svg...>" so the whole <svg>...</svg> is in one ML_DATA */
					size_t end_close = hs->off + elen;
					while (end_close < len && hs->data[end_close] != '>')
						end_close++;
					if (end_close < len)
						end_close++;
					n = hs_create_element(hs, hs->data + poff, end_close - poff);
					n->type = ML_DATA;
					hs_add_element(hs, n);
					hs->off = end_close;
					hs_push(hs, MLS_DATA);
					continue;
				}
				if (hs->off > poff) {
					n = hs_create_element(hs, hs->data + poff, hs->off - poff);
					n->type = ML_DATA;
					hs_add_element(hs, n);
				}
				hs_push(hs, MLS_TAG);
			}
			hs->off++;
		} else if (IN_STATE(hs, MLS_PSCOMMENT)) {
			hs_pop(hs);
			if (*cp == '-') {
				hs_push(hs, MLS_COMMENT);
				hs->off++;
			} else if (*cp == '>') {
				poff = hs_pop(hs);
				n = hs_create_tag(hs, hs->data + poff, hs->off - poff + 1);
				hs_add_element(hs, n);
				hs->off++;
				hs_push(hs, MLS_DATA);
			} else hs->off++;
		} else if (IN_STATE(hs, MLS_AVS)) {
			if (*cp == '\'') {
				hs_pop(hs);
				hs->off++;
			} else hs->off++;
		} else if (IN_STATE(hs, MLS_AVD)) {
			if (*cp == '"') {
				hs_pop(hs);
				hs->off++;
			} else hs->off++;
		} else if (IN_STATE(hs, MLS_COMMENT)) {
			if (*cp == '-') hs_push(hs, MLS_PECOMMENT);
			hs->off++;
		} else if (IN_STATE(hs, MLS_PECOMMENT)) {
		  /* Depends on only COMMENT state pushing PECOMMENT state */
			hs_pop(hs);
			if (*cp == '-') {
				hs->off++;
				hs_pop(hs);
			} else if (*cp == '>') {
				poff = hs_pop(hs);
				n = hs_create_tag(hs, hs->data + poff, hs->off - poff + 1);
				hs_add_element(hs, n);
				hs->off++;
				hs_push(hs, MLS_DATA);
			} else hs->off++;
		} else {
			fprintf(stderr, "Invalid markup parser state.\n");
			hs->off++;
		}
	}
}

/*
 * MLAddData
 */
void MLAddData(MLState hs, char *data, size_t len) {
	if (!hs)
		return;

	hs_handle_data(hs, data, len, false);
}

/*
 * MLEndData
 */
void MLEndData(MLState hs, char *data, size_t len) {
	MLElement p;
	size_t poff;

	if (!hs || data == NULL || len == 0 || len < hs->off)
		return;

	hs_handle_data(hs, data, len, true);

	poff = hs_pop(hs);
	if (len - poff > 0) {
		if (IN_STATE(hs, MLS_DATA)) {
			p = hs_create_text(hs, hs->data + poff, len - poff);
		} else {
			p = hs_create_tag(hs, hs->data + poff, len - poff);
		}
		hs_add_element(hs, p);
	}

	p = (MLElement)MPCGet(hs->mp, sizeof(struct MLElementP));
	p->type = ML_EOF;
	hs_add_element(hs, p);

	MPDestroy(hs->tmp);
	hs->tmp = NULL;
}

/*
 * MLFindAttribute
 */
char *MLFindAttribute(MLElement p, char *name) {
	MLAttribute ta;
	if (p) {
		for (ta = p->ta; ta != NULL; ta = ta->next) {
			if (strcasecmp(ta->name, name) == 0) {
				return(ta->value == NULL ? "" : ta->value);
			}
		}
	}

	return(NULL);
}

/*
 * MLGetText
 */
void MLGetText(MLElement p, char **text, size_t *len) {
	if (p) {
		*text = p->ptext;
		*len = p->plen;
	}
}

void MLSetText(MLElement p, char *text, size_t len) {
	if (p) {
		p->ptext = text;
		p->plen = len;
	}
}

/*
 * MLGetType
 */
MLElementType MLGetType(MLElement p) {
	return(p->type);
}

/*
 * MLTagName
 */
char *MLTagName(MLElement p) {
	if (p && (p->type == ML_BEGINTAG || p->type == ML_ENDTAG) && p->ta != NULL) {
		return(p->ta->name);
	}
	return(NULL);
}

/*
 * MLCreateTag
 */
MLElement MLCreateTag(MLState hs, char *text, size_t len) {
	return(hs_create_tag(hs, text, len));
}

/*
 * MLAttributeToInt
 */
int MLAttributeToInt(MLElement p, char *name) {
	char *value;

	if (!p || (value = MLFindAttribute(p, name)) == NULL) return(-1);

	return(atoi(value));
}
