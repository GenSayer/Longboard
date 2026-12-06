/*
 * Copyright 2026 MacSurf
 *
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * NetSurf is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 2 of the License.
 */

/**
 * \file
 * HTML layout implementation: display: grid.
 *
 * From MacSurf 2.3's layout_grid.c.  Here libcss parses the real grid
 * properties, so this reads those instead of MacSurf's packed -macsurf-grid
 * values.  That adds, over MacSurf: lengths other than px, up to 16 tracks,
 * auto-fill and auto-fit, negative line numbers, grid-area names, justify
 * end, cell width across spans, align-items: stretch, and no limit on the
 * number of items.
 *
 * Placement runs in three passes.
 *   0 - mark the cells of items placed on both axes.
 *   1 - give every item a cell; auto-flow skips occupied cells.
 *   2 - lay each item out in its cell width and track row heights.
 *   3 - position the items, the row heights being known.
 *
 * grid-auto-columns and grid-auto-rows size the implicit tracks (lengths
 * only for rows); rows in % resolve against a definite height.
 *
 * Not done: subgrid, named lines, rows in fr, and row heights shared
 * across a row span (the first row takes all of the height).
 */

#include <stdlib.h>
#include <string.h>

#include "utils/log.h"
#include "utils/utils.h"

#include "html/box.h"
#include "html/html.h"
#include "html/private.h"
#include "html/box_inspect.h"
#include "html/layout_internal.h"

/* Occupancy is a 16 bit mask per row. */
#define GRID_TRACK_MAX 16

/* Rows beyond the items, for explicit row numbers past the end. */
#define GRID_ROWS_EXTRA 256

struct grid_slot {
	int col;
	int row;
	int col_span;
	int row_span;
	int width;
};

/* A grid item's placement; start is 1 based, 0 for auto. */
struct grid_place {
	int col_start;
	int col_span;
	int row_start;
	int row_span;
};

/* What a grid container says about its tracks. */
struct grid_tracks {
	int cols;		/* grid columns */
	int n_tracks;		/* of them, the ones with explicit sizes */
	int n_rows;		/* explicit rows */
	lwc_string *areas;	/* grid-template-areas, or NULL */
};

static bool grid_size_bad(int v)
{
	return v == AUTO || v < -1000000 || v > 1000000;
}

/* Items are the in-flow children. */
static struct box *grid_item_from(struct box *b)
{
	while (b != NULL && b->style != NULL && lh__box_is_absolute(b))
		b = b->next;
	return b;
}

static int grid_track_px(const css_grid_track *track, int base,
		const css_computed_style *style, const css_unit_ctx *ctx)
{
	if (track->unit == CSS_UNIT_PCT)
		return FPCT_OF_INT_TOINT(track->value, base);

	return FIXTOINT(css_unit_len2device_px(style, ctx, track->value,
			(css_unit)track->unit));
}

/**
 * Read a track list, repeating an auto-fill or auto-fit part to fit.
 *
 * \param tracks  list from libcss, or NULL
 * \param avail   width to fill, or -1 if there is none
 * \param gap     gap between tracks
 * \param style   grid container's style
 * \param ctx     unit context
 * \param out     receives GRID_TRACK_MAX tracks
 * \return the number of tracks
 */
static int grid_tracks_get(lwc_string *tracks, int avail, int gap,
		const css_computed_style *style, const css_unit_ctx *ctx,
		css_grid_track *out)
{
	css_grid_track raw[GRID_TRACK_MAX];
	int count = css_grid_tracks_read(tracks, raw, GRID_TRACK_MAX);
	int marker = -1;
	int repeated = 0;
	int repeated_size = 0;
	int other_size = 0;
	int times = 1;
	int n = 0;
	int i;
	int t;

	for (i = 0; i < count; i++) {
		if (raw[i].kind == CSS_GRID_TRACK_AUTO_REPEAT) {
			marker = i;
			repeated = raw[i].value;
			if (repeated > count - i - 1)
				repeated = count - i - 1;
			break;
		}
	}

	if (marker < 0) {
		memcpy(out, raw, count * sizeof(raw[0]));
		return count;
	}

	/* Each repeated track takes its fixed size or its floor; other
	 * tracks take their fixed size. */
	for (i = 0; i < count; i++) {
		int size = 0;

		if (i == marker)
			continue;

		if (raw[i].kind == CSS_GRID_TRACK_LENGTH ||
				raw[i].kind == CSS_GRID_TRACK_MINMAX_FR) {
			size = grid_track_px(&raw[i], avail, style, ctx);
		}

		if (i > marker && i <= marker + repeated)
			repeated_size += size + gap;
		else
			other_size += size + gap;
	}

	if (avail >= 0 && repeated_size > 0) {
		times = (avail + gap - other_size) / repeated_size;
		if (times < 1)
			times = 1;
	}

	for (i = 0; i < marker; i++)
		out[n++] = raw[i];

	for (t = 0; t < times; t++) {
		for (i = 0; i < repeated && n < GRID_TRACK_MAX; i++)
			out[n++] = raw[marker + 1 + i];
	}

	for (i = marker + 1 + repeated; i < count && n < GRID_TRACK_MAX; i++)
		out[n++] = raw[i];

	return n;
}

/* Size of a grid-template-areas value. */
static void grid_areas_size(lwc_string *areas, int *cols, int *rows)
{
	const char *p = lwc_string_data(areas);
	const char *end = p + lwc_string_length(areas);
	int row_cols = 1;

	*rows = 1;
	*cols = 1;

	for (; p < end; p++) {
		if (*p == ' ') {
			row_cols++;
		} else if (*p == '/') {
			(*rows)++;
			row_cols = 1;
		}
		if (row_cols > *cols)
			*cols = row_cols;
	}
}

/* Find a named area, as lines.  False if it is not there. */
static bool grid_area_find(lwc_string *areas, lwc_string *name,
		struct grid_place *place)
{
	const char *p = lwc_string_data(areas);
	const char *end = p + lwc_string_length(areas);
	const char *want = lwc_string_data(name);
	size_t want_len = lwc_string_length(name);
	int col = 1, row = 1;
	int min_col = 0, max_col = 0, min_row = 0, max_row = 0;

	while (p < end) {
		const char *start = p;

		while (p < end && *p != ' ' && *p != '/')
			p++;

		if ((size_t)(p - start) == want_len &&
				memcmp(start, want, want_len) == 0) {
			if (min_col == 0 || col < min_col)
				min_col = col;
			if (col > max_col)
				max_col = col;
			if (min_row == 0)
				min_row = row;
			max_row = row;
		}

		if (p < end && *p == '/') {
			row++;
			col = 1;
		} else {
			col++;
		}
		p++;
	}

	if (min_col == 0)
		return false;

	place->col_start = min_col;
	place->col_span = max_col - min_col + 1;
	place->row_start = min_row;
	place->row_span = max_row - min_row + 1;
	return true;
}

/* Resolve one axis of line properties. */
static void grid_axis_resolve(uint8_t start_type, int32_t start,
		uint8_t end_type, int32_t end, int count,
		int *out_start, int *out_span)
{
	*out_start = 0;
	*out_span = 1;

	/* Negative lines count from the end of the explicit grid. */
	if (start_type == CSS_GRID_LINE_SET && start < 0) {
		start = (count > 0) ? count + 2 + start : 1;
		if (start < 1)
			start = 1;
	}
	if (end_type == CSS_GRID_LINE_SET && end < 0) {
		if (count > 0) {
			end = count + 2 + end;
			if (end < 1)
				end = 1;
		} else {
			/* No explicit grid to count from. */
			end_type = CSS_GRID_LINE_AUTO;
		}
	}

	if (start_type == CSS_GRID_LINE_SET) {
		*out_start = start;
		if (end_type == CSS_GRID_LINE_SET) {
			if (end < start) {
				*out_start = end;
				*out_span = start - end;
			} else if (end > start) {
				*out_span = end - start;
			}
		} else if (end_type == CSS_GRID_LINE_SPAN) {
			*out_span = end;
		}
	} else if (start_type == CSS_GRID_LINE_SPAN) {
		*out_span = start;
		if (end_type == CSS_GRID_LINE_SET) {
			*out_start = end - start;
			if (*out_start < 1)
				*out_start = 1;
		}
	} else if (end_type == CSS_GRID_LINE_SET) {
		*out_start = (end > 1) ? end - 1 : 1;
	} else if (end_type == CSS_GRID_LINE_SPAN) {
		*out_span = end;
	}
}

