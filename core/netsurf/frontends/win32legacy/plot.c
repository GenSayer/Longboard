/*
 * Copyright 2008 Vincent Sanders <vince@simtec.co.uk>
 * Copyright 2009 Mark Benjamin <netsurf-browser.org.MarkBenjamin@dfgh.net>
 *
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * NetSurf is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 2 of the License.
 *
 * NetSurf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/**
 * \file
 * win32 plotter implementation.
 */

#include "win32legacy/compat.h" /* first: names newer than the SDK */
#include "utils/config.h"
#include <sys/types.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <math.h>
#include <windows.h>

#include "utils/log.h"
#include "utils/utf8.h"
#include "netsurf/mouse.h"
#include "netsurf/window.h"
#include "netsurf/plotters.h"

#include "win32legacy/bitmap.h"
#include "win32legacy/font.h"
#include "win32legacy/gui.h"
#include "win32legacy/plot.h"
#include "win32legacy/wide.h"

HDC plot_hdc;

/** currently set clipping rectangle */
static RECT plot_clip;


/**
 * bitmap helper to plot a solid block of colour
 *
 * \param col colour to plot with
 * \param x the x coordinate to plot at
 * \param y the y coordinate to plot at
 * \param width the width of block to plot
 * \param height the height to plot
 * \return NSERROR_OK on sucess else error code.
 */
static nserror
plot_block(COLORREF col, int x, int y, int width, int height)
{
	HRGN clipregion;
	HPEN pen;
	HBRUSH brush;
	HGDIOBJ oldpen, oldbrush;

	/* Bail early if we can */
	if ((x >= plot_clip.right) ||
	    ((x + width) < plot_clip.left) ||
	    (y >= plot_clip.bottom) ||
	    ((y + height) < plot_clip.top)) {
		/* Image completely outside clip region */
		return NSERROR_OK;
	}

	/* ensure the plot HDC is set */
	if (plot_hdc == NULL) {
		NSLOG(netsurf, INFO, ("HDC not set on call to plotters"));
		return NSERROR_INVALID;
	}

	clipregion = CreateRectRgnIndirect(&plot_clip);
	if (clipregion == NULL) {
		return NSERROR_INVALID;
	}

	SelectClipRgn(plot_hdc, clipregion);

	/* A pen and brush of the colour, not the DC_PEN/DC_BRUSH stock
	 * objects with SetDCPenColor/SetDCBrushColor: those are Windows
	 * 2000 and later. */
	pen = CreatePen(PS_SOLID, 1, col);
	brush = CreateSolidBrush(col);
	if (pen == NULL || brush == NULL) {
		if (pen != NULL) DeleteObject(pen);
		if (brush != NULL) DeleteObject(brush);
		DeleteObject(clipregion);
		return NSERROR_INVALID;
	}
	oldpen = SelectObject(plot_hdc, pen);
	oldbrush = SelectObject(plot_hdc, brush);
	Rectangle(plot_hdc, x, y, width, height);
	SelectObject(plot_hdc, oldbrush);
	SelectObject(plot_hdc, oldpen);
	DeleteObject(brush);
	DeleteObject(pen);

	DeleteObject(clipregion);

	return NSERROR_OK;

}


/**
 * plot an alpha blended bitmap
 *
 * blunt force truma way of achiving alpha blended plotting
 *
 * \param hdc drawing cotext
 * \param bitmap bitmap to render
 * \param x x coordinate to plot at
 * \param y y coordinate to plot at
 * \param width The width to plot the bitmap into
 * \param height The height to plot the bitmap into
 * \return NSERROR_OK on success else appropriate error code.
 */
static nserror
plot_alpha_bitmap(HDC hdc,
		  struct bitmap *bitmap,
		  int x, int y,
		  int width, int height)
{
#ifdef WINDOWS_GDI_ALPHA_WORKED
	BLENDFUNCTION blnd = {  AC_SRC_OVER, 0, 0xff, AC_SRC_ALPHA };
	HDC bmihdc;
	bool bltres;
	bmihdc = CreateCompatibleDC(hdc);
	SelectObject(bmihdc, bitmap->windib);
	bltres = AlphaBlend(hdc,
			    x, y,
			    width, height,
			    bmihdc,
			    0, 0,
			    bitmap->width, bitmap->height,
			    blnd);
	DeleteDC(bmihdc);
	if (!bltres) {
		return NSERROR_INVALID;
	}
#else
	HDC Memhdc;
	BITMAPINFOHEADER bmih;
	int v, vv, vi, h, hh, width4, transparency;
	unsigned char alpha;
	bool isscaled = false; /* set if the scaled bitmap requires freeing */
	BITMAP MemBM;
	BITMAPINFO *bmi;
	HBITMAP MemBMh;

	NSLOG(plot, DEEPDEBUG, ("%p bitmap %d,%d width %d height %d",
		 bitmap, x, y, width, height));
	NSLOG(plot, DEEPDEBUG, ("clipped %ld,%ld to %ld,%ld",
		 plot_clip.left, plot_clip.top,
		 plot_clip.right, plot_clip.bottom));

	Memhdc = CreateCompatibleDC(hdc);
	if (Memhdc == NULL) {
		return NSERROR_INVALID;
	}

	if ((bitmap->width != width) ||
	    (bitmap->height != height)) {
		NSLOG(plot, DEEPDEBUG, ("scaling from %d,%d to %d,%d",
			 bitmap->width, bitmap->height, width, height));
		bitmap = bitmap_scale(bitmap, width, height);
		if (bitmap == NULL) {
			return NSERROR_INVALID;
		}
		isscaled = true;
	}

	bmi = (BITMAPINFO *) malloc(sizeof(BITMAPINFOHEADER) +
				    (bitmap->width * bitmap->height * 4));
	if (bmi == NULL) {
		DeleteDC(Memhdc);
		return NSERROR_INVALID;
	}

	MemBMh = CreateCompatibleBitmap(hdc, bitmap->width, bitmap->height);
	if (MemBMh == NULL){
		free(bmi);
		DeleteDC(Memhdc);
		return NSERROR_INVALID;
	}

	/* save 'background' data for alpha channel work */
	{
		/* deselected again before GetDIBits reads it (see
		 * plot_alpha_fill) */
		HGDIOBJ old = SelectObject(Memhdc, MemBMh);
		BitBlt(Memhdc, 0, 0, bitmap->width, bitmap->height,
				hdc, x, y, SRCCOPY);
		SelectObject(Memhdc, old);
	}
	GetObject(MemBMh, sizeof(BITMAP), &MemBM);

	bmih.biSize = sizeof(bmih);
	bmih.biWidth = bitmap->width;
	bmih.biHeight = bitmap->height;
	bmih.biPlanes = 1;
	bmih.biBitCount = 32;
	bmih.biCompression = BI_RGB;
	bmih.biSizeImage = 4 * bitmap->height * bitmap->width;
	bmih.biXPelsPerMeter = 3600; /* 100 dpi */
	bmih.biYPelsPerMeter = 3600;
	bmih.biClrUsed = 0;
	bmih.biClrImportant = 0;
	bmi->bmiHeader = bmih;

	GetDIBits(hdc, MemBMh, 0, bitmap->height, bmi->bmiColors, bmi,
		  DIB_RGB_COLORS);

	/* then load 'foreground' bits from bitmap->pixdata */

	width4 = bitmap->width * 4;
	for (v = 0, vv = 0, vi = (bitmap->height - 1) * width4;
	     v < bitmap->height;
	     v++, vv += bitmap->width, vi -= width4) {
		for (h = 0, hh = 0; h < bitmap->width; h++, hh += 4) {
			alpha = bitmap->pixdata[vi + hh + 3];
/* multiplication of alpha value; subject to profiling could be optional */
/* pixels are B,G,R,A bytes (bitmap.c): blue at +0, red at +2 */
			if (alpha == 0xFF) {
				bmi->bmiColors[vv + h].rgbBlue =
					bitmap->pixdata[vi + hh];
				bmi->bmiColors[vv + h].rgbGreen =
					bitmap->pixdata[vi + hh + 1];
				bmi->bmiColors[vv + h].rgbRed =
					bitmap->pixdata[vi + hh + 2];
			} else if (alpha > 0) {
				transparency = 0x100 - alpha;
				bmi->bmiColors[vv + h].rgbBlue =
					(bmi->bmiColors[vv + h].rgbBlue
					 * transparency +
					 (bitmap->pixdata[vi + hh]) *
					 alpha) >> 8;
				bmi->bmiColors[vv + h].rgbGreen =
					(bmi->bmiColors[vv + h].
					 rgbGreen
					 * transparency +
					 (bitmap->pixdata[vi + hh + 1]) *
					 alpha) >> 8;
				bmi->bmiColors[vv + h].rgbRed =
					(bmi->bmiColors[vv + h].rgbRed
					 * transparency +
					 bitmap->pixdata[vi + hh + 2]
					 * alpha) >> 8;
			}
		}
	}
	SetDIBitsToDevice(hdc, x, y, bitmap->width, bitmap->height,
			  0, 0, 0, bitmap->height,
			  (const void *) bmi->bmiColors,
			  bmi, DIB_RGB_COLORS);

	if (isscaled && bitmap && bitmap->pixdata) {
		free(bitmap->pixdata);
		free(bitmap);
	}

	free(bmi);
	DeleteObject(MemBMh);
	DeleteDC(Memhdc);
#endif

	return NSERROR_OK;
}


