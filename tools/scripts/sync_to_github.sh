#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 2 ]]; then
  echo "Usage: $0 <bundle-or-tar.gz> <feature-branch> [pr-title]" >&2
  exit 1
fi

INPUT="$1"
BRANCH="$2"
TITLE="${3:-$BRANCH}"
TMPDIR="$(mktemp -d)"
trap 'rm -rf "$TMPDIR"' EXIT

if [[ "$INPUT" == *.tar.gz || "$INPUT" == *.tgz ]]; then
  tar -xzf "$INPUT" -C "$TMPDIR"
  BUNDLE="$(find "$TMPDIR" -maxdepth 2 -name '*.bundle' | head -n 1)"
else
  BUNDLE="$INPUT"
fi

git checkout develop
git pull --ff-only origin develop
git checkout -b "$BRANCH"
git fetch "$BUNDLE" main:bundle-sync
git merge --no-ff bundle-sync -m "$TITLE"
git branch -d bundle-sync
git push -u origin "$BRANCH"
gh pr create --base develop --head "$BRANCH" --title "$TITLE" --fill
