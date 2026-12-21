#!/bin/sh
#
## On the crash server: remove the symbols of nightlies older than a number of
## days. CI leaves a list of each build's symbols in builds/<channel>/, and only
## what a nightly's list names is ever removed: not what another build that is
## kept names too, not the newest nightly's, not a release's, and not what no
## list names. For the deploy user's crontab, e.g.
##
##   47 4 * * *  /home/deploy/prune-symbols.sh -s 20G /var/lib/quickdc-crashd/symbols 90
##
##   prune-symbols.sh [-n] [-s size] <symbols directory> [days, default 90]
##
## -n only says what would be removed.
## -s keeps the symbols within a size, in bytes or with K, M or G: where what is
##    left after the days would still be more, the oldest nightlies go too, one
##    at a time until it fits - still never the newest nightly's, a release's, or
##    anything uploaded in the last day. What cannot be made to fit is said, and
##    left.
#

set -eu
export LC_ALL=C

dry=
cap=
while getopts ns: option; do
	case "$option" in
		n) dry=1 ;;
		s) cap=$OPTARG ;;
		*) exit 2 ;;
	esac
done
shift $((OPTIND - 1))
root=${1:?usage: prune-symbols.sh [-n] [-s size] <symbols directory> [days]}
days=${2:-90}
case "$days" in ''|*[!0-9]*) echo "$0: not a number of days: $days" >&2; exit 2 ;; esac

if [ -n "$cap" ]; then
	case "$cap" in
		*[!0-9KMG]*|[KMG]*|*[KMG]?*) echo "$0: not a size: $cap" >&2; exit 2 ;;
		*K) cap=$((${cap%K} * 1024)) ;;
		*M) cap=$((${cap%M} * 1024 * 1024)) ;;
		*G) cap=$((${cap%G} * 1024 * 1024 * 1024)) ;;
	esac
fi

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

names() {
	while read -r list; do cat -- "$list" || return 1; done < "$1" > "$tmp/names"
	sort -u "$tmp/names"
}

# The lists only ever narrow down what is found here, and find follows no links.
symbols() {
	find . -mindepth 3 -maxdepth 3 -type f "$@" -regextype posix-extended \
		-regex '\./[A-Za-z0-9_.+-]+/[0-9A-Fa-f]+/[A-Za-z0-9_.+-]+\.sym' -printf '%P\n' > "$tmp/found"
	sort "$tmp/found"
}

# What the lists in old account for alone, among the symbol files in $1.
plan() {
	comm -23 "$tmp/lists" "$tmp/old" > "$tmp/kept"
	names "$tmp/kept" > "$tmp/needed"
	names "$tmp/old" > "$tmp/named"
	comm -23 "$tmp/named" "$tmp/needed" > "$tmp/unneeded"
	comm -12 "$tmp/unneeded" "$1" > "$tmp/remove"
}

# By its own age as well, since a build being uploaded now may bring it again.
symbols -mtime +"$days" > "$tmp/aged"
plan "$tmp/aged"

if [ -n "$cap" ]; then
	# Within a day rather than the days: the cap is there for a store that is full now.
	symbols -mtime +0 > "$tmp/day"
	find . -mindepth 3 -maxdepth 3 -type f -regextype posix-extended \
		-regex '\./[A-Za-z0-9_.+-]+/[0-9A-Fa-f]+/[A-Za-z0-9_.+-]+\.sym' -printf '%s %P\n' > "$tmp/sizes"
	left() {
		awk -v remove="$tmp/remove" '
			BEGIN { while ((getline name < remove) > 0) gone[name] = 1 }
			!($2 in gone) { n += $1 }
			END { printf "%.0f\n", n }' "$tmp/sizes"
	}

	# The nightlies the cap may take as well, oldest first, never the newest.
	sort -n "$tmp/times" | sed 's/^[^ ]* //' > "$tmp/older"

	while [ "$(left)" -gt "$cap" ]; do
		next=
		while read -r list; do
			[ "$list" = "$newest" ] && continue
			grep -qxF -- "$list" "$tmp/old" && continue
			next=$list
			break
		done < "$tmp/older"

		if [ -z "$next" ]; then
			echo "$0: $(left) bytes are left, over the $cap allowed: what remains is kept" >&2
			break
		fi

		echo "$next" >> "$tmp/old"
		sort -o "$tmp/old" "$tmp/old"
		plan "$tmp/day"
	done
fi

[ -s "$tmp/old" ] || exit 0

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
