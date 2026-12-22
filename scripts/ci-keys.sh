#!/bin/sh
# Issue (or reissue) the two deploy keys CI uses to reach the private companion
# repository, and store them as this repository's Actions secrets:
#
#   DISKS_READ_KEY     read-only: the disk images, on every build
#   RELEASE_WRITE_KEY  write: commits and tags the package there when a tag is released
#
# Needs gh, logged in as the owner of both repositories.  The private halves exist only
# in a temporary folder while this runs, and then as the secrets.
set -eu
PUBLIC=${PUBLIC:-casibbald/xenon-megablast2}
PRIVATE=${PRIVATE:-casibbald/xenon-megablast2-private}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

issue() {  # issue <secret> <title> [--allow-write]
	secret=$1 title=$2
	shift 2
	gh repo deploy-key list -R "$PRIVATE" --json id,title --jq ".[] | select(.title == \"$title\") | .id" |
		while read -r id; do gh repo deploy-key delete "$id" -R "$PRIVATE"; done
	ssh-keygen -q -t ed25519 -N '' -C "$title" -f "$tmp/$secret"
	gh repo deploy-key add "$tmp/$secret.pub" -R "$PRIVATE" -t "$title" "$@"
	gh secret set "$secret" -R "$PUBLIC" < "$tmp/$secret"
}

issue DISKS_READ_KEY    "xenon-megablast2 CI: read the disk images"
issue RELEASE_WRITE_KEY "xenon-megablast2 CI: push a tagged package" --allow-write
