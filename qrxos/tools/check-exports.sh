#!/usr/bin/env bash
# Fails when a program needs names the kernel does not offer. usage: check-exports.sh EXPORTS.c PROGRAM...
set -o pipefail
have=$(grep -o '{ *"[^"]*"' "$1" | sed 's/.*"\(.*\)"/\1/' | LC_ALL=C sort -u); shift; bad=0
for p in "$@"; do
  miss=$(sh-elf-nm -u "$p" | awk '{print $NF}' | LC_ALL=C sort -u | LC_ALL=C comm -23 - <(echo "$have")) || exit 2
  [ -z "$miss" ] || { echo "error: $p needs what the kernel does not have:" $miss >&2; bad=1; }
done
exit $bad
