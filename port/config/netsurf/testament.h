/* testament.h for the NetSurf legacy-Windows port.
 *
 * Upstream generates this at build time with tools/git-testament.pl (perl
 * and git on the build host, neither of which the legacy build hosts
 * have).  This fixed version names the mainline revision the port is
 * based on and records no user or host names.  Upstream's generator writes
 * an empty WT_MODIFICATIONS { } when nothing is modified, which C89 can't
 * compile; the dummy entry here is never read, since the testament page
 * only reads WT_MODIFIED entries.
 */
#ifndef NETSURF_PORT_TESTAMENT_H
#define NETSURF_PORT_TESTAMENT_H

#define USERNAME ""
#define GECOS ""

#define WT_ROOT ""
#define WT_HOSTNAME ""
#define WT_COMPILEDATE __DATE__ " " __TIME__

#define WT_BRANCHPATH "master (legacy-Windows port)"
#define WT_BRANCHISMASTER 1
#define WT_REVID "44d122bcb"
#define WT_MODIFIED 0
#define WT_MODIFICATIONS { { "", "" } }
#define WT_SBOM { NULL }

#endif
