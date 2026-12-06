/*
 * Copyright 2011 Vincent Sanders <vince@simtec.co.uk>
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

/* the legacy-Windows port's build has no makefile to set this */
#ifndef NETSURF_WINDOWS_RESPATH
#define NETSURF_WINDOWS_RESPATH "${NETSURFRES}"
#endif

#include "win32legacy/compat.h" /* first: names newer than the SDK */
#include "utils/config.h"

#include <limits.h>
#include <stdbool.h>
#include <windows.h>
#include <io.h>

#include "utils/utils.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "utils/filepath.h"
#include "utils/file.h"
#include "utils/nsurl.h"
#include "utils/nsoption.h"
#include "netsurf/bitmap.h"
#include "netsurf/url_db.h"
#include "netsurf/cookie_db.h"
#include "netsurf/browser.h"
#include "netsurf/browser_window.h"
#include "netsurf/fetch.h"
#include "netsurf/misc.h"
#include "netsurf/netsurf.h"
#include "desktop/hotlist.h"
#include "desktop/version.h"

#include "win32legacy/findfile.h"
#include "win32legacy/file.h"
#include "win32legacy/cookies.h"
#include "win32legacy/drawable.h"
#include "win32legacy/corewindow.h"
#include "win32legacy/download.h"
#include "win32legacy/pagecmd.h"
#include "win32legacy/local_history.h"
#include "win32legacy/window.h"
#include "win32legacy/schedule.h"
#include "win32legacy/font.h"
#include "content/handlers/html/canvas2d.h"
#include "win32legacy/notify.h"
#include "win32legacy/audioout.h"
#include "win32legacy/fetch.h"
#include "win32legacy/pointers.h"
#include "win32legacy/bitmap.h"
#include "win32legacy/clipboard.h"
#include "win32legacy/gui.h"
#include "win32legacy/wide.h"


/**
 * Obtain the DPI of the display.
 *
 * \return The DPI of the device the window is displayed on.
 */
static int get_screen_dpi(void)
{
	HDC screendc = GetDC(0);
	int dpi = GetDeviceCaps(screendc, LOGPIXELSY);
	ReleaseDC(0, screendc);

	if (dpi <= 10) {
		dpi = 96; /* 96DPI is the default */
	}

	NSLOG(netsurf, INFO, ("FIX DPI %d", dpi));

	return dpi;
}

/**
 * legacy-Windows port: the first time the "Longboard" profile directory is
 * made, copy the files of an older "NetSurf" one beside it (Choices,
 * Hotlist, Cookies, URLs and so on: the profile has no subdirectories),
 * so bookmarks and settings carry over from builds before the rename.
 * The old directory is left as it was.
 */
static void migrate_netsurf_profile(const char *new_dir)
{
	char old_dir[MAX_PATH], from[MAX_PATH], to[MAX_PATH];
	WIN32_FIND_DATAA fd;
	HANDLE h;
	char *slash;

	if (strlen(new_dir) >= sizeof(old_dir))
		return;
	strcpy(old_dir, new_dir);
	slash = strrchr(old_dir, '\\');
	if (slash == NULL || (size_t)(slash - old_dir) + 10 >= sizeof(old_dir))
		return;
	strcpy(slash + 1, "NetSurf");
	if (strlen(old_dir) + 3 >= sizeof(from))
		return;
	strcpy(from, old_dir);
	strcat(from, "\\*");
	h = FindFirstFileA(from, &fd);
	if (h == INVALID_HANDLE_VALUE)
		return;
	do {
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			continue;
		if (strlen(old_dir) + 1 + strlen(fd.cFileName) >= sizeof(from) ||
		    strlen(new_dir) + 1 + strlen(fd.cFileName) >= sizeof(to))
			continue;
		strcpy(from, old_dir);
		strcat(from, "\\");
		strcat(from, fd.cFileName);
		strcpy(to, new_dir);
		strcat(to, "\\");
		strcat(to, fd.cFileName);
		CopyFileA(from, to, TRUE);
	} while (FindNextFileA(h, &fd));
	FindClose(h);
	NSLOG(netsurf, INFO, ("copied the profile in \"%s\"", old_dir));
}

/**
 * Get the path to the config directory.
 *
 * The legacy-Windows port keeps it in a "Longboard" directory beside the
 * executable: there is no per-user application data folder API on
 * Windows 95 or the first NT releases.
 *
 * @param config_home_out Path to configuration directory.
 * @return NSERROR_OK on sucess and \a config_home_out updated else error code.
 */