/**
 * Fill a rectangle with a colour that is partly transparent.
 *
 * GDI has no alpha before Windows 98 (AlphaBlend is in msimg32), so the
 * area under the rectangle is read back and blended here, as
 * plot_alpha_bitmap does for images.
 *
 * \param colour  NetSurf colour: (255 - alpha) in the top byte, then B G R
 * \param x0      left, inclusive
 * \param y0      top, inclusive
 * \param x1      right, exclusive
 * \param y1      bottom, exclusive
 */
static nserror
plot_alpha_fill(colour c, int x0, int y0, int x1, int y1)
{
	int alpha = 255 - (int)((c >> 24) & 0xff);
	int keep = 255 - alpha;	/* exact: src a/255 + dst (255-a)/255 */
	int r = (int)(c & 0xff) * alpha;
	int g = (int)((c >> 8) & 0xff) * alpha;
	int b = (int)((c >> 16) & 0xff) * alpha;
	int width, height, i, n;
	BITMAPINFO *bmi;
	HBITMAP membm;
	HGDIOBJ oldbm;
	HDC memdc;
	RGBQUAD *px;

	if (x0 < plot_clip.left) x0 = plot_clip.left;
	if (y0 < plot_clip.top) y0 = plot_clip.top;
	if (x1 > plot_clip.right) x1 = plot_clip.right;
	if (y1 > plot_clip.bottom) y1 = plot_clip.bottom;
	width = x1 - x0;
	height = y1 - y0;
	if (width <= 0 || height <= 0 || alpha <= 0)
		return NSERROR_OK;

	memdc = CreateCompatibleDC(plot_hdc);
	if (memdc == NULL)
		return NSERROR_INVALID;
	membm = CreateCompatibleBitmap(plot_hdc, width, height);
	bmi = malloc(sizeof(BITMAPINFOHEADER) + (size_t)width * height * 4);
	if (membm == NULL || bmi == NULL) {
		if (membm != NULL)
			DeleteObject(membm);
		free(bmi);
		DeleteDC(memdc);
		return NSERROR_INVALID;
	}

	oldbm = SelectObject(memdc, membm);
	BitBlt(memdc, 0, 0, width, height, plot_hdc, x0, y0, SRCCOPY);
	/* GetDIBits needs the bitmap out of any DC: selected, what it
	 * returns is undefined (stale pixels, the ghost text under
	 * translucent backgrounds) */
	SelectObject(memdc, oldbm);

	memset(&bmi->bmiHeader, 0, sizeof(bmi->bmiHeader));
	bmi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bmi->bmiHeader.biWidth = width;
	bmi->bmiHeader.biHeight = height;
	bmi->bmiHeader.biPlanes = 1;
	bmi->bmiHeader.biBitCount = 32;
	bmi->bmiHeader.biCompression = BI_RGB;
	GetDIBits(plot_hdc, membm, 0, height, bmi->bmiColors, bmi,
			DIB_RGB_COLORS);

	px = bmi->bmiColors;
	n = width * height;
	for (i = 0; i < n; i++) {
		int v;

		/* v / 255, rounded: (v + 128 + ((v + 128) >> 8)) >> 8 */
		v = px[i].rgbRed * keep + r + 128;
		px[i].rgbRed = (BYTE)((v + (v >> 8)) >> 8);
		v = px[i].rgbGreen * keep + g + 128;
		px[i].rgbGreen = (BYTE)((v + (v >> 8)) >> 8);
		v = px[i].rgbBlue * keep + b + 128;
		px[i].rgbBlue = (BYTE)((v + (v >> 8)) >> 8);
	}

	SetDIBitsToDevice(plot_hdc, x0, y0, width, height, 0, 0, 0, height,
			bmi->bmiColors, bmi, DIB_RGB_COLORS);

	free(bmi);
	DeleteObject(membm);
	DeleteDC(memdc);
	return NSERROR_OK;
}


/**
 * Internal bitmap plotting
 *
 * \param bitmap The bitmap to plot
 * \param x x coordinate to plot at
 * \param y y coordinate to plot at
 * \param width The width to plot the bitmap into
 * \param height The height to plot the bitmap into
 * \return NSERROR_OK on success else appropriate error code.
 */
static nserror
plot_bitmap(struct bitmap *bitmap, int x, int y, int width, int height)
{
	HRGN clipregion;
	nserror res = NSERROR_OK;

	/* Bail early if we can */
	if ((x >= plot_clip.right) ||
	    ((x + width) < plot_clip.left) ||
	    (y >= plot_clip.bottom) ||
	    ((y + height) < plot_clip.top)) {
		/* Image completely outside clip region */
		return NSERROR_OK;
	}

	/* ensure the plot HDC is set */
	if (plot_hdc == NULL) {
		NSLOG(netsurf, INFO, ("HDC not set on call to plotters"));
		return NSERROR_INVALID;
	}

	clipregion = CreateRectRgnIndirect(&plot_clip);
	if (clipregion == NULL) {
		return NSERROR_INVALID;
	}

	SelectClipRgn(plot_hdc, clipregion);

	if (bitmap->opaque) {
		int bltres;
		/* opaque bitmap */
		if ((bitmap->width == width) &&
		    (bitmap->height == height)) {
			/* unscaled */
			bltres = SetDIBitsToDevice(plot_hdc,
						   x, y,
						   width, height,
						   0, 0,
						   0,
						   height,
						   bitmap->pixdata,
						   (BITMAPINFO *)bitmap->pbmi,
						   DIB_RGB_COLORS);
		} else {
			/* scaled */
			SetStretchBltMode(plot_hdc, COLORONCOLOR);
			bltres = StretchDIBits(plot_hdc,
					       x, y,
					       width, height,
					       0, 0,
					       bitmap->width, bitmap->height,
					       bitmap->pixdata,
					       (BITMAPINFO *)bitmap->pbmi,
					       DIB_RGB_COLORS,
					       SRCCOPY);


		}
		/* check to see if GDI operation failed */
		if (bltres == 0) {
			res = NSERROR_INVALID;
		}
		NSLOG(plot, DEEPDEBUG, ("bltres = %d", bltres));
	} else {
		/* Bitmap with alpha.*/
		res = plot_alpha_bitmap(plot_hdc, bitmap, x, y, width, height);
	}

	DeleteObject(clipregion);

	return res;
}


