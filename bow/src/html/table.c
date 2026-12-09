/*
 * table.c
 *
 * libhtml5 - HTML->X renderer
 */

#include <stdio.h>
#include <ctype.h>
#include "html.h"

typedef struct {
	HTMLBox box;
	unsigned int width;
	int rowspan, colspan;
} HData;

typedef struct {
	bool original;
	int rowspan, colspan;
	HData *ds;
	int rowspan2, colspan2;
	HData *ds2;
} HCell;

typedef struct {
	GList datas;
	int colcount;
	HCell *ca;
} HRow;

typedef struct {
	MemPool mp;
	unsigned int border;                  /* table border width */
	HTMLBox box;                          /* table box */
	HTMLBox dbox;                         /* current data box */
	MLElement p;                          /* table tag element */

	GList grid;                           /* grid of rows and data */

	GList klist;                          /* list of kids */

	int rowcount, colcount;               /* nearly always greater than real */

	int pass;

	unsigned int *cwidth, *rheight;       /* column widths, row heights */
	unsigned int *swidth;                 /* scaled columns widths */

	unsigned int max_width;               /* width available for table */
	unsigned int inf_width;               /* width with unbounded table size */
} HTable;

/*
 * Private functions
 */
static void DestroyTable(HTMLInfo, HTMLBox);
static void SetupTable(HTMLInfo, HTMLBox);
static void RenderTable(HTMLInfo, HTMLBox, Region);
static void TablePosition1(HTable *);
static void TablePosition2(HTable *);
static void FillSpans(HTable *);

/*
 * SetupTable
 *
 * Called when the position of the table is known.  Now set the location
 * of the child boxes and arrange to have their setup function called.
 */
static void SetupTable(HTMLInfo li, HTMLBox box) {
	int i, j;
	HRow *rs;
	HData *ds;
	int bx, by;
	HTable *ts = (HTable *)box->closure;

	bx = 0;
	by = 0;

	for (j = 0, rs = (HRow *)GListGetHead(ts->grid); rs != NULL;
		rs = (HRow *)GListGetNext(ts->grid), j++) {
		if (rs->ca == NULL) continue;

		for (i = 0; i < ts->colcount; i++) {
			if (rs->ca[i].ds != NULL && rs->ca[i].original) {
				ds = rs->ca[i].ds;
				ds->box->x = bx + box->x;
				ds->box->y = by + box->y;
				HTMLSetupBox(li, ds->box);

				bx += ts->cwidth[i];
			} else {
				bx += ts->cwidth[i];
			}
		}
		bx = 0;
		by += ts->rheight[j];
	}
}

/*
 * RenderTable
 *
 * Called when the table has been exposed.  Since the child boxes
 * will handle their own refresh only need to refresh the border if
 * there is one.
 */
