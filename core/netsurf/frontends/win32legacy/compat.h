/*
 * compat.h - what the win32legacy frontend needs from Windows headers
 * newer than Visual C++ 4.x/6's SDK (and WINVER 0x0400, which the
 * legacy-Windows port builds with so that newer APIs can't slip in).
 * Included first by every frontend source.
 *
 * Only names are provided here, never calls to newer APIs: a constant
 * for a message that Windows 95 or NT 3.51 simply never sends is
 * harmless, but a function they lack must be avoided or loaded at run
 * time by the code that needs it.
 */

#ifndef NETSURF_WIN32LEGACY_COMPAT_H
#define NETSURF_WIN32LEGACY_COMPAT_H

/* winsock2.h before windows.h: otherwise windows.h brings in winsock.h,
 * which clashes with the winsock2.h that utils/inet.h includes. Only
 * the Winsock 1.1 subset is called, so wsock32 still links. */
#include <winsock2.h>
#include <windows.h>
#include <commctrl.h>

/* 64-bit-clean window long names (SDKs before Visual C++ .NET) */
#if !defined(_W64) && !defined(_WIN64)
typedef long LONG_PTR;
#endif
/* INT_PTR (what a 64-bit DLGPROC returns) is in basetsd.h from Visual
 * C++ 6 on; Visual C++ 4.x has no basetsd.h */
#ifndef _BASETSD_H_
typedef int INT_PTR;
typedef unsigned int UINT_PTR;
#endif
#ifndef GWLP_WNDPROC
#define GWLP_WNDPROC GWL_WNDPROC
#define GWLP_HINSTANCE GWL_HINSTANCE
#define GWLP_USERDATA GWL_USERDATA
#define GWLP_ID GWL_ID
#endif
#ifndef SetWindowLongPtr
#define SetWindowLongPtr SetWindowLong
#define GetWindowLongPtr GetWindowLong
#endif

/* Mouse wheel (NT 4 / Windows 98 on; never sent before) */
#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL 0x020A
#endif
#ifndef WHEEL_DELTA
#define WHEEL_DELTA 120
#endif

/* WM_UNICHAR (XP on; never sent before) */
#ifndef WM_UNICHAR
#define WM_UNICHAR 0x0109
#endif
#ifndef UNICODE_NOCHAR
#define UNICODE_NOCHAR 0xFFFF
#endif

/* WideCharToMultiByte flag from Windows 2000: older systems reject
 * flags they don't know, so it is 0 (no flag) here */
#ifndef WC_NO_BEST_FIT_CHARS
#define WC_NO_BEST_FIT_CHARS 0
#endif

/* The hand cursor is Windows 98/2000 on; pointers.c falls back to the
 * arrow when LoadCursor can't find it */
#ifndef IDC_HAND
#define IDC_HAND MAKEINTRESOURCE(32649)
#endif

/* comctl32 4.72 name for an ordinary toolbar button */
#ifndef BTNS_BUTTON
#define BTNS_BUTTON TBSTYLE_BUTTON
#endif

/* Mouse wheel delta (the SDK macro arrived with Windows 2000) */
#ifndef GET_WHEEL_DELTA_WPARAM
#define GET_WHEEL_DELTA_WPARAM(wParam) ((short)HIWORD(wParam))
#endif

/*
 * comctl32 4.70 (Internet Explorer 3) names. Windows 95, NT 3.51 and
 * NT 4 ship older versions: window.c checks at run time with
 * nsws_comctl_470() and uses InitCommonControls and TB_ADDBITMAP there.
 * Older toolbars ignore TBSTYLE_FLAT.
 */
#ifndef TB_SETIMAGELIST
#define NMUPDOWN NM_UPDOWN
#define TBSTYLE_FLAT 0x0800
#define TB_SETIMAGELIST (WM_USER + 48)
#define TB_SETHOTIMAGELIST (WM_USER + 52)
#define TB_SETDISABLEDIMAGELIST (WM_USER + 54)
#endif
/* Property sheet structure sizes comctl32 4.00 knows; older SDKs only
 * have those structures, so their sizeof is the same */
#ifndef PROPSHEETPAGE_V1_SIZE
#define PROPSHEETPAGE_V1_SIZE sizeof(PROPSHEETPAGE)
#define PROPSHEETHEADER_V1_SIZE sizeof(PROPSHEETHEADER)
#endif
#ifndef ICC_WIN95_CLASSES
#define ICC_BAR_CLASSES 0x00000004
#define ICC_WIN95_CLASSES 0x000000FF
#endif

#endif /* NETSURF_WIN32LEGACY_COMPAT_H */
