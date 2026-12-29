#!/usr/bin/env bash
# Checks the ad blocker on the PC with the list of the browser.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d); trap 'rm -rf -- "$tmp"' EXIT
sed "s|/cd/res/ads.bin|$PWD/ads/ads.bin|" dc/ads_dc.c >"$tmp/ads_dc.c"
${CC:-gcc} -Wall -fsanitize=address,undefined -iquote dc/include -include strings.h -o "$tmp/t" tests/ads.c "$tmp/ads_dc.c"
"$tmp/t"