static void grid_item_place(const struct box *item,
		const struct grid_tracks *tracks, struct grid_place *place)
{
	lwc_string *name = NULL;
	int32_t start = 0, end = 0;
	uint8_t start_type, end_type;

	place->col_start = 0;
	place->col_span = 1;
	place->row_start = 0;
	place->row_span = 1;

	if (item->style == NULL)
		return;

	if (css_computed_grid_area(item->style, &name) ==
			CSS_GRID_TEMPLATE_SET && name != NULL) {
		if (tracks->areas != NULL &&
				grid_area_find(tracks->areas, name, place))
			return;
		/* No such area: every implicit line has the name, so the
		 * item takes the second implicit track on each axis.  Line
		 * names aren't kept, so only where there are no explicit
		 * tracks to carry them; else auto placement. */
		if (tracks->n_tracks == 0 && tracks->n_rows == 0 &&
				tracks->areas == NULL) {
			place->col_start = 2;
			place->row_start = 2;
			return;
		}
	}

	start_type = css_computed_grid_column_start(item->style, &start);
	end_type = css_computed_grid_column_end(item->style, &end);
	grid_axis_resolve(start_type, start, end_type, end, tracks->cols,
			&place->col_start, &place->col_span);

	start_type = css_computed_grid_row_start(item->style, &start);
	end_type = css_computed_grid_row_end(item->style, &end);
	grid_axis_resolve(start_type, start, end_type, end, tracks->n_rows,
			&place->row_start, &place->row_span);
}

/* justify-self, or the container's justify-items if that is auto. */
static uint8_t grid_justify_effective(const struct box *grid,
		const struct box *item)
{
	uint8_t justify = CSS_JUSTIFY_ITEMS_STRETCH;

	if (item->style != NULL) {
		switch (css_computed_justify_self(item->style)) {
		case CSS_JUSTIFY_SELF_STRETCH:
			return CSS_JUSTIFY_ITEMS_STRETCH;
		case CSS_JUSTIFY_SELF_START:
			return CSS_JUSTIFY_ITEMS_START;
		case CSS_JUSTIFY_SELF_END:
			return CSS_JUSTIFY_ITEMS_END;
		case CSS_JUSTIFY_SELF_CENTER:
			return CSS_JUSTIFY_ITEMS_CENTER;
		default:
			break;
		}
	}

	if (grid != NULL && grid->style != NULL)
		justify = css_computed_justify_items(grid->style);

	if (justify == CSS_JUSTIFY_ITEMS_INHERIT)
		justify = CSS_JUSTIFY_ITEMS_STRETCH;

	return justify;
}

/* Grid areas of absolutely positioned children, recorded when their grid
 * is laid out and read by layout_absolute afterwards. */
#define GRID_ABS_MAX 128

struct grid_abs_area {
	const struct box *grid;
	const struct box *child;
	int x, y, w, h;		/* from the grid's padding edge */
	int ax, ay;		/* 0 start, 1 center, 2 end */
};

static struct grid_abs_area grid_abs[GRID_ABS_MAX];
static int grid_abs_next = 0;

/* Column widths of grids as last laid out, for getComputedStyle's
 * gridTemplateColumns (browsers give the used track sizes in px; pages
 * count the columns from it). A ring: the oldest grid's entry is reused. */
#define GRID_COLS_MAX 64

struct grid_cols_rec {
	const struct box *grid;
	int n;
	int w[GRID_TRACK_MAX];
};

static struct grid_cols_rec grid_cols[GRID_COLS_MAX];
static int grid_cols_next = 0;

static void grid_cols_store(const struct box *grid, const int *w, int n)
{
	struct grid_cols_rec *r = NULL;
	int i;

	for (i = 0; i < GRID_COLS_MAX; i++) {
		if (grid_cols[i].grid == grid) {
			r = &grid_cols[i];
			break;
		}
	}
	if (r == NULL) {
		r = &grid_cols[grid_cols_next];
		grid_cols_next = (grid_cols_next + 1) % GRID_COLS_MAX;
	}
	if (n > GRID_TRACK_MAX)
		n = GRID_TRACK_MAX;
	r->grid = grid;
	r->n = n;
	for (i = 0; i < n; i++)
		r->w[i] = w[i];
}

/* exported interface documented in html/layout_internal.h */
int layout_grid_column_widths(const struct box *grid, int *out, int max)
{
	int i, j;

	for (i = 0; i < GRID_COLS_MAX; i++) {
		if (grid_cols[i].grid != grid || grid == NULL)
			continue;
		for (j = 0; j < grid_cols[i].n && j < max; j++)
			out[j] = grid_cols[i].w[j];
		return j;
	}
	return 0;
}

static struct grid_abs_area *grid_abs_find(const struct box *child)
{
	int i;

	for (i = 0; i < GRID_ABS_MAX; i++) {
		if (grid_abs[i].child == child)
			return &grid_abs[i];
	}
	return NULL;
}

/* exported interface documented in html/layout_internal.h */
bool layout_grid_abspos_area(const struct box *grid, const struct box *child,
		int *x, int *y, int *w, int *h, int *ax, int *ay)
{
	struct grid_abs_area *a = grid_abs_find(child);

	if (a == NULL || a->grid != grid || child->parent != grid)
		return false;
	*x = a->x;
	*y = a->y;
	*w = a->w;
	*h = a->h;
	*ax = a->ax;
	*ay = a->ay;
	return true;
}

/* An abspos child's lines on one axis, each side on its own: 0 for auto
 * (the padding edge), else a line in 1..lines.  Lines outside the grid
 * count as auto.  count is the explicit tracks, for negative lines. */
static void grid_abs_lines(uint8_t st, int32_t s, uint8_t et, int32_t e,
		int count, int lines, int *l0, int *l1)
{
	int a = 0, b = 0;

	if (st == CSS_GRID_LINE_SET)
		a = (s < 0) ? count + 2 + s : s;
	if (et == CSS_GRID_LINE_SET)
		b = (e < 0) ? count + 2 + e : e;
	if (st == CSS_GRID_LINE_SPAN && et == CSS_GRID_LINE_SET)
		a = b - s;
	if (et == CSS_GRID_LINE_SPAN && st == CSS_GRID_LINE_SET)
		b = a + e;
	if ((st == CSS_GRID_LINE_SET || et == CSS_GRID_LINE_SET) &&
			(st == CSS_GRID_LINE_SET || st == CSS_GRID_LINE_SPAN) &&
			(et == CSS_GRID_LINE_SET || et == CSS_GRID_LINE_SPAN)) {
		if (b < a) {
			int t = a;

			a = b;
			b = t;
		}
		if (a == b)
			b = a + 1;
	}
	*l0 = (a >= 1 && a <= lines) ? a : 0;
	*l1 = (b >= 1 && b <= lines) ? b : 0;
}

/* Offset of grid line (1-based) from the content box's start */
static int grid_line_offset(int line, const int *start, const int *size,
		int n)
{
	if (n <= 0)
		return 0;
	if (line <= 1)
		return start[0];
	if (line - 1 < n)
		return start[line - 1];
	return start[n - 1] + size[n - 1];
}

/* Which of an item's margins in the row axis are auto: bit 1 left,
 * bit 2 right. */
static int grid_margin_auto_x(const struct box *item)
{
	css_fixed len = 0;
	css_unit unit = CSS_UNIT_PX;
	int m = 0;

	if (item->style == NULL)
		return 0;
	if (css_computed_margin_left(item->style, &len, &unit) ==
			CSS_MARGIN_AUTO)
		m |= 1;
	if (css_computed_margin_right(item->style, &len, &unit) ==
			CSS_MARGIN_AUTO)
		m |= 2;
	return m;
}

