#!/bin/sh
#
# The Tor that QuickDC's Tor mode runs (docs/tor.md, phase 3): the Tor Project's
# expert bundle for one platform, checked against the checksum pinned below, with
# what QuickDC needs of it copied into a directory that goes beside the program
# as tor/ - the executable, the libraries it loads from beside itself, and the
# licences. Not the pluggable transports (bridges are not offered yet) or the
# GeoIP files, which a client uses only to exclude countries.
#
#   packaging/tor/fetch.sh [--keep] linux-x86_64|macos-universal|macos-aarch64|macos-x86_64|windows-x86_64 DIR
#
# DIR is replaced, and a file "version" in it says what it holds; with --keep, a
# DIR that already holds this version for this platform is left as it is.
#
# Updating: take the new version's sha256sums-signed-build.txt and its .asc from
# https://dist.torproject.org/torbrowser/VERSION/, check the signature against
# the Tor Browser Developers key (EF6E 286D DA85 EA2A 4BA7  DE68 4E2C 6E87 9329 8290),
# and copy the expert bundles' lines into the table below.
#

set -eu

VERSION=16.0.4

sum_for() {
	case "$1" in
	linux-x86_64)   echo a5ac5838df392c793e98170ff86b4de01d85e9ac11a6471e5c8b6b60c83fc6c7 ;;
	macos-aarch64)  echo cad68d130daeaa24a10a6dd3c42174f5c20cbc0a91e84a9e0a88422fafebf0c8 ;;
	macos-x86_64)   echo ef8d2b4e251b4649816caccac4b1006c0b44aa1d61ee7f08f3e10bb7724a6fd0 ;;
	windows-x86_64) echo a604c095282582fb7a466a47c945715f0ea148cbe8bbfe71a070970c702dbbd9 ;;
	*) return 1 ;;
	esac
}

keep=
[ "${1:-}" = --keep ] && { keep=1; shift; }
[ $# -eq 2 ] || { echo "usage: $0 [--keep] PLATFORM DIR" >&2; exit 2; }
platform=$1
dest=$2
case "$dest" in ""|/) echo "$0: will not replace '$dest'" >&2; exit 2 ;; esac

if [ -n "$keep" ] && [ "$(cat "$dest/version" 2>/dev/null)" = "$VERSION $platform" ]; then
	exit 0
fi

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
cache="$root/build/tor-bundle/$VERSION"
mkdir -p "$cache"

# The unpacked bundles are mostly what is left out, and are not kept.
unpacked="$cache/unpacked.$$"
trap 'rm -rf "$unpacked"' EXIT

sha256() {
	if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | cut -d' ' -f1
	else shasum -a 256 "$1" | cut -d' ' -f1
	fi
}

# The bundle for one architecture, unpacked; its directory is printed.
unpack() {
	arch=$1
	sum=$(sum_for "$arch") || { echo "$0: no Tor bundle for $arch" >&2; exit 2; }
	file="tor-expert-bundle-$arch-$VERSION.tar.gz"

	if [ ! -f "$cache/$file" ] || [ "$(sha256 "$cache/$file")" != "$sum" ]; then
		curl -fsSL -o "$cache/$file.part" "https://dist.torproject.org/torbrowser/$VERSION/$file"
		mv "$cache/$file.part" "$cache/$file"
	fi
	if [ "$(sha256 "$cache/$file")" != "$sum" ]; then
		echo "$0: $file does not have the checksum it was pinned with" >&2
		rm -f "$cache/$file"
		exit 1
	fi

	mkdir -p "$unpacked/$arch"
	tar -xzf "$cache/$file" -C "$unpacked/$arch"
	echo "$unpacked/$arch"
}

rm -rf "$dest"
mkdir -p "$dest/licences"

case "$platform" in
linux-x86_64)
	from=$(unpack linux-x86_64)
	cp "$from/tor/tor" "$from"/tor/lib*.so* "$dest/"
	;;
windows-x86_64)
	from=$(unpack windows-x86_64)
	cp "$from/tor/tor.exe" "$dest/"
	;;
macos-aarch64|macos-x86_64)
	from=$(unpack "$platform")
	cp "$from/tor/tor" "$from"/tor/libevent-*.dylib "$dest/"
	;;
macos-universal)
	arm=$(unpack macos-aarch64)
	intel=$(unpack macos-x86_64)
	from=$arm
	lipo -create "$arm/tor/tor" "$intel/tor/tor" -output "$dest/tor"
	for lib in "$arm"/tor/libevent-*.dylib; do
		name=$(basename "$lib")
		lipo -create "$lib" "$intel/tor/$name" -output "$dest/$name"
	done
	;;
*)
	echo "$0: no Tor bundle for $platform" >&2
	exit 2
	;;
esac

for licence in tor libevent openssl zlib; do
	[ -f "$from/docs/$licence.txt" ] && cp "$from/docs/$licence.txt" "$dest/licences/"
done
# The tarballs are owner-only, and an installation is for every user.
find "$dest" -type d -exec chmod 755 {} +
find "$dest" -type f -exec chmod 644 {} +
for program in "$dest/tor" "$dest/tor.exe"; do [ -f "$program" ] && chmod 755 "$program"; done
echo "$VERSION $platform" >"$dest/version"

echo "Tor $VERSION ($platform) in $dest"