static nserror get_config_home(char **config_home_out)
{
	char adPath[MAX_PATH]; /* config path */
	DWORD attr;
	int fresh = 0;
	nserror res;

	/* is this the first run under the new name? */
	res = nsws_app_dir(NULL, adPath, sizeof(adPath));
	if (res == NSERROR_OK &&
	    strlen(adPath) + sizeof("\\" LONGBOARD_NAME) <= sizeof(adPath)) {
		strcat(adPath, "\\" LONGBOARD_NAME);
		attr = GetFileAttributesA(adPath);
		fresh = (attr == (DWORD)-1);
	}

	res = nsws_app_dir(LONGBOARD_NAME, adPath, sizeof(adPath));
	if (res != NSERROR_OK) {
		return res;
	}
	if (fresh) {
		migrate_netsurf_profile(adPath);
	}

	*config_home_out = strdup(adPath);
	if (*config_home_out == NULL) {
		return NSERROR_NOMEM;
	}

	NSLOG(netsurf, INFO, ("using config path \"%s\"", *config_home_out));

	return NSERROR_OK;
}


/**
 * Cause an abnormal program termination.
 *
 * \note This never returns and is intended to terminate without any cleanup.
 *
 * \param error The message to display to the user.
 */
static void die(const char *error)
{
	exit(1);
}



/**
 * Ensures output logging stream is available
 */
static bool nslog_ensure(FILE *fptr)
{
	/* mwindows compile flag normally invalidates standard io unless
	 *  already redirected
	 */
	if (_get_osfhandle(fileno(fptr)) == -1) {
		AllocConsole();
		freopen("CONOUT$", "w", fptr);
	}
	return true;
}

/**
 * Set option defaults for windows frontend
 *
 * @param defaults The option table to update.
 * @return error status.
 */
static nserror set_defaults(struct nsoption_s *defaults)
{
	/* Set defaults for absent option strings */

	/* locate CA bundle and set as default, cannot rely on curl
	 * compiled in default on windows.
	 */
	DWORD res_len;
	DWORD buf_tchar_size = PATH_MAX + 1;
	DWORD buf_bytes_size = sizeof(TCHAR) * buf_tchar_size;
	char *ptr = NULL;
	char *buf;
	char *fname;

	buf = malloc(buf_bytes_size);
	if (buf== NULL) {
		return NSERROR_NOMEM;
	}
	buf[0] = '\0';

	/* locate certificate bundle */
	res_len = SearchPathA(NULL,
			      "ca-bundle.crt",
			      NULL,
			      buf_tchar_size,
			      buf,
			      &ptr);
	if (res_len > 0) {
		nsoption_setnull_charp(ca_bundle, strdup(buf));
	} else {
		ptr = filepath_sfind(G_resource_pathv, buf, "ca-bundle.crt");
		if (ptr != NULL) {
			nsoption_setnull_charp(ca_bundle, strdup(buf));
		}
	}


	/* download directory default
	 *
	 * a "Downloads" directory beside the executable: Windows 95 and
	 * the first NT releases have no shell folder API to find a better place
	 */
	buf[0] = '\0';

	if (nsws_app_dir("Downloads", buf, PATH_MAX) == NSERROR_OK) {
		nsoption_setnull_charp(downloads_directory, strdup(buf));
	}

	free(buf);

	/* ensure homepage option has a default */
	nsoption_setnull_charp(homepage_url, strdup(NETSURF_HOMEPAGE));

	/* cookie file default */
	fname = NULL;
	netsurf_mkpath(&fname, NULL, 2, G_config_path, "Cookies");
	if (fname != NULL) {
		nsoption_setnull_charp(cookie_file, fname);
	}

	/* cookie jar default */
	fname = NULL;
	netsurf_mkpath(&fname, NULL, 2, G_config_path, "Cookies");
	if (fname != NULL) {
		nsoption_setnull_charp(cookie_jar, fname);
	}

	/* url database default */
	fname = NULL;
	netsurf_mkpath(&fname, NULL, 2, G_config_path, "URLs");
	if (fname != NULL) {
		nsoption_setnull_charp(url_file, fname);
	}

	/* bookmark database default */
	fname = NULL;
	netsurf_mkpath(&fname, NULL, 2, G_config_path, "Hotlist");
	if (fname != NULL) {
		nsoption_setnull_charp(hotlist_path, fname);
	}

	/* Web fonts default off on Windows 95, 98 and ME: there, once one
	 * was registered, other text stopped being drawn (html5test.com).
	 * Options > General > Load Web Fonts turns them on, and Choices
	 * keeps that. */
	/* 2026-12-04: the causes were 9x drawing no weights but 400 and
	 * 700 (font.c get_font rounds them now) and web font name tables
	 * in the system-wide font table (webfont_rename); on everywhere
	 * again. */

	/* There is no native select popup here, so the core draws the
	 * menu; without this, clicking a <select> did nothing */
	nsoption_set_bool(core_select_menu, true);

	/* NetSurf port: text with no font-family is serif (Times New
	 * Roman), as in every other Windows browser; NetSurf's own default
	 * is sans-serif, and old-style pages (frogfind.com, all <font> and
	 * no CSS fonts) looked wrong in it.  Form controls keep sans-serif
	 * (default.css); Options > Fonts > Default changes it. */
	nsoption_set_int(font_default, PLOT_FONT_FAMILY_SERIF);

	/* legacy-Windows port: JavaScript on by default (the core's default
	 * is off); Options > Content turns it off, and that is saved */
	nsoption_set_bool(enable_javascript, true);

	/* NetSurf port: the memory cache follows the machine's RAM, an
	 * eighth of it between 4 and 64 MB (core default 12 MB, too much
	 * for a 16 MB 486, too little where there is RAM to spare); a
	 * size saved in Options still wins. */
	{
		MEMORYSTATUS ms;
		DWORD mb;

		ms.dwLength = sizeof(ms);
		GlobalMemoryStatus(&ms);
		mb = (DWORD) (ms.dwTotalPhys / (1024 * 1024)) / 8;
		if (mb < 4)
			mb = 4;
		if (mb > 64)
			mb = 64;
		nsoption_set_int(memory_cache_size, (int) mb * 1024 * 1024);
	}

	return NSERROR_OK;
}


