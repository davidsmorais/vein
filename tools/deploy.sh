#!/usr/bin/env bash
# Publish VeinExplorer/Omavein to a tagged GitHub release.
#
# Starts the two release workflows for the tag and waits for them:
#   release.yml  Windows exe        -> attaches VeinExplorer.exe
#   arch.yml     Arch Linux binary + AppImage -> attaches omavein-*.tar.gz,
#                Omavein-*.AppImage, and (if the AUR_SSH_PRIVATE_KEY secret
#                is set) updates vein-bin on the AUR.
# This script builds nothing on this machine. The GitHub CLI (gh) must be signed in,
# and the tag must be on GitHub before the start.
#
# Usage:
#   ./tools/deploy.sh [--tag TAG] [--dry-run]
set -euo pipefail

cd "$(dirname "$0")/.."
REPO="davidsmorais/vein"
TAG=""
DRY_RUN=0
while [ $# -gt 0 ]; do
  case "$1" in
    --tag) TAG="$2"; shift 2 ;;
    --dry-run) DRY_RUN=1; shift ;;
    *) echo "unknown option: $1" >&2; exit 2 ;;
  esac
done

command -v gh >/dev/null || { echo "error: GitHub CLI (gh) is not installed: https://cli.github.com" >&2; exit 1; }

if [ -z "$TAG" ]; then
  TAG="v$(sed -n 's/.*version: *"\([^"]*\)".*/\1/p' package.blood | head -1)"
fi
VERSION="${TAG#v}"

gh api "repos/$REPO/git/ref/tags/$TAG" --silent \
  || { echo "error: GitHub does not have the tag $TAG. Push the tag first: git push origin $TAG" >&2; exit 1; }

if ! grep -q "^## \[$VERSION\]" CHANGELOG.md; then
  echo "error: CHANGELOG.md does not contain a [$VERSION] entry. Add the entry, commit and push. Then run this script again." >&2
  exit 1
fi

# The newest run id of each workflow, to identify our runs later.
latest_run() {
  gh run list --repo "$REPO" --workflow "$1" --event workflow_dispatch \
    --json databaseId --jq '[.[].databaseId] | max // 0'
}
find_run() { # workflow, title-prefix, after-id
  gh run list --repo "$REPO" --workflow "$1" --event workflow_dispatch \
    --json databaseId,displayTitle \
    --jq "[.[] | select(.databaseId > $3 and (.displayTitle | startswith(\"$2\")))] | .[0].databaseId // empty"
}
wait_latest() { # workflow, title, after-id
  local id=""
  for _ in $(seq 1 30); do
    id="$(find_run "$1" "$2" "$3")"
    [ -n "$id" ] && break
    sleep 2
  done
  [ -n "$id" ] || { echo "error: the $1 run for $TAG did not start. Go to https://github.com/$REPO/actions" >&2; exit 1; }
  gh run watch "$id" --repo "$REPO" --exit-status --interval 15
}

if [ "$DRY_RUN" = 1 ]; then
  echo "The checks are completed. Without --dry-run, this script starts release.yml and arch.yml for the tag $TAG."
  exit 0
fi

prev_release="$(latest_run release.yml)"
prev_arch="$(latest_run arch.yml)"
gh workflow run release.yml --repo "$REPO" --ref main -f "tag=$TAG"
gh workflow run arch.yml --repo "$REPO" --ref main -f "tag=$TAG"

wait_latest release.yml "Release $TAG" "$prev_release"
wait_latest arch.yml "Deploy Arch Linux $TAG" "$prev_arch"

echo "Published:"
gh release view "$TAG" --repo "$REPO" --json url,assets \
  --jq '.url, (.assets[].name | "  " + .)'