/**
 * \brief Sets a clip rectangle for subsequent plot operations.
 *
 * \param ctx The current redraw context.
 * \param clip The rectangle to limit all subsequent plot
 *              operations within.
 * \return NSERROR_OK on success else error code.
 */
static nserror clip(const struct redraw_context *ctx, const struct rect *clip)
{
	NSLOG(plot, DEEPDEBUG, ("clip %d,%d to %d,%d", clip->x0, clip->y0, clip->x1, clip->y1));

	plot_clip.left = clip->x0;
	plot_clip.top = clip->y0;
	/* Core's x1/y1 are already exclusive, as GDI's are (the GTK
	 * frontend clips to x1 - x0). Upstream's +1 here widened every
	 * clip by a pixel, showing a column of the next background tile:
	 * netsurf-browser.org's download box corners had slivers. */
	plot_clip.right = clip->x1;
	plot_clip.bottom = clip->y1;

	return NSERROR_OK;
}


/**
 * A geometric pen one pixel wide (legacy-Windows port).
 *
 * Made with ExtCreatePen, as rectangle() does: CreatePen is not documented
 * for PS_GEOMETRIC, and NT on PowerPC drew arcs, discs and polygons from
 * such pens wrongly or not at all (the media controls' icons).
 *
 * \param style PS_SOLID or PS_NULL
 * \param col its colour
 * \return the pen, or NULL
 */
static HPEN plot_geo_pen(DWORD style, COLORREF col)
{
	LOGBRUSH lb;

	lb.lbStyle = BS_SOLID;
	lb.lbColor = col;
	lb.lbHatch = 0;
	return ExtCreatePen(PS_GEOMETRIC | style, 1, &lb, 0, NULL);
}


/**
 * Plots an arc
 *
 * plot an arc segment around (x,y), anticlockwise from angle1
 *  to angle2. Angles are measured anticlockwise from
 *  horizontal, in degrees.
 *
 * \param ctx The current redraw context.
 * \param style Style controlling the arc plot.
 * \param x The x coordinate of the arc.
 * \param y The y coordinate of the arc.
 * \param radius The radius of the arc.
 * \param angle1 The start angle of the arc.
 * \param angle2 The finish angle of the arc.
 * \return NSERROR_OK on success else error code.
 */
static nserror
arc(const struct redraw_context *ctx,
    const plot_style_t *style,
    int x, int y,
    int radius, int angle1, int angle2)
{
	double a1, a2, b1, b2; /* C89: declared first */
	HPEN pen;
	int q1, q2;
	HGDIOBJ penbak;
	COLORREF col;
	HRGN clipregion;
	NSLOG(plot, DEEPDEBUG, ("arc centre %d,%d radius %d from %d to %d", x, y, radius,
		 angle1, angle2));

	/* ensure the plot HDC is set */
	if (plot_hdc == NULL) {
		NSLOG(netsurf, INFO, ("HDC not set on call to plotters"));
		return NSERROR_INVALID;
	}

	clipregion = CreateRectRgnIndirect(&plot_clip);
	if (clipregion == NULL) {
		return NSERROR_INVALID;
	}

	col = (DWORD)(style->stroke_colour & 0x00FFFFFF);
	pen = plot_geo_pen(PS_SOLID, col);
	if (pen == NULL) {
		DeleteObject(clipregion);
		return NSERROR_INVALID;
	}
	penbak = SelectObject(plot_hdc, (HGDIOBJ) pen);
	if (penbak == NULL) {
		DeleteObject(clipregion);
		DeleteObject(pen);
		return NSERROR_INVALID;
	}

	
	a1 = 1.0; a2 = 1.0; b1 = 1.0; b2 = 1.0;
	q1 = (int) ((angle1 + 45) / 90) - 45;
	q2 = (int) ((angle2 + 45) / 90) - 45;
	while (q1 > 4)
		q1 -= 4;
	while (q2 > 4)
		q2 -= 4;
	while (q1 <= 0)
		q1 += 4;
	while (q2 <= 0)
		q2 += 4;
	angle1 = ((angle1 + 45) % 90) - 45;
	angle2 = ((angle2 + 45) % 90) - 45;

	switch(q1) {
	case 1:
		a1 = 1.0;
		b1 = -tan((M_PI / 180) * angle1);
		break;
	case 2:
		b1 = -1.0;
		a1 = -tan((M_PI / 180) * angle1);
		break;
	case 3:
		a1 = -1.0;
		b1 = tan((M_PI / 180) * angle1);
		break;
	case 4:
		b1 = 1.0;
		a1 = tan((M_PI / 180) * angle1);
		break;
	}

	switch(q2) {
	case 1:
		a2 = 1.0;
		b2 = -tan((M_PI / 180) * angle2);
		break;
	case 2:
		b2 = -1.0;
		a2 = -tan((M_PI / 180) * angle2);
		break;
	case 3:
		a2 = -1.0;
		b2 = tan((M_PI / 180) * angle2);
		break;
	case 4:
		b2 = 1.0;
		a2 = tan((M_PI / 180) * angle2);
		break;
	}

	SelectClipRgn(plot_hdc, clipregion);

	Arc(plot_hdc, x - radius, y - radius, x + radius, y + radius,
	    x + (int)(a1 * radius), y + (int)(b1 * radius),
	    x + (int)(a2 * radius), y + (int)(b2 * radius));

	SelectClipRgn(plot_hdc, NULL);
	pen = SelectObject(plot_hdc, penbak);
	DeleteObject(clipregion);
	DeleteObject(pen);

	return NSERROR_OK;
}


/**
 * Plots a circle
 *
 * Plot a circle centered on (x,y), which is optionally filled.
 *
 * \param ctx The current redraw context.
 * \param style Style controlling the circle plot.
 * \param x x coordinate of circle centre.
 * \param y y coordinate of circle centre.
 * \param radius circle radius.
 * \return NSERROR_OK on success else error code.
 */