/**
 * Initialise user options location and contents
 */
static nserror
nsw32_option_init(int *pargc, char** argv, char **respaths, char *config_path)
{
	nserror ret;
	char *choices = NULL;

	/* set the globals that will be used in the set_defaults() callback */
	G_resource_pathv = respaths;
	G_config_path = config_path;

	/* user options setup */
	ret = nsoption_init(set_defaults, &nsoptions, &nsoptions_default);
	if (ret != NSERROR_OK) {
		return ret;
	}

	/* Attempt to load the user choices */
	ret = netsurf_mkpath(&choices, NULL, 2, config_path, "Choices");
	if (ret == NSERROR_OK) {
		nsoption_read(choices, nsoptions);
		free(choices);
	}

	/* overide loaded options with those from commandline */
	nsoption_commandline(pargc, argv, nsoptions);

	return NSERROR_OK;
}

/**
 * Initialise messages
 */
static nserror nsw32_messages_init(char **respaths)
{
	char *messages;
	nserror res;
	const uint8_t *data;
	size_t data_size;

	res = nsw32_get_resource_data("messages", &data, &data_size);
	if (res == NSERROR_OK) {
		res = messages_add_from_inline(data, data_size);
	} else {
		/* Obtain path to messages */
		messages = filepath_find(respaths, "messages");
		if (messages == NULL) {
			res = NSERROR_NOT_FOUND;
		} else {
			res = messages_add_from_file(messages);
			free(messages);
		}
	}

	return res;
}


/**
 * Construct a unix style argc/argv
 *
 * \param argc_out number of commandline arguments
 * \param argv_out string vector of command line arguments
 * \return NSERROR_OK on success else error code
 */
static nserror win32_to_unix_commandline(int *argc_out, char ***argv_out)
{
	/* The C library's own split of the command line (in the system
	 * code page): CommandLineToArgvW is a stub on Windows 95. */
	int argc = __argc;
	char **argv;
	int cura;

	if (__argv == NULL || argc < 1) {
		return NSERROR_INVALID;
	}

	argv = malloc(sizeof(char *) * argc);
	if (argv == NULL) {
		return NSERROR_NOMEM;
	}

	for (cura = 0; cura < argc; cura++) {
		argv[cura] = strdup(__argv[cura]);
		if (argv[cura] == NULL) {
			free(argv);
			return NSERROR_NOMEM;
		}
		/* alter windows-style forward slash flags to hyphen flags. */
		if (argv[cura][0] == '/') {
			argv[cura][0] = '-';
		}
	}

	*argc_out = argc;
	*argv_out = argv;

	return NSERROR_OK;
}


static struct gui_misc_table win32_misc_table = {
	/* .schedule = */ win32_schedule, /* .quit = */ 0, /* .launch_url = */ 0,
	/* .login = */ 0, /* .pdf_password = */ 0, /* .present_cookies = */ nsw32_cookies_present,
};

/**
 * Entry point from windows
 **/