static void RenderTable(HTMLInfo li, HTMLBox box, Region r) {
	HTable *ts = (HTable *)box->closure;
	HTMLBox c;
	int i, j;
	HRow *rs;

	if (box->env != NULL && box->env->has_bg) {
		XSetForeground(li->dpy, li->gc, box->env->bg);
		XFillRectangle(li->dpy, li->win, li->gc,
			box->x, box->y, box->width, box->height);
		XSetForeground(li->dpy, li->gc, li->fg);
	}

	/* Fill per-cell background colors across the full cell dimensions */
	if (li->dpy != NULL && li->win != None && li->gc != NULL) {
		int bx = 0, by = 0;
		for (j = 0, rs = (HRow *)GListGetHead(ts->grid); rs != NULL;
			rs = (HRow *)GListGetNext(ts->grid), j++) {
			if (rs->ca == NULL) { by += ts->rheight[j]; continue; }
			bx = 0;
			for (i = 0; i < ts->colcount; i++) {
				if (rs->ca[i].ds != NULL && rs->ca[i].original &&
					rs->ca[i].ds->box != NULL &&
					rs->ca[i].ds->box->env != NULL &&
					rs->ca[i].ds->box->env->has_bg) {
					unsigned int cw = 0, ch = 0;
					int k;
					for (k = 0; k + i < ts->colcount && k < rs->ca[i].colspan; k++)
						cw += ts->cwidth[i + k];
					for (k = 0; k + j < ts->rowcount && k < rs->ca[i].rowspan; k++)
						ch += ts->rheight[j + k];
					if (cw > 0 && ch > 0) {
						XSetForeground(li->dpy, li->gc, rs->ca[i].ds->box->env->bg);
						XFillRectangle(li->dpy, li->win, li->gc,
							box->x + bx, box->y + by, cw, ch);
					}
				}
				bx += ts->cwidth[i];
			}
			by += ts->rheight[j];
		}
		XSetForeground(li->dpy, li->gc, li->fg);
	}

	for (c = (HTMLBox)GListGetHead(ts->klist); c != NULL;
		c = (HTMLBox)GListGetNext(ts->klist)) {
		HTMLRenderBox(li, r, c);
	}

	if (ts->border > 0 && li->dpy != NULL && li->win != None && li->gc != NULL) {
		int bx = 0, by = 0;
		XSetForeground(li->dpy, li->gc, li->fg);
		if (box->width > 1 && box->height > 1) {
			XDrawRectangle(li->dpy, li->win, li->gc,
				box->x, box->y, box->width - 1, box->height - 1);
		}
		for (j = 0, rs = (HRow *)GListGetHead(ts->grid); rs != NULL;
			rs = (HRow *)GListGetNext(ts->grid), j++) {
			if (rs->ca == NULL) continue;
			bx = 0;
			for (i = 0; i < ts->colcount; i++) {
				if (rs->ca[i].ds != NULL && rs->ca[i].original) {
					unsigned int cw = 0, ch = 0;
					int k;
					for (k = 0; k + i < ts->colcount && k < rs->ca[i].colspan; k++)
						cw += ts->cwidth[i + k];
					for (k = 0; k + j < ts->rowcount && k < rs->ca[i].rowspan; k++)
						ch += ts->rheight[j + k];
					if (cw > 1 && ch > 1) {
						XDrawRectangle(li->dpy, li->win, li->gc,
							box->x + bx, box->y + by, cw - 1, ch - 1);
					}
				}
				bx += ts->cwidth[i];
			}
			by += ts->rheight[j];
		}
	}
}

/*
 * DestroyTable
 */
static void DestroyTable(HTMLInfo li, HTMLBox box) {
	HTable *ts = (HTable *)box->closure;
	HTMLBox c;

	while ((c = (HTMLBox)GListPop(ts->klist)) != NULL) {
		HTMLDestroyBox(li, c);
	}
}


void HTMLTableAddBox(HTMLInfo li, HTMLEnv env, HTMLBox box) {
}

void HTMLTDAddBox(HTMLInfo li, HTMLEnv env, HTMLBox box) {
	HTable *ts = (HTable *)env->closure;
	HTMLLayoutBox(li, ts->dbox, box);
}

/*
 * HTMLTDBegin
 *
 * Called when a <td> tag is encountered
 */
void HTMLTDBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTable *ts;
	HRow *rs;
	HData *ds;
	HTMLTagID tagid;
	HTMLFlowAlign default_align;

	ts = (HTable *)env->penv->closure;
	env->closure = ts;

	tagid = HTMLTagToID(env->tag);
	default_align = (tagid == TAG_TH) ? FLOW_CENTER_JUSTIFY : env->ff;
	env->ff = HTMLResolveAlignment(li, env, p, default_align);

	if (ts->pass == 0) {
		rs = (HRow *)GListGetTail(ts->grid);
		myassert(rs != NULL, "Could not find row data (1).");

		ds = (HData *)MPCGet(ts->mp, sizeof(HData));
		if (p == NULL) {
			ds->colspan = 1;
			ds->rowspan = 1;
		} else {
			if ((ds->colspan = MLAttributeToInt(p, "colspan")) < 1) ds->colspan = 1;
			if ((ds->rowspan = MLAttributeToInt(p, "rowspan")) < 1) ds->rowspan = 1;
		}

		GListAddTail(rs->datas, ds);

		rs->colcount += ds->colspan;
		if (rs->colcount > ts->colcount) ts->colcount = rs->colcount;
		/* this is more than the real count but that's ok. */
		ts->rowcount += ds->rowspan;

		ts->dbox = ds->box = HTMLCreateFlowBox(li, env, li->tableCellInfinity);
	} else {
		rs = (HRow *)GListGetCurrent(ts->grid);
		myassert(rs != NULL, "Could not find row data (2).");

		ds = (HData *)GListGetCurrent(rs->datas);
		myassert(ds != NULL, "Could not find cell data (2).");

		ts->dbox = ds->box = HTMLCreateFlowBox(li, env, ds->width);
	}

	GListAddHead(ts->klist, ds->box);
}

/*
 * HTMLTDEnd
 *
 * Called when a <td> tag is encountered
 */
void HTMLTDEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTable *ts = (HTable *)env->closure;
	HRow *rs;

	HTMLFinishFlowBox(li, ts->dbox);
	if (ts->pass > 0) {
		rs = (HRow *)GListGetCurrent(ts->grid);
		GListGetNext(rs->datas);
	}
}

void HTMLTRBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTable *ts;
	HRow *rs;

	ts = (HTable *)env->penv->closure;
	env->closure = ts;

	env->ff = HTMLResolveAlignment(li, env, p, env->ff);

	if (ts->pass == 0) {
		rs = (HRow *)MPCGet(ts->mp, sizeof(HRow));
		GListAddTail(ts->grid, rs);
		rs->datas = GListCreateX(ts->mp);
	} else {
		rs = (HRow *)GListGetCurrent(ts->grid);
		GListGetHead(rs->datas);
	}
}

void HTMLTREnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTable *ts;

	ts = (HTable *)env->penv->closure;
	env->closure = ts;
	if (ts->pass > 0) GListGetNext(ts->grid);
}

/*
 * HTMLTableBegin
 *
 * Called when <table> is encountered.  Has to deal with two passes.
 */
void HTMLTableBegin(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLBox box;
	HTable *ts;
	char *value, *cp;
	int x;
	int border;
	unsigned int width, maxwidth;
	HTMLFlowAlign table_align;
	HTMLEnv box_env;

	maxwidth = width = HTMLGetMaxWidth(li, env->penv);

	/* Determine table's horizontal alignment in the outer flow:
	 * 1. Inherit from parent environment (e.g. FLOW_CENTER_JUSTIFY from <center>)
	 * 2. Override by align attribute on <table> or CSS */
	table_align = (env->penv != NULL) ? env->penv->ff : FLOW_LEFT_JUSTIFY;
	table_align = HTMLResolveAlignment(li, env, p, table_align);

	/* Set internal table default alignment for cells:
	 * If enclosed in <center> or center parent, cells default to centered.
	 * Otherwise default to left-justified. */
	if (env->penv != NULL && env->penv->ff == FLOW_CENTER_JUSTIFY) {
		env->ff = FLOW_CENTER_JUSTIFY;
	} else {
		env->ff = FLOW_LEFT_JUSTIFY;
	}
	env->anchor = NULL;

	if (env->closure == NULL) {
		ts = (HTable *)MPCGet(li->mp, sizeof(HTable));
		ts->mp = li->mp;
		ts->p = p;
		env->closure = ts;

		if ((border = MLAttributeToInt(p, "border")) < 0)
			border = 0;

		char *tclass = (p != NULL) ? MLFindAttribute(p, "class") : NULL;
		char *tstyle = (p != NULL) ? MLFindAttribute(p, "style") : NULL;
		char *cfloat = CSSGetInlineProperty(tstyle, "float");
		if (!cfloat && li->css)
			cfloat = CSSFindProperty(li->css, li->selectors, "float");

		bool is_infobox = (tclass != NULL &&
			(strstr(tclass, "infobox") != NULL || strstr(tclass, "sidebar") != NULL));
		bool is_wikitable = (tclass != NULL && strstr(tclass, "wikitable") != NULL);

		if (border == 0 && (is_infobox || is_wikitable))
			border = 1;
		ts->border = border;

		if (is_infobox && width > 290) {
			width = 290;
		}

		ts->grid = GListCreateX(ts->mp);
		ts->klist = GListCreateX(li->mp);

		if ((value = MLFindAttribute(p, "width")) != NULL) {
			if (isdigit(value[0])) {
				x = atoi(value);
				for (cp = value; ; cp++) {
					if (!isdigit(*cp)) break;
				}
				if (*cp != '\0') {
					if (*cp == '%') {
						if (x >= 10) width = width * x / 100;
					} else if (x >= 100) width = x;
				} else if (x >= 100) width = x;
			}
		}
		if (width > 0) ts->max_width = width;
		else ts->max_width = 0;
	} else {
		ts = (HTable *)env->closure;
		GListGetHead(ts->grid);
		GListClear(ts->klist);
	}
	ts->pass = env->pass;

	/*
	 * Create the table box with table's outer flow alignment
	 */
	box_env = (HTMLEnv)MPCGet(li->mp, sizeof(struct HTMLEnvP));
	*box_env = *env;
	box_env->ff = table_align;

	ts->box = box = HTMLCreateBox(li, box_env);
	box->setup = SetupTable;
	box->render = RenderTable;
	box->destroy = DestroyTable;
	box->closure = ts;
}

