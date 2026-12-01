/*
 * html.c
 *
 * libhtml - HTML->X renderer
 *
 * Copyright (c) 1994-1997, John Kilburg <john@cs.unlv.edu>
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



#include <stdio.h>


#include "html.h"

static void EndTag _ArgProto((HTMLInfo, HTMLTag, MLElement));
static void StartTag _ArgProto((HTMLInfo, HTMLTag, MLElement));
static void AddObject _ArgProto((HTMLInfo, HTMLObjectType, void *));
static void DoEnd _ArgProto((HTMLInfo, HTMLEnv, MLElement));
static bool BoxifyObject _ArgProto((HTMLInfo, HTMLEnv, HTMLObject));
static bool Boxify _ArgProto((HTMLInfo, HTMLEnv));

static void HTMLDocumentBegin _ArgProto((HTMLInfo, HTMLEnv, MLElement));
static void HTMLDocumentEnd _ArgProto((HTMLInfo, HTMLEnv, MLElement));
static void HTMLDocumentAddBox _ArgProto((HTMLInfo, HTMLEnv, HTMLBox));
static unsigned int HTMLDocumentWidth _ArgProto((HTMLInfo, HTMLEnv));
static void Unboxify _ArgProto((HTMLInfo, HTMLEnv));
static void PrintObject _ArgProto((HTMLObject));

#include "htmltags.h"

typedef struct {
	HTMLTag tag;
	MLElement p;
} PendingEnd;

struct av {
	char *name;
	HTMLAttribID align;
};

struct av alist[] =
{
  {"left", ATTRIB_LEFT},
  {"right", ATTRIB_RIGHT},
  {"center", ATTRIB_CENTER},
  {"top", ATTRIB_TOP},
  {"bottom", ATTRIB_BOTTOM},
  {"middle", ATTRIB_MIDDLE},
  {"all", ATTRIB_ALL},
  {NULL, ATTRIB_UNKNOWN}
};

static int alist_len = sizeof(alist) / sizeof(alist[0]);

/*
 * HTMLAttributeToID
 */
HTMLAttribID HTMLAttributeToID(MLElement p, char *name) {
	char *value;
	int i;

	if ((value = MLFindAttribute(p, name)) == NULL) return(ATTRIB_UNKNOWN);
	for (i = 0; i < alist_len; i++) {
		if (alist[i].name != NULL && strcasecmp(value, alist[i].name) == 0) {
			return(alist[i].align);
		}
	}

	return(ATTRIB_UNKNOWN);
}

/*
 * HTMLGetTag
 */
HTMLTag HTMLGetTag(MLElement p) {
	int i;
	char *name;

	if ((name = MLTagName(p)) == NULL) return(NULL);

	for (i = 0; i < tlist_len; i++) {
		if (tlist[i].name != NULL &&
			strlen(name) == strlen(tlist[i].name) &&
			strcasecmp(name, tlist[i].name) == 0 &&
			!HTMLTestM(&tlist[i], MARKUP_FAKE)) {
			return(&tlist[i]);
		}
	}

	return(NULL);
}

/*
 * HTMLTagIDToTag
 */
HTMLTag HTMLTagIDToTag(HTMLTagID tagid) {
	int i;

	for (i = 0; i < tlist_len; i++) {
		if (tlist[i].id == tagid) return(&tlist[i]);
	}

	return(NULL);
}

/*
 * HTMLFindEnv
 */
HTMLEnv HTMLFindEnv(HTMLInfo li, HTMLTagID tagid) {
	HTMLEnv env;
	GList list;

	list = li->envstack;
	for (env = (HTMLEnv)GListGetHead(list); env != NULL;
		env = (HTMLEnv)GListGetNext(list)) {
		if (env->tag->id == tagid) return(env);
	}

	return(NULL);
}

/*
 * HTMLDelayLayout
 */
void HTMLDelayLayout(HTMLInfo li) {
	li->delayed++;
}

/*
 * HTMLContinueLayout
 */
