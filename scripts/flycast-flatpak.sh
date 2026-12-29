#!/bin/sh
# Start Flycast from Flathub without the Flatpak sandbox, for headless Linux
# machines and containers that have no D-Bus session (where "flatpak run"
# fails). Uses the Flatpak runtime and its Mesa extension directly:
#
#   flatpak install flathub org.flycast.Flycast \
#       runtime/org.freedesktop.Platform.GL.default/x86_64/26.08
#   FLYCAST=scripts/flycast-flatpak.sh scripts/test-flycast.sh
# FAST: libraries to load first, for tests (saturn/tests/dc: fast.so, snd.so).
set -eu
branch=${FLATPAK_RUNTIME_BRANCH:-26.08}
APP=$(flatpak info -l org.flycast.Flycast)/files
RT=$(flatpak info -l "runtime/org.freedesktop.Platform/x86_64/$branch")/files
GL=$(flatpak info -l "runtime/org.freedesktop.Platform.GL.default/x86_64/$branch")/files
LIBS=$GL/lib:$RT/lib/x86_64-linux-gnu:$RT/lib/x86_64-linux-gnu/pulseaudio:$APP/lib
export LIBGL_DRIVERS_PATH=$GL/lib/dri
export __EGL_VENDOR_LIBRARY_DIRS=$GL/share/glvnd/egl_vendor.d
export GBM_BACKENDS_PATH=$GL/lib/gbm
exec "$RT/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2" --library-path "$LIBS" ${FAST:+--preload "$FAST"} "$APP/bin/flycast" "$@"