static nserror
disc(const struct redraw_context *ctx,
     const plot_style_t *style,
     int x, int y, int radius)
{
	HPEN pen;
	HGDIOBJ brushbak;
	HBRUSH brush;
	HGDIOBJ penbak;
	COLORREF col;
	HRGN clipregion;
	NSLOG(plot, DEEPDEBUG, ("disc at %d,%d radius %d", x, y, radius));

	/* ensure the plot HDC is set */
	if (plot_hdc == NULL) {
		NSLOG(netsurf, INFO, ("HDC not set on call to plotters"));
		return NSERROR_INVALID;
	}

	clipregion = CreateRectRgnIndirect(&plot_clip);
	if (clipregion == NULL) {
		return NSERROR_INVALID;
	}

	col = (DWORD)((style->fill_colour | style->stroke_colour)
			       & 0x00FFFFFF);
	pen = plot_geo_pen(PS_SOLID, col);
	if (pen == NULL) {
		DeleteObject(clipregion);
		return NSERROR_INVALID;
	}
	penbak = SelectObject(plot_hdc, (HGDIOBJ) pen);
	if (penbak == NULL) {
		DeleteObject(clipregion);
		DeleteObject(pen);
		return NSERROR_INVALID;
	}
	brush = CreateSolidBrush(col);
	if (brush == NULL) {
		DeleteObject(clipregion);
		SelectObject(plot_hdc, penbak);
		DeleteObject(pen);
		return NSERROR_INVALID;
	}
	brushbak = SelectObject(plot_hdc, (HGDIOBJ) brush);
	if (brushbak == NULL) {
		DeleteObject(clipregion);
		SelectObject(plot_hdc, penbak);
		DeleteObject(pen);
		DeleteObject(brush);
		return NSERROR_INVALID;
	}

	SelectClipRgn(plot_hdc, clipregion);

	if (style->fill_type == PLOT_OP_TYPE_NONE) {
		Arc(plot_hdc, x - radius, y - radius, x + radius, y + radius,
		    x - radius, y - radius,
		    x - radius, y - radius);
	} else {
		Ellipse(plot_hdc, x - radius, y - radius, x + radius, y + radius);
	}

	SelectClipRgn(plot_hdc, NULL);
	pen = SelectObject(plot_hdc, penbak);
	brush = SelectObject(plot_hdc, brushbak);
	DeleteObject(clipregion);
	DeleteObject(pen);
	DeleteObject(brush);

	return NSERROR_OK;
}


/**
 * Plots a line
 *
 * plot a line from (x0,y0) to (x1,y1). Coordinates are at
 *  centre of line width/thickness.
 *
 * \param ctx The current redraw context.
 * \param style Style controlling the line plot.
 * \param line A rectangle defining the line to be drawn
 * \return NSERROR_OK on success else error code.
 */
static nserror
line(const struct redraw_context *ctx,
     const plot_style_t *style,
     const struct rect *line)
{
	HPEN pen;
	LOGBRUSH lb; /* C89: set by assignment */
	DWORD penstyle;
	HGDIOBJ bak;
	COLORREF col;
	HRGN clipregion;
	NSLOG(plot, DEEPDEBUG, ("from %d,%d to %d,%d",
	      line->x0, line->y0, line->x1, line->y1));

	/* ensure the plot HDC is set */
	if (plot_hdc == NULL) {
		NSLOG(netsurf, INFO, ("HDC not set on call to plotters"));
		return NSERROR_INVALID;
	}

	clipregion = CreateRectRgnIndirect(&plot_clip);
	if (clipregion == NULL) {
		return NSERROR_INVALID;
	}

	col = (DWORD)(style->stroke_colour & 0x00FFFFFF);
	/* windows 0x00bbggrr */
	penstyle = PS_GEOMETRIC |
		((style->stroke_type == PLOT_OP_TYPE_DOT) ? PS_DOT :
		 (style->stroke_type == PLOT_OP_TYPE_DASH) ? PS_DASH:
		 0);
	lb.lbStyle = BS_SOLID; lb.lbColor = col; lb.lbHatch = 0;
	pen = ExtCreatePen(penstyle,
			plot_style_fixed_to_int(style->stroke_width),
			&lb, 0, NULL);
	if (pen == NULL) {
		DeleteObject(clipregion);
		return NSERROR_INVALID;
	}
	bak = SelectObject(plot_hdc, (HGDIOBJ) pen);
	if (bak == NULL) {
		DeleteObject(pen);
		DeleteObject(clipregion);
		return NSERROR_INVALID;
	}

	SelectClipRgn(plot_hdc, clipregion);

	MoveToEx(plot_hdc, line->x0, line->y0, (LPPOINT) NULL);

	LineTo(plot_hdc, line->x1, line->y1);

	SelectClipRgn(plot_hdc, NULL);
	pen = SelectObject(plot_hdc, bak);

	DeleteObject(pen);
	DeleteObject(clipregion);

	return NSERROR_OK;
}


/**
 * Plots a rectangle.
 *
 * The rectangle can be filled an outline or both controlled
 *  by the plot style The line can be solid, dotted or
 *  dashed. Top left corner at (x0,y0) and rectangle has given
 *  width and height.
 *
 * \param ctx The current redraw context.
 * \param style Style controlling the rectangle plot.
 * \param rect A rectangle defining the line to be drawn
 * \return NSERROR_OK on success else error code.
 */
static nserror
rectangle(const struct redraw_context *ctx,
	  const plot_style_t *style,
	  const struct rect *rect)
{
	LOGBRUSH lb, lb1; /* C89: set by assignment */
	DWORD penstyle;
	HGDIOBJ brushbak;
	HBRUSH brush;
	HGDIOBJ penbak;
	HPEN pen;
	COLORREF pencol;
	HRGN clipregion;
	bool alpha_fill;
	NSLOG(plot, DEEPDEBUG, ("rectangle from %d,%d to %d,%d",
		 rect->x0, rect->y0, rect->x1, rect->y1));

	/* ensure the plot HDC is set */
	if (plot_hdc == NULL) {
		NSLOG(netsurf, INFO, ("HDC not set on call to plotters"));
		return NSERROR_INVALID;
	}

	clipregion = CreateRectRgnIndirect(&plot_clip);
	if (clipregion == NULL) {
		return NSERROR_INVALID;
	}

	pencol = (DWORD)(style->stroke_colour & 0x00FFFFFF);
	penstyle = PS_GEOMETRIC |
		(style->stroke_type == PLOT_OP_TYPE_DOT ? PS_DOT :
		 (style->stroke_type == PLOT_OP_TYPE_DASH ? PS_DASH :
		  (style->stroke_type == PLOT_OP_TYPE_NONE ? PS_NULL :
		   0)));
	lb.lbStyle = BS_SOLID; lb.lbColor = pencol; lb.lbHatch = 0;
	lb1.lbStyle = BS_SOLID;
	lb1.lbColor = (DWORD)(style->fill_colour & 0x00FFFFFF);
	lb1.lbHatch = 0;
	/* The top byte is transparency; GDI would take it as a palette
	 * flag and paint black.  A part transparent fill is blended after. */
	alpha_fill = style->fill_type != PLOT_OP_TYPE_NONE &&
			(style->fill_colour & 0xff000000) != 0;
	if (style->fill_type == PLOT_OP_TYPE_NONE || alpha_fill)
		lb1.lbStyle = BS_HOLLOW;

	pen = ExtCreatePen(penstyle,
			plot_style_fixed_to_int(style->stroke_width),
			&lb, 0, NULL);
	if (pen == NULL) {
		return NSERROR_INVALID;
	}
	penbak = SelectObject(plot_hdc, (HGDIOBJ) pen);
	if (penbak == NULL) {
		DeleteObject(pen);
		return NSERROR_INVALID;
	}
	brush = CreateBrushIndirect(&lb1);
	if (brush  == NULL) {
		SelectObject(plot_hdc, penbak);
		DeleteObject(pen);
		return NSERROR_INVALID;
	}
	brushbak = SelectObject(plot_hdc, (HGDIOBJ) brush);
	if (brushbak == NULL) {
		SelectObject(plot_hdc, penbak);
		DeleteObject(pen);
		DeleteObject(brush);
		return NSERROR_INVALID;
	}

	SelectClipRgn(plot_hdc, clipregion);

	/* windows GDI call coordinates are inclusive */
	if (alpha_fill)
		plot_alpha_fill(style->fill_colour, rect->x0, rect->y0,
				rect->x1 + 1, rect->y1 + 1);
	Rectangle(plot_hdc, rect->x0, rect->y0, rect->x1 + 1, rect->y1 + 1);

	pen = SelectObject(plot_hdc, penbak);
	brush = SelectObject(plot_hdc, brushbak);
	SelectClipRgn(plot_hdc, NULL);
	DeleteObject(pen);
	DeleteObject(brush);
	DeleteObject(clipregion);

	return NSERROR_OK;
}


