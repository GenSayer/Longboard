#!/bin/sh
# Runs libsvgtiny's own test images (test/data and the 881 AFL cases in
# test/ns-afl-svg) through its svg2mvg test program on several builds and
# compares the MVG each one writes.
#
#   port/tools/run_svg_tests.sh BUILD...
#
# A BUILD is one of:
#   orig   host gcc, every library as committed in its git repository
#          (libsvgtiny, libdom with its expat binding, libwapcaplet,
#          libparserutils and libexpat: upstream, no C89 work)
#   port   host gcc, the working tree, built the way the port builds it
#          (strict-ish C89 with ns_c89.h forced in)
#   PATH   an svg2mvg.exe built by the MSVC build (build.cmd ... svg_test);
#          absolute path
#
# Both host builds use the port's generated colour table and parserutils
# aliases (port/generated) and the port's expat_config.h, since upstream
# makes those at build time with gperf, perl and CMake.
#
# Prints a summary per build and every image where the builds disagree:
# a different exit status or different MVG output.  Output that differs
# from the first build's only in how the C runtime prints numbers
# (1e+038, 1.#INF) or in the last digits FPU rounding changes is counted
# separately; port/tools/mvgcmp.py decides.  libsvgtiny's own
# runtest.sh additionally compares a few images against committed .mvg
# files; that check is repeated here for the first build given.

set -e
PORT=$(cd "$(dirname "$0")/.." && pwd)
ROOT=$(cd "$PORT/.." && pwd)
OUT="$PORT/out/host/svg"
mkdir -p "$OUT"

LIBS="libsvgtiny libdom libwapcaplet libparserutils libexpat"

# libdir LIB: where LIB is in the working tree
libdir() {
	if [ "$1" = libexpat ]; then
		echo "$ROOT/thirdparty/$1"
	else
		echo "$ROOT/core/$1"
	fi
}

# compile_lib TREE STAGE OBJDIR CFLAGS...: one object per source, each
# library with only its own include paths (libdom and libparserutils both
# have a src/utils/utils.h)
compile_set() {
	objdir="$1"; shift
	incs="$1"; shift
	mkdir -p "$objdir"
	for src in "$@"; do
		obj="$objdir/$(echo "$src" | tr '/:' '__').o"
		gcc $CFLAGS $incs -c "$src" -o "$obj"
	done
}

