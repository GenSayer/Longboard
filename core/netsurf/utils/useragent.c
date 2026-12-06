/*
 * Copyright 2007 Daniel Silverstone <dsilvers@digital-scurf.org>
 * Copyright 2007 Rob Kendrick <rjek@netsurf-browser.org>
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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utils/config.h"
#include "utils/utsname.h"
#include "desktop/version.h"
#include "utils/log.h"
#include "utils/nsoption.h"
#include "utils/useragent.h"

static const char *core_user_agent_string = NULL;

/* legacy-Windows port: Longboard's own user agent is the default; NetSurf's
 * original one is a preset (user_agent_preset) */
#ifndef NETSURF_UA_FORMAT_STRING
#define NETSURF_UA_FORMAT_STRING "Mozilla/5.0 (%s) NetSurf/%d.%d"
#endif
/* Longboard's token, then NetSurf's, which sites that know NetSurf use to
 * send simpler pages (user 2026-12-05) */
#define LONGBOARD_UA_FORMAT_STRING "Mozilla/5.0 (%s) " LONGBOARD_NAME "/" \
	LONGBOARD_VERSION " NetSurf/%d.%d"

static const char *netsurf_user_agent_string = NULL;

/**
 * Build a user agent from a format with the system name and, for
 * NetSurf's, NetSurf's major and minor version.
 */
static const char *
user_agent_build(const char *fmt)
{
        struct utsname un;
        const char *sysname = "Unknown";
        char *ua_string;
        int len;

        if (uname(&un) >= 0) {
                sysname = un.sysname;
                if (strcmp(sysname, "Linux") == 0) {
			/* Force desktop, not mobile */
                        sysname = "X11; Linux";
                }
        }

        len = snprintf(NULL, 0, fmt,
                       sysname,
                       netsurf_version_major,
                       netsurf_version_minor);
        ua_string = malloc(len + 1);
        if (!ua_string) {
                /** \todo this needs handling better */
                return NULL;
        }
        snprintf(ua_string, len + 1,
                 fmt,
                 sysname,
                 netsurf_version_major,
                 netsurf_version_minor);

        NSLOG(netsurf, INFO, ("Built user agent \"%s\"", ua_string));
        return ua_string;
}

/**
 * Prepare core_user_agent_string with a string suitable for use as a
 * user agent in HTTP requests.
 */
static void
user_agent_build_string(void)
{
	core_user_agent_string = user_agent_build(LONGBOARD_UA_FORMAT_STRING);
}

/* This is a function so that later we can override it trivially */
const char *
user_agent_string(void)
{
	const char *opt = nsoption_charp(user_agent);

	if (opt != NULL && opt[0] != '\0')
		return opt;
        if (core_user_agent_string == NULL)
                user_agent_build_string();
	return core_user_agent_string;
}

/*
 * User agents from MacSurf 2.3 (frontends/macos9/macos9_fetch.c), where
 * they are the browser's own and the per-site table's.
 */
static const char ua_macsurf[] = "MacSurf/2.3 (Macintosh; PPC Mac OS 9)";
static const char ua_kaios[] = "Mozilla/5.0 (Mobile; "
	"LYF/F90M/LYF-F90M-000-02-44-130319; rv:48.0) Gecko/48.0 "
	"Firefox/48.0 KAIOS/2.5";
static const char ua_firefox[] = "Mozilla/5.0 (Windows NT 10.0; Win64; "
	"x64; rv:134.0) Gecko/20100101 Firefox/134.0";
static const char ua_chrome_linux[] = "Mozilla/5.0 (X11; Linux x86_64) "
	"AppleWebKit/537.36 (KHTML, like Gecko) Chrome/149.0.0.0 "
	"Safari/537.36";

/*
 * Sites that refuse or break with NetSurf's own user agent, after MacSurf:
 * Facebook serves its basic mobile site to the KaiOS phone and its desktop
 * site and CDNs to Firefox; Hacker News and emaculation.com block unknown
 * browsers. A suffix matches the host or any subdomain; first match wins.
 */