/**
 * Plot a polygon
 *
 * Plots a filled polygon with straight lines between
 * points. The lines around the edge of the ploygon are not
 * plotted. The polygon is filled with the non-zero winding
 * rule.
 *
 * \param ctx The current redraw context.
 * \param style Style controlling the polygon plot.
 * \param p verticies of polygon
 * \param n number of verticies.
 * \return NSERROR_OK on success else error code.
 */
static nserror
polygon(const struct redraw_context *ctx,
	const plot_style_t *style,
	const int *p,
	unsigned int n)
{
	HRGN clipregion;
	unsigned int i;
	POINT *points;
	HPEN pen;
	COLORREF brushcol;
	HBRUSH brushbak;
	HBRUSH brush;
	HPEN penbak;
	COLORREF pencol;
	NSLOG(plot, DEEPDEBUG, ("polygon %d points", n));

	/* ensure the plot HDC is set */
	if (plot_hdc == NULL) {
		NSLOG(netsurf, INFO, ("HDC not set on call to plotters"));
		return NSERROR_INVALID;
	}

	 /* C89: heap, not a variable-length array */
	
	clipregion = CreateRectRgnIndirect(&plot_clip);
	if (clipregion == NULL) {
		return NSERROR_INVALID;
	}

	pencol = (DWORD)(style->fill_colour & 0x00FFFFFF);
	brushcol = (DWORD)(style->fill_colour & 0x00FFFFFF);
	pen = plot_geo_pen(PS_NULL, pencol);
	if (pen == NULL) {
		DeleteObject(clipregion);
		return NSERROR_INVALID;
	}
	penbak = SelectObject(plot_hdc, pen);
	if (penbak == NULL) {
		DeleteObject(clipregion);
		DeleteObject(pen);
		return NSERROR_INVALID;
	}
	brush = CreateSolidBrush(brushcol);
	if (brush == NULL) {
		DeleteObject(clipregion);
		SelectObject(plot_hdc, penbak);
		DeleteObject(pen);
		return NSERROR_INVALID;
	}
	brushbak = SelectObject(plot_hdc, brush);
	if (brushbak == NULL) {
		DeleteObject(clipregion);
		SelectObject(plot_hdc, penbak);
		DeleteObject(pen);
		DeleteObject(brush);
		return NSERROR_INVALID;
	}
	SetPolyFillMode(plot_hdc, WINDING);
	points = malloc(sizeof(POINT) * (n > 0 ? n : 1));
	for (i = 0; points != NULL && i < n; i++) {
		points[i].x = (long) p[2 * i];
		points[i].y = (long) p[2 * i + 1];

		NSLOG(plot, DEEPDEBUG, ("%ld,%ld ", points[i].x, points[i].y));
	}

	SelectClipRgn(plot_hdc, clipregion);

	if (n >= 2 && points != NULL) {
		Polygon(plot_hdc, points, n);
	}
	free(points);

	SelectClipRgn(plot_hdc, NULL);

	pen = SelectObject(plot_hdc, penbak);
	brush = SelectObject(plot_hdc, brushbak);
	DeleteObject(clipregion);
	DeleteObject(pen);
	DeleteObject(brush);

	return NSERROR_OK;
}


/**
 * Plots a path.
 *
 * Path plot consisting of cubic Bezier curves. Line and fill colour is
 *  controlled by the plot style.
 *
 * \param ctx The current redraw context.
 * \param pstyle Style controlling the path plot.
 * \param p elements of path
 * \param n nunber of elements on path
 * \param transform A transform to apply to the path.
 * \return NSERROR_OK on success else error code.
 */
static nserror
path(const struct redraw_context *ctx,
     const plot_style_t *pstyle,
     const float *p,
     unsigned int n,
     const float transform[6])
{
	/*
	 * Legacy-Windows port: implemented (upstream's win32 frontend left
	 * it a stub, so SVG images drew nothing). GDI paths, there on NT 3.51
	 * and Windows 95, take the points after the transform has been
	 * applied here; coordinates are clamped to 16 bits for Windows 9x's
	 * GDI. Fill uses the nonzero (winding) rule, SVG's default, or
	 * evenodd (ALTERNATE) when the shape asks.
	 */
	HRGN clipregion;
	HPEN pen;
	HPEN penbak;
	HBRUSH brush;
	HBRUSH brushbak;
	POINT pt[3];
	unsigned int i;
	int k;
	int width;
	bool fill = (pstyle->fill_colour != NS_TRANSPARENT);
	bool stroke = (pstyle->stroke_colour != NS_TRANSPARENT);

	if (n == 0 || (!fill && !stroke)) {
		return NSERROR_OK;
	}
	if (plot_hdc == NULL) {
		NSLOG(netsurf, INFO, ("HDC not set on call to plotters"));
		return NSERROR_INVALID;
	}
	if (p[0] != PLOTTER_PATH_MOVE) {
		NSLOG(netsurf, INFO, ("Path does not start with move"));
		return NSERROR_INVALID;
	}

	clipregion = CreateRectRgnIndirect(&plot_clip);
	if (clipregion == NULL) {
		return NSERROR_INVALID;
	}

	if (stroke) {
		width = plot_style_fixed_to_int(pstyle->stroke_width);
		if (width < 1) {
			width = 1;
		}
		pen = CreatePen(PS_SOLID, width,
				(DWORD)(pstyle->stroke_colour & 0x00FFFFFF));
	} else {
		pen = CreatePen(PS_NULL, 1, 0);
	}
	if (pen == NULL) {
		DeleteObject(clipregion);
		return NSERROR_INVALID;
	}
	if (fill) {
		brush = CreateSolidBrush(
				(DWORD)(pstyle->fill_colour & 0x00FFFFFF));
	} else {
		brush = (HBRUSH)GetStockObject(NULL_BRUSH);
	}
	if (brush == NULL) {
		DeleteObject(pen);
		DeleteObject(clipregion);
		return NSERROR_INVALID;
	}
	penbak = SelectObject(plot_hdc, pen);
	brushbak = SelectObject(plot_hdc, brush);
	SetPolyFillMode(plot_hdc,
			pstyle->fill_evenodd ? ALTERNATE : WINDING);
	SelectClipRgn(plot_hdc, clipregion);

	BeginPath(plot_hdc);
	for (i = 0; i < n; ) {
		int count;

		if (p[i] == PLOTTER_PATH_CLOSE) {
			CloseFigure(plot_hdc);
			i++;
			continue;
		}
		if (p[i] == PLOTTER_PATH_MOVE || p[i] == PLOTTER_PATH_LINE) {
			count = 1;
		} else if (p[i] == PLOTTER_PATH_BEZIER) {
			count = 3;
		} else {
			NSLOG(netsurf, INFO, ("bad path command %f", p[i]));
			break;
		}
		if (i + 1 + 2 * count > n) {
			break; /* truncated */
		}
		for (k = 0; k < count; k++) {
			float x = p[i + 1 + 2 * k];
			float y = p[i + 2 + 2 * k];
			float tx = transform[0] * x + transform[2] * y +
					transform[4];
			float ty = transform[1] * x + transform[3] * y +
					transform[5];

			if (tx > 32767.0f) tx = 32767.0f;
			if (tx < -32767.0f) tx = -32767.0f;
			if (ty > 32767.0f) ty = 32767.0f;
			if (ty < -32767.0f) ty = -32767.0f;
			pt[k].x = (long)(tx < 0 ? tx - 0.5f : tx + 0.5f);
			pt[k].y = (long)(ty < 0 ? ty - 0.5f : ty + 0.5f);
		}
		if (p[i] == PLOTTER_PATH_MOVE) {
			MoveToEx(plot_hdc, pt[0].x, pt[0].y, NULL);
		} else if (p[i] == PLOTTER_PATH_LINE) {
			LineTo(plot_hdc, pt[0].x, pt[0].y);
		} else {
			PolyBezierTo(plot_hdc, pt, 3);
		}
		i += 1 + 2 * count;
	}
	EndPath(plot_hdc);

	if (fill && stroke) {
		StrokeAndFillPath(plot_hdc);
	} else if (fill) {
		FillPath(plot_hdc);
	} else {
		StrokePath(plot_hdc);
	}

	SelectClipRgn(plot_hdc, NULL);
	SelectObject(plot_hdc, brushbak);
	SelectObject(plot_hdc, penbak);
	if (fill) {
		DeleteObject(brush);
	}
	DeleteObject(pen);
	DeleteObject(clipregion);

	return NSERROR_OK;
}