/*
 * HTMLTableEnd
 *
 * Called when </table> is encountered.  Has to deal with two passes.
 */
void HTMLTableEnd(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTable *ts = (HTable *)env->closure;

	if (ts->colcount == 0) return;

	if (ts->pass == 0) {
	  /*
	   * Do first pass size calculations.
	   */
		FillSpans(ts);
		TablePosition1(ts);

		/*
		 * Now destroy the table box and its children since we need to rebuild
		 * from scratch.
		 */
		HTMLDestroyBox(li, ts->box);
		ts->box = NULL;
	} else {
		TablePosition2(ts);

		char *tclass = (p != NULL) ? MLFindAttribute(p, "class") : NULL;
		char *tstyle = (p != NULL) ? MLFindAttribute(p, "style") : NULL;
		char *cfloat = CSSGetInlineProperty(tstyle, "float");
		if (!cfloat && li->css)
			cfloat = CSSFindProperty(li->css, li->selectors, "float");

		if ((cfloat && strcasecmp(cfloat, "right") == 0) ||
			(tclass && (strstr(tclass, "infobox") != NULL ||
				strstr(tclass, "tright") != NULL ||
				strstr(tclass, "floatright") != NULL))) {
			HTMLSetB(ts->box, BOX_FLOAT_RIGHT);
		} else if ((cfloat && strcasecmp(cfloat, "left") == 0) ||
			(tclass && (strstr(tclass, "tleft") != NULL ||
				strstr(tclass, "floatleft") != NULL))) {
			HTMLSetB(ts->box, BOX_FLOAT_LEFT);
		}

		HTMLEnvAddBox(li, env->penv, ts->box);
	}
}

static void FillSpans(HTable *ts) {
	HRow *rs;
	HData *ds;
	int i, j, k;
	HCell *pca;

	ts->colcount *= 2;

	/*
	 * Allocate an array for each row to keep track of the data grid.
	 */
	for (k = 0, rs = (HRow *)GListGetHead(ts->grid); rs != NULL;
		rs = (HRow *)GListGetNext(ts->grid), k++) {
		rs->ca = (HCell *)MPCGet(ts->mp, sizeof(HCell) * ts->colcount);
	}
	/*
	 * Its possible rowspan has pushed things down a bit so add rows as
	 * necessary.  Overkill is OK.
	 */
	for (; k < ts->rowcount; k++) {
		rs = (HRow *)MPCGet(ts->mp, sizeof(HRow));
		GListAddTail(ts->grid, rs);
		rs->datas = GListCreateX(ts->mp);
		rs->ca = (HCell *)MPCGet(ts->mp, sizeof(HCell) * ts->colcount);
	}

	/*
	 * Put the data into the grids according to rowspan and colspan.
	 */
	pca = NULL;
	for (rs = (HRow *)GListGetHead(ts->grid); rs != NULL;
		rs = (HRow *)GListGetNext(ts->grid)) {
	 /*
	  * If there is a previous row then look at the HCell's above and
	  * see if they need to be extended.  We know the HCell above needs to
	  * be extended down if rowspan > 1.  Move rowspan - 1 down to the
	  * current row.  Also, move the colspan
	  * value down (its not used, though) and the HData pointer.
	  */
		if (pca != NULL) {
			for (i = 0; i < ts->colcount; i++) {
				if (pca[i].ds != NULL && pca[i].rowspan > 1) {
					myassert(rs->ca[i].ds == NULL, "Cell visitation unexpected!");
					rs->ca[i].rowspan = pca[i].rowspan - 1;
					rs->ca[i].colspan = pca[i].colspan;
					rs->ca[i].ds = pca[i].ds;
				}
				if (pca[i].ds2 != NULL && pca[i].rowspan2 > 1) {
					myassert(rs->ca[i].ds == NULL, "Cell visitation unexpected! (2)");
					rs->ca[i].rowspan = pca[i].rowspan2 - 1;
					rs->ca[i].colspan = pca[i].colspan2;
					rs->ca[i].ds = pca[i].ds2;
				}
			}
		}

		/*
		 * Now extend HData to the right depending on the colspan.
		 */
		for (ds = (HData *)GListGetHead(rs->datas); ds != NULL;
			ds = (HData *)GListGetNext(rs->datas)) {
			 /*
			  * Scan to the right and look for the first empty HCell.  This needs
			  * to be done because an HData above could have spanned down to fill
			  * in the beginning of the row.
			  *
			  * This has to be done for each data section because a row that
			  * was extended down may have used up space in the middle of the
			  * row.
			  */
			for (i = 0; i < ts->colcount; i++) {
				if (rs->ca[i].ds == NULL) break;
			}
			myassert(ts->colcount != i, "Table column count confused.");

			rs->ca[i].original = true;
			for (j = 0; j < ds->colspan; j++, i++) {
				if (rs->ca[i].ds == NULL) {
					rs->ca[i].ds = ds;
					rs->ca[i].colspan = ds->colspan - j;
					rs->ca[i].rowspan = ds->rowspan;
				} else {
					rs->ca[i].ds2 = ds;
					rs->ca[i].colspan2 = ds->colspan - j;
					rs->ca[i].rowspan2 = ds->rowspan;
				}
			}
		}

		pca = rs->ca;
	}

  /*
   * Test code.  Print out patterns to see if the internal representation
   * looks reasonable.
   */
  /*
	for (rs = (HRow *)GListGetHead(ts->grid); rs != NULL;
		 rs = (HRow *)GListGetNext(ts->grid))
	{
	  for (i = 0; i < ts->colcount; i++)
	  {
		if (rs->ca[i].ds2 != NULL) printf ("o");
		else if (rs->ca[i].ds != NULL && rs->ca[i].original)
		{
	  printf ("%c", (char )((int)('A') + i));
		}
		else if (rs->ca[i].ds != NULL) printf ("%c", (char )((int)('a') + i));
		else printf ("x");
	  }
	  printf("\n");
	}
  */
}