/**
 * Lay out a single grid item into a cell of given width.
 */
static bool grid_layout_item(struct box *item, int cell_width,
		html_content *content)
{
	bool success;
	int width = cell_width;
	int min_w = -1;
	int max_w = -1;
	int min_h = -1;
	int max_h = -1;
	uint8_t justify = grid_justify_effective(item->parent, item);

	if (item->style != NULL) {
		item->float_container = item->parent;
		/* Passing &item->height leaves it AUTO when it is, for
		 * layout_block_context to fill in. */
		layout_find_dimensions(&content->unit_len_ctx,
				cell_width, -1, item, item->style,
				&width, &item->height,
				&max_w, &min_w, &max_h, &min_h,
				item->margin, item->padding, item->border);
		item->float_container = NULL;

		/* A percentage height is of the grid area, which isn't
		 * known yet: lay the content out as auto, and size the
		 * item when its rows are (pass 3). */
		{
			css_fixed len = 0;
			css_unit unit = CSS_UNIT_PX;

			if (css_computed_height(item->style, &len, &unit) ==
					CSS_HEIGHT_SET && unit == CSS_UNIT_PCT)
				item->height = AUTO;
		}
	}

	/* cell_width is the item's whole budget; its width is the content
	 * width within that. */
	if (width == AUTO) {
		int mbp = lh__delta_outer_width(item);

		if (mbp < 0 || mbp > cell_width)
			mbp = 0;
		item->width = cell_width - mbp;

		/* Not stretched: fit-content, which can be wider than the
		 * cell when the min-content width is */
		if (justify != CSS_JUSTIFY_ITEMS_STRETCH ||
				grid_margin_auto_x(item)) {
			int full = lh__delta_outer_width(item);
			int mx = item->max_width - ((full > 0) ? full : 0);
			int mn = item->min_width - ((full > 0) ? full : 0);

			if (item->max_width > 0 && !grid_size_bad(mx) &&
					mx < item->width)
				item->width = mx;
			if (!grid_size_bad(mn) && mn > item->width)
				item->width = mn;
		}
	} else {
		item->width = width;
		if (item->width > cell_width) {
			int mbp = lh__delta_outer_width(item);

			if (mbp < 0 || mbp > cell_width)
				mbp = 0;
			item->width = cell_width - mbp;
		}
	}

	if (item->width < 0)
		item->width = 0;

	switch (item->type) {
	case BOX_BLOCK:
	case BOX_INLINE_BLOCK:
		success = layout_block_context(item, -1, content);
		break;
	case BOX_TABLE:
		item->float_container = item->parent;
		success = layout_table(item, cell_width, content);
		item->float_container = NULL;
		break;
	case BOX_FLEX:
	case BOX_INLINE_FLEX:
		item->float_container = item->parent;
		success = layout_flex(item, cell_width, content);
		item->float_container = NULL;
		break;
	case BOX_GRID:
	case BOX_INLINE_GRID:
		item->float_container = item->parent;
		success = layout_grid(item, cell_width, content);
		item->float_container = NULL;
		break;
	default:
		item->height = 0;
		success = true;
		break;
	}

	return success;
}

static bool grid_cell_free(const unsigned short *occ, int rows_max,
		int col, int row)
{
	if (row < 0 || row >= rows_max)
		return false;
	if (col < 0 || col >= GRID_TRACK_MAX)
		return false;
	return (occ[row] & (unsigned short)(1u << col)) == 0;
}

static bool grid_run_free(const unsigned short *occ, int rows_max,
		int col, int row, int col_span, int cols)
{
	int c;

	for (c = col; c < col + col_span && c < cols; c++) {
		if (!grid_cell_free(occ, rows_max, c, row))
			return false;
	}
	return true;
}

static void grid_mark(unsigned short *occ, int rows_max, int col, int row,
		int col_span, int row_span, int cols)
{
	int r, c;
	int end_r = row + row_span;
	int end_c = col + col_span;

	if (end_r > rows_max)
		end_r = rows_max;
	if (end_c > cols)
		end_c = cols;

	for (r = row; r < end_r; r++) {
		if (r < 0)
			continue;
		for (c = col; c < end_c; c++) {
			if (c >= 0 && c < GRID_TRACK_MAX)
				occ[r] |= (unsigned short)(1u << c);
		}
	}
}

/* A row's height: its explicit size, or its tallest item. */
static int grid_row_height(int r, const int *row_max_h,
		const int *row_track_h, int n_row_tracks)
{
	if (r < n_row_tracks && row_track_h[r] > 0)
		return row_track_h[r];
	return row_max_h[r];
}

/* justify-content: move the tracks within the free space. */
static void grid_justify_tracks(uint8_t justify, int free_space,
		const int *track_widths, int n_tracks, int col_gap,
		int *track_x)
{
	int start = 0;
	int extra = 0;
	int x;
	int i;

	switch (justify) {
	case CSS_JUSTIFY_CONTENT_FLEX_END:
		start = free_space;
		break;
	case CSS_JUSTIFY_CONTENT_CENTER:
		start = free_space / 2;
		break;
	case CSS_JUSTIFY_CONTENT_SPACE_BETWEEN:
		if (n_tracks > 1)
			extra = free_space / (n_tracks - 1);
		break;
	case CSS_JUSTIFY_CONTENT_SPACE_AROUND:
		extra = free_space / n_tracks;
		start = extra / 2;
		break;
	case CSS_JUSTIFY_CONTENT_SPACE_EVENLY:
		extra = free_space / (n_tracks + 1);
		start = extra;
		break;
	default:
		break;
	}

	x = start;
	for (i = 0; i < n_tracks; i++) {
		track_x[i] = x;
		x += track_widths[i] + col_gap + extra;
	}
}

/* align-content: move the rows within the free space. */
static void grid_align_rows(uint8_t align, int free_space, int n_rows,
		int row_gap, const int *row_max_h, const int *row_track_h,
		int n_row_tracks, int *row_y)
{
	int start = 0;
	int extra = 0;
	int y;
	int r;

	switch (align) {
	case CSS_ALIGN_CONTENT_FLEX_END:
		start = free_space;
		break;
	case CSS_ALIGN_CONTENT_CENTER:
		start = free_space / 2;
		break;
	case CSS_ALIGN_CONTENT_SPACE_BETWEEN:
		if (n_rows > 1)
			extra = free_space / (n_rows - 1);
		break;
	case CSS_ALIGN_CONTENT_SPACE_AROUND:
		extra = free_space / n_rows;
		start = extra / 2;
		break;
	case CSS_ALIGN_CONTENT_SPACE_EVENLY:
		extra = free_space / (n_rows + 1);
		start = extra;
		break;
	default:
		break;
	}

	y = start;
	for (r = 0; r < n_rows; r++) {
		row_y[r] = y;
		y += grid_row_height(r, row_max_h, row_track_h, n_row_tracks) +
				row_gap + extra;
	}
}

/* The share of an item's min/max width that layout_minmax_block put there
 * for percentage margins and padding (it divides by 1 - fraction, at most
 * 0.9).  In a grid they resolve against the track, so count as 0 when
 * sizing it. */
static double grid_pct_frac(const struct box *item)
{
	css_fixed len = 0;
	css_unit unit = CSS_UNIT_PX;
	double frac = 0;

	if (item->style == NULL)
		return 0;
	if (css_computed_margin_left(item->style, &len, &unit) ==
			CSS_MARGIN_SET && unit == CSS_UNIT_PCT)
		frac += FIXTOFLT(len) / 100;
	if (css_computed_margin_right(item->style, &len, &unit) ==
			CSS_MARGIN_SET && unit == CSS_UNIT_PCT)
		frac += FIXTOFLT(len) / 100;
	if (css_computed_padding_left(item->style, &len, &unit) ==
			CSS_PADDING_SET && unit == CSS_UNIT_PCT)
		frac += FIXTOFLT(len) / 100;
	if (css_computed_padding_right(item->style, &len, &unit) ==
			CSS_PADDING_SET && unit == CSS_UNIT_PCT)
		frac += FIXTOFLT(len) / 100;
	if (frac < 0)
		frac = 0;
	if (frac >= 1)
		frac = 0.9;
	return frac;
}

