#!/bin/sh
# Runs quickjs-ng's own tests (quickjs/tests/*.js) through port/test/qjs_run
# on several builds of the engine and prints one line per test with each
# build's result, so differences stand out.
#
#   port/tools/run_qjs_tests.sh BUILD...
#
# A BUILD is one of:
#   orig   host gcc, quickjs as staged in git (v0.18.0 + fixes, no C89 work)
#   port   host gcc, quickjs as it is in the working tree (the C89 port)
#   PATH   a qjs_run.exe built by the MSVC build (build.cmd ... qjs_test)
#
# Tests that need the real quickjs-libc (files, signals, workers, bjson)
# are skipped; qjs_run only stubs qjs:std.gc/evalScript and qjs:os.platform.

set -e
PORT=$(cd "$(dirname "$0")/.." && pwd)
ROOT=$(cd "$PORT/.." && pwd)
OUT="$PORT/out/host/qjs"
mkdir -p "$OUT/orig" "$OUT/port"
QJS_SRC="quickjs.c libregexp.c libunicode.c dtoa.c"

build_orig() {
	# the staged (index) version of each file: upstream plus the three
	# post-release fixes, before any C89 changes
	for f in $QJS_SRC quickjs.h cutils.h list.h libregexp.h \
			libregexp-opcode.h libunicode.h libunicode-table.h dtoa.h \
			quickjs-atom.h quickjs-opcode.h quickjs-c-atomics.h \
			builtin-array-fromasync.h builtin-iterator-zip.h \
			builtin-iterator-zip-keyed.h; do
		git -C "$ROOT/thirdparty/quickjs" show ":$f" > "$OUT/orig/$f"
	done
	gcc -O2 -std=gnu11 -w -D_GNU_SOURCE -I"$OUT/orig" \
		"$PORT/test/qjs_run.c" $(for f in $QJS_SRC; do echo "$OUT/orig/$f"; done) \
		-lm -o "$OUT/orig/qjs_run"
}

build_port() {
	gcc -O2 -std=gnu89 -w -D_GNU_SOURCE -DJS_NO_THREADS -DJS_NO_X87_FPCW \
		-include "$PORT/include/ns_c89.h" -I"$PORT/include" \
		-I"$PORT/include/c89" -I"$ROOT/thirdparty/quickjs" -include alloca.h \
		"$PORT/test/qjs_run.c" "$PORT/src/ns_c89.c" \
		$(for f in $QJS_SRC; do echo "$ROOT/thirdparty/quickjs/$f"; done) \
		-lm -o "$OUT/port/qjs_run"
}

runners=""
for b in "$@"; do
	case "$b" in
	orig) build_orig; runners="$runners $OUT/orig/qjs_run" ;;
	port) build_port; runners="$runners $OUT/port/qjs_run" ;;
	*) runners="$runners $b" ;;
	esac
done

SKIP="test_std.js test_worker.js test_worker_module.js microbench.js test_bjson.js"
cd "$ROOT/thirdparty/quickjs"
for t in tests/*.js; do
	n=$(basename "$t")
	case " $SKIP " in *" $n "*) continue ;; esac
	# fixtures and helpers are imported by tests, not tests themselves
	case "$n" in assert.js|fixture_*|empty.js|destructured-export.js|import-attributes-identity.js) continue ;; esac
	line="$n"
	for r in $runners; do
		if timeout 120 "$r" "$t" > /dev/null 2>&1; then res=PASS; else res=FAIL; fi
		line="$line $res"
	done
	echo "$line"
done
