#!/usr/bin/env bash
#
# Create a Well Dweller DS release: bump companion.json, commit the bump,
# create the tag v<version> and push the commit and tag to the remote.
# Pushing the tag triggers .github/workflows/release.yml, which builds
# game/WINMM.dll, packs the .ddcompanion archive and creates the GitHub
# Release with that archive attached.
#
# Required (exactly one):
#   --fix      bump the fix (patch) version: 0.2.1 -> 0.2.2
#   --minor    bump the minor version:       0.2.1 -> 0.3.0
#   --major    bump the major version:       0.2.1 -> 1.0.0
#
# Optional:
#   --remote <name>   git remote to push to (default: origin)
#   --dry-run         print the release plan, make no changes
#   -h, --help        show this help
#
# Examples:
#   tools/release.sh --fix
#   tools/release.sh --minor
#   tools/release.sh --major
#   tools/release.sh --minor --dry-run
#   tools/release.sh --fix --remote upstream
#
# Requirements: bash, git, python3, a clean main branch, and push access to
# the remote. The working tree must be clean; the script commits the version
# bump in companion.json itself and requires main to contain the remote's
# main branch.
#
set -euo pipefail

usage() {
  sed -n '2,/^set -euo pipefail$/p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//' | sed '$d'
}

BUMP=""
DRY_RUN=0
REMOTE="origin"

while [ $# -gt 0 ]; do
  case "$1" in
    --fix|--minor|--major)
      if [ -n "$BUMP" ]; then
        echo "error: specify only one of --fix, --minor, --major" >&2
        exit 2
      fi
      BUMP="${1#--}"
      ;;
    --remote)
      if [ $# -lt 2 ] || [ -z "$2" ]; then
        echo "error: --remote needs a remote name" >&2
        exit 2
      fi
      REMOTE="$2"
      shift
      ;;
    --remote=*)
      REMOTE="${1#--remote=}"
      if [ -z "$REMOTE" ]; then
        echo "error: --remote needs a remote name" >&2
        exit 2
      fi
      ;;
    --dry-run)
      DRY_RUN=1
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "error: unknown argument: $1" >&2
      usage >&2
      exit 2
      ;;
  esac
  shift
done

if [ -z "$BUMP" ]; then
  echo "error: one of --fix, --minor, --major is required" >&2
  usage >&2
  exit 2
fi

for tool in git python3; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "error: missing required tool: $tool" >&2
    exit 1
  fi
done

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT"

if ! git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
  echo "error: $ROOT is not a git repository" >&2
  exit 1
fi

if [ "$(git rev-parse --show-toplevel)" != "$ROOT" ]; then
  echo "error: expected the package repository root at $ROOT" >&2
  exit 1
fi

if [ "$(git symbolic-ref --short HEAD 2>/dev/null || true)" != "main" ]; then
  echo "error: releases must be made from branch 'main' (current: $(git symbolic-ref --short HEAD 2>/dev/null || echo detached))" >&2
  exit 1
fi

if [ -n "$(git status --porcelain)" ]; then
  echo "error: working tree is not clean; commit or stash changes first" >&2
  git status --short >&2
  exit 1
fi

if ! git remote get-url "$REMOTE" >/dev/null 2>&1; then
  echo "error: git remote '$REMOTE' is not configured" >&2
  exit 1
fi

CURRENT_VERSION="$(python3 - <<'PY'
import json
manifest = json.load(open("companion.json", encoding="utf-8"))
print(manifest["version"])
PY
)"

NEW_VERSION="$(python3 - "$BUMP" "$CURRENT_VERSION" <<'PY'
import re
import sys

kind, version = sys.argv[1], sys.argv[2]
match = re.fullmatch(r"(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)", version)
if not match:
    raise SystemExit(f"error: companion.json version is not MAJOR.MINOR.FIX: {version!r}")
major, minor, fix = (int(part) for part in match.groups())
if kind == "fix":
    fix += 1
elif kind == "minor":
    minor += 1
    fix = 0
elif kind == "major":
    major += 1
    minor = 0
    fix = 0
else:
    raise SystemExit(f"error: unknown bump kind: {kind!r}")
print(f"{major}.{minor}.{fix}")
PY
)"

TAG="v${NEW_VERSION}"
COMMIT_MESSAGE="chore(release): ${TAG}"

if git rev-parse -q --verify "refs/tags/$TAG" >/dev/null 2>&1; then
  echo "error: local tag $TAG already exists" >&2
  exit 1
fi

echo "Fetching '$REMOTE'..."
git fetch --tags --prune "$REMOTE"

if ! git rev-parse -q --verify "refs/remotes/$REMOTE/main" >/dev/null 2>&1; then
  echo "error: remote '$REMOTE' has no main branch" >&2
  exit 1
fi

if ! git merge-base --is-ancestor "refs/remotes/$REMOTE/main" HEAD; then
  echo "error: local main is behind or diverged from '$REMOTE/main'; pull/rebase before releasing" >&2
  exit 1
fi

if git ls-remote --exit-code --tags "$REMOTE" "refs/tags/$TAG" >/dev/null 2>&1; then
  echo "error: tag $TAG already exists on '$REMOTE'" >&2
  exit 1
fi

if [ "$DRY_RUN" -eq 1 ]; then
  cat <<EOF
Release plan (dry run, nothing changed):
  current version: ${CURRENT_VERSION}
  next version:    ${NEW_VERSION}
  tag:             ${TAG}
  commit:          ${COMMIT_MESSAGE}
  push:            ${REMOTE} main + ${TAG}
EOF
  exit 0
fi

python3 - "$NEW_VERSION" <<'PY'
import json
import pathlib
import sys

path = pathlib.Path("companion.json")
manifest = json.loads(path.read_text(encoding="utf-8"))
manifest["version"] = sys.argv[1]
path.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
PY

if ! git diff --quiet -- companion.json; then
  git add companion.json
  git commit -m "$COMMIT_MESSAGE"
else
  echo "error: companion.json version did not change (already ${NEW_VERSION}?)" >&2
  exit 1
fi

git tag -a "$TAG" -m "Release ${TAG}"

echo "Pushing main and ${TAG} to ${REMOTE}..."
if ! git push "$REMOTE" main; then
  echo "error: failed to push main; local commit ${COMMIT_MESSAGE} and tag ${TAG} were created." >&2
  echo "       fix the push issue and run: git push ${REMOTE} main && git push ${REMOTE} refs/tags/${TAG}" >&2
  echo "       to undo locally: git tag -d ${TAG} && git reset --hard HEAD~1" >&2
  exit 1
fi
if ! git push "$REMOTE" "refs/tags/$TAG"; then
  echo "error: main was pushed, but tag ${TAG} was not." >&2
  echo "       fix the push issue and run: git push ${REMOTE} refs/tags/${TAG}" >&2
  exit 1
fi

echo "Released ${TAG}. GitHub Actions will build the .ddcompanion and publish the release:"
REMOTE_URL="$(git remote get-url "$REMOTE")"
echo "  ${REMOTE_URL%.git}/actions"
