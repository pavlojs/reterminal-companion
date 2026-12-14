#!/bin/bash
# Each Monday (.github/workflows/upstream.yml): what Sticky OS's main has that
# this fork's dev hasn't, kept in one open issue labelled "upstream": the
# commits, and the files a trial merge finds in conflict. Nothing is merged
# here, and the issue closes once dev has them all.
#   DRY_RUN=1 .github/scripts/upstream-check.sh   # print the issue instead
set -euo pipefail

UPSTREAM=https://github.com/Sticky-OS/sticky-os
git fetch --quiet "$UPSTREAM" main:refs/remotes/upstream/main
behind=$(git rev-list --count HEAD..upstream/main)
commits=commits
[ "$behind" -eq 1 ] && commits=commit

body=$(mktemp)
{
  echo "Sticky OS's main has $behind $commits that dev hasn't, oldest first:"
  echo
  git log --reverse --format='- [`%h`]('"$UPSTREAM"'/commit/%H) `%s`' HEAD..upstream/main
  echo
  if conflicts=$(git merge-tree --write-tree --name-only --no-messages HEAD upstream/main); then
    echo "A trial merge has no conflicts."
  else
    echo "A trial merge has conflicts in:"
    echo
    echo "$conflicts" | tail -n +2 | sed 's/.*/- `&`/'
  fi
} > "$body"
title="Upstream: $behind new $commits in Sticky OS"

if [ -n "${DRY_RUN:-}" ]; then
  echo "$title"
  echo
  cat "$body"
  exit 0
fi

gh label create upstream --color c5def5 --description "Commits from Sticky OS that dev hasn't" --force >/dev/null
open=$(gh issue list --state open --label upstream --json number --jq '.[0].number // empty')
if [ "$behind" -eq 0 ]; then
  if [ -n "$open" ]; then gh issue close "$open" --comment "dev has every commit of Sticky OS's main."; fi
  echo "dev has everything"
elif [ -n "$open" ]; then
  gh issue edit "$open" --title "$title" --body-file "$body"
else
  gh issue create --title "$title" --label upstream --body-file "$body"
fi