/**
 * Plot a bitmap
 *
 * Tiled plot of a bitmap image. (x,y) gives the top left
 * coordinate of an explicitly placed tile. From this tile the
 * image can repeat in all four directions -- up, down, left
 * and right -- to the extents given by the current clip
 * rectangle.
 *
 * The bitmap_flags say whether to tile in the x and y
 * directions. If not tiling in x or y directions, the single
 * image is plotted. The width and height give the dimensions
 * the image is to be scaled to.
 *
 * \param ctx The current redraw context.
 * \param bitmap The bitmap to plot
 * \param x The x coordinate to plot the bitmap
 * \param y The y coordiante to plot the bitmap
 * \param width The width of area to plot the bitmap into
 * \param height The height of area to plot the bitmap into
 * \param bg the background colour to alpha blend into
 * \param flags the flags controlling the type of plot operation
 * \return NSERROR_OK on success else error code.
 */
static nserror
bitmap(const struct redraw_context *ctx,
       struct bitmap *bitmap,
       int x, int y,
       int width,
       int height,
       colour bg,
       bitmap_flags_t flags)
{
	int xf,yf;
	bool repeat_x = ((flags & BITMAPF_REPEAT_X) != 0);
	bool repeat_y = ((flags & BITMAPF_REPEAT_Y) != 0);

	/* Bail early if we can */

	NSLOG(plot, DEEPDEBUG, ("Plotting %p at %d,%d by %d,%d",bitmap, x,y,width,height));

	if (bitmap == NULL) {
		NSLOG(netsurf, INFO, ("Passed null bitmap!"));
		return NSERROR_OK;
	}

	/* check if nothing to plot */
	if (width == 0 || height == 0)
		return NSERROR_OK;

	/* x and y define coordinate of top left of of the initial explicitly
	 * placed tile. The width and height are the image scaling and the
	 * bounding box defines the extent of the repeat (which may go in all
	 * four directions from the initial tile).
	 */

	if (!(repeat_x || repeat_y)) {
		/* Not repeating at all, so just plot it */
		if ((bitmap->width == 1) && (bitmap->height == 1)) {
			if ((*(bitmap->pixdata + 3) & 0xff) == 0) {
				return NSERROR_OK;
			}
			return plot_block((*(COLORREF *)bitmap->pixdata) & 0xffffff,
					  x,
					  y,
					  x + width,
					  y + height);

		} else {
			return plot_bitmap(bitmap, x, y, width, height);
		}
	}

	/* Optimise tiled plots of 1x1 bitmaps by replacing with a flat fill
	 * of the area.  Can only be done when image is fully opaque. */
	if ((bitmap->width == 1) && (bitmap->height == 1)) {
		if ((*(COLORREF *)bitmap->pixdata & 0xff000000) != 0) {
			return plot_block((*(COLORREF *)bitmap->pixdata) & 0xffffff,
					  plot_clip.left,
					  plot_clip.top,
					  plot_clip.right,
					  plot_clip.bottom);
		}
	}

	/* Optimise tiled plots of bitmaps scaled to 1x1 by replacing with
	 * a flat fill of the area.  Can only be done when image is fully
	 * opaque.
	 */
	if ((width == 1) && (height == 1)) {
		if (bitmap->opaque) {
			/** TODO: Currently using top left pixel. Maybe centre
			 *        pixel or average value would be better. */
			return plot_block((*(COLORREF *)bitmap->pixdata) & 0xffffff,
					  plot_clip.left,
					  plot_clip.top,
					  plot_clip.right,
					  plot_clip.bottom);
		}
	}

	NSLOG(plot, DEEPDEBUG, ("Tiled plotting %d,%d by %d,%d", x, y, width, height));
	NSLOG(plot, DEEPDEBUG, ("clipped %ld,%ld to %ld,%ld",
		 plot_clip.left, plot_clip.top,
		 plot_clip.right, plot_clip.bottom));

	/* get left most tile position */
	if (repeat_x) {
		for (; x > plot_clip.left; x -= width);
	}

	/* get top most tile position */
	if (repeat_y) {
		for (; y > plot_clip.top; y -= height);
	}

	NSLOG(plot, DEEPDEBUG, ("repeat from %d,%d to %ld,%ld",
		 x, y, plot_clip.right, plot_clip.bottom));

	/* tile down and across to extents */
	for (xf = x; xf < plot_clip.right; xf += width) {
		for (yf = y; yf < plot_clip.bottom; yf += height) {

			plot_bitmap(bitmap, xf, yf, width, height);
			if (!repeat_y)
				break;
		}
		if (!repeat_x)
			break;
	}
	return NSERROR_OK;
}


/**
 * Text plotting.
 *
 * \param ctx The current redraw context.
 * \param fstyle plot style for this text
 * \param x x coordinate
 * \param y y coordinate
 * \param text UTF-8 string to plot
 * \param length length of string, in bytes
 * \return NSERROR_OK on success else error code.
 */