void HTMLContinueLayout(HTMLInfo li) {
	myassert(li->delayed > 0, "Layout was not delayed.");

	li->delayed--;

	if (li->delayed == 0) Boxify(li, li->topenv);
}

/*
 * HTMLTagToID
 */
HTMLTagID HTMLTagToID(HTMLTag tag) {
	return(tag->id);
}

/*
 * HTMLPopEnv
 */
HTMLEnv HTMLPopEnv(HTMLInfo li, HTMLTagID tagid) {
	HTMLEnv c;

	/* if (tagid == TAG_DOCUMENT) abort(); */

	for (c = (HTMLEnv)GListGetHead(li->envstack); c != NULL;
		c = (HTMLEnv)GListGetNext(li->envstack)) {
		if (c->tag->id == tagid) break;
	}

	if (c == NULL) return(NULL);

	while ((c = (HTMLEnv)GListGetHead(li->envstack)) != NULL) {
		if (c->tag->id == tagid) break;
		DoEnd(li, c, NULL);
	}

	return(c);
}

/*
 * HTMLStartEnv
 */
void HTMLStartEnv(HTMLInfo li, HTMLTagID tagid, MLElement p) {
	char *str;
	HTMLTag tag;

	tag = HTMLTagIDToTag(tagid);
	if (p == NULL) {
		str = MPGet(li->mp, strlen(tag->name) + 3);
		strcpy(str, "<");
		strcat(str, tag->name);
		strcat(str, ">");
		p = MLCreateTag(li->hs, str, strlen(str));
	}
	StartTag(li, tag, p);
}

/*
 * HTMLEndEnv
 */
void HTMLEndEnv(HTMLInfo li, HTMLTagID tagid) {
	EndTag(li, HTMLTagIDToTag(tagid), NULL);
}

/*
 * HTMLGetMaxWidth
 */
unsigned int HTMLGetMaxWidth(HTMLInfo li, HTMLEnv env) {
	HTMLEnv c;

	for (c = env; c != NULL; c = c->penv) {
		if (c->tag->w != NULL) return((c->tag->w)(li, c));
	}

	return(0);
}

/*
 * PrintObject
 */
static void PrintObject(HTMLObject ho) {
	char *text;
	size_t len;
	MLElementType mt;

	if (ho->type == HTML_ELEMENT) {
		MLGetText(ho->o.p, &text, &len);
		fwrite(text, 1, len, stdout);
		printf("\n");
	} else if (ho->type == HTML_TAG || ho->type == HTML_BEGINTAG ||
		ho->type == HTML_ENDTAG) {
		mt = MLGetType(ho->o.p);
		if (mt == ML_ENDTAG) printf("End tag: %s\n", MLTagName(ho->o.p));
		else printf("Begin tag: %s\n", MLTagName(ho->o.p));
	}
}

/*
 * AddObject
 */
static void AddObject(HTMLInfo li, HTMLObjectType hot, void *obj) {
	HTMLEnv env;
	HTMLObject ho;

	ho = (HTMLObject)MPGet(li->mp, sizeof(struct HTMLObjectP));
	ho->type = hot;
	if (hot == HTML_ENV) ho->o.env = (HTMLEnv)obj;
	else if (hot == HTML_ELEMENT) ho->o.p = (MLElement)obj;
	else if (hot == HTML_TAG) ho->o.p = (MLElement)obj;
	else if (hot == HTML_BEGINTAG) ho->o.p = (MLElement)obj;
	else if (hot == HTML_ENDTAG) ho->o.p = (MLElement)obj;
	else abort();

	if (li->printTags) PrintObject(ho);

	if (hot != HTML_BEGINTAG && hot != HTML_ENDTAG) {
		for (env = (HTMLEnv)GListGetHead(li->envstack); env != NULL;
			env = (HTMLEnv)GListGetNext(li->envstack)) {
			if (env->tag->m == NULL || (env->tag->m)(li, ho)) break;
		}
		if (env == NULL) return;
	} else env = (HTMLEnv)GListGetHead(li->envstack);

	if (hot == HTML_ENV) ho->o.env->penv = env;

	/*
	 * Add object to the object list for the environment.  The first list
	 * will be modified later.  The second list will always stay the
	 * same so there is always a place to find all the objects in an
	 * environment.
	 */
	GListAddTail(env->olist, ho);
	GListAddTail(env->slist, ho);
}

