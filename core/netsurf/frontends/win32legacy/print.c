/*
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
 * Print and print preview.
 *
 * Each page is drawn into a memory bitmap by the ordinary screen plotters, and
 * the bitmap goes to the printer or the preview window.  Plotting directly on
 * a printer DC won't do: plot.c's clip regions are in device units and its
 * transparent images read the DC back, which a printer can't do.  So print and
 * preview show the same thing, and text is printed at the bitmap's resolution
 * rather than the printer's.
 */

#include "win32legacy/compat.h" /* first: names newer than the SDK */
#include "utils/config.h"

#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <commdlg.h>
#include <libcss/fpmath.h>

#include "utils/errors.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "netsurf/browser_window.h"
#include "netsurf/content.h"
#include "netsurf/plotters.h"
#include "desktop/print.h"
#include "desktop/printer.h"
#include "desktop/save_pdf.h"
#include "desktop/font_haru.h"

#include "win32legacy/font.h"
#include "win32legacy/gui.h"
#include "win32legacy/plot.h"
#include "win32legacy/print.h"
#include "win32legacy/resourceid.h"
#include "win32legacy/window.h"

/* Resolution of the page bitmap when printing.  A4 is about 5 MB at this. */
#define PRINT_DPI 150
/* CSS pixels to the inch */
#define PAGE_CSS_DPI 96
/* Space added inside the printer's printable area, in inches */
#define PAGE_MARGIN 0.25f
/* The margin of a PDF, in points */
#define PDF_MARGIN 36
/* Paper to preview on when there is no printer: A4, in inches */
#define PAPER_W 8.27f
#define PAPER_H 11.69f

static HDC page_dc;
static HBITMAP page_bitmap;
static HBITMAP page_old;
static void *page_bits;
static BITMAPINFO page_info;
static int page_w, page_h;
static bool print_busy; /* a job has the page reformatted for paper */

/* -- the page bitmap ------------------------------------------------------ */

static void page_free(void)
{
	if (page_dc != NULL) {
		SelectObject(page_dc, page_old);
		DeleteObject(page_bitmap);
		DeleteDC(page_dc);
		page_dc = NULL;
	}
}

static bool page_create(int width, int height)
{
	HDC screen;

	memset(&page_info, 0, sizeof(page_info));
	page_info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	page_info.bmiHeader.biWidth = width;
	page_info.bmiHeader.biHeight = -height; /* top down */
	page_info.bmiHeader.biPlanes = 1;
	page_info.bmiHeader.biBitCount = 24;
	page_info.bmiHeader.biCompression = BI_RGB;

	screen = GetDC(NULL);
	page_dc = CreateCompatibleDC(screen);
	page_bitmap = CreateDIBSection(screen, &page_info, DIB_RGB_COLORS,
				       &page_bits, NULL, 0);
	ReleaseDC(NULL, screen);
	if (page_dc == NULL || page_bitmap == NULL) {
		if (page_dc != NULL) {
			DeleteDC(page_dc);
			page_dc = NULL;
		}
		if (page_bitmap != NULL) {
			DeleteObject(page_bitmap);
		}
		return false;
	}
	page_old = SelectObject(page_dc, page_bitmap);
	page_w = width;
	page_h = height;
	return true;
}

/* -- the core's printer interface ----------------------------------------- */

static bool page_print_begin(struct print_settings *settings)
{
	(void)settings;
	return true;
}

static bool page_next_page(void)
{
	PatBlt(page_dc, 0, 0, page_w, page_h, WHITENESS);
	plot_hdc = page_dc;
	return true;
}

static void page_print_end(void)
{
}

static struct printer page_printer = {
	&win_plotters,
	page_print_begin,
	page_next_page,
	page_print_end
};

/**
 * Start a job: lays the page out to fit the paper.
 *
 * \param c The page.
 * \param width_in Width to use on the paper, in inches.
 * \param scale Bitmap pixels to the CSS pixel.
 * \return The settings, for print_cleanup() to free, or NULL.
 */
static struct print_settings *
job_begin(struct hlcache_handle *c, float width_in, float scale)
{
	struct print_settings *settings;
	double height;

	settings = calloc(1, sizeof(*settings));
	if (settings == NULL) {
		return NULL;
	}
	settings->page_width = (float)page_w;
	settings->page_height = (float)page_h;
	settings->scale = scale;
	settings->copies = 1;
	settings->font_func = win32_layout_table;
	(void)width_in;
	win32_font_set_measure_scale(scale);
	if (!print_set_up(c, &page_printer, settings, &height)) {
		win32_font_set_measure_scale(1.0f);
		free(settings);
		return NULL;
	}
	print_busy = true;
	return settings;
}