static nserror
text(const struct redraw_context *ctx,
     const struct plot_font_style *fstyle,
     int x,
     int y,
     const char *text,
     size_t length)
{
	HFONT fontbak, font; /* C89: declared first */
	SIZE s;
	LPWSTR wstring;
	int wlen;
	HRGN clipregion;
	NSLOG(plot, DEEPDEBUG, ("words %s at %d,%d", text, x, y));

	/* ensure the plot HDC is set */
	if (plot_hdc == NULL) {
		NSLOG(netsurf, INFO, ("HDC not set on call to plotters"));
		return NSERROR_INVALID;
	}

	/* font-size 0 draws nothing (GDI would take height 0 as its
	 * default size) */
	if (fstyle->size <= 0)
		return NSERROR_OK;

	clipregion = CreateRectRgnIndirect(&plot_clip);
	if (clipregion == NULL) {
		return NSERROR_INVALID;
	}

	font = get_font(fstyle);
	if (font == NULL) {
		NSLOG(netsurf, INFO, ("text: no font (size %d weight %d)",
				(int)fstyle->size, (int)fstyle->weight));
		DeleteObject(clipregion);
		return NSERROR_INVALID;
	}
	
	
	
	fontbak = (HFONT) SelectObject(plot_hdc, font);
	GetTextExtentPoint(plot_hdc, text, length, &s);

	SelectClipRgn(plot_hdc, clipregion);

	SetTextAlign(plot_hdc, TA_BASELINE | TA_LEFT);
	if ((fstyle->background & 0xFF000000) != 0x01000000) {
		/* 100% alpha */
		SetBkColor(plot_hdc, (DWORD) (fstyle->background & 0x00FFFFFF));
	}
	SetBkMode(plot_hdc, TRANSPARENT);
	SetTextColor(plot_hdc, (DWORD) (fstyle->foreground & 0x00FFFFFF));

	wstring = nsws_utf8_to_wide_dup(text, (int)length, &wlen);
	if (wstring != NULL) {
		/* legacy-Windows port: CSS letter- and word-spacing
		 * (plot_style.h); GDI has both, on Windows 9x too */
		int ls = FONTF_LETTER_SPACING(fstyle->flags);
		int ws = FONTF_WORD_SPACING(fstyle->flags);
		int breaks = 0, i;

		if (ws != 0)
			for (i = 0; i < wlen; i++)
				if (wstring[i] == L' ')
					breaks++;
		if (ls != 0)
			SetTextCharacterExtra(plot_hdc, ls);
		if (ws != 0 && breaks > 0)
			SetTextJustification(plot_hdc, ws * breaks, breaks);
		TextOutW(plot_hdc, x, y, wstring, wlen);
		if (ls != 0)
			SetTextCharacterExtra(plot_hdc, 0);
		if (ws != 0 && breaks > 0)
			SetTextJustification(plot_hdc, 0, 0);
		free(wstring);
	}

	/* Legacy-Windows port: the failure path used to return here with
	 * the clip region and font still selected, clipping away all later
	 * painting; now it always restores both */
	SelectClipRgn(plot_hdc, NULL);
	font = SelectObject(plot_hdc, fontbak);
	DeleteObject(clipregion);
	DeleteObject(font);

	return NSERROR_OK;
}


/**
 * win32 API plot operation table
 */
/*
 * legacy-Windows port: offscreen layers (plotters.h), for CSS transforms
 * that GDI can't draw on Windows 9x (no world transforms there) and for
 * filters.  A layer is a 32-bit DIB section filled with a key colour (the
 * background behind the box); what is still the key at the end is
 * transparent.  layer_end turns that into alpha, applies the colour
 * matrix and blur, and composites the layer onto the previous target
 * through the matrix, sampling bilinearly, by reading the destination
 * back into a DIB and writing it out again.  Only for display DCs (not a
 * printer's, which can't be read back).
 */
#define LAYER_DEPTH 4

static struct win_layer {
	HDC dc;
	HBITMAP bm;
	HGDIOBJ old;
	DWORD *px;
	int w, h;
	DWORD key;
	HDC prev_hdc;
	RECT prev_clip;
} layers[LAYER_DEPTH];
static int layer_count;

/** A top-down 32-bit DIB section and a DC with it selected */
static bool layer_dib(HDC like, int w, int h, HDC *dc, HBITMAP *bm,
		HGDIOBJ *old, DWORD **px)
{
	BITMAPINFO bmi;

	memset(&bmi, 0, sizeof(bmi));
	bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bmi.bmiHeader.biWidth = w;
	bmi.bmiHeader.biHeight = -h;
	bmi.bmiHeader.biPlanes = 1;
	bmi.bmiHeader.biBitCount = 32;
	bmi.bmiHeader.biCompression = BI_RGB;
	*bm = CreateDIBSection(like, &bmi, DIB_RGB_COLORS, (void **) px,
			NULL, 0);
	if (*bm == NULL || *px == NULL)
		return false;
	*dc = CreateCompatibleDC(like);
	if (*dc == NULL) {
		DeleteObject(*bm);
		return false;
	}
	*old = SelectObject(*dc, *bm);
	return true;
}

static void layer_dib_free(HDC dc, HBITMAP bm, HGDIOBJ old)
{
	SelectObject(dc, old);
	DeleteDC(dc);
	DeleteObject(bm);
}

static nserror
layer_begin(const struct redraw_context *ctx, int w, int h, colour key)
{
	struct win_layer *l;
	long i, n;

	if (layer_count >= LAYER_DEPTH || plot_hdc == NULL || w <= 0 ||
			h <= 0 || GetDeviceCaps(plot_hdc, TECHNOLOGY) !=
			DT_RASDISPLAY)
		return NSERROR_NOT_IMPLEMENTED;
	l = &layers[layer_count];
	if (!layer_dib(plot_hdc, w, h, &l->dc, &l->bm, &l->old, &l->px))
		return NSERROR_NOMEM;
	l->w = w;
	l->h = h;
	/* netsurf colours are 0xBBGGRR, DIB pixels 0xRRGGBB */
	l->key = ((key & 0xff) << 16) | (key & 0xff00) |
			((key >> 16) & 0xff);
	n = (long) w * h;
	for (i = 0; i < n; i++)
		l->px[i] = l->key;
	l->prev_hdc = plot_hdc;
	l->prev_clip = plot_clip;
	plot_hdc = l->dc;
	layer_count++;
	return NSERROR_OK;
}

/* Box blur, radius r, of premultiplied pixels, one line (n of them,
 * step apart) */
static void layer_blur_line(DWORD *p, int n, int step, int r, DWORD *tmp)
{
	long s[4];
	int i, k, d = 2 * r + 1;

	for (k = 0; k < 4; k++)
		s[k] = 0;
	for (i = 0; i < n; i++)
		tmp[i] = p[(long) i * step];
	for (i = 0; i < r && i < n; i++)
		for (k = 0; k < 4; k++)
			s[k] += (tmp[i] >> (k * 8)) & 0xff;
	for (i = 0; i < n; i++) {
		DWORD out = 0;
		if (i + r < n)
			for (k = 0; k < 4; k++)
				s[k] += (tmp[i + r] >> (k * 8)) & 0xff;
		if (i - r - 1 >= 0)
			for (k = 0; k < 4; k++)
				s[k] -= (tmp[i - r - 1] >> (k * 8)) & 0xff;
		for (k = 0; k < 4; k++)
			out |= (DWORD) (s[k] / d) << (k * 8);
		p[(long) i * step] = out;
	}
}

