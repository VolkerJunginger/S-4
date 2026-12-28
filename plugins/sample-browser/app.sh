#!/bin/sh
# === LAUNCHER APP ===
# id: esc-sample-browser
# name: Sample Browser
# version: 1.0.0
# description: Enables MATERIAL sample loading for CLOUDS and BEADS. Launch to check installation.
# exec: sh ./app.sh status
# mode: foreground
# requires: launcher>=1.3.0
# install: sh ./app.sh install
# uninstall: sh ./app.sh uninstall
# === END ===
set -eu
fail() { echo "Sample Browser: $*" >&2; exit 1; }
root=/opt/launcher
[ "$LAUNCHER_ROOT" = "$root" ] && [ "$APP_DIR" = "$root/apps/esc-sample-browser" ] || fail "Unexpected Launcher layout"
hooks=$root/hooks
target=$hooks/esc_cornflakes_browser.so
lib=$APP_DIR/sample-browser.so
expected=0c545b25fd97dd09b43bf7bfb4e24a01b92f3c17fdbae66ae999cab187c06ec9
owned() { [ -L "$target" ] && [ "$(readlink "$target")" = "$lib" ]; }
check_file() {
    value=$(sha256sum "$1") || fail "Cannot read $1"
    [ "${value%% *}" = "$2" ] || fail "Unsupported or changed file: $1"
}
[ ! -L "$hooks" ] || fail "Unexpected hooks directory"
case "${1:-}" in
uninstall)
    if owned; then rm "$target"; fi
    exit 0 ;;
install|status) ;;
*) fail "Unknown action" ;;
esac
[ "$(uname -m)" = aarch64 ] || fail "Requires an ARM64 S-4"
case "$(cat /version)" in 2.2.0|v2.2.0) ;; *) fail "Requires OS 2.2.0";; esac
[ -f /usr/bin/S4-service ] || fail "Not an S-4"
grep -Fq '/opt/launcher/hooks/*.so' "$root/apps/factory/app.sh" || fail "No Factory hook support"
check_file /usr/bin/S4 3ae905d26cf3ac60ef67d4b579f0f95c7b06989eda832d12d00d52f668a4ca8f
check_file /usr/lib/libpd-multi.so 980ec5e13ea2624aa23e9f9aa491caeb9f527eb7981858dc9aa5292eac1edf4a
[ -f "$lib" ] && [ ! -L "$lib" ] || fail "Missing library"
check_file "$lib" "$expected"
if owned; then :
elif [ -L "$target" ]; then fail "Another installation owns the link"
elif [ -e "$target" ]; then
    [ -f "$target" ] || fail "Unexpected existing hook"
    check_file "$target" "$expected"
    echo "Identical standalone hook retained"
elif [ "$1" = install ]; then
    mkdir -p "$hooks"
    ln -s "$lib" "$target"
    owned || fail "Link verification failed"
else fail "Missing hook"
fi
if [ "$1" = status ] && [ -x "$root/bin/s4-overlay" ]; then
    "$root/bin/s4-overlay" toast "Sample Browser verified" -s 2 || :
fi