/*
 * DoEnd
 */
static void DoEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	char *name;
	char *str;

	if (p == NULL) {
		if (env->tag->name == NULL) name = "internal";
		else name = env->tag->name;
		str = (char *)MPGet(li->mp, strlen(name) + 4);
		strcpy(str, "</");
		strcat(str, name);
		strcat(str, ">");
		p = MLCreateTag(li->hs, str, strlen(str));
	}

	AddObject(li, HTML_ENDTAG, p);

	env = (HTMLEnv)GListPop(li->envstack);

	AddObject(li, HTML_ENV, env);

	return;
}

/*
 * EndTag
 */
static void EndTag(HTMLInfo li, HTMLTag tag, MLElement p) {
	HTMLEnv etop;
	PendingEnd *pe;
	HTMLEnv env;

	/*
	 * If there was no start tag then ignore.
	 */
	if (HTMLFindEnv(li, tag->id) == NULL) return;

	/*
	 * Check to see if the end tag is supposed to clamp down on all
	 * unterminated environments.
	 */
	if (HTMLTestM(tag, MARKUP_CLAMP)) {
		if (tag->c != NULL) {
			if ((tag->c)(li, (HTMLEnv)GListGetHead(li->envstack))) {
				while ((env = (HTMLEnv)GListGetHead(li->envstack)) != NULL) {
					DoEnd(li, env, NULL);
					if (env->tag->id == tag->id) break;
				}
			}
		} else {
			while ((env = (HTMLEnv)GListGetHead(li->envstack)) != NULL) {
				DoEnd(li, env, NULL);
				if (env->tag->id == tag->id) break;
			}
		}
		if ((pe = (PendingEnd *)GListPop(li->endstack)) != NULL) {
			EndTag(li, pe->tag, pe->p);
			return;
		}
	} else {
	  /*
	   * Make sure the end tag matches the current environment before
	   * terminating the environment.  If it doesn't match then stick it
	   * in a list for possible use later.
	   */
		etop = (HTMLEnv)GListGetHead(li->envstack);
		if (tag->id == etop->tag->id) {
			DoEnd(li, etop, p);

			if ((pe = (PendingEnd *)GListPop(li->endstack)) != NULL) {
				EndTag(li, pe->tag, pe->p);
				return;
			}
		} else {
			pe = MPGet(li->mp, sizeof(PendingEnd));
			pe->tag = tag;
			pe->p = p;
			GListAddTail(li->endstack, pe);
		}
	}

	return;
}

/*
 * StartTag
 */
static void StartTag(HTMLInfo li, HTMLTag tag, MLElement p) {
	HTMLEnv env;
	HTMLEnv etop;
	HTMLInsertStatus status;

	if ((etop = (HTMLEnv)GListGetHead(li->envstack)) != NULL) {
		if (tag->p != NULL) {
			if ((status = (tag->p)(li, etop, p)) == HTMLInsertReject) return;
		} else status = HTMLInsertOK;
	} else status = HTMLInsertOK;

	if (!HTMLTestM(tag, MARKUP_EMPTY) || status == HTMLInsertEmpty) {
		env = MPCGet(li->mp, sizeof(struct HTMLEnvP));
		env->tag = tag;
		env->olist = GListCreateX(li->mp);
		env->blist = GListCreateX(li->mp);
		env->slist = GListCreateX(li->mp);

		if (etop == NULL) li->topenv = env;

		GListAddHead(li->envstack, env);

		AddObject(li, HTML_BEGINTAG, p);
	} else AddObject(li, HTML_TAG, p);

	return;
}

