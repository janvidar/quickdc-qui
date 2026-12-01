#!/bin/sh
#
## On the crash server: remove the symbols of nightlies older than a number of
## days. CI leaves a list of each build's symbols in builds/<channel>/, and only
## what a nightly's list names is ever removed: not what another build that is
## kept names too, not the newest nightly's, not a release's, and not what no
## list names. For the deploy user's crontab, e.g.
##
##   47 4 * * *  /home/deploy/prune-symbols.sh /var/lib/quickdc-crashd/symbols 90
##
##   prune-symbols.sh [-n] <symbols directory> [days, default 90]
##
## -n only says what would be removed.
#

set -eu
export LC_ALL=C

dry=
if [ "${1:-}" = -n ]; then dry=1; shift; fi
root=${1:?usage: prune-symbols.sh [-n] <symbols directory> [days]}
days=${2:-90}
case "$days" in ''|*[!0-9]*) echo "$0: not a number of days: $days" >&2; exit 2 ;; esac

cd -- "$root"
if [ ! -e builds ] && [ ! -L builds ]; then exit 0; fi

tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT

# A list that cannot be relied on might be what keeps a release's symbols, so
# it stops everything. Each find has a command of its own: set -e does not see
# one fail in a pipeline.
find builds ! -type d ! -type f > "$tmp/odd"
find builds -type f -name '*.txt' -size 0 >> "$tmp/odd"
find builds -name '*.txt' -regextype posix-extended \
	! -regex 'builds/[a-z]+/[A-Za-z0-9_.~+-]+\.txt' >> "$tmp/odd"
if [ -s "$tmp/odd" ]; then
	echo "$0: nothing removed, because of:" >&2
	cat "$tmp/odd" >&2
	exit 1
fi

find builds -type f -name '*.txt' > "$tmp/found"
sort "$tmp/found" > "$tmp/lists"
find builds -type f -path 'builds/nightly/*.txt' -printf '%T@ %p\n' > "$tmp/times"
newest=$(sort -rn "$tmp/times" | sed -n '1s/^[^ ]* //p')
find builds -type f -path 'builds/nightly/*.txt' -mtime +"$days" ! -path "$newest" > "$tmp/found"
sort "$tmp/found" > "$tmp/old"
[ -s "$tmp/old" ] || exit 0
comm -23 "$tmp/lists" "$tmp/old" > "$tmp/kept"

names() {
	while read -r list; do cat -- "$list" || return 1; done < "$1" > "$tmp/names"
	sort -u "$tmp/names"
}
names "$tmp/kept" > "$tmp/needed"
names "$tmp/old" > "$tmp/named"
comm -23 "$tmp/named" "$tmp/needed" > "$tmp/unneeded"

# The lists only ever narrow down what is found here, and find follows no links.
# By its own age as well, since a build being uploaded now may bring it again.
find . -mindepth 3 -maxdepth 3 -type f -mtime +"$days" -regextype posix-extended \
	-regex '\./[A-Za-z0-9_.+-]+/[0-9A-Fa-f]+/[A-Za-z0-9_.+-]+\.sym' -printf '%P\n' > "$tmp/found"
sort "$tmp/found" > "$tmp/store"
comm -12 "$tmp/unneeded" "$tmp/store" > "$tmp/remove"

while read -r file; do
	if [ -z "$dry" ]; then
		rm -f -- "$file"
		rmdir -- "${file%/*}" 2>/dev/null && rmdir -- "${file%%/*}" 2>/dev/null || :
	fi
	echo "${dry:+would have }removed $file"
done < "$tmp/remove"

# A list goes once nothing is left that it alone accounts for.
[ -z "$dry" ] || exit 0
while read -r list; do
	sort -u -- "$list" > "$tmp/names"
	comm -12 "$tmp/names" "$tmp/unneeded" > "$tmp/own"
	left=
	while read -r file; do
		if [ -e "$file" ]; then left=1; fi
	done < "$tmp/own"
	if [ -z "$left" ]; then
		rm -f -- "$list"
		echo "removed $list"
	fi
done < "$tmp/old"
