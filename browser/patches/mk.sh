#!/usr/bin/env bash
# For work on NetSurf itself: writes the changes in the source tree since the
# last commit of the git repository in there as a patch.
#   browser/patches/mk.sh 0005-name FILE...       (FILE as in netsurf/content/fetch.c)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
name=$1; shift
git -C "$here/../../build/browser/netsurf-all-3.11" diff --no-color --no-ext-diff HEAD -- "$@" >"$here/$name.patch"