/* Size auto tracks from the items in them, once placement is known.  A
 * spanning item's unmet size goes to the auto tracks it crosses. */
static void grid_size_auto_tracks(struct box *grid,
		const struct grid_slot *slots, int n_items,
		int *track_widths, const int *auto_track, int n_tracks,
		int col_gap, int fixed_total, int container_width)
{
	int min_track[GRID_TRACK_MAX];
	int max_track[GRID_TRACK_MAX];
	int pass;
	int j;

	for (j = 0; j < n_tracks; j++)
		min_track[j] = auto_track[j] ? 0 : track_widths[j];

	/* Minimum contributions, then maximum. */
	for (pass = 0; pass < 2; pass++) {
		int *size = (pass == 0) ? min_track : max_track;
		struct box *child = grid_item_from(grid->children);
		int i;

		if (pass == 1) {
			for (j = 0; j < n_tracks; j++)
				max_track[j] = min_track[j];
		}

		for (i = 0; child != NULL && i < n_items;
				i++, child = grid_item_from(child->next)) {
			int start = slots[i].col;
			int end = start + slots[i].col_span;
			int want = (pass == 0) ? child->min_width :
					child->max_width;
			int current = 0;
			int eligible = 0;
			int need, share, rem;

			if (end > n_tracks)
				end = n_tracks;
			if (grid_size_bad(want) || want < 0)
				want = 0;
			want = (int)(want * (1.0 - grid_pct_frac(child)));
			/* a replaced item with a percentage width or max-width
			 * can shrink to nothing (css-sizing: compressible) */
			if (pass == 0 && child->object != NULL &&
					child->style != NULL) {
				css_fixed len = 0;
				css_unit unit = CSS_UNIT_PX;

				if ((css_computed_width(child->style, &len,
						&unit) == CSS_WIDTH_SET &&
						unit == CSS_UNIT_PCT) ||
						(css_computed_max_width(child->style,
						&len, &unit) == CSS_MAX_WIDTH_SET &&
						unit == CSS_UNIT_PCT))
					want = 0;
			}

			for (j = start; j < end; j++) {
				current += size[j];
				if (j > start)
					current += col_gap;
				if (auto_track[j])
					eligible++;
			}

			need = want - current;
			if (need <= 0 || eligible == 0)
				continue;

			share = need / eligible;
			rem = need % eligible;
			for (j = start; j < end; j++) {
				if (!auto_track[j])
					continue;
				size[j] += share;
				if (rem-- > 0)
					size[j]++;
			}
		}
	}

	/* Between min and max content, as far as the space goes. */
	{
		int min_total = 0, max_total = 0;
		int space = container_width - fixed_total -
				col_gap * (n_tracks - 1);
		int grow, room;

		for (j = 0; j < n_tracks; j++) {
			if (auto_track[j]) {
				min_total += min_track[j];
				max_total += max_track[j];
			}
		}

		room = max_total - min_total;
		grow = space - min_total;
		if (grow > room)
			grow = room;
		if (grow < 0)
			grow = 0;

		for (j = 0; j < n_tracks; j++) {
			if (!auto_track[j])
				continue;
			track_widths[j] = min_track[j];
			if (room > 0) {
				track_widths[j] += (int)(((long)grow *
						(long)(max_track[j] -
						min_track[j])) / (long)room);
			}
		}
	}
}

/* Share out the space left among the flexible tracks, or if there are
 * none among the auto tracks, which stretch by default. */
static void grid_share_space(int *track_widths, const int *track_base,
		const int *auto_track, int n_tracks, int remaining,
		int fr_total, bool stretch_auto)
{
	int auto_count = 0;
	int i;

	if (fr_total > 0) {
		/* Find the size of an fr (css-grid 12.7.1): the space for
		 * the flexible tracks over their flex sum (at least 1); a
		 * track whose base size is more than its share keeps its
		 * base and leaves the rest to the others.  remaining has
		 * the flexible tracks' bases taken off already. */
		char frozen[GRID_TRACK_MAX];
		double space = remaining;
		double fr = 0;
		bool again = true;

		for (i = 0; i < n_tracks; i++) {
			frozen[i] = 0;
			if (track_widths[i] < 0)
				space += track_base[i];
		}
		while (again) {
			double avail = space;
			double flex = 0;

			again = false;
			for (i = 0; i < n_tracks; i++) {
				if (track_widths[i] >= 0)
					continue;
				if (frozen[i])
					avail -= track_base[i];
				else
					flex += FIXTOFLT(-track_widths[i]);
			}
			if (flex <= 0)
				break;
			if (flex < 1)
				flex = 1;
			fr = (avail > 0) ? avail / flex : 0;
			for (i = 0; i < n_tracks; i++) {
				if (track_widths[i] < 0 && !frozen[i] &&
						FIXTOFLT(-track_widths[i]) * fr <
						track_base[i]) {
					frozen[i] = 1;
					again = true;
				}
			}
		}
		for (i = 0; i < n_tracks; i++) {
			if (track_widths[i] < 0) {
				int w = frozen[i] ? track_base[i] :
						(int)(FIXTOFLT(-track_widths[i]) *
						fr + 0.5);

				if (w < track_base[i])
					w = track_base[i];
				track_widths[i] = w;
			}
		}
		return;
	}

	if (remaining < 0)
		remaining = 0;

	for (i = 0; i < n_tracks; i++) {
		if (auto_track[i])
			auto_count++;
		if (track_widths[i] < 0)
			track_widths[i] = 0;
	}

	/* justify-content other than normal (or stretch) keeps the free
	 * space for itself */
	if (auto_count > 0 && remaining > 0 && stretch_auto) {
		int share = remaining / auto_count;
		int rem = remaining % auto_count;

		for (i = 0; i < n_tracks; i++) {
			if (!auto_track[i])
				continue;
			track_widths[i] += share;
			if (rem-- > 0)
				track_widths[i]++;
		}
	}
}

/**
 * Work out a grid's width as a shrink-to-fit box.
 *
 * Cheap and approximate: each track that is not a fixed length is taken
 * to be as wide as the widest item.
 *
 * \param grid  grid container, with its children's widths known
 * \param ctx   unit context
 * \param min   holds the widest item's minimum, updated to the grid's
 * \param max   holds the widest item's maximum, updated to the grid's
 */
void layout_grid_minmax(const struct box *grid, const css_unit_ctx *ctx,
		int *min, int *max)
{
	css_grid_track list[GRID_TRACK_MAX];
	lwc_string *tracks = NULL;
	lwc_string *areas = NULL;
	css_fixed gap_len = 0;
	css_unit gap_unit = CSS_UNIT_PX;
	int gap = 0;
	int count;
	int cols;
	int total_min = 0;
	int total_max = 0;
	int i;

	if (grid->style == NULL)
		return;

	css_computed_grid_template_columns(grid->style, &tracks);
	count = grid_tracks_get(tracks, -1, 0, grid->style, ctx, list);
	cols = count;

	css_computed_grid_template_areas(grid->style, &areas);
	if (areas != NULL) {
		int area_cols, area_rows;

		grid_areas_size(areas, &area_cols, &area_rows);
		if (area_cols > cols)
			cols = area_cols;
	}

	if (cols < 2 && count == 0)
		return;

	if (css_computed_column_gap(grid->style, &gap_len, &gap_unit) ==
			CSS_COLUMN_GAP_SET) {
		gap = FIXTOINT(css_unit_len2device_px(grid->style, ctx,
				gap_len, gap_unit));
	}

	for (i = 0; i < cols; i++) {
		if (i < count && list[i].kind == CSS_GRID_TRACK_LENGTH &&
				list[i].unit != CSS_UNIT_PCT) {
			int px = grid_track_px(&list[i], 0, grid->style, ctx);

			total_min += px;
			total_max += px;
		} else {
			total_min += *min;
			total_max += *max;
		}
		if (i > 0) {
			total_min += gap;
			total_max += gap;
		}
	}

	*min = total_min;
	*max = total_max;
}

