#!/usr/bin/env bash
# Keeps the `status:` labels of issues in step with the pull requests that reference them.
# The convention is described under "Issue status" in CONTRIBUTING.md.
#
# Needs GH_TOKEN, GITHUB_REPOSITORY, GITHUB_EVENT_NAME and GITHUB_EVENT_PATH, as GitHub Actions provides.
# The PR title and description are read from the event file, never interpolated into a command.
set -euo pipefail

REPO="$GITHUB_REPOSITORY"
EVENT_FILE="$GITHUB_EVENT_PATH"
ACTION=$(jq -r '.action' "$EVENT_FILE")
IN_PROGRESS='status: in progress'
VERIFY='status: needs verification'

# Issue numbers referenced as work, one per line: "Fixes #12", "Refs #14 and #15", "Part of #21",
# "Implements issue #19". A bare "#N" or "Related: #N" is not work on that issue.
WORK='close[sd]?|fix(e[sd])?|resolve[sd]?|refs?|part of|implements?'
CLOSING='close[sd]?|fix(e[sd])?|resolve[sd]?'
LIST='[[:space:]]*:?[[:space:]]+(issues?[[:space:]]+)?#[0-9]+(([[:space:]]*,[[:space:]]*|[[:space:]]+and[[:space:]]+|[[:space:]]*&[[:space:]]*)#[0-9]+)*'
refs() { { grep -oiE "\\b($1)\\b$LIST" || true; } | { grep -oE '#[0-9]+' || true; } | tr -d '#' | sort -un; }

pr_text() { jq -r '(.pull_request.title // "") + "\n" + (.pull_request.body // "")' "$EVENT_FILE"; }

# An open issue (not a PR) that is not a [Tracking] umbrella; prints its JSON.
work_issue() {
  local issue
  issue=$(gh api "repos/$REPO/issues/$1" 2>/dev/null) || return 1
  jq -e '.state == "open" and (.pull_request | not) and ((.title | test("^\\[Tracking\\]"; "i")) | not)' <<<"$issue" >/dev/null || return 1
  printf '%s' "$issue"
}
has_label() { jq -e --arg l "$2" '[.labels[].name] | index($l)' <<<"$1" >/dev/null; }
add_label() { gh api "repos/$REPO/issues/$1/labels" -f "labels[]=$2" --silent; }
remove_label() { gh api -X DELETE "repos/$REPO/issues/$1/labels/$(jq -rn --arg l "$2" '$l | @uri')" --silent || true; }
comment() { gh api "repos/$REPO/issues/$1/comments" -f body="$2" --silent; }

# True when another open PR still references issue $1 as work.
other_open_pr() {
  local line
  while IFS= read -r line; do
    [ "$(jq -r '.n' <<<"$line")" = "$2" ] && continue
    if jq -r '.t' <<<"$line" | refs "$WORK" | grep -x "$1" >/dev/null; then return 0; fi
  done < <(gh api "repos/$REPO/pulls?state=open&per_page=100" --jq '.[] | {n: .number, t: (.title + "\n" + (.body // ""))} | @json')
  return 1
}

case "$GITHUB_EVENT_NAME:$ACTION" in
issues:closed)
  n=$(jq -r '.issue.number' "$EVENT_FILE")
  for label in "$IN_PROGRESS" "$VERIFY"; do
    if jq -e --arg l "$label" '[.issue.labels[].name] | index($l)' "$EVENT_FILE" >/dev/null; then
      remove_label "$n" "$label"
      echo "#$n closed: removed '$label'"
    fi
  done
  ;;
pull_request:opened | pull_request:reopened | pull_request:edited)
  pr=$(jq -r '.pull_request.number' "$EVENT_FILE")
  author=$(jq -r '.pull_request.user.login' "$EVENT_FILE")
  author_type=$(jq -r '.pull_request.user.type' "$EVENT_FILE")
  for n in $(pr_text | refs "$WORK"); do
    issue=$(work_issue "$n") || continue
    if has_label "$issue" "$VERIFY"; then remove_label "$n" "$VERIFY"; fi
    if ! has_label "$issue" "$IN_PROGRESS"; then add_label "$n" "$IN_PROGRESS"; fi
    if [ "$(jq '.assignees | length' <<<"$issue")" = 0 ] && [ "$author_type" = User ]; then
      gh api "repos/$REPO/issues/$n/assignees" -f "assignees[]=$author" --silent || true
    fi
    echo "#$n: in progress (PR #$pr)"
  done
  ;;
pull_request:closed)
  pr=$(jq -r '.pull_request.number' "$EVENT_FILE")
  merged=$(jq -r '.pull_request.merged' "$EVENT_FILE")
  closing=$(pr_text | refs "$CLOSING")
  for n in $(pr_text | refs "$WORK"); do
    # GitHub closes "Fixes #N" issues itself when the PR merges; the issues:closed run clears their labels.
    if [ "$merged" = true ] && grep -qx "$n" <<<"$closing"; then continue; fi
    issue=$(work_issue "$n") || continue
    has_label "$issue" "$IN_PROGRESS" || continue
    if other_open_pr "$n" "$pr"; then continue; fi
    remove_label "$n" "$IN_PROGRESS"
    if [ "$merged" = true ]; then
      add_label "$n" "$VERIFY"
      comment "$n" "PR #$pr was merged and this issue stays open, so it is now \`$VERIFY\`. List the \"Done when\" checks that are left, close it if they all have evidence, or put it back to \`$IN_PROGRESS\` if more work is coming."
      echo "#$n: needs verification (PR #$pr merged)"
    else
      comment "$n" "PR #$pr was closed without merging, so \`$IN_PROGRESS\` was removed. Unassign yourself if nobody is working on this now."
      echo "#$n: no longer in progress (PR #$pr closed)"
    fi
  done
  ;;
*)
  echo "Nothing to do for $GITHUB_EVENT_NAME:$ACTION"
  ;;
esac