/*
 * HTMLHandler
 *
 * This is where elements from the ML scanner come into the HTML parser.
 */
void HTMLHandler(void *closure, MLElement p) {
	HTMLInfo li = (HTMLInfo)closure;
	HTMLTag tag;
	MLElementType mt;

	if ((mt = MLGetType(p)) == ML_EOF) {
	  /*
	   * fake a </xxx-document> tag.
	   */
		HTMLFinish(li);

		/*
		 * Render the parsed HTML
		 */
		Boxify(li, li->topenv);
		bow_set_title(li->wc, NULL);
	} else if (mt == ML_DATA) {
		AddObject(li, HTML_ELEMENT, p);
	} else if ((tag = HTMLGetTag(p)) != NULL) {
		if (mt == ML_ENDTAG) EndTag(li, tag, p);
		else StartTag(li, tag, p);
	} else if (li->printTags) {
		printf("Unknown tag: %s\n", MLTagName(p));
	}
}

/*
 * BoxifyObject
 */
static bool BoxifyObject(HTMLInfo li, HTMLEnv env, HTMLObject obj) {
	HTMLTag tag;
	HTMLEnv cenv;
	CSSSelector cs;

	if (obj->type == HTML_ELEMENT) {
		if (env->tag->d != NULL) (env->tag->d)(li, env, obj->o.p);
	} else if (obj->type == HTML_TAG) {
		if ((tag = HTMLGetTag(obj->o.p)) != NULL) {
			myassert(tag->b != NULL, "No tag handler for lone tag!");
			(tag->b)(li, env, obj->o.p);
		}
	} else if (obj->type == HTML_ENV) {
		cenv = obj->o.env;
		if (!cenv->visited) {
			cenv->ff = env->ff;
			cenv->hidden = env->hidden;
			cenv->has_fg = env->has_fg;
			cenv->fg = env->fg;
			cenv->anchor = env->anchor;
			cenv->fi = HTMLDupFont(li, env->fi);

			if (!cenv->hidden && HTMLTestM(cenv->tag, MARKUP_SPACER)) {
				HTMLAddBlankLine(li, env);
			}
			cenv->visited = true;
		}

		if ((cs = (CSSSelector)GListPop(li->oldselectors)) == NULL) {
			cs = CSSCreateSelector(li->mp);
		}
		char *sel_id = NULL;
		char *sel_class = NULL;
		MLElement first_elem = NULL;
		HTMLObject first_obj = (HTMLObject)GListGetHead(cenv->slist);
		if (first_obj != NULL && (first_obj->type == HTML_BEGINTAG || first_obj->type == HTML_TAG)) {
			first_elem = first_obj->o.p;
			sel_id = MLFindAttribute(first_elem, "id");
			sel_class = MLFindAttribute(first_elem, "class");
		}
		CSSSetSelector(cs, cenv->tag->name, sel_id, sel_class, NULL);
		GListAddHead(li->selectors, cs);

		if (first_elem != NULL) {
			HTMLResolveColor(li, cenv, first_elem);
		}

		if (cenv->tag->id == TAG_NOSCRIPT || cenv->tag->id == TAG_TEMPLATE ||
			cenv->tag->id == TAG_SVG || cenv->tag->id == TAG_MATH ||
			cenv->tag->id == TAG_DATALIST ||
			(first_elem != NULL && cenv->tag->id != TAG_HEAD &&
			 cenv->tag->id != TAG_SCRIPT && cenv->tag->id != TAG_STYLE &&
			 HTMLIsHiddenElement(li, first_elem))) {
			cenv->hidden = true;
		}

		if (!cenv->hidden && Boxify(li, cenv)) return(true);

		GListAddHead(li->oldselectors, GListPop(li->selectors));

		if (!cenv->hidden && HTMLTestM(cenv->tag, MARKUP_SPACER)) {
			HTMLAddBlankLine(li, env);
		}
	} else if (obj->type == HTML_BEGINTAG) {
		if (env->tag->b != NULL) (env->tag->b)(li, env, obj->o.p);
	} else if (obj->type == HTML_ENDTAG) {
		if (env->tag->e != NULL) (env->tag->e)(li, env, obj->o.p);
	} else abort();

	if (li->delayed > 0) {
		return(true);
	}

	return(false);
}

