#!/bin/sh
#
## Breakpad symbols for the crash reports: Mozilla's dump_syms, pinned and
## checked, over one module's debug information, into a symbol store laid out as
## <module>/<debug-id>/<module>.sym, which is where minidump-stackwalk looks.
##
##   symbols.sh <store> <binary> [<its debug file>]
##   symbols.sh -a <arch> <store> <binary>   one architecture of a universal Mach-O
##
## Linux: the stripped binary and its .debug file, or a binary that still has its
## debug information. macOS: the DWARF file in a .dSYM, once per architecture.
## Windows: the .pdb, with the .exe beside it.
#

set -eu

version=v2.3.9
arch=
case "${1:-}" in
	-a) arch=${2:?-a needs an architecture}; shift 2 ;;
	-h|--help) sed -n 's/^## \{0,1\}//p' "$0"; exit 0 ;;
esac
[ $# -ge 2 ] || { sed -n 's/^## \{0,1\}//p' "$0" >&2; exit 2; }
store=$1
shift

here=$(cd -- "$(dirname -- "$0")" && pwd)
tools="$here/../build/symbols-tools"
mkdir -p "$tools" "$store"

case "$(uname -s)-$(uname -m)" in
	Linux-x86_64)
		asset=dump_syms-x86_64-unknown-linux-gnu.tar.xz
		sum=0fc852a86b00337407d9d423cc388a24c3b489ccaaedcf92623cad57af5ca8ad ;;
	Darwin-arm64)
		asset=dump_syms-aarch64-apple-darwin.tar.xz
		sum=4945b7e5de0d7ad403822635f0fb912b69990fc412741ff2b7b512e168c40a32 ;;
	Darwin-x86_64)
		asset=dump_syms-x86_64-apple-darwin.tar.xz
		sum=e255caf99e403b31613c756babcead8463f6e600c1a9e1e5531fbe27a7e29cf2 ;;
	MINGW*|MSYS*|CYGWIN*)
		asset=dump_syms-x86_64-pc-windows-msvc.zip
		sum=bdf48486220708808a3e00aec78856ee1cce096189d47a1e2cb1c635f93bacc7 ;;
	*) echo "$0: no pinned dump_syms for $(uname -s) $(uname -m)" >&2; exit 1 ;;
esac

sha256() {
	if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1
}

archive="$tools/$asset"
if [ ! -f "$archive" ] || [ "$(sha256 "$archive")" != "$sum" ]; then
	curl -fsSL -o "$archive" "https://github.com/mozilla/dump_syms/releases/download/$version/$asset"
	if [ "$(sha256 "$archive")" != "$sum" ]; then
		echo "$0: $asset does not have the checksum it was pinned with" >&2
		rm -f "$archive"
		exit 1
	fi
fi
dump_syms=$(find "$tools" -type f \( -name dump_syms -o -name dump_syms.exe \) | head -n 1)
if [ -z "$dump_syms" ]; then
	case "$asset" in
		*.zip) if command -v unzip >/dev/null 2>&1; then (cd "$tools" && unzip -qo "$asset"); else 7z x -y -bso0 -o"$tools" "$archive"; fi ;;
		*) tar -C "$tools" -xJf "$archive" ;;
	esac
	dump_syms=$(find "$tools" -type f \( -name dump_syms -o -name dump_syms.exe \) | head -n 1)
fi

set -- --inlines --store "$store" "$@"
[ -z "$arch" ] || set -- --arch "$arch" "$@"
"$dump_syms" "$@"

find "$store" -name '*.sym' -exec head -n 1 {} \;
