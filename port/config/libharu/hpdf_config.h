/* NetSurf port: what libharu's CMake build writes to hpdf_config.h.
 *
 * zlib compresses the pages.  libpng is left out, as NetSurf gives libharu raw
 * pixels and it would only add a dependency. */
#define LIBHPDF_HAVE_ZLIB

#define LIBHPDF_MAJOR 2
#define LIBHPDF_MINOR 4
#define LIBHPDF_BUGFIX 6
#define LIBHPDF_EXTRA ""
#define LIBHPDF_VERSION_TEXT "2.4.6"
#define LIBHPDF_VERSION_ID 20406