static const struct {
	const char *suffix;
	const char *ua;
} ua_site_rules[] = {
	{ "m.facebook.com", ua_kaios },
	{ "facebook.com", ua_firefox },
	{ "fbcdn.net", ua_firefox },
	{ "facebook.net", ua_firefox },
	{ "news.ycombinator.com", ua_chrome_linux },
	{ "emaculation.com", ua_chrome_linux }
};

/** case-insensitive comparison of n bytes */
static int ua_ncaseeq(const char *a, const char *b, size_t n)
{
	size_t i;
	for (i = 0; i < n; i++) {
		char ca = a[i], cb = b[i];
		if (ca >= 'A' && ca <= 'Z') ca = ca - 'A' + 'a';
		if (cb >= 'A' && cb <= 'Z') cb = cb - 'A' + 'a';
		if (ca != cb)
			return 0;
	}
	return 1;
}

/* Public API documented in useragent.h */
const char *
user_agent_for_host(const char *host)
{
	const char *opt = nsoption_charp(user_agent);
	size_t hl, sl, i;

	if (opt != NULL && opt[0] != '\0')
		return opt;
	if (host != NULL) {
		hl = strlen(host);
		for (i = 0; i < sizeof ua_site_rules / sizeof ua_site_rules[0];
				i++) {
			sl = strlen(ua_site_rules[i].suffix);
			if (hl >= sl && ua_ncaseeq(host + hl - sl,
					ua_site_rules[i].suffix, sl) &&
			    (hl == sl || host[hl - sl - 1] == '.'))
				return ua_site_rules[i].ua;
		}
	}
	return user_agent_string();
}

/* Public API documented in useragent.h */
const char *
user_agent_preset(int i, const char **label)
{
	static const struct {
		const char *label;
		const char *ua;
	} presets[] = {
		{ LONGBOARD_NAME " (default)", NULL },
		{ "NetSurf", NULL },	/* built below: it names the system */
		{ "MacSurf 2.3 (Mac OS 9)", ua_macsurf },
		{ "Firefox (Windows)", ua_firefox },
		{ "Chrome (Windows)", "Mozilla/5.0 (Windows NT 10.0; Win64; "
		  "x64) AppleWebKit/537.36 (KHTML, like Gecko) "
		  "Chrome/149.0.0.0 Safari/537.36" },
		{ "Chrome (Linux)", ua_chrome_linux },
		{ "Safari (macOS)", "Mozilla/5.0 (Macintosh; Intel Mac OS X "
		  "10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) "
		  "Version/18.0 Safari/605.1.15" },
		{ "Safari (iPhone)", "Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 "
		  "like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) "
		  "Version/18.0 Mobile/15E148 Safari/604.1" },
		{ "KaiOS phone (light mobile sites)", ua_kaios },
		{ "RetroZilla 2.3 (Windows 98)", "Mozilla/5.0 (Windows; U; "
		  "Win98; en-US; rv:1.8.1.24) Gecko/20100101 RetroZilla/2.3 "
		  "SeaMonkey/1.1.19 Firefox/2.0.20" },
		{ "Internet Explorer 6 (Windows 98)",
		  "Mozilla/4.0 (compatible; MSIE 6.0; Windows 98)" },
		{ "Netscape 4.8 (Windows 98)", "Mozilla/4.8 [en] (Win98; U)" }
	};

	if (i < 0 || i >= (int)(sizeof presets / sizeof presets[0])) {
		*label = NULL;
		return NULL;
	}
	*label = presets[i].label;
	if (i == 1) {
		/* NetSurf's own user agent, as NetSurf builds it */
		if (netsurf_user_agent_string == NULL)
			netsurf_user_agent_string =
				user_agent_build(NETSURF_UA_FORMAT_STRING);
		return netsurf_user_agent_string;
	}
	return presets[i].ua;
}

/* Public API documented in useragent.h */
void
free_user_agent_string(void)
{
	if (core_user_agent_string != NULL) {
		/* Nasty cast because we need to de-const it to free it */
		free((void *)core_user_agent_string);
		core_user_agent_string = NULL;
	}
	if (netsurf_user_agent_string != NULL) {
		free((void *)netsurf_user_agent_string);
		netsurf_user_agent_string = NULL;
	}
}
