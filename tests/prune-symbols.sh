#!/bin/sh
#
## packaging/server/prune-symbols.sh over a symbol store made up for it.
##
##   prune-symbols.sh <source root>
#

set -eu

prune=$(cd -- "$1" && pwd)/packaging/server/prune-symbols.sh
work=$(mktemp -d)
trap 'chmod -R u+rwx "$work"; rm -rf -- "$work"' EXIT
failed=0

# sym <age in days> <path>; list <age in days> <channel/name> <path>...
sym() { mkdir -p "$(dirname "$2")"; echo MODULE > "$2"; touch -d "$1 days ago" "$2"; }
list() {
	age=$1; to=builds/$2.txt; shift 2
	mkdir -p "$(dirname "$to")"; printf '%s\n' "$@" > "$to"; touch -d "$age days ago" "$to"
}
store() { rm -rf "$work/s"; mkdir "$work/s"; cd "$work/s"; }
run() { status=0; "$prune" "$@" > "$work/out" 2>&1 || status=$?; }
check() { if ! eval "$2"; then echo "FAIL: $1"; cat "$work/out"; failed=1; fi; }
kept() { check "$1: $2 is kept" "[ -f '$2' ]"; }
gone() { check "$1: $2 is removed" "[ ! -e '$2' ]"; }

ordinary() {
	store
	sym 100 app/A1/app.sym;      list 100 nightly/old app/A1/app.sym app/A2/app.sym app/AA/app.sym lib/B1/lib.sym
	sym 100 app/A2/app.sym;      list 200 stable/1.0 app/A2/app.sym app/A3/app.sym
	sym 200 app/A3/app.sym
	sym 5 app/AA/app.sym;        list 5 nightly/new app/AA/app.sym
	sym 300 app/A4/app.sym       # in no list
	sym 80 app/A5/app.sym;       list 80 nightly/recent app/A5/app.sym
	sym 100 lib/B1/lib.sym
}

ordinary; run -n . 90
check "dry run succeeds" '[ $status = 0 ]'
check "dry run names what would go" 'grep -q "would have removed app/A1/app.sym" "$work/out"'
kept "dry run" app/A1/app.sym; kept "dry run" builds/nightly/old.txt

ordinary; run . 90
check "succeeds" '[ $status = 0 ]'
gone "old nightly" app/A1; gone "old nightly" lib; gone "old nightly" builds/nightly/old.txt
kept "shared with a release" app/A2/app.sym; kept "release" app/A3/app.sym
kept "release" builds/stable/1.0.txt; kept "shared with a new nightly" app/AA/app.sym
kept "in no list" app/A4/app.sym; kept "80 days" app/A5/app.sym; kept "80 days" builds/nightly/recent.txt

store; sym 400 app/A1/app.sym; list 400 nightly/a app/A1/app.sym
sym 300 app/A2/app.sym; list 300 nightly/z-older-name app/A2/app.sym; touch -d '500 days ago' builds/nightly/z-older-name.txt
run . 90
kept "newest nightly" app/A1/app.sym; kept "newest nightly" builds/nightly/a.txt; gone "not the newest" app/A2

store; list 1 nightly/new app/A9/app.sym; sym 2 app/A1/app.sym; list 100 nightly/old app/A1/app.sym
run . 90
kept "uploaded again" app/A1/app.sym; kept "uploaded again, so its list too" builds/nightly/old.txt

# What a list says must not reach outside the store, nor anything but symbols.
store; list 1 nightly/new app/A9/app.sym
sym 100 ../outside/A1/x.sym; ln -s ../outside link; sym 100 app/A1/notes.txt; sym 100 app/A2/app.sym
ln -s ../../../outside/A1/x.sym app/A2/x.sym
touch -h -d '100 days ago' app/A2/x.sym
list 100 nightly/old ../outside/A1/x.sym "$work/outside/A1/x.sym" link/A1/x.sym app/A1/notes.txt \
	app/../../outside/A1/x.sym builds/nightly/new.txt app/A2/x.sym