/*
 * Unboxify
 */
static void Unboxify(HTMLInfo li, HTMLEnv env) {
	HTMLObject c;
	GList t;

	env->visited = false;

	while ((c = (HTMLObject)GListPop(env->olist)) != NULL) {
		GListAddTail(env->blist, c);
	}

	t = env->olist;
	env->olist = env->blist;
	env->blist = t;

	for (c = (HTMLObject)GListGetHead(env->olist); c != NULL;
		c = (HTMLObject)GListGetNext(env->olist)) {
		if (c->type == HTML_ENV) Unboxify(li, c->o.env);
	}

	return;
}

/*
 * Boxify
 */
bool Boxify(HTMLInfo li, HTMLEnv env) {
	HTMLObject c;

	myassert(li->delayed == 0, "yikes");

	while ((c = (HTMLObject)GListPop(env->olist)) != NULL) {
		if (BoxifyObject(li, env, c)) {
			if (c->type == HTML_ENV) GListAddHead(env->olist, c);
			else GListAddTail(env->blist, c);
			return(true);
		} else GListAddTail(env->blist, c);
	}

	if (HTMLTestM(env->tag, MARKUP_TWOPASS) && env->pass == 0) {
		env->pass++;
		Unboxify(li, env);
		Boxify(li, env);
	}

	return(false);
}

/*
 * HTMLEnvAddBox
 */
void HTMLEnvAddBox(HTMLInfo li, HTMLEnv env, HTMLBox box) {
	HTMLEnv c;

	for (c = env; c != NULL; c = c->penv) {
		if (c->tag->a != NULL) {
			(c->tag->a)(li, c, box);
			break;
		}
	}
}

/*
 * HTMLDocumentEnd
 */
static void HTMLDocumentEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLFinishFlowBox(li, li->firstbox);
}

/*
 * HTMLDocumentBegin
 */
static void HTMLDocumentBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
}

/*
 * HTMLDocumentWidth
 */
static unsigned int HTMLDocumentWidth(HTMLInfo li, HTMLEnv env) {
	return(HTMLGetBoxWidth(li, li->firstbox));
}

/*
 * HTMLDocumentAddBox
 */
static void HTMLDocumentAddBox(HTMLInfo li, HTMLEnv env, HTMLBox box) {
	HTMLLayoutBox(li, li->firstbox, box);
}

/*
 * HTMLFinish
 */
void HTMLFinish(HTMLInfo li) {
	HTMLPopEnv(li, TAG_DOCUMENT);
	HTMLEndEnv(li, TAG_DOCUMENT);
}

/*
 * HTMLStart
 */
void HTMLStart(HTMLInfo li) {
	HTMLStartEnv(li, TAG_DOCUMENT,
		MLCreateTag(li->hs,
			"<xxx-document>", strlen("<xxx-document>")));

	li->topenv->ff = FLOW_LEFT_JUSTIFY;
	li->topenv->anchor = NULL;
	li->topenv->fi = HTMLDupFont(li, li->cfi);

	li->firstbox = HTMLCreateFlowBox(li, li->topenv,
		li->maxwidth - (li->lmargin + li->rmargin));
	li->firstbox->x = li->lmargin;
	li->firstbox->y = li->rmargin;
	HTMLSetB(li->firstbox, BOX_TOPLEVEL);
}

/*
 * HTMLGetIDEnv
 */
HTMLEnv HTMLGetIDEnv(HTMLEnv env, HTMLTagID tid) {
	HTMLEnv penv;
	HTMLTagID ptid;

	penv = env;
	while ((ptid = HTMLTagToID(penv->tag)) != TAG_DOCUMENT) {
		if (ptid == tid) return(penv);
		penv = penv->penv;
	}

	return(NULL);
}
