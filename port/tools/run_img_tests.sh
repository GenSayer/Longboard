#!/bin/sh
# Runs libnsgif's and libnsbmp's own decode tests with MSVC-built test
# decoders (port/test/test_nsgif_dec.c, test_nsbmp_decode_{bmp,ico}.c),
# the way the libraries' test/runtest.sh do:
#
#   GIF: test/data and the AFL cases; each output PPM (colour) and PBM
#        (transparency) must match the reference, and stderr must match the
#        "stderr:" lines of the .meta file. Exit 1 is a decode failure the
#        test expects for bad files; a mismatch is an error.
#   BMP/ICO: bmpsuite, test/bmp, test/icons and the AFL cases; each output
#        must match its reference .ppm where there is one. Exits 2-5 are
#        decode failures the test expects for bad files.
#
# Any other exit status is an error: on Windows a crash exits with an
# exception code, which upstream's scripts (written for Unix) never see.
#
# Windows differences from upstream's scripts:
#  - The AFL cases' names contain ':', which a Windows program cannot open
#    (it means an NTFS stream). Every input is copied to a plain name first,
#    and as the outputs' second line names the input, that one header line
#    is left out of the comparison; the image data is compared byte for
#    byte as upstream does.
#  - MSYS's rewriting of path-like arguments is turned off.
#
#   port/tools/run_img_tests.sh OUTDIR
#
# OUTDIR is a build output directory, e.g. port/out/Rel_i386_cl1200 (build
# it with: build.cmd i386 img_test). Results go to OUTDIR/imgtest.

set -u
export MSYS2_ARG_CONV_EXCL='*'
export MSYS_NO_PATHCONV=1

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN=$(cd "$1" && pwd)
OUT="$BIN/imgtest"
rm -rf "$OUT"
mkdir -p "$OUT"
LOG="$OUT/test.log"
: > "$LOG"
if command -v cygpath > /dev/null 2>&1; then
	WOUT=$(cygpath -m "$OUT")
else
	WOUT=$OUT
fi
ERRORS=0

# same: compare two Netpbm files, leaving out line 2 (the input's name)
same()
{
	[ -f "$2" ] || return 1
	sed '2d' "$1" > "$OUT/_a"
	sed '2d' "$2" > "$OUT/_b"
	cmp -s "$OUT/_a" "$OUT/_b"
}

# ---- GIF ----
cd "$ROOT/core/libnsgif" || exit 2
TOT=0; PASS=0; FAIL=0; ERR=0
for GIF in test/data/*.gif test/ns-afl-gif/*.gif; do
	TOT=$((TOT + 1))
	REF=${GIF%.gif}
	cp "$GIF" "$OUT/_in.gif"
	"$BIN/test_nsgif_dec.exe" "$WOUT/_in.gif" "$WOUT/_out.ppm" \
		"$WOUT/_out.pbm" 2> "$OUT/_err"
	E=$?
	R=ok
	if [ "$E" -ne 0 ] && [ "$E" -ne 1 ]; then
		R="crash($E)"
	elif [ "$E" -eq 0 ]; then
		for X in ppm pbm; do
			if [ -f "$REF.$X" ] && ! same "$REF.$X" "$OUT/_out.$X"; then
				R="$X differs"
			fi
		done
	fi
	if [ "$R" = ok ] && [ -f "$REF.meta" ]; then
		sed -n 's/^stderr: \{0,1\}//p' "$REF.meta" | tr -d '\r' > "$OUT/_experr"
		tr -d '\r' < "$OUT/_err" > "$OUT/_goterr"
		cmp -s "$OUT/_experr" "$OUT/_goterr" || R="stderr differs"
	fi
	echo "GIF $GIF exit=$E $R" >> "$LOG"
	case "$R" in
	ok) if [ "$E" -eq 0 ]; then PASS=$((PASS + 1)); else FAIL=$((FAIL + 1)); fi ;;
	*) ERR=$((ERR + 1)); echo "Error $GIF: $R" ;;
	esac
done
echo "GIF  Tests:$TOT Pass:$PASS Fail(expected):$FAIL Error:$ERR"
ERRORS=$((ERRORS + ERR))

# ---- BMP and ICO ----
cd "$ROOT/core/libnsbmp" || exit 2
img_tests()
{
	KIND=$1; EXE=$2; MAXOK=$3; shift 3
	TOT=0; PASS=0; FAIL=0; ERR=0
	for F in "$@"; do
		TOT=$((TOT + 1))
		REF=${F%.*}.ppm
		cp "$F" "$OUT/_in"
		rm -f "$OUT/_out.ppm"
		if [ "$KIND" = ICO ]; then
			"$BIN/$EXE" "$WOUT/_in" 255 255 "$WOUT/_out.ppm" 2>> "$LOG"
		else
			"$BIN/$EXE" "$WOUT/_in" "$WOUT/_out.ppm" 2>> "$LOG"
		fi
		E=$?
		R=ok
		if [ "$E" -gt "$MAXOK" ]; then
			R="crash($E)"
		elif [ "$E" -eq 1 ]; then
			R="driver error"
		elif [ -f "$REF" ] && ! same "$REF" "$OUT/_out.ppm"; then
			R="ppm differs"
		fi
		echo "$KIND $F exit=$E $R" >> "$LOG"
		if [ "$R" = ok ]; then
			if [ "$E" -eq 0 ]; then PASS=$((PASS + 1)); else FAIL=$((FAIL + 1)); fi
		else
			ERR=$((ERR + 1))
			echo "Error $F: $R"
		fi
	done
	echo "$KIND  Tests:$TOT Pass:$PASS Fail(expected):$FAIL Error:$ERR"
	ERRORS=$((ERRORS + ERR))
}
img_tests BMP test_nsbmp_decode_bmp.exe 5 test/bmpsuite/*.bmp test/bmp/*.bmp \
	test/afl-bmp/*.bmp test/ns-afl-bmp/*.bmp
img_tests ICO test_nsbmp_decode_ico.exe 3 test/icons/*.ico test/afl-ico/*.ico \
	test/ns-afl-ico/*.ico

rm -f "$OUT/_in" "$OUT/_in.gif" "$OUT/_out.ppm" "$OUT/_out.pbm" "$OUT/_err" \
	"$OUT/_experr" "$OUT/_goterr" "$OUT/_a" "$OUT/_b"
echo "Log: $LOG"
[ "$ERRORS" -eq 0 ]
