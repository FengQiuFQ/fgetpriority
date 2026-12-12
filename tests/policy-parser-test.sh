#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
actual=$(printf '%s\n' \
    'package:android uid:1000' \
    'package:system.one uid:10124' \
    'package:system.shared uid:10124' \
    'package:system.work uid:1010124' \
    'package:system.two uid:19999' | awk -f module/system-app-ids.awk)
[ "$actual" = '10124,19999' ]
for input in '' 'Error: service unavailable' 'package:system uid:-1' \
    'package:system uid:2147483648' 'package:system uid:abc' \
    'package:android uid:1000'; do
    if printf '%s\n' "$input" | awk -f module/system-app-ids.awk >/dev/null; then
        exit 1
    fi
done
if printf '%s\n' 'package:system.one uid:10124' 'invalid output' | \
    awk -f module/system-app-ids.awk >/dev/null; then
    exit 1
fi
if awk 'BEGIN { for (i=10000; i<11025; ++i) print "package:p" i " uid:" i }' | \
    awk -f module/system-app-ids.awk >/dev/null; then
    exit 1
fi
printf '%s\n' 'PASS: actual PackageManager UID-policy parser'