/** Ends a job, and puts the page back as it was on screen */
static void job_end(struct gui_window *gw, struct hlcache_handle *c,
		    const struct printer *printer,
		    struct print_settings *settings)
{
	RECT r;

	print_busy = false;
	print_cleanup(c, printer, settings);
	win32_font_set_measure_scale(1.0f);

	/* now, as print_cleanup() left no widths for a repaint to use */
	GetClientRect(gw->drawingarea, &r);
	browser_window_reformat(gw->bw, false, r.right, r.bottom);
}

/* exported interface documented in win32legacy/print.h */
bool nsws_print_is_busy(void)
{
	return print_busy;
}

/* -- printing ------------------------------------------------------------- */

static bool print_to_dc(struct gui_window *gw, struct hlcache_handle *c,
			HDC printer, int copies)
{
	struct print_settings *settings;
	DOCINFOA doc;
	float dpi_x = (float)GetDeviceCaps(printer, LOGPIXELSX);
	float dpi_y = (float)GetDeviceCaps(printer, LOGPIXELSY);
	float wide = GetDeviceCaps(printer, HORZRES) / dpi_x - PAGE_MARGIN * 2;
	float high = GetDeviceCaps(printer, VERTRES) / dpi_y - PAGE_MARGIN * 2;
	int x = (int)(PAGE_MARGIN * dpi_x);
	int y = (int)(PAGE_MARGIN * dpi_y);
	int copy;
	bool ok = true;
	HCURSOR cursor;

	if (!page_create((int)(wide * PRINT_DPI), (int)(high * PRINT_DPI))) {
		return false;
	}
	settings = job_begin(c, wide, (float)PRINT_DPI / PAGE_CSS_DPI);
	if (settings == NULL) {
		page_free();
		return false;
	}

	memset(&doc, 0, sizeof(doc));
	doc.cbSize = sizeof(doc);
	doc.lpszDocName = content_get_title(c);
	if (doc.lpszDocName == NULL) {
		doc.lpszDocName = "Longboard";
	}

	/* StartDoc runs a message loop if the driver asks for a file name,
	 * and the window must not be used or closed under the job */
	EnableWindow(gw->main, FALSE);
	cursor = SetCursor(LoadCursor(NULL, IDC_WAIT));
	if (StartDocA(printer, &doc) <= 0) {
		ok = false;
	}
	for (copy = 0; ok && copy < copies; copy++) {
		if (copy > 0) {
			print_restart();
		}
		do {
			ok = print_draw_next_page(&page_printer, settings);
			if (ok && StartPage(printer) <= 0) {
				ok = false;
			}
			if (ok) {
				StretchDIBits(printer, x, y,
					      (int)(wide * dpi_x),
					      (int)(high * dpi_y),
					      0, 0, page_w, page_h,
					      page_bits, &page_info,
					      DIB_RGB_COLORS, SRCCOPY);
				if (EndPage(printer) <= 0) {
					ok = false;
				}
			}
		} while (ok && print_more_pages());
	}
	if (ok) {
		EndDoc(printer);
	} else {
		AbortDoc(printer);
	}
	SetCursor(cursor);
	EnableWindow(gw->main, TRUE);
	SetActiveWindow(gw->main);

	job_end(gw, c, &page_printer, settings);
	page_free();
	return ok;
}

/**
 * Print dialog hook, which does nothing.
 *
 * Windows 11 replaces PrintDlg's dialog with its own modern one unless the
 * caller has a hook or a template, so this keeps the classic dialog.
 */
static UINT_PTR CALLBACK
print_dialog_hook(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
	(void)hwnd;
	(void)msg;
	(void)wparam;
	(void)lparam;
	return 0;
}

/* exported interface documented in win32legacy/print.h */
void nsws_print(struct gui_window *gw)
{
	struct hlcache_handle *c = browser_window_get_content(gw->bw);
	PRINTDLGA pd;

	if (c == NULL) {
		return;
	}
	memset(&pd, 0, sizeof(pd));
	pd.lStructSize = sizeof(pd);
	pd.hwndOwner = gw->main;
	pd.Flags = PD_RETURNDC | PD_NOSELECTION | PD_NOPAGENUMS |
		PD_ENABLEPRINTHOOK;
	pd.lpfnPrintHook = (LPPRINTHOOKPROC)print_dialog_hook;
	pd.nCopies = 1;
	if (!PrintDlgA(&pd)) {
		return;
	}
	if (!print_to_dc(gw, c, pd.hDC, (pd.nCopies > 0) ? pd.nCopies : 1)) {
		win32_warning("Printing failed", NULL);
	}
	DeleteDC(pd.hDC);
	if (pd.hDevMode != NULL) {
		GlobalFree(pd.hDevMode);
	}
	if (pd.hDevNames != NULL) {
		GlobalFree(pd.hDevNames);
	}
}