static void TablePosition1(HTable *ts) {
	int i, j;
	HRow *rs;
	HData *ds;
	unsigned int twidth, width;

	/*
	 * Allocate arrays to hold the column widths and row heights.
	 *
	 * cwidth  = column width
	 * swidth  = scaled column width
	 * rheight = row height
	 */
	ts->cwidth = (unsigned int *)MPCGet(ts->mp, sizeof(unsigned int) *
		ts->colcount);
	ts->swidth = (unsigned int *)MPCGet(ts->mp, sizeof(unsigned int) *
		ts->colcount);
	ts->rheight = (unsigned int *)MPCGet(ts->mp, sizeof(unsigned int) *
		ts->rowcount);

/*
 * Figure out the unrestrained widths of the columns.  Needed a little
 * later to determine the width of the table.
 */
	twidth = 0;
	for (rs = (HRow *)GListGetHead(ts->grid); rs != NULL;
		rs = (HRow *)GListGetNext(ts->grid)) {
		for (i = 0; i < ts->colcount; i++) {
			if (rs->ca[i].ds != NULL) {
				ds = rs->ca[i].ds;
				width = ds->box->width / ds->colspan;
				if (width > ts->cwidth[i]) ts->cwidth[i] = width;
			}
			if (rs->ca[i].ds2 != NULL) {
				ds = rs->ca[i].ds2;
				width = ds->box->width / ds->colspan;
				if (width > ts->cwidth[i]) ts->cwidth[i] = width;
			}
		}
	}

	/*
	 * Determine the width of the unrestrained table.
	 */
	twidth = 0;
	for (i = 0; i < ts->colcount; i++) {
		twidth += ts->cwidth[i];
	}

	if (twidth > 0 && twidth > ts->max_width) {
	  /*
	   * Now scale the columns to fit in the space available attempting to keep
	   * things in proportion.
	   */
		for (i = 0; i < ts->colcount; i++) {
			ts->swidth[i] = ts->max_width * ts->cwidth[i] / twidth;
		}
	} else {
	  /*
	   * No size problems so just copy the widths as-is.
	   */
		for (i = 0; i < ts->colcount; i++) {
			ts->swidth[i] = ts->cwidth[i];
		}
	}

	/*
	 * Finally, figure out the widths of individual cells.
	 */
	for (rs = (HRow *)GListGetHead(ts->grid); rs != NULL;
		rs = (HRow *)GListGetNext(ts->grid)) {
		for (i = 0; i < ts->colcount; i++) {
			if (rs->ca[i].ds != NULL && rs->ca[i].original) {
		  /*
		   * Add in the widths of all the columns for a column spanning
		   * cell.
		   */
				ds = rs->ca[i].ds;
				for (j = 0; j + i < ts->colcount && j < ds->colspan; j++) {
					ds->width += ts->swidth[i + j];
				}
			}
		}
	}
}

