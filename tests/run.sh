#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT HUP INT TERM
${CC:-cc} -std=gnu11 -Wall -Wextra -Werror -fno-builtin -Itests/stubs \
    tests/branch_patch_test.c -o "$build/branch_patch_test"
"$build/branch_patch_test"
for script in module/*.sh; do sh -n "$script"; done
sh tests/policy-parser-test.sh
printf '%s\n' 'PASS: production branch-patch, raw lifecycle, UID-policy and package-parser tests; shell syntax'