/* -- preview -------------------------------------------------------------- */

struct preview {
	struct gui_window *gw;
	struct hlcache_handle *c;
	struct print_settings *settings;
	int page;	/**< the page in the bitmap, from 1 */
	bool more;	/**< there is a page after it */
	float paper_w, paper_h; /**< usable paper, in inches */
};

/** The usable size of the default printer's paper */
static void preview_paper(struct preview *p)
{
	PRINTDLGA pd;

	p->paper_w = PAPER_W - PAGE_MARGIN * 2;
	p->paper_h = PAPER_H - PAGE_MARGIN * 2;

	memset(&pd, 0, sizeof(pd));
	pd.lStructSize = sizeof(pd);
	pd.Flags = PD_RETURNDEFAULT | PD_RETURNDC;
	if (PrintDlgA(&pd) && pd.hDC != NULL) {
		float dx = (float)GetDeviceCaps(pd.hDC, LOGPIXELSX);
		float dy = (float)GetDeviceCaps(pd.hDC, LOGPIXELSY);

		p->paper_w = GetDeviceCaps(pd.hDC, HORZRES) / dx -
			PAGE_MARGIN * 2;
		p->paper_h = GetDeviceCaps(pd.hDC, VERTRES) / dy -
			PAGE_MARGIN * 2;
		DeleteDC(pd.hDC);
	}
	if (pd.hDevMode != NULL) {
		GlobalFree(pd.hDevMode);
	}
	if (pd.hDevNames != NULL) {
		GlobalFree(pd.hDevNames);
	}
}

/** Draws pages until \a page is in the bitmap */
static void preview_show(HWND hwnd, struct preview *p, int page)
{
	char label[32];
	RECT r;
	HCURSOR cursor = SetCursor(LoadCursor(NULL, IDC_WAIT));

	/* a page's boxes are marked as printed, and what fits on a page
	 * depends on the one before, so going back starts again */
	if (page <= p->page) {
		print_restart();
		p->page = 0;
	}
	while (p->page < page) {
		print_draw_next_page(&page_printer, p->settings);
		p->page++;
		if (!print_more_pages()) {
			break;
		}
	}
	p->more = print_more_pages();
	SetCursor(cursor);

	wsprintfA(label, "Page %d", p->page);
	SetDlgItemTextA(hwnd, IDC_PV_LABEL, label);
	EnableWindow(GetDlgItem(hwnd, IDC_PV_PREV), p->page > 1);
	EnableWindow(GetDlgItem(hwnd, IDC_PV_NEXT), p->more);

	GetClientRect(hwnd, &r);
	InvalidateRect(hwnd, &r, FALSE);
}

static void preview_paint(HWND hwnd)
{
	PAINTSTRUCT ps;
	RECT r, top, band;
	int x, y;

	BeginPaint(hwnd, &ps);
	GetClientRect(hwnd, &r);
	r.top = 32;
	x = (r.right - page_w) / 2;
	y = r.top + 6;

	/* grey around the sheet, left to right of it */
	top = r;
	top.bottom = y;
	FillRect(ps.hdc, &top, GetSysColorBrush(COLOR_APPWORKSPACE));
	band = r;
	band.top = y;
	band.right = x;
	FillRect(ps.hdc, &band, GetSysColorBrush(COLOR_APPWORKSPACE));
	band = r;
	band.top = y;
	band.left = x + page_w;
	FillRect(ps.hdc, &band, GetSysColorBrush(COLOR_APPWORKSPACE));
	band = r;
	band.left = x;
	band.right = x + page_w;
	band.top = y + page_h;
	FillRect(ps.hdc, &band, GetSysColorBrush(COLOR_APPWORKSPACE));

	BitBlt(ps.hdc, x, y, page_w, page_h, page_dc, 0, 0, SRCCOPY);
	EndPaint(hwnd, &ps);
}

