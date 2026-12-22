#!/bin/sh
#
## Sign and publish a release's feeds, on your own machine: the one step of a
## release that needs the stable key, which never goes to CI or to the server.
##
##   packaging/release-feeds.sh <version>
##
## CI has put the packages in stable/<version>/ already. What they have to be is
## taken from the CI run of the tag v<version> on GitHub, not from the download
## server: whoever can write there could put up a package and an entry that agree.
## The run has to be of the commit the tag names in this checkout, and GitHub has to
## attest that the packaging workflow made each package and entry from it. Each
## package served is then compared with CI's, and its entry signed
## with $STABLE_SEED (default ~/quickdc-keys/stable.seed), and with ML-DSA-87 as well
## with $STABLE_MLDSA_SEED (default ~/quickdc-keys/stable-mldsa.seed) where that is
## there, which needs OpenSSL 3.5 or newer. It has to be once the stable channel
## has an ML-DSA-87 key (quickdc/core/update/keys.cpp). Then it uploads the signed
## feeds to stable/ with the deploy key ($DEPLOY_KEY, default ~/quickdc-deploy).
## Needs gh, logged in, and to be run within the 14 days the run keeps its artifacts.
## Every install on the stable channel takes the update from then on.
#

set -eu

version=${1:?usage: release-feeds.sh <version>}
seed=${STABLE_SEED:-$HOME/quickdc-keys/stable.seed}
mldsa=${STABLE_MLDSA_SEED:-$HOME/quickdc-keys/stable-mldsa.seed}
key=${DEPLOY_KEY:-$HOME/quickdc-deploy}
site=${DOWNLOAD_SITE:-https://download.quickdc.org}
host=${DEPLOY_HOST:-deploy@download.quickdc.org}
repo=${GITHUB_REPOSITORY:-janvidar/quickdc-qui}
here=$(cd -- "$(dirname -- "$0")/.." && pwd)

[ -r "$seed" ] || { echo "release-feeds.sh: no stable seed at $seed" >&2; exit 1; }
[ -r "$key" ] || { echo "release-feeds.sh: no deploy key at $key" >&2; exit 1; }
if [ -r "$mldsa" ]; then
	set -- "$mldsa"
elif grep -qE '\{"stable", *"[0-9a-f]{64}", *""\}' "$here/quickdc/core/update/keys.cpp"; then
	echo "release-feeds.sh: no ML-DSA-87 seed at $mldsa; signing with Ed25519 alone" >&2
	set --
else
	echo "release-feeds.sh: the stable channel has an ML-DSA-87 key, and there is no seed for it at $mldsa" >&2
	exit 1
fi

tag=v$version
commit=$(git -C "$here" rev-parse -q --verify "refs/tags/$tag^{commit}") \
	|| { echo "release-feeds.sh: no tag $tag in $here" >&2; exit 1; }
# Not only the runs that succeeded: one whose macOS job no machine took has failed, and still built it.
run=$(gh run list -R "$repo" --workflow package.yml --event push --branch "$tag" --commit "$commit" \
	--limit 1 --json databaseId --jq '.[0].databaseId // empty')
[ -n "$run" ] || { echo "release-feeds.sh: no packaging run of $tag at $commit on GitHub" >&2; exit 1; }

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/stable"

for platform in linux-x86_64 macos-universal windows-x86_64; do
	built="$work/built/$platform"
	gh run download "$run" -R "$repo" -n "$platform" -D "$built" \
		|| { echo "release-feeds.sh: run $run has no $platform package to compare with" >&2; exit 1; }
	entry="$built/$platform.unsigned.json"
	[ -f "$entry" ] || { echo "release-feeds.sh: run $run has no entry for $platform" >&2; exit 1; }

	grep -q "\"channel\": \"stable\"" "$entry" || { echo "release-feeds.sh: $platform's entry is not for stable" >&2; exit 1; }
	grep -q "\"version\": \"$version\"" "$entry" || { echo "release-feeds.sh: $platform's entry is not $version" >&2; exit 1; }

	url=$(sed -n 's/^  "url": "\(.*\)",$/\1/p' "$entry")
	size=$(sed -n 's/^  "size": \([0-9]*\),$/\1/p' "$entry")
	sha=$(sed -n 's/^  "sha256": "\([0-9a-f]*\)"$/\1/p' "$entry")
	package="$built/${url#"$version"/}"
	[ "$url" = "$version/$(basename "$package")" ] && [ -f "$package" ] \
		|| { echo "release-feeds.sh: $platform's entry names $url, which run $run did not build" >&2; exit 1; }
	if command -v sha256sum >/dev/null 2>&1; then built_sha=$(sha256sum "$package" | cut -d' ' -f1)
	else built_sha=$(shasum -a 256 "$package" | cut -d' ' -f1); fi
	[ "$(wc -c < "$package" | tr -d ' ')" = "$size" ] && [ "$built_sha" = "$sha" ] \
		|| { echo "release-feeds.sh: $platform's entry does not describe the package beside it" >&2; exit 1; }

	for file in "$package" "$entry"; do
		gh attestation verify "$file" -R "$repo" --signer-workflow "$repo/.github/workflows/package.yml" \
			--source-ref "refs/tags/$tag" --source-digest "$commit" --deny-self-hosted-runners > /dev/null \
			|| { echo "release-feeds.sh: GitHub does not attest that CI built $(basename "$file") from $tag" >&2; exit 1; }
	done

	curl -fsS -o "$work/package" "$site/stable/$url" \
		|| { echo "release-feeds.sh: $site/stable/$url is not there" >&2; exit 1; }
	cmp -s "$work/package" "$package" \
		|| { echo "release-feeds.sh: the $platform package served is not the one CI built" >&2; exit 1; }

	"$here/quickdc/tools/sign-feed.sh" "$entry" "$seed" "$@" > "$work/stable/$platform.json"
	"$here/quickdc/tools/verify-feed.sh" "$work/stable/$platform.json" stable "$here/quickdc/core/update/keys.cpp"
	echo "$platform: signed $url"
done

ssh="ssh -i $key -o IdentitiesOnly=yes"
rsync -rt --delay-updates --chmod=D755,F644 -e "$ssh" "$work/stable" "$host:"

for platform in linux-x86_64 macos-universal windows-x86_64; do
	curl -fsS "$site/stable/$platform.json" | grep -q "\"version\": \"$version\"" \
		|| { echo "release-feeds.sh: $site/stable/$platform.json does not offer $version" >&2; exit 1; }
done
echo "Stable now offers $version."
