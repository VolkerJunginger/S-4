#!/bin/sh
# Read-only runtime/firmware gate before the upstream installer makes changes.
set -eu
PKG=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
fail() { echo "Link test package: $*" >&2; exit 1; }
[ "$(uname -m)" = aarch64 ] || fail "requires an aarch64 S-4"
[ -x /usr/bin/S4-service ] || fail "S-4 service missing"
VERSION=$(tr -d '\r\n ' </version)
case "$VERSION" in v2.2.0|2.2.0) ;; *) fail "firmware $VERSION is not this test package's v2.2.0 reference" ;; esac
[ -f /usr/share/fonts/Torso-Display-Light.ttf ] || fail "S-4 display font missing"
[ -x /usr/bin/python3 ] || fail "Python 3 missing"
python3 -c 'import sys; assert sys.version_info >= (3,9)' || fail "requires Python 3.9 or newer"
(cd "$PKG" && sha256sum -c SHA256SUMS > /tmp/s4-link-preflight-sums.log 2>&1) || fail "package checksum mismatch; recopy the USB files"
unset LD_PRELOAD LD_LIBRARY_PATH
while IFS= read -r binary; do
  [ -f "$PKG/$binary" ] || fail "missing $binary"
  directory=$(dirname "$PKG/$binary")
  LD_LIBRARY_PATH="$directory/lib:$directory" /lib/ld-linux-aarch64.so.1 --list "$PKG/$binary" > /tmp/s4-link-preflight-loader.log 2>&1 || {
    cat /tmp/s4-link-preflight-loader.log >&2
    fail "runtime libraries are incompatible with $binary; nothing installed"
  }
done < "$PKG/ELF-LIST.txt"
"$PKG/apps/link/s4-linkd" --sdk-check || fail "Link SDK initialization failed; nothing installed"
"$PKG/apps/link/link-ui" --preflight || fail "Link UI loader check failed; nothing installed"
echo "Link test package preflight PASS ($VERSION, aarch64)"