static INT_PTR CALLBACK
preview_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
	struct preview *p = (struct preview *)GetProp(hwnd, TEXT("Preview"));

	switch (msg) {
	case WM_INITDIALOG: {
		int sh = GetSystemMetrics(SM_CYSCREEN);
		int top = 32 + 12;
		int avail = sh - 96 - top;
		int high, wide, cw, ch;
		float scale;
		RECT r;

		p = (struct preview *)lparam;
		SetProp(hwnd, TEXT("Preview"), (HANDLE)p);

		high = avail;
		wide = (int)(high * p->paper_w / p->paper_h);
		scale = (float)wide / (p->paper_w * PAGE_CSS_DPI);
		if (!page_create(wide, high)) {
			EndDialog(hwnd, IDCANCEL);
			return TRUE;
		}
		p->settings = job_begin(p->c, p->paper_w, scale);
		if (p->settings == NULL) {
			page_free();
			EndDialog(hwnd, IDCANCEL);
			return TRUE;
		}

		cw = wide + 40;
		if (cw < 340) {
			cw = 340;
		}
		ch = high + top;
		SetRect(&r, 0, 0, cw, ch);
		AdjustWindowRect(&r, GetWindowLong(hwnd, GWL_STYLE), FALSE);
		SetWindowPos(hwnd, NULL, 20, 10, r.right - r.left,
			     r.bottom - r.top, SWP_NOZORDER);

		preview_show(hwnd, p, 1);
		return TRUE;
	}

	case WM_ERASEBKGND:
		return FALSE;

	case WM_PAINT:
		preview_paint(hwnd);
		return TRUE;

	case WM_COMMAND:
		switch (LOWORD(wparam)) {
		case IDC_PV_PREV:
			if (p->page > 1) {
				preview_show(hwnd, p, p->page - 1);
			}
			return TRUE;

		case IDC_PV_NEXT:
			if (p->more) {
				preview_show(hwnd, p, p->page + 1);
			}
			return TRUE;

		case IDC_PV_PRINT:
			EndDialog(hwnd, IDC_PV_PRINT);
			return TRUE;

		case IDCANCEL:
			EndDialog(hwnd, IDCANCEL);
			return TRUE;
		}
		break;

	case WM_DESTROY:
		RemoveProp(hwnd, TEXT("Preview"));
		break;
	}
	return FALSE;
}

/* exported interface documented in win32legacy/print.h */
void nsws_print_preview(struct gui_window *gw)
{
	struct preview p;
	INT_PTR result;

	memset(&p, 0, sizeof(p));
	p.gw = gw;
	p.c = browser_window_get_content(gw->bw);
	if (p.c == NULL) {
		return;
	}
	preview_paper(&p);

	result = DialogBoxParam(hinst, MAKEINTRESOURCE(IDD_PREVIEW), gw->main,
				preview_proc, (LPARAM)&p);

	if (p.settings != NULL) {
		job_end(gw, p.c, &page_printer, p.settings);
		page_free();
	}
	if (result == IDC_PV_PRINT) {
		nsws_print(gw);
	}
}

/* -- PDF ------------------------------------------------------------------ */

/* exported interface documented in win32legacy/print.h */
bool nsws_save_pdf(struct gui_window *gw, const char *path)
{
	struct hlcache_handle *c = browser_window_get_content(gw->bw);
	struct print_settings *settings;
	struct preview paper;
	double height;
	HCURSOR cursor;
	bool ok = true;

	if (c == NULL) {
		return false;
	}
	settings = calloc(1, sizeof(*settings));
	if (settings == NULL) {
		return false;
	}
	settings->output = strdup(path);
	if (settings->output == NULL) {
		free(settings);
		return false;
	}

	/* points on the paper of the default printer, with half an inch all
	 * round; layout is in CSS pixels, three quarters of a point */
	preview_paper(&paper);
	settings->page_width = (paper.paper_w + PAGE_MARGIN * 2) * 72;
	settings->page_height = (paper.paper_h + PAGE_MARGIN * 2) * 72;
	settings->margins[MARGINLEFT] = INTTOFIX(PDF_MARGIN);
	settings->margins[MARGINRIGHT] = INTTOFIX(PDF_MARGIN);
	settings->margins[MARGINTOP] = INTTOFIX(PDF_MARGIN);
	settings->margins[MARGINBOTTOM] = INTTOFIX(PDF_MARGIN);
	settings->scale = 0.75f;
	settings->copies = 1;
	settings->font_func = win32_layout_table;

	win32_font_set_measure_table(&haru_nsfont);
	if (!print_set_up(c, &pdf_printer, settings, &height)) {
		win32_font_set_measure_table(NULL);
		free((void *)settings->output);
		free(settings);
		return false;
	}
	print_busy = true;

	DeleteFileA(path);
	cursor = SetCursor(LoadCursor(NULL, IDC_WAIT));
	do {
		ok = print_draw_next_page(&pdf_printer, settings);
	} while (ok && print_more_pages());
	SetCursor(cursor);

	/* the file is written by print_cleanup, through pdf_end */
	print_busy = false;
	print_cleanup(c, &pdf_printer, settings);
	win32_font_set_measure_table(NULL);
	haru_nsfont_finish();
	{
		RECT r;

		GetClientRect(gw->drawingarea, &r);
		browser_window_reformat(gw->bw, false, r.right, r.bottom);
	}

	return ok && GetFileAttributesA(path) != (DWORD)-1;
}
