#!/bin/sh
# Runs each section of quickjs/tests/test_builtin.js by itself through a
# qjs_run and prints PASS or FAIL for each.  Plain test_builtin.js stops at its
# first failure, and it fails early here because qjs_run has no `qjs` global,
# so run_qjs_tests.sh never reaches test_regexp, test_date and the rest.
#
#   port/tools/run_qjs_builtin.sh path/to/qjs_run.exe
#
# Compare the output of two builds.  These five fail on the unchanged port,
# with MSVC 4.1 and 6: test_string (no `qjs`), test_math (Math.fround),
# test_exception_source_pos, test_exception_prepare_stack and
# test_exception_stack_size_limit.

set -e
PORT=$(cd "$(dirname "$0")/.." && pwd)
QJS=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
cd "$PORT/../thirdparty/quickjs"
trap 'rm -f tests/z_each.js' EXIT
sed -E "s/^(test[a-z_0-9]*)\(\);[[:space:]]*$/try { \1(); print('PASS \1'); } catch (e) { print('FAIL \1 ' + e); }/" \
	tests/test_builtin.js > tests/z_each.js
"$QJS" tests/z_each.js 2>&1
