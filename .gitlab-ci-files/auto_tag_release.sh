#!/usr/bin/env bash
#
# auto_tag_release.sh
#
# Tags a commit of a release/MAJOR.MINOR branch with the next MAJOR.MINOR.PATCH version of its line
# and pushes the tag. Run by the auto-tag-release job at the start of a release branch nightly, so
# that the nightly builds and publishes a final version.
#
# Creates nothing (exit 0) when:
#  - the branch is not named release/MAJOR.MINOR (master included);
#  - the commit already carries a tag, of any kind (no new commit since the last nightly);
#  - the line has no MAJOR.MINOR.PATCH tag yet: its first version is tagged by hand.
#
# Usage: auto_tag_release.sh --branch <branch> [--commit <commit>] [--remote <remote>] [--dry-run]
#   -b, --branch   the release branch.
#   -c, --commit   the commit to tag; default: the head of the branch on the remote.
#   -r, --remote   remote name or URL read and pushed to; default: origin.
#   -d, --dry-run  print the tag that would be created; create and push nothing.
#   -h, --help     print the usage.
#
# The tag is annotated, with the version as message, like the tags created by hand. Its tagger is
# git's committer identity (user.name/user.email, or GIT_COMMITTER_NAME/GIT_COMMITTER_EMAIL).

set -euo pipefail

usage() {
	echo "Usage: $0 --branch <branch> [--commit <commit>] [--remote <remote>] [--dry-run]"
}

BRANCH=
COMMIT_REF=
REMOTE=origin
DRY_RUN=0
while [ $# -gt 0 ]; do
	case $1 in
	-b | --branch)
		BRANCH=${2:?"$1 needs a value"}
		shift 2
		;;
	-c | --commit)
		COMMIT_REF=${2:?"$1 needs a value"}
		shift 2
		;;
	-r | --remote)
		REMOTE=${2:?"$1 needs a value"}
		shift 2
		;;
	-d | --dry-run)
		DRY_RUN=1
		shift
		;;
	-h | --help)
		usage
		exit 0
		;;
	*)
		echo "Unknown argument: $1" >&2
		usage >&2
		exit 2
		;;
	esac
done
if [ -z "$BRANCH" ]; then
	echo "Missing --branch." >&2
	usage >&2
	exit 2
fi

if [[ ! $BRANCH =~ ^release/[0-9]+\.[0-9]+$ ]]; then
	echo "$BRANCH is not a release/MAJOR.MINOR branch: nothing to tag."
	exit 0
fi
MAJOR_MINOR=${BRANCH#release/}

if [ -z "$COMMIT_REF" ]; then
	git fetch --quiet --no-tags "$REMOTE" "refs/heads/$BRANCH"
	COMMIT_REF=FETCH_HEAD
fi
COMMIT=$(git rev-parse --verify "$COMMIT_REF^{commit}")

# One line per tag, plus one "^{}" line per annotated tag giving the commit it points to.
REMOTE_TAGS=$(git ls-remote --tags "$REMOTE")

TAGS_ON_COMMIT=$(awk -F'\t' -v commit="$COMMIT" '
	$1 == commit {
		name = substr($2, length("refs/tags/") + 1)
		sub(/\^\{\}$/, "", name)
		print name
	}' <<<"$REMOTE_TAGS")
if [ -n "$TAGS_ON_COMMIT" ]; then
	echo "$COMMIT is already tagged ($(echo $TAGS_ON_COMMIT)): nothing to tag."
	exit 0
fi

LAST_PATCH=$(awk -F'\t' -v prefix="refs/tags/$MAJOR_MINOR." '
	index($2, prefix) == 1 {
		patch = substr($2, length(prefix) + 1)
		if (patch ~ /^[0-9]+$/ && (last == "" || patch + 0 > last + 0))
			last = patch
	}
	END { print last }' <<<"$REMOTE_TAGS")
if [ -z "$LAST_PATCH" ]; then
	echo "No $MAJOR_MINOR.PATCH tag on $REMOTE yet: the first version of the $MAJOR_MINOR line is tagged by hand."
	exit 0
fi

NEW_TAG="$MAJOR_MINOR.$((10#$LAST_PATCH + 1))"

if [ "$DRY_RUN" -eq 1 ]; then
	echo "Dry run: would tag $COMMIT as $NEW_TAG (previous: $MAJOR_MINOR.$LAST_PATCH) and push it to $REMOTE."
	exit 0
fi

echo "Tagging $COMMIT as $NEW_TAG (previous: $MAJOR_MINOR.$LAST_PATCH)."
# -f: a reused clone may still hold a tag since deleted from the remote. It only replaces the local
# tag: the push below is not forced, so a tag present on the remote is never overwritten.
git tag -f -a "$NEW_TAG" -m "$NEW_TAG" "$COMMIT"
if ! git push "$REMOTE" "refs/tags/$NEW_TAG"; then
	git tag -d "$NEW_TAG" >/dev/null
	echo "Failed to push $NEW_TAG to $REMOTE: local tag deleted." >&2
	exit 1
fi
echo "Pushed $NEW_TAG to $REMOTE."
