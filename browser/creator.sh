#!/usr/bin/env bash
# Puts the browser made by build.sh into the image creator:
#   browser/creator.sh [FOLDER]        (default tools/gdicreator/resources/browser)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=${OUT:-$here/../build/browser}
to=${1:-$here/../tools/gdicreator/resources/browser}
set +u; . "${KOS_DIR:-$HOME/kallistios}/environ.sh"; set -u
res=$(ls -d "$out"/netsurf-all-*/netsurf/frontends/framebuffer/res)
mkdir -p "$to"
sh-elf-objcopy -O binary -R .stack "$out/netsurf.elf" "$to/1ST_READ.BIN"
[ -x "$KOS_BASE/utils/makeip/makeip" ] || make -C "$KOS_BASE/utils/makeip" >/dev/null
"$KOS_BASE/utils/makeip/makeip" -f -g "DREAMCAST BROWSER" -c "PASCAL PAPARA" "$to/IP.BIN" >/dev/null
for f in default.css internal.css quirks.css licence.html credits.html netsurf.png; do
    install -m 644 "$(realpath "$res/$f")" "$to/$f"
done
install -m 644 "$(realpath "$res/en/Messages")" "$to/Messages"
install -m 644 "$(realpath "$res/de/Messages")" "$to/Messages.de"
install -m 644 "$here/Choices" "$here"/pages/start.*.html "$here/ui/ui.bin" "$here/ui/page.bin" "$here/ui/page_font_licence.txt" \
    "$here/ads/ads.bin" "$here/ads/adblock.css" "$to/"
install -m 644 "$here/ads/licence.txt" "$to/ads_licence.txt"
install -m 644 "$out"/quickjs-*/LICENSE "$to/quickjs_licence.txt"