run . 90
kept "outside" "$work/outside/A1/x.sym"; kept "not a symbol file" app/A1/notes.txt
kept "another list" builds/nightly/new.txt; check "a link is kept" '[ -L app/A2/x.sym ]'

refuses() {
	check "$1: fails" '[ $status != 0 ]'
	kept "$1" app/A1/app.sym; check "$1: list kept" '[ -f builds/nightly/old.txt ]'
}
ordinary; : > builds/stable/1.0.txt; run . 90; refuses "empty list"
ordinary; ln -s /dev/null builds/stable/2.0.txt; run . 90; refuses "linked list"
ordinary; list 1 'stable/a b' app/A1/app.sym; run . 90; refuses "odd name"
if [ "$(id -u)" != 0 ]; then
	ordinary; chmod 0 builds/stable/1.0.txt; run . 90; refuses "unreadable list"
	ordinary; chmod 0 builds/stable; run . 90; chmod 755 builds/stable; refuses "unreadable directory"
fi
for days in ninety -5 1.5; do
	ordinary; run . "$days"; refuses "$days days"; check "$days days: says so" 'grep -q "not a number of days" "$work/out"'
done

# big <age in days> <bytes> <path>: a symbol file of a size, for the cap.
big() { mkdir -p "$(dirname "$3")"; head -c "$2" /dev/zero > "$3"; touch -d "$1 days ago" "$3"; }

# Three nightlies inside the days, a newer one, and a release: 1000 bytes each.
capped() {
	store
	big 50 1000 app/C1/app.sym;  list 50 nightly/n50 app/C1/app.sym
	big 40 1000 app/C2/app.sym;  list 40 nightly/n40 app/C2/app.sym app/C5/app.sym
	big 30 1000 app/C3/app.sym;  list 30 nightly/n30 app/C3/app.sym
	big 2 1000 app/C4/app.sym;   list 2 nightly/n2 app/C4/app.sym
	big 200 1000 app/C5/app.sym; list 200 stable/2.0 app/C5/app.sym
}

capped; run -s 3000 . 90
check "cap: succeeds" '[ $status = 0 ]'
gone "cap: oldest nightly" app/C1; gone "cap: next oldest" app/C2/app.sym
gone "cap: its list" builds/nightly/n50.txt; gone "cap: its list" builds/nightly/n40.txt
kept "cap: fits once two are gone" app/C3/app.sym; kept "cap: newest nightly" app/C4/app.sym
kept "cap: shared with a release" app/C5/app.sym; kept "cap: release" builds/stable/2.0.txt

capped; run -s 1K . 90
check "cap in K: says what cannot fit" 'grep -q "over the 1024 allowed" "$work/out"'
check "cap in K: still succeeds" '[ $status = 0 ]'
gone "cap in K" app/C3/app.sym; kept "cap in K: newest nightly" app/C4/app.sym
kept "cap in K: release" app/C5/app.sym

capped; run -s 100G . 90
kept "under the cap" app/C1/app.sym; kept "under the cap" builds/nightly/n50.txt

capped; run -n -s 3000 . 90
check "cap dry run names what would go" 'grep -q "would have removed app/C1/app.sym" "$work/out"'
kept "cap dry run" app/C1/app.sym; kept "cap dry run" builds/nightly/n50.txt

# Uploaded again today by a build whose list is not newest: not the cap's to take.
capped; touch app/C1/app.sym; run -s 1 . 90
kept "cap: uploaded today" app/C1/app.sym

for size in 1.5G G 10T -1; do
	capped; run -s "$size" . 90
	check "size $size: fails" '[ $status != 0 ]'; kept "size $size" app/C1/app.sym
	check "size $size: says so" 'grep -q "not a size" "$work/out"'
done

store; sym 300 app/A1/app.sym; run . 90
check "no lists at all succeeds" '[ $status = 0 ]'; kept "no lists at all" app/A1/app.sym

[ $failed = 0 ] && echo "all as expected"
exit $failed