static void TablePosition2(HTable *ts) {
	int i, j;
	unsigned int width, height;
	HRow *rs;
	HData *ds;

	memset(ts->cwidth, 0, ts->colcount * sizeof(unsigned int));
	memset(ts->rheight, 0, ts->rowcount * sizeof(unsigned int));

	/*
	 * Get the columns widths and row heights for the restrained table
	 * (second pass).
	 */
	for (j = 0, rs = (HRow *)GListGetHead(ts->grid); rs != NULL;
		rs = (HRow *)GListGetNext(ts->grid), j++) {
		for (i = 0; i < ts->colcount; i++) {
			if (rs->ca[i].ds != NULL) {
				ds = rs->ca[i].ds;
				width = ds->box->width / ds->colspan;
				if (width > ts->cwidth[i]) ts->cwidth[i] = width;

				height = ds->box->height / ds->rowspan;
				if (height > ts->rheight[j]) ts->rheight[j] = height;
			}

			if (rs->ca[i].ds2 != NULL) {
				ds = rs->ca[i].ds2;
				width = ds->box->width / ds->colspan;
				if (width > ts->cwidth[i]) ts->cwidth[i] = width;

				height = ds->box->height / ds->rowspan;
				if (height > ts->rheight[j]) ts->rheight[j] = height;
			}
		}
	}

	/*
	 * Find the final width and height of the table.
	 */
	width = 0;
	height = 0;
	for (i = 0; i < ts->colcount; i++) {
		width += ts->cwidth[i];
	}
	for (i = 0; i < ts->rowcount; i++) {
		height += ts->rheight[i];
	}

	ts->box->width = width;
	ts->box->height = height;
}

bool HTMLTableAccept(HTMLInfo li, HTMLObject obj) {
	if (obj->type != HTML_ENV) return(false);
	if (HTMLTagToID(obj->o.env->tag) != TAG_TR) return(false);
	return(true);
}

bool HTMLTRAccept(HTMLInfo li, HTMLObject obj) {
	HTMLTagID tagid;

	if (obj->type != HTML_ENV) return(false);
	tagid = HTMLTagToID(obj->o.env->tag);
	if (tagid != TAG_TD && tagid != TAG_TH) return(false);

	return(true);
}

HTMLInsertStatus HTMLTDInsert(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLEnv c;
	HTMLTagID tid;

	for (c = (HTMLEnv)GListGetHead(li->envstack); c != NULL;
		c = (HTMLEnv)GListGetNext(li->envstack)) {
		tid = HTMLTagToID(c->tag);
		if (tid == TAG_TABLE || tid == TAG_TR) break;
	}

	if (c == NULL) return(HTMLInsertReject);
	else if (tid == TAG_TABLE) HTMLStartEnv(li, TAG_TR, NULL);
	else HTMLPopEnv(li, TAG_TR);

	return(HTMLInsertOK);
}

bool HTMLTDClamp(HTMLInfo li, HTMLEnv env) {
	HTMLEnv c;
	HTMLTagID tid;

	for (c = (HTMLEnv)GListGetHead(li->envstack); c != NULL;
		c = (HTMLEnv)GListGetNext(li->envstack)) {
		tid = HTMLTagToID(c->tag);
		if (tid == TAG_TABLE || tid == TAG_TD) break;
	}
	if (c == NULL) return(false);
	else if (tid == TAG_TABLE) return(false);

	return(true);
}


HTMLInsertStatus HTMLTRInsert(HTMLInfo li, HTMLEnv env, MLElement p) {
	HTMLEnv tenv;

	if ((tenv = HTMLFindEnv(li, TAG_TABLE)) == NULL) return(HTMLInsertReject);

	HTMLPopEnv(li, TAG_TABLE);

	return(HTMLInsertOK);
}

bool HTMLTRClamp(HTMLInfo li, HTMLEnv env) {
	HTMLEnv c;
	HTMLTagID tid;

	for (c = (HTMLEnv)GListGetHead(li->envstack); c != NULL;
		c = (HTMLEnv)GListGetNext(li->envstack)) {
		tid = HTMLTagToID(c->tag);
		if (tid == TAG_TABLE || tid == TAG_TR) break;
	}
	if (c == NULL) return(false);
	else if (tid == TAG_TABLE) return(false);

	return(true);
}

unsigned int HTMLTDWidth(HTMLInfo li, HTMLEnv env) {
	HTable *ts = (HTable *)env->closure;
	return(HTMLGetBoxWidth(li, ts->dbox));
}