build_tree() {
	# $1 = tree root, $2 = dir with dom/bindings/xml/*.h, $3 = output dir
	t="$1"; st="$2"; o="$3"
	gen="$ROOT/port/generated"
	# the working tree keeps the libraries in core/ and thirdparty/; the
	# staged upstream copies (build_orig) sit side by side
	if [ "$t" = "$ROOT" ]; then
		for l in $LIBS; do eval "L_$l=\$(libdir $l)"; done
	else
		for l in $LIBS; do eval "L_$l=\$t/$l"; done
	fi
	compile_set "$o/obj/svgtiny" "-I$L_libsvgtiny/include -I$L_libsvgtiny/src -I$gen/libsvgtiny/src -I$L_libdom/include -I$st -I$L_libwapcaplet/include" \
		$(ls "$L_libsvgtiny"/src/*.c)
	compile_set "$o/obj/dom" "-I$L_libdom/include -I$L_libdom/src -I$L_libwapcaplet/include -I$L_libparserutils/include" \
		$(find "$L_libdom/src" -name '*.c')
	compile_set "$o/obj/domxml" "-I$L_libdom/include -I$L_libdom/src -I$L_libdom/bindings/xml -I$L_libwapcaplet/include -I$L_libexpat/expat/lib" \
		"$L_libdom/bindings/xml/expat_xmlparser.c"
	compile_set "$o/obj/wapcaplet" "-I$L_libwapcaplet/include -I$L_libwapcaplet/src" \
		$(ls "$L_libwapcaplet"/src/*.c)
	compile_set "$o/obj/parserutils" "-I$L_libparserutils/include -I$L_libparserutils/src -I$gen/libparserutils/src/charset" \
		$(find "$L_libparserutils/src" -name '*.c')
	compile_set "$o/obj/expat" "-I$L_libexpat/expat/lib -I$ROOT/port/config/libexpat" \
		"$L_libexpat/expat/lib/xmlparse.c" "$L_libexpat/expat/lib/xmlrole.c" \
		"$L_libexpat/expat/lib/xmltok.c" "$L_libexpat/expat/lib/xcs.c"
	compile_set "$o/obj/test" "-I$L_libsvgtiny/include" "$L_libsvgtiny/test/svg2mvg.c"
	gcc $(find "$o/obj" -name '*.o') -lm -o "$o/svg2mvg"
}

DEFS="-DWITHOUT_ICONV_FILTER -DXML_STATIC -D_GNU_SOURCE -DNDEBUG"

build_orig() {
	o="$OUT/orig"
	rm -rf "$o/obj"
	mkdir -p "$o/stage/dom/bindings/xml"
	for l in $LIBS; do
		mkdir -p "$o/$l"
		# libexpat's top level has symlinks Cygwin tar can't make; only
		# its lib/ is needed
		if [ "$l" = libexpat ]; then
			git -C "$(libdir $l)" archive HEAD expat/lib | tar -x -C "$o/$l"
		else
			git -C "$(libdir $l)" archive HEAD | tar -x -C "$o/$l"
		fi
	done
	cp "$o"/libdom/bindings/xml/*.h "$o/stage/dom/bindings/xml/"
	CFLAGS="-O2 -std=gnu99 -w $DEFS"
	build_tree "$o" "$o/stage" "$o"
}

build_port() {
	o="$OUT/port"
	rm -rf "$o/obj"
	mkdir -p "$o"
	CFLAGS="-O2 -std=gnu89 -w $DEFS -include $PORT/include/ns_c89.h -I$PORT/include -I$PORT/include/c89"
	build_tree "$ROOT" "$PORT/stage/include" "$o"
}

runners=""
names=""
for b in "$@"; do
	case "$b" in
	orig) build_orig; runners="$runners $OUT/orig/svg2mvg"; names="$names orig" ;;
	port) build_port; runners="$runners $OUT/port/svg2mvg"; names="$names port" ;;
	*) runners="$runners $b"; names="$names $(basename "$(dirname "$b")")" ;;
	esac
done

cd "$ROOT/core/libsvgtiny"
i=0
for r in $runners; do
	i=$((i + 1))
	mkdir -p "$OUT/mvg$i"
done

total=0
differ=0
near=0
refbad=0
for svg in test/data/*.svg test/ns-afl-svg/*.svg; do
	total=$((total + 1))
	leaf=$(basename "$svg" .svg)
	i=0
	line="$svg"
	first=""
	same=1
	for r in $runners; do
		i=$((i + 1))
		outf="$OUT/mvg$i/$leaf.mvg"
		rm -f "$outf"
		if timeout -s KILL 60 "$r" "$svg" 1.0 "$outf" > /dev/null 2>&1; then
			code=0
		else
			code=$?
		fi
		sum="$code:$( [ -f "$outf" ] && tr -d '\r' < "$outf" | md5sum | cut -c1-8 || echo none)"
		line="$line $sum"
		if [ -z "$first" ]; then
			first="$sum"
			ref="test/data/$leaf.mvg"
			if [ -f "$ref" ] && ! tr -d '\r' < "$outf" | cmp -s - "$ref"; then
				refbad=$((refbad + 1))
				echo "REFERENCE MISMATCH $svg"
			fi
		elif [ "$sum" != "$first" ]; then
			# same exit status and output equivalent once the C
			# runtime's number spelling and FPU rounding are allowed
			# for (mvgcmp.py)?
			why=""
			if [ "${sum%%:*}" = "${first%%:*}" ] && [ -f "$outf" ] &&
					why=$(python3 "$PORT/tools/mvgcmp.py" "$OUT/mvg1/$leaf.mvg" "$outf"); then
				near=$((near + 1))
			else
				same=0
				line="$line [${why:-exit status}]"
			fi
		fi
	done
	if [ $same -eq 0 ]; then
		differ=$((differ + 1))
		echo "DIFFER $line"
	fi
done
echo "builds:$names"
echo "images: $total, differing between builds: $differ, reference .mvg mismatches (first build): $refbad"
echo "outputs equal only within mvgcmp.py's tolerance (number spelling, last-digit rounding): $near"