/**
 * Lay out a grid container
 *
 * \param grid             box of type BOX_GRID or BOX_INLINE_GRID
 * \param available_width  width of containing block
 * \param content          html content
 * \return  true on success, false on memory exhaustion
 */
bool layout_grid(struct box *grid, int available_width, html_content *content)
{
	const css_unit_ctx *ctx = &content->unit_len_ctx;
	struct grid_tracks tracks;
	css_grid_track col_tracks[GRID_TRACK_MAX];
	css_grid_track row_tracks[GRID_TRACK_MAX];
	int track_widths[GRID_TRACK_MAX];
	int track_base[GRID_TRACK_MAX];
	int track_x[GRID_TRACK_MAX];
	int auto_track[GRID_TRACK_MAX];
	css_grid_track auto_cols[GRID_TRACK_MAX];
	css_grid_track auto_rows[GRID_TRACK_MAX];
	int n_auto_cols;
	int n_auto_rows;
	int row_fill;
	int *row_track_h;
	int n_sized_rows;
	int explicit_cols = 0;
	css_fixed row_flex[GRID_TRACK_MAX];	/* fr rows' factors, else 0 */
	int row_base[GRID_TRACK_MAX];		/* their minmax() floors */
	bool any_fr_row = false;
	lwc_string *list = NULL;
	struct grid_slot *slots;
	int *row_max_h;
	int *row_y_arr;
	unsigned short *occupancy;
	int n_items = 0;
	int rows_max;
	int container_width;
	int max_height = -1;
	int min_height = -1;
	int col_gap = 0;
	int row_gap = 0;
	int n_tracks;
	int n_row_tracks;
	int cols;
	int fixed_total = 0;
	int fr_total = 0;
	int cur_col = 0;
	int cur_row = 0;
	int max_row_used = -1;
	int row_y;
	int definite_height;
	uint8_t flow;
	bool flow_dense;
	bool flow_column;
	css_fixed gap_len = 0;
	css_unit gap_unit = CSS_UNIT_PX;
	struct box *child;
	int i;

	if (grid->style == NULL || grid_size_bad(available_width))
		return false;

	layout_find_dimensions(ctx, available_width, -1,
			grid, grid->style, NULL, &grid->height,
			NULL, NULL, &max_height, &min_height,
			grid->margin, grid->padding, grid->border);

	container_width = grid->width;
	if (container_width <= 0 || grid_size_bad(container_width)) {
		container_width = available_width;
		grid->width = available_width;
	}

	if (css_computed_column_gap(grid->style, &gap_len, &gap_unit) ==
			CSS_COLUMN_GAP_SET) {
		col_gap = FIXTOINT(css_unit_len2device_px(grid->style, ctx,
				gap_len, gap_unit));
		if (col_gap < 0)
			col_gap = 0;
	}

	gap_len = 0;
	gap_unit = CSS_UNIT_PX;
	if (css_computed_row_gap(grid->style, &gap_len, &gap_unit) ==
			CSS_ROW_GAP_SET) {
		row_gap = FIXTOINT(css_unit_len2device_px(grid->style, ctx,
				gap_len, gap_unit));
		if (row_gap < 0)
			row_gap = 0;
	}

	/* The explicit grid */
	css_computed_grid_template_columns(grid->style, &list);
	n_tracks = grid_tracks_get(list, container_width, col_gap,
			grid->style, ctx, col_tracks);

	/* auto-fill rows repeat to the height, or else the max-height */
	row_fill = (grid->height != AUTO) ? grid->height : max_height;
	if (row_fill >= 0 && min_height > row_fill)
		row_fill = min_height;
	list = NULL;
	css_computed_grid_template_rows(grid->style, &list);
	n_row_tracks = grid_tracks_get(list, row_fill, row_gap,
			grid->style, ctx, row_tracks);

	/* The implicit tracks' sizes, used in turn */
	list = NULL;
	css_computed_grid_auto_columns(grid->style, &list);
	n_auto_cols = css_grid_tracks_read(list, auto_cols, GRID_TRACK_MAX);
	list = NULL;
	css_computed_grid_auto_rows(grid->style, &list);
	n_auto_rows = css_grid_tracks_read(list, auto_rows, GRID_TRACK_MAX);

	tracks.areas = NULL;
	css_computed_grid_template_areas(grid->style, &tracks.areas);
	tracks.n_tracks = n_tracks;
	tracks.cols = n_tracks;
	tracks.n_rows = n_row_tracks;
	if (tracks.areas != NULL) {
		int area_cols, area_rows;

		grid_areas_size(tracks.areas, &area_cols, &area_rows);
		if (area_cols > tracks.cols)
			tracks.cols = area_cols;
		if (area_rows > tracks.n_rows)
			tracks.n_rows = area_rows;
	}

	/* Count items, and take implicit columns from where they are put. */
	cols = tracks.cols;
	explicit_cols = tracks.cols;
	for (child = grid_item_from(grid->children); child != NULL;
			child = grid_item_from(child->next)) {
		struct grid_place place;

		grid_item_place(child, &tracks, &place);
		if (place.col_start + place.col_span - 1 > cols)
			cols = place.col_start + place.col_span - 1;
		if (place.col_start == 0 && place.col_span > cols)
			cols = place.col_span;
		n_items++;
	}
	if (cols < 1)
		cols = 1;
	if (cols > GRID_TRACK_MAX)
		cols = GRID_TRACK_MAX;

	/* Implicit tracks take grid-auto-columns, else auto (sized from
	 * their items, then stretched to share what is left). */
	for (i = n_tracks; i < cols; i++) {
		memset(&col_tracks[i], 0, sizeof(col_tracks[i]));
		if (n_auto_cols > 0 && auto_cols[(i - n_tracks) %
				n_auto_cols].kind != CSS_GRID_TRACK_AUTO_REPEAT) {
			col_tracks[i] = auto_cols[(i - n_tracks) % n_auto_cols];
			continue;
		}
		col_tracks[i].kind = CSS_GRID_TRACK_AUTO;
		col_tracks[i].value = INTTOFIX(1);
	}
	n_tracks = cols;
	tracks.cols = cols;

	for (i = 0; i < GRID_TRACK_MAX; i++) {
		track_widths[i] = 0;
		track_base[i] = 0;
		track_x[i] = 0;
		auto_track[i] = 0;
	}

	for (i = 0; i < n_tracks; i++) {
		const css_grid_track *t = &col_tracks[i];

		switch (t->kind) {
		case CSS_GRID_TRACK_LENGTH:
			track_widths[i] = grid_track_px(t, container_width,
					grid->style, ctx);
			if (track_widths[i] < 0)
				track_widths[i] = 0;
			fixed_total += track_widths[i];
			break;
		case CSS_GRID_TRACK_FR:
			/* Negative until the remainder is known. */
			track_widths[i] = -t->value;
			fr_total += t->value;
			break;
		case CSS_GRID_TRACK_MINMAX_FR:
			track_base[i] = grid_track_px(t, container_width,
					grid->style, ctx);
			if (track_base[i] < 0)
				track_base[i] = 0;
			{
				/* flex factor, 8.8 fixed point in pad */
				css_fixed flex = (css_fixed) ((t->pad[0] |
						(t->pad[1] << 8)) << 2);

				if (flex <= 0)
					flex = INTTOFIX(1);
				track_widths[i] = -flex;
				fr_total += flex;
			}
			fixed_total += track_base[i];
			break;
		default:
			auto_track[i] = 1;
			break;
		}
	}

	/* Rows and cells for this grid; n_items can be any size. */
	rows_max = n_items + GRID_ROWS_EXTRA;
	slots = malloc((n_items + 1) * sizeof(*slots));
	row_max_h = calloc(rows_max, sizeof(*row_max_h));
	row_y_arr = calloc(rows_max, sizeof(*row_y_arr));
	occupancy = calloc(rows_max, sizeof(*occupancy));
	row_track_h = calloc(rows_max, sizeof(*row_track_h));
	if (slots == NULL || row_max_h == NULL || row_y_arr == NULL ||
			occupancy == NULL || row_track_h == NULL) {
		free(slots);
		free(row_max_h);
		free(row_y_arr);
		free(occupancy);
		free(row_track_h);
		return false;
	}

	/* Fixed row heights: explicit rows, then grid-auto-rows in turn.
	 * A row of 0 or less takes its tallest item. */
	n_sized_rows = rows_max;
	for (i = 0; i < GRID_TRACK_MAX; i++) {
		row_flex[i] = 0;
		row_base[i] = 0;
	}
	for (i = 0; i < rows_max; i++) {
		const css_grid_track *t = NULL;

		if (i < n_row_tracks)
			t = &row_tracks[i];
		else if (n_auto_rows > 0)
			t = &auto_rows[(i - n_row_tracks) % n_auto_rows];
		if (t != NULL && i < GRID_TRACK_MAX &&
				t->kind == CSS_GRID_TRACK_FR) {
			row_flex[i] = (t->value > 0) ? t->value : 0;
			any_fr_row = any_fr_row || row_flex[i] > 0;
		} else if (t != NULL && i < GRID_TRACK_MAX &&
				t->kind == CSS_GRID_TRACK_MINMAX_FR) {
			row_flex[i] = (css_fixed) ((t->pad[0] |
					(t->pad[1] << 8)) << 2);
			if (row_flex[i] <= 0)
				row_flex[i] = INTTOFIX(1);
			row_base[i] = grid_track_px(t, 0, grid->style, ctx);
			if (row_base[i] < 0)
				row_base[i] = 0;
			any_fr_row = true;
		}
		if (t == NULL || t->kind != CSS_GRID_TRACK_LENGTH)
			continue;
		if (t->unit == CSS_UNIT_PCT) {
			if (grid->height != AUTO)
				row_track_h[i] = grid_track_px(t, grid->height,
						grid->style, ctx);
		} else {
			row_track_h[i] = grid_track_px(t, 0, grid->style, ctx);
		}
	}

	flow = css_computed_grid_auto_flow(grid->style);
	flow_dense = (flow == CSS_GRID_AUTO_FLOW_ROW_DENSE ||
			flow == CSS_GRID_AUTO_FLOW_COLUMN_DENSE);
	flow_column = (flow == CSS_GRID_AUTO_FLOW_COLUMN ||
			flow == CSS_GRID_AUTO_FLOW_COLUMN_DENSE);

	/* Pass 0: cells of items placed on both axes. */
	for (child = grid_item_from(grid->children); child != NULL;
			child = grid_item_from(child->next)) {
		struct grid_place p;

		grid_item_place(child, &tracks, &p);
		if (p.col_start > 0 && p.row_start > 0) {
			grid_mark(occupancy, rows_max, p.col_start - 1,
					p.row_start - 1, p.col_span,
					p.row_span, cols);
		}
	}

	/* Pass 1: a cell for every item. */
	i = 0;
	for (child = grid_item_from(grid->children); child != NULL;
			child = grid_item_from(child->next), i++) {
		struct grid_place p;
		int slot_col;
		int slot_row;

		grid_item_place(child, &tracks, &p);

		if (p.col_span > cols)
			p.col_span = cols;

		if (p.col_start > 0 && p.row_start > 0) {
			slot_col = p.col_start - 1;
			slot_row = p.row_start - 1;
		} else if (p.col_start > 0) {
			/* Explicit column, first free row from the cursor */
			slot_col = p.col_start - 1;
			if (slot_col >= cols)
				slot_col = cols - 1;
			slot_row = cur_row;
			while (slot_row < rows_max && !grid_run_free(occupancy,
					rows_max, slot_col, slot_row,
					p.col_span, cols)) {
				slot_row++;
			}
			grid_mark(occupancy, rows_max, slot_col, slot_row,
					p.col_span, p.row_span, cols);
		} else if (p.row_start > 0) {
			/* Explicit row, first free column */
			slot_row = p.row_start - 1;
			if (slot_row >= rows_max)
				slot_row = rows_max - 1;
			slot_col = cur_col;
			while (slot_col + p.col_span <= cols &&
					!grid_run_free(occupancy, rows_max,
					slot_col, slot_row, p.col_span, cols)) {
				slot_col++;
			}
			if (slot_col + p.col_span > cols)
				slot_col = 0;
			grid_mark(occupancy, rows_max, slot_col, slot_row,
					p.col_span, p.row_span, cols);
		} else {
			/* Auto-flow.  Row flow fills across then down, and
			 * column flow down the explicit rows then across.
			 * Dense starts each item again at the top left. */
			int row_wrap = (n_row_tracks > 0) ? n_row_tracks :
					rows_max;
			int safety = rows_max * GRID_TRACK_MAX + 4;

			slot_col = flow_dense ? 0 : cur_col;
			slot_row = flow_dense ? 0 : cur_row;

			while (safety-- > 0) {
				if (flow_column) {
					if (slot_row + p.row_span > row_wrap) {
						slot_row = 0;
						slot_col++;
					}
					if (slot_col + p.col_span > cols)
						break;
				} else {
					if (slot_col + p.col_span > cols) {
						slot_col = 0;
						slot_row++;
					}
					if (slot_row >= rows_max)
						break;
				}
				if (grid_run_free(occupancy, rows_max,
						slot_col, slot_row,
						p.col_span, cols)) {
					break;
				}
				if (flow_column)
					slot_row++;
				else
					slot_col++;
			}

			grid_mark(occupancy, rows_max, slot_col, slot_row,
					p.col_span, p.row_span, cols);

			if (!flow_dense) {
				if (flow_column) {
					cur_col = slot_col;
					cur_row = slot_row + p.row_span;
					if (cur_row >= row_wrap) {
						cur_row = 0;
						cur_col++;
					}
				} else {
					cur_col = slot_col + p.col_span;
					cur_row = slot_row;
					if (cur_col >= cols) {
						cur_col = 0;
						cur_row++;
					}
				}
			}
		}

		if (slot_col < 0)
			slot_col = 0;
		if (slot_col >= cols)
			slot_col = cols - 1;
		if (slot_col + p.col_span > cols)
			p.col_span = cols - slot_col;
		if (slot_row < 0)
			slot_row = 0;
		if (slot_row >= rows_max)
			slot_row = rows_max - 1;
		if (slot_row + p.row_span > rows_max)
			p.row_span = rows_max - slot_row;

		slots[i].col = slot_col;
		slots[i].row = slot_row;
		slots[i].col_span = p.col_span;
		slots[i].row_span = p.row_span;

		if (slot_row + p.row_span - 1 > max_row_used)
			max_row_used = slot_row + p.row_span - 1;
	}

	/* A plain fr track is minmax(auto, fr): its base size is the
	 * min-content of the items in it alone. */
	if (fr_total > 0) {
		struct box *it = grid_item_from(grid->children);
		int k;

		for (k = 0; it != NULL && k < n_items;
				k++, it = grid_item_from(it->next)) {
			int c = slots[k].col;
			int w = it->min_width;

			if (slots[k].col_span != 1 || c < 0 || c >= n_tracks ||
					col_tracks[c].kind != CSS_GRID_TRACK_FR ||
					grid_size_bad(w))
				continue;
			w = (int)(w * (1.0 - grid_pct_frac(it)));
			if (w > track_base[c])
				track_base[c] = w;
		}
		/* held like a minmax() base from here on */
		for (k = 0; k < n_tracks; k++) {
			if (col_tracks[k].kind == CSS_GRID_TRACK_FR)
				fixed_total += track_base[k];
		}
	}

	/* Now that items have cells, size the tracks. */
	{
		int auto_count = 0;
		int auto_total = 0;

		for (i = 0; i < n_tracks; i++)
			auto_count += auto_track[i];

		if (auto_count > 0) {
			grid_size_auto_tracks(grid, slots, n_items,
					track_widths, auto_track, n_tracks,
					col_gap, fixed_total, container_width);
			for (i = 0; i < n_tracks; i++) {
				if (auto_track[i])
					auto_total += track_widths[i];
			}
		}

		grid_share_space(track_widths, track_base, auto_track,
				n_tracks, container_width -
				col_gap * (n_tracks - 1) - fixed_total -
				auto_total, fr_total,
				css_computed_justify_content(grid->style) ==
				CSS_JUSTIFY_CONTENT_NORMAL ||
				css_computed_justify_content(grid->style) ==
				CSS_JUSTIFY_CONTENT_INHERIT);
	}

	{
		int x = 0;
		int free_space;
		uint8_t justify = css_computed_justify_content(grid->style);

		for (i = 0; i < n_tracks; i++) {
			track_x[i] = x;
			x += track_widths[i] + col_gap;
		}

		free_space = container_width - (x - col_gap);
		if (free_space > 0 && justify != CSS_JUSTIFY_CONTENT_INHERIT &&
				justify != CSS_JUSTIFY_CONTENT_NORMAL &&
				justify != CSS_JUSTIFY_CONTENT_FLEX_START) {
			grid_justify_tracks(justify, free_space, track_widths,
					n_tracks, col_gap, track_x);
		}
		grid_cols_store(grid, track_widths, n_tracks);
	}

	/* Pass 2: lay out each item in its cell. */
	i = 0;
	for (child = grid_item_from(grid->children); child != NULL;
			child = grid_item_from(child->next), i++) {
		int cell_w = track_widths[slots[i].col];
		int saved_grid_width = grid->width;
		int end_col = slots[i].col + slots[i].col_span;
		int k;
		int h;

		for (k = slots[i].col + 1; k < end_col && k < cols; k++)
			cell_w += col_gap + track_widths[k];
		slots[i].width = cell_w;

		/* Auto widths resolve against the cell, not the grid. */
		grid->width = cell_w;
		if (!grid_layout_item(child, cell_w, content)) {
			grid->width = saved_grid_width;
			free(slots);
			free(row_max_h);
			free(row_y_arr);
			free(occupancy);
			free(row_track_h);
			return false;
		}
		grid->width = saved_grid_width;

		if (grid_size_bad(child->height))
			child->height = 0;
		if (child->width > cell_w &&
				grid_justify_effective(grid, child) ==
				CSS_JUSTIFY_ITEMS_STRETCH &&
				!grid_margin_auto_x(child))
			child->width = cell_w;

		h = child->height + lh__delta_outer_height(child);
		if (h > row_max_h[slots[i].row])
			row_max_h[slots[i].row] = h;
	}

	/* The explicit rows are there even with nothing in them */
	if (max_row_used < n_row_tracks - 1)
		max_row_used = (n_row_tracks - 1 < rows_max - 1) ?
				n_row_tracks - 1 : rows_max - 1;

	/* fr rows: shared from a definite height as columns are, else
	 * one fr is the most any of them needs per fr for its content */
	if (any_fr_row && max_row_used >= 0) {
		int nr = (max_row_used + 1 < GRID_TRACK_MAX) ?
				max_row_used + 1 : GRID_TRACK_MAX;
		int base[GRID_TRACK_MAX];
		char frozen[GRID_TRACK_MAX];
		double fr = 0;
		int r;

		for (r = 0; r < nr; r++) {
			frozen[r] = 0;
			base[r] = (row_base[r] > 0) ? row_base[r] :
					row_max_h[r];
		}
		if (grid->height != AUTO) {
			double space = grid->height - row_gap * max_row_used;
			bool again = true;

			for (r = 0; r <= max_row_used; r++) {
				if (r >= nr || row_flex[r] == 0)
					space -= grid_row_height(r, row_max_h,
							row_track_h, n_sized_rows);
			}
			while (again) {
				double avail = space, flex = 0;

				again = false;
				for (r = 0; r < nr; r++) {
					if (row_flex[r] == 0)
						continue;
					if (frozen[r])
						avail -= base[r];
					else
						flex += FIXTOFLT(row_flex[r]);
				}
				if (flex <= 0)
					break;
				if (flex < 1)
					flex = 1;
				fr = (avail > 0) ? avail / flex : 0;
				for (r = 0; r < nr; r++) {
					if (row_flex[r] != 0 && !frozen[r] &&
							FIXTOFLT(row_flex[r]) * fr <
							base[r]) {
						frozen[r] = 1;
						again = true;
					}
				}
			}
		} else {
			for (r = 0; r < nr; r++) {
				double f = FIXTOFLT(row_flex[r]);

				if (row_flex[r] != 0 && f > 0) {
					int need = (row_max_h[r] > base[r]) ?
							row_max_h[r] : base[r];

					if (f < 1)
						f = 1;
					if (need / f > fr)
						fr = need / f;
				}
			}
		}
		for (r = 0; r < nr; r++) {
			int h;

			if (row_flex[r] == 0)
				continue;
			h = frozen[r] ? base[r] :
					(int)(FIXTOFLT(row_flex[r]) * fr + 0.5);
			if (h < base[r])
				h = base[r];
			row_track_h[r] = h;
			row_max_h[r] = h;
		}
	}

	/* Row positions */
	{
		int r;
		int y = 0;

		for (r = 0; r <= max_row_used; r++) {
			row_y_arr[r] = y;
			y += grid_row_height(r, row_max_h, row_track_h,
					n_sized_rows) + row_gap;
		}

		row_y = y;
		if (max_row_used >= 0)
			row_y -= row_gap;

		definite_height = (grid->height != AUTO) ? grid->height : 0;
		if (min_height > definite_height)
			definite_height = min_height;

		if (max_row_used >= 0 && definite_height > row_y) {
			uint8_t align = css_computed_align_content(grid->style);
			int free_space = definite_height - row_y;

			if (align == CSS_ALIGN_CONTENT_INHERIT ||
					align == CSS_ALIGN_CONTENT_STRETCH) {
				/* Rows without an explicit size share it. */
				int stretchy = 0;

				for (r = 0; r <= max_row_used; r++) {
					if (row_track_h[r] <= 0)
						stretchy++;
				}
				for (r = 0; r <= max_row_used &&
						stretchy > 0; r++) {
					if (row_track_h[r] <= 0) {
						row_max_h[r] += free_space /
								stretchy;
					}
				}
				if (stretchy > 0)
					row_y = definite_height;
				grid_align_rows(CSS_ALIGN_CONTENT_FLEX_START,
						0, max_row_used + 1, row_gap,
						row_max_h, row_track_h,
						n_sized_rows, row_y_arr);
			} else if (align != CSS_ALIGN_CONTENT_FLEX_START) {
				grid_align_rows(align, free_space,
						max_row_used + 1, row_gap,
						row_max_h, row_track_h,
						n_sized_rows, row_y_arr);
			}
		}
	}

	/* Pass 3: position each item. */
	i = 0;
	for (child = grid_item_from(grid->children); child != NULL;
			child = grid_item_from(child->next), i++) {
		uint8_t justify = grid_justify_effective(grid, child);
		uint8_t align = CSS_ALIGN_ITEMS_STRETCH;
		uint8_t self_align = CSS_ALIGN_SELF_AUTO;
		int outer_w = child->width + lh__delta_outer_width(child);
		int x_pos = track_x[slots[i].col];
		int y_pos = row_y_arr[slots[i].row];
		int outer_h = child->height + lh__delta_outer_height(child);
		int cell_h = 0;
		int end_row = slots[i].row + slots[i].row_span;
		int r;
		int mx = grid_margin_auto_x(child);

		if (mx != 0) {
			/* auto margins take the free space first */
			if (slots[i].width > outer_w)
				x_pos += (mx == 3) ?
						(slots[i].width - outer_w) / 2 :
						(mx == 1) ? slots[i].width - outer_w :
						0;
		} else if (justify == CSS_JUSTIFY_ITEMS_CENTER &&
				slots[i].width > outer_w) {
			x_pos += (slots[i].width - outer_w) / 2;
		} else if (justify == CSS_JUSTIFY_ITEMS_END &&
				slots[i].width > outer_w) {
			x_pos += slots[i].width - outer_w;
		}

		for (r = slots[i].row; r < end_row; r++) {
			cell_h += grid_row_height(r, row_max_h, row_track_h,
					n_sized_rows);
			if (r + 1 < end_row)
				cell_h += row_gap;
		}

		/* A percentage height is of the grid area's height */
		if (child->style != NULL) {
			css_fixed len = 0;
			css_unit unit = CSS_UNIT_PX;

			if (css_computed_height(child->style, &len, &unit) ==
					CSS_HEIGHT_SET && unit == CSS_UNIT_PCT) {
				int h = (int)(FIXTOFLT(len) * cell_h / 100 +
						0.5f);

				if (css_computed_box_sizing(child->style) ==
						CSS_BOX_SIZING_BORDER_BOX)
					h -= child->padding[TOP] +
						child->padding[BOTTOM] +
						child->border[TOP].width +
						child->border[BOTTOM].width;
				if (h < 0)
					h = 0;
				child->height = h;
				outer_h = child->height +
						lh__delta_outer_height(child);
			}
		}

		align = css_computed_align_items(grid->style);
		if (child->style != NULL)
			self_align = css_computed_align_self(child->style);

		if (self_align != CSS_ALIGN_SELF_AUTO &&
				self_align != CSS_ALIGN_SELF_INHERIT) {
			align = self_align;
		}

		/* Auto margins in the column axis take the free space first. */
		if (child->style != NULL) {
			css_fixed len = 0;
			css_unit unit = CSS_UNIT_PX;
			bool top = css_computed_margin_top(child->style, &len,
					&unit) == CSS_MARGIN_AUTO;
			bool bottom = css_computed_margin_bottom(child->style,
					&len, &unit) == CSS_MARGIN_AUTO;

			if (top || bottom) {
				if (cell_h > outer_h)
					y_pos += (top && bottom) ?
							(cell_h - outer_h) / 2 :
							top ? cell_h - outer_h : 0;
				align = CSS_ALIGN_ITEMS_FLEX_START;
			}
		}

		switch (align) {
		case CSS_ALIGN_ITEMS_FLEX_END:
			if (cell_h > outer_h)
				y_pos += cell_h - outer_h;
			break;
		case CSS_ALIGN_ITEMS_CENTER:
			if (cell_h > outer_h)
				y_pos += (cell_h - outer_h) / 2;
			break;
		case CSS_ALIGN_ITEMS_FLEX_START:
		case CSS_ALIGN_ITEMS_BASELINE:
			break;
		default:
			/* Stretch to the cell's height exactly (taller content
			 * overflows), if nothing fixes the item's height and
			 * no margin in the column axis is auto. */
			if (child->style != NULL && child->object == NULL &&
					cell_h != outer_h) {
				css_fixed len = 0;
				css_unit unit = CSS_UNIT_PX;

				if (css_computed_height(child->style, &len,
						&unit) == CSS_HEIGHT_AUTO &&
						css_computed_margin_top(child->style,
						&len, &unit) != CSS_MARGIN_AUTO &&
						css_computed_margin_bottom(child->style,
						&len, &unit) != CSS_MARGIN_AUTO) {
					child->height += cell_h - outer_h;
					if (child->height < 0)
						child->height = 0;
				}
			}
			break;
		}

		/* children are placed from the padding edge */
		child->x = grid->padding[LEFT] + x_pos +
				lh__non_auto_margin(child, LEFT) +
				child->border[LEFT].width;
		child->y = grid->padding[TOP] + y_pos +
				lh__non_auto_margin(child, TOP) +
				child->border[TOP].width;
	}

	/* a definite height holds; taller rows overflow it */
	if (grid->height == AUTO)
		grid->height = row_y;
	if (max_height >= 0 && grid->height > max_height)
		grid->height = max_height;
	if (min_height > 0 && grid->height < min_height)
		grid->height = min_height;

	/* An abspos child's static position is the content box's start,
	 * as in a block.  One with grid lines has that area as its
	 * containing block, and starts at the area's start. */
	for (child = grid->children; child != NULL; child = child->next) {
		struct grid_abs_area *a;
		lwc_string *area_name = NULL;
		int c0, c1, r0, r1;	/* lines, 0 for auto */

		if (child->style == NULL || !lh__box_is_absolute(child))
			continue;
		child->x = grid->padding[LEFT];
		child->y = grid->padding[TOP];

		if (css_computed_grid_area(child->style, &area_name) ==
				CSS_GRID_TEMPLATE_SET && area_name != NULL) {
			struct grid_place p;

			grid_item_place(child, &tracks, &p);
			c0 = p.col_start;
			c1 = (c0 > 0) ? c0 + p.col_span : 0;
			r0 = p.row_start;
			r1 = (r0 > 0) ? r0 + p.row_span : 0;
		} else {
			int32_t s = 0, e = 0;
			uint8_t st, et;

			st = css_computed_grid_column_start(child->style, &s);
			et = css_computed_grid_column_end(child->style, &e);
			grid_abs_lines(st, s, et, e, explicit_cols,
					n_tracks + 1, &c0, &c1);
			st = css_computed_grid_row_start(child->style, &s);
			et = css_computed_grid_row_end(child->style, &e);
			grid_abs_lines(st, s, et, e, tracks.n_rows,
					max_row_used + 2, &r0, &r1);
		}

		a = grid_abs_find(child);
		if (c0 == 0 && c1 == 0 && r0 == 0 && r1 == 0) {
			if (a != NULL)
				a->child = NULL;
			continue;
		}
		if (a == NULL) {
			a = &grid_abs[grid_abs_next];
			grid_abs_next = (grid_abs_next + 1) % GRID_ABS_MAX;
		}
		a->grid = grid;
		a->child = child;
		a->x = 0;
		a->w = grid->padding[LEFT] + grid->width + grid->padding[RIGHT];
		a->y = 0;
		a->h = grid->padding[TOP] + grid->height +
				grid->padding[BOTTOM];
		a->ax = 0;
		a->ay = 0;
		/* an auto side is the padding edge */
		if (c0 != 0 || c1 != 0) {
			int x0 = 0, x1 = a->w;
			uint8_t j = grid_justify_effective(grid, child);

			if (c0 > 0)
				x0 = grid->padding[LEFT] + grid_line_offset(c0,
						track_x, track_widths, n_tracks);
			if (c1 > 1 && c1 - 1 <= n_tracks)
				x1 = grid->padding[LEFT] + track_x[c1 - 2] +
						track_widths[c1 - 2];
			else if (c1 == 1)
				x1 = grid->padding[LEFT] + grid_line_offset(1,
						track_x, track_widths, n_tracks);

			a->x = x0;
			a->w = (x1 > x0) ? x1 - x0 : 0;
			child->x = a->x;
			a->ax = (j == CSS_JUSTIFY_ITEMS_CENTER) ? 1 :
					(j == CSS_JUSTIFY_ITEMS_END) ? 2 : 0;
		}
		if (r0 != 0 || r1 != 0) {
			int y0 = 0, y1 = a->h;
			uint8_t al = css_computed_align_items(grid->style);
			uint8_t as = css_computed_align_self(child->style);

			if (r0 > 0)
				y0 = grid->padding[TOP] +
						((r0 - 1 <= max_row_used) ?
						row_y_arr[r0 - 1] : row_y);
			if (r1 > 1)
				y1 = grid->padding[TOP] +
						((r1 - 1 <= max_row_used) ?
						row_y_arr[r1 - 1] - row_gap : row_y);
			else if (r1 == 1)
				y1 = grid->padding[TOP] +
						((max_row_used >= 0) ?
						row_y_arr[0] : 0);
			a->y = y0;
			a->h = (y1 > y0) ? y1 - y0 : 0;
			child->y = a->y;
			if (as != CSS_ALIGN_SELF_AUTO &&
					as != CSS_ALIGN_SELF_INHERIT)
				al = as;
			a->ay = (al == CSS_ALIGN_ITEMS_CENTER) ? 1 :
					(al == CSS_ALIGN_ITEMS_FLEX_END) ? 2 : 0;
		}
	}

	free(slots);
	free(row_max_h);
	free(row_y_arr);
	free(occupancy);
	free(row_track_h);

	return true;
}