int WINAPI
WinMain(HINSTANCE hInstance, HINSTANCE hLastInstance, LPSTR lpcli, int ncmd)
{
	int argc;
	char **argv;
	char **respaths;
	char *nsw32_config_home = NULL;
	nserror ret;
	const char *addr;
	nsurl *url;
	struct netsurf_table win32_table = { 0 };
		win32_table.misc = &win32_misc_table;
		win32_table.window = win32_window_table;
		win32_table.corewindow = win32_core_window_table;
		win32_table.clipboard = win32_clipboard_table;
		win32_table.download = win32_download_table;
		win32_table.search = win32_search_table;
		win32_table.fetch = win32_fetch_table;
		win32_table.file = win32_file_table;
		win32_table.utf8 = win32_utf8_table;
		win32_table.bitmap = win32_bitmap_table;
		win32_table.layout = win32_layout_table;


	ret = netsurf_register(&win32_table);
	if (ret != NSERROR_OK) {
		die("Longboard operation table registration failed");
	}

	/* Save the application-instance handle. */
	hinst = hInstance;

	setbuf(stderr, NULL);

	ret = win32_to_unix_commandline(&argc, &argv);
	if (ret != NSERROR_OK) {
		/* no log as logging requires this for initialisation */
		return 1;
	}

	/* initialise logging - not fatal if it fails but not much we
	 * can do about it
	 */
	nslog_init(nslog_ensure, &argc, argv);

	/* build resource path string vector */
	respaths = nsws_init_resource("${APPDATA}\\Longboard:${PROGRAMFILES}\\Longboard\\:"NETSURF_WINDOWS_RESPATH);

	/* Locate the correct user configuration directory path */
	ret = get_config_home(&nsw32_config_home);
	if (ret != NSERROR_OK) {
		NSLOG(netsurf, INFO,
		      ("Unable to locate a configuration directory."));
	}

	/* Initialise user options */
	ret = nsw32_option_init(&argc, argv, respaths, nsw32_config_home);
	if (ret != NSERROR_OK) {
		NSLOG(netsurf, ERROR, ("Options failed to initialise (%s)\n",
		      messages_get_errorcode(ret)));
		return 1;
	}

	/* Initialise translated messages */
	ret = nsw32_messages_init(respaths);
	if (ret != NSERROR_OK) {
		fprintf(stderr, "Unable to load translated messages (%s)\n",
			messages_get_errorcode(ret));
		NSLOG(netsurf, INFO, ("Unable to load translated messages"));
		/** \todo decide if message load faliure should be fatal */
	}

	/* common initialisation */
	ret = netsurf_init(NULL);
	if (ret != NSERROR_OK) {
		NSLOG(netsurf, INFO, ("NetSurf failed to initialise"));
		return 1;
	}

	/* bitmaps are 32-bit BI_RGB DIBs: B,G,R,A bytes (bitmap.c) */
	{
		bitmap_fmt_t fmt;
		fmt.layout = BITMAP_LAYOUT_B8G8R8A8;
		fmt.pma = false;
		bitmap_set_format(&fmt);
	}
	/* text for <canvas> */
	canvas2d_text_render = win32_canvas_text;
	/* Web Notifications */
	win32_notify_init();
	/* audio output for <audio> */
	win32_audio_out_init();
	nsws_fullscreen_init();

	browser_set_dpi(get_screen_dpi());

	urldb_load(nsoption_charp(url_file));
	urldb_load_cookies(nsoption_charp(cookie_file));
	hotlist_init(nsoption_charp(hotlist_path),
			nsoption_charp(hotlist_path));

	ret = nsws_create_main_class(hInstance);
	ret = nsws_create_drawable_class(hInstance);
	ret = nsw32_create_corewindow_class(hInstance);

	nsoption_set_bool(target_blank, false);

	nsws_window_init_pointers(hInstance);

	/* If there is a url specified on the command line use it */
	if (argc > 1) {
		/* the command line is in the ANSI code page; URLs are UTF-8
		 * (a typed IDN such as https://münchen.de/ was refused) */
		char *u8 = nsws_local_to_utf8(argv[1]);
		addr = (u8 != NULL) ? u8 : argv[1];
	} else if (nsoption_charp(homepage_url) != NULL) {
		addr = nsoption_charp(homepage_url);
	} else {
		addr = NETSURF_HOMEPAGE;
	}

	NSLOG(netsurf, INFO, ("calling browser_window_create"));

	ret = nsurl_create(addr, &url);
	if (ret == NSERROR_OK) {
		ret = browser_window_create(BW_CREATE_HISTORY,
					      url,
					      NULL,
					      NULL,
					      NULL);
		nsurl_unref(url);

	}
	if (ret != NSERROR_OK) {
		win32_warning(messages_get_errorcode(ret), 0);
	} else {
		win32_run();
	}

	urldb_save_cookies(nsoption_charp(cookie_jar));
	urldb_save(nsoption_charp(url_file));

	netsurf_exit();

	nsws_download_finalise();
	nsws_cmd_finalise();
	win32_font_cache_finalise();

	/* finalise options */
	nsoption_finalise(nsoptions, nsoptions_default);

	/* finalise logging */
	nslog_finalise();

	return 0;
}
