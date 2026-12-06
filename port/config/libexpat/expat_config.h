/* expat_config.h for the NetSurf legacy-Windows port.
 *
 * Hand-written from expat's expat_config.h.cmake, because the build hosts
 * have no CMake.  Every Windows target is little-endian (NT on PPC and
 * MIPS included).  __func__ comes from ns_c89.h, not from here.
 */
#ifndef EXPAT_CONFIG_H
#define EXPAT_CONFIG_H 1

#define BYTEORDER 1234

#define HAVE_MEMORY_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define STDC_HEADERS 1

#define PACKAGE "expat"
#define PACKAGE_BUGREPORT "https://github.com/libexpat/libexpat/issues"
#define PACKAGE_NAME "expat"
#define PACKAGE_STRING "expat 2.10.0"
#define PACKAGE_TARNAME "expat"
#define PACKAGE_URL ""
#define PACKAGE_VERSION "2.10.0"

/* expat's defaults: 1 KiB of context, general and parameter entities,
 * namespaces (libdom's binding creates its parser with
 * XML_ParserCreateNS). */
#define XML_CONTEXT_BYTES 1024
#define XML_DTD 1
#define XML_GE 1
#define XML_NS 1

/* Only the gcc lint (Cygwin, no _WIN32) gets here: it checks syntax and
 * never runs, so it needs no entropy source. */
#if !defined(_WIN32)
#define XML_POOR_ENTROPY 1
#endif

#endif /* EXPAT_CONFIG_H */