static nserror
layer_end(const struct redraw_context *ctx, const struct plot_layer *pl)
{
	struct win_layer *l;
	HDC ddc;
	HBITMAP dbm;
	HGDIOBJ dold;
	DWORD *dpx;
	float inv[6], det, fx0 = 1e9f, fy0 = 1e9f, fx1 = -1e9f, fy1 = -1e9f;
	int dx0, dy0, dx1, dy1, dw, dh, x, y, i;
	long n, k;
	long cm[12];
	int op;

	if (layer_count == 0)
		return NSERROR_INVALID;
	GdiFlush();
	l = &layers[--layer_count];
	plot_hdc = l->prev_hdc;
	plot_clip = l->prev_clip;

	/* alpha from the key; colour matrix (16.16) on what is left */
	n = (long) l->w * l->h;
	for (i = 0; i < 12; i++)
		cm[i] = (long) (pl->cm[i] * 65536.0f);
	for (k = 0; k < n; k++) {
		DWORD p = l->px[k] & 0xffffff;

		if (p == l->key) {
			l->px[k] = 0;
			continue;
		}
		if (pl->colour) {
			long r = (p >> 16) & 0xff, g = (p >> 8) & 0xff,
					b = p & 0xff, c[3];
			int j;

			for (j = 0; j < 3; j++) {
				c[j] = (cm[j * 4] * r + cm[j * 4 + 1] * g +
						cm[j * 4 + 2] * b) / 65536 +
						cm[j * 4 + 3] / 65536;
				if (c[j] < 0)
					c[j] = 0;
				else if (c[j] > 255)
					c[j] = 255;
			}
			p = (DWORD) ((c[0] << 16) | (c[1] << 8) | c[2]);
		}
		l->px[k] = p | 0xff000000;
	}

	/* blur: three box passes each way, about a gaussian */
	if (pl->blur > 0) {
		DWORD *tmp = malloc(sizeof(DWORD) *
				(l->w > l->h ? l->w : l->h));
		int pass;

		if (tmp != NULL) {
			for (pass = 0; pass < 3; pass++) {
				for (y = 0; y < l->h; y++)
					layer_blur_line(l->px + (long) y * l->w,
							l->w, 1, pl->blur, tmp);
				for (x = 0; x < l->w; x++)
					layer_blur_line(l->px + x, l->h, l->w,
							pl->blur, tmp);
			}
			free(tmp);
		}
	}

	/* where it lands, inside the clip */
	{
		float cx[4], cy[4];

		cx[0] = 0; cy[0] = 0;
		cx[1] = (float) l->w; cy[1] = 0;
		cx[2] = 0; cy[2] = (float) l->h;
		cx[3] = (float) l->w; cy[3] = (float) l->h;
		for (i = 0; i < 4; i++) {
			float tx = pl->m[0] * cx[i] + pl->m[2] * cy[i] +
					pl->m[4];
			float ty = pl->m[1] * cx[i] + pl->m[3] * cy[i] +
					pl->m[5];
			if (tx < fx0) fx0 = tx;
			if (ty < fy0) fy0 = ty;
			if (tx > fx1) fx1 = tx;
			if (ty > fy1) fy1 = ty;
		}
	}
	dx0 = (int) floor(fx0);
	dy0 = (int) floor(fy0);
	dx1 = (int) ceil(fx1);
	dy1 = (int) ceil(fy1);
	if (dx0 < pl->clip.x0) dx0 = pl->clip.x0;
	if (dy0 < pl->clip.y0) dy0 = pl->clip.y0;
	if (dx1 > pl->clip.x1) dx1 = pl->clip.x1;
	if (dy1 > pl->clip.y1) dy1 = pl->clip.y1;
	dw = dx1 - dx0;
	dh = dy1 - dy0;
	if (dw <= 0 || dh <= 0) {
		layer_dib_free(l->dc, l->bm, l->old);
		return NSERROR_OK;
	}

	det = pl->m[0] * pl->m[3] - pl->m[1] * pl->m[2];
	if ((det > -1e-6f && det < 1e-6f) ||
			!layer_dib(plot_hdc, dw, dh, &ddc, &dbm, &dold, &dpx)) {
		layer_dib_free(l->dc, l->bm, l->old);
		return NSERROR_OK;
	}
	inv[0] = pl->m[3] / det;
	inv[1] = -pl->m[1] / det;
	inv[2] = -pl->m[2] / det;
	inv[3] = pl->m[0] / det;
	inv[4] = -(inv[0] * pl->m[4] + inv[2] * pl->m[5]);
	inv[5] = -(inv[1] * pl->m[4] + inv[3] * pl->m[5]);
	op = (int) (pl->opacity * 256.0f + 0.5f);
	if (op > 256)
		op = 256;

	BitBlt(ddc, 0, 0, dw, dh, plot_hdc, dx0, dy0, SRCCOPY);
	GdiFlush();

	for (y = 0; y < dh; y++) {
		/* layer position of this row's first pixel centre, 16.16,
		 * less half a pixel for bilinear sampling */
		float px = dx0 + 0.5f, py = dy0 + y + 0.5f;
		long u = (long) ((inv[0] * px + inv[2] * py + inv[4] - 0.5f) *
				65536.0f);
		long v = (long) ((inv[1] * px + inv[3] * py + inv[5] - 0.5f) *
				65536.0f);
		long du = (long) (inv[0] * 65536.0f);
		long dv = (long) (inv[1] * 65536.0f);
		DWORD *drow = dpx + (long) y * dw;

		for (x = 0; x < dw; x++, u += du, v += dv) {
			long iu = u >> 16, iv = v >> 16;
			long fu = (u >> 8) & 0xff, fv = (v >> 8) & 0xff;
			DWORD s00, s10, s01, s11, d;
			long ch[4], w00, w10, w01, w11, sa;
			int c;

			if (iu < -1 || iv < -1 || iu >= l->w || iv >= l->h)
				continue;
			s00 = (iu >= 0 && iv >= 0) ?
					l->px[iv * l->w + iu] : 0;
			s10 = (iu + 1 < l->w && iv >= 0) ?
					l->px[iv * l->w + iu + 1] : 0;
			s01 = (iu >= 0 && iv + 1 < l->h) ?
					l->px[(iv + 1) * l->w + iu] : 0;
			s11 = (iu + 1 < l->w && iv + 1 < l->h) ?
					l->px[(iv + 1) * l->w + iu + 1] : 0;
			if ((s00 | s10 | s01 | s11) == 0)
				continue;
			w00 = (256 - fu) * (256 - fv);
			w10 = fu * (256 - fv);
			w01 = (256 - fu) * fv;
			w11 = fu * fv;
			for (c = 0; c < 4; c++) {
				int sh = c * 8;
				ch[c] = (((s00 >> sh) & 0xff) * w00 +
						((s10 >> sh) & 0xff) * w10 +
						((s01 >> sh) & 0xff) * w01 +
						((s11 >> sh) & 0xff) * w11) >> 16;
				ch[c] = (ch[c] * op) >> 8;
			}
			sa = ch[3];
			if (sa == 0)
				continue;
			d = drow[x];
			for (c = 0; c < 3; c++) {
				int sh = c * 8;
				long dc = (d >> sh) & 0xff;
				long o = ch[c] + (dc * (255 - sa) + 127) / 255;
				if (o > 255)
					o = 255;
				ch[c] = o;
			}
			drow[x] = (DWORD) ((ch[2] << 16) | (ch[1] << 8) |
					ch[0]);
		}
	}

	BitBlt(plot_hdc, dx0, dy0, dw, dh, ddc, 0, 0, SRCCOPY);
	layer_dib_free(ddc, dbm, dold);
	layer_dib_free(l->dc, l->bm, l->old);
	return NSERROR_OK;
}

const struct plotter_table win_plotters = {
	/* .clip = */ clip, /* .arc = */ arc,
	/* .disc = */ disc, /* .line = */ line,
	/* .rectangle = */ rectangle, /* .polygon = */ polygon,
	/* .path = */ path, /* .bitmap = */ bitmap,
	/* .text = */ text, /* .group_start = */ 0,
	/* .group_end = */ 0, /* .flush = */ 0,
	/* .option_knockout = */ true,
	/* .layer_begin = */ layer_begin, /* .layer_end = */ layer_end,


};
