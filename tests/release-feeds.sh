#!/bin/sh
#
## packaging/release-feeds.sh with stand-ins for GitHub, the download server and
## the stable key: what it signs, and what it refuses to.
##
##   release-feeds.sh <source root>
#

set -eu

root=$(cd -- "$1" && pwd)
for tool in git openssl xxd curl; do
	command -v "$tool" >/dev/null || { echo "no $tool"; exit 77; }
done

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
failed=0
platforms="linux-x86_64 macos-universal windows-x86_64"

# A tree with the script and the tools it calls, whose stable key is one made here.
tree=$work/tree
mkdir -p "$tree/packaging" "$tree/quickdc/tools" "$tree/quickdc/core/update" "$work/bin"
cp "$root/packaging/release-feeds.sh" "$tree/packaging/"
cp "$root/quickdc/tools/sign-feed.sh" "$root/quickdc/tools/verify-feed.sh" "$tree/quickdc/tools/"
openssl rand -hex 32 > "$work/seed"
public=$(printf '302e020100300506032b657004220420%s' "$(cat "$work/seed")" | xxd -r -p \
	| openssl pkey -inform DER -pubout -outform DER | xxd -p -c 256 | tail -c 65)
printf '\t{"stable", "%s", ""},\n' "$public" > "$tree/quickdc/core/update/keys.cpp"
git -C "$tree" init -q
git -C "$tree" -c user.name=t -c user.email=t@example.org commit -q --allow-empty -m tagged
git -C "$tree" -c tag.gpgsign=false tag v9.9.9
commit=$(git -C "$tree" rev-parse HEAD)

# gh: the run's artifacts from $GITHUB, which attests the hashes in $GITHUB/attested.
cat > "$work/bin/gh" <<'E'
#!/bin/sh
case "$1 $2" in
	"run list")
		case "$*" in *"--branch v9.9.9 --commit $COMMIT "*) cat "$GITHUB/run" ;; esac ;;
	"run download")
		while [ $# -gt 0 ]; do case "$1" in -n) name=$2 ;; -D) to=$2 ;; esac; shift; done
		[ -d "$GITHUB/$name" ] && mkdir -p "$to" && cp "$GITHUB/$name"/* "$to/" ;;
	"attestation verify")
		case "$*" in *"--source-ref refs/tags/v9.9.9 --source-digest $COMMIT "*) ;; *) exit 1 ;; esac
		grep -q "^$(sha256sum < "$3" | cut -d' ' -f1)$" "$GITHUB/attested" ;;
	*) exit 2 ;;
esac
E
# rsync: the last two arguments are the directory to send and the server.
cat > "$work/bin/rsync" <<'E'
#!/bin/sh
while [ $# -gt 2 ]; do shift; done
cp -R "$1" "$SERVER/"
E
chmod +x "$work/bin/gh" "$work/bin/rsync"

entry() { # <platform> <package>
	cat <<E
{
  "format": 1,
  "channel": "stable",
  "platform": "$1",
  "version": "9.9.9",
  "url": "9.9.9/$(basename "$2")",
  "size": $(wc -c < "$2" | tr -d ' '),
  "sha256": "$(sha256sum "$2" | cut -d' ' -f1)"
}
E
}

fresh() {
	rm -rf "$work/github" "$work/server"
	mkdir -p "$work/github" "$work/server/stable/9.9.9"
	echo 42 > "$work/github/run"
	for p in $platforms; do
		mkdir "$work/github/$p"
		echo "the $p package" > "$work/github/$p/QuickDC-9.9.9-$p"
		entry "$p" "$work/github/$p/QuickDC-9.9.9-$p" > "$work/github/$p/$p.unsigned.json"
		cp "$work/github/$p"/* "$work/server/stable/9.9.9/"
		sha256sum "$work/github/$p"/* | cut -d' ' -f1 >> "$work/github/attested"
	done
}

run() {
	status=0
	env PATH="$work/bin:$PATH" GITHUB="$work/github" SERVER="$work/server" COMMIT="$commit" \
		STABLE_SEED="$work/seed" STABLE_MLDSA_SEED="$work/none" DEPLOY_KEY="$work/seed" DEPLOY_HOST=nobody@invalid \
		DOWNLOAD_SITE="file://$work/server" GITHUB_REPOSITORY=example/example \
		"$tree/packaging/release-feeds.sh" "${1:-9.9.9}" > "$work/out" 2>&1 || status=$?
}
fail() { echo "FAIL: $1"; cat "$work/out"; failed=1; }
refused() { # <what> <said>
	[ "$status" -ne 0 ] && grep -q "$2" "$work/out" || fail "$1 is refused"
	[ ! -e "$work/server/stable/linux-x86_64.json" ] || fail "$1: a feed went out"
}

fresh; run
[ "$status" -eq 0 ] || fail "what CI built is signed"
for p in $platforms; do
	grep -q '"signature"' "$work/server/stable/$p.json" 2>/dev/null || fail "$p's feed is uploaded"
done

evil=$work/server/stable/9.9.9/QuickDC-9.9.9-windows-x86_64
fresh; echo malware > "$evil"; run
refused "a changed package" "is not the one CI built"

fresh; echo malware > "$evil"; entry windows-x86_64 "$evil" > "$work/server/stable/9.9.9/windows-x86_64.unsigned.json"; run
refused "a changed package with an entry to match" "is not the one CI built"

fresh; built=$work/github/windows-x86_64
echo malware > "$evil"; cp "$evil" "$built/"; entry windows-x86_64 "$evil" > "$built/windows-x86_64.unsigned.json"; run
refused "an artifact GitHub does not attest" "does not attest"

fresh; echo more >> "$built/QuickDC-9.9.9-windows-x86_64"; run
refused "an entry for another package" "does not describe"

fresh; sed -i 's|9.9.9/QuickDC|9.9.9/../QuickDC|' "$built/windows-x86_64.unsigned.json"; run
refused "an entry naming a path" "did not build"

fresh; : > "$work/github/run"; run
refused "a tag CI did not build" "no packaging run"

fresh; run 9.9.8
refused "a version with no tag" "no tag v9.9.8"

[ "$failed" -eq 0 ] && echo "release-feeds.sh: all as expected"
exit "$failed"
