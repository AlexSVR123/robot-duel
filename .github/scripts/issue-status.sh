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

# Quoted examples are not references: drop HTML comments, code blocks and code spans first.
strip() { perl -0pe 's/<!--.*?-->//gs; s/```.*?```//gs; s/~~~.*?~~~//gs; s/`[^`\n]*`//g'; }
pr_text() { jq -r '(.pull_request.title // "") + "\n" + (.pull_request.body // "")' "$EVENT_FILE" | strip; }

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

# Prints the number of another open PR (not $2) that references issue $1 as work; fails if there is none.
other_open_pr() {
  local line
  while IFS= read -r line; do
    [ "$(jq -r '.n' <<<"$line")" = "$2" ] && continue
    if jq -r '.t' <<<"$line" | strip | refs "$WORK" | grep -x "$1" >/dev/null; then jq -r '.n' <<<"$line"; return 0; fi
  done < <(gh api "repos/$REPO/pulls?state=open&per_page=100" --jq '.[] | {n: .number, t: (.title + "\n" + (.body // ""))} | @json')
  return 1
}

# The issue from an issues event, if it is open work (not a PR and not [Tracking]).
event_issue() {
  jq -e '.issue.state == "open" and (.issue.pull_request | not) and ((.issue.title | test("^\\[Tracking\\]"; "i")) | not)' "$EVENT_FILE" >/dev/null
}

case "$GITHUB_EVENT_NAME:$ACTION" in
issues:assigned)
  # Assigning someone is how work is claimed: the label follows, so nobody else starts it.
  event_issue || exit 0
  n=$(jq -r '.issue.number' "$EVENT_FILE")
  issue=$(jq -c '.issue' "$EVENT_FILE")
  if has_label "$issue" "$VERIFY"; then remove_label "$n" "$VERIFY"; fi
  if ! has_label "$issue" "$IN_PROGRESS"; then add_label "$n" "$IN_PROGRESS"; fi
  echo "#$n assigned: in progress"
  ;;
issues:unassigned)
  # The last assignee let go: the issue is free again unless an open PR is still working on it.
  event_issue || exit 0
  n=$(jq -r '.issue.number' "$EVENT_FILE")
  issue=$(jq -c '.issue' "$EVENT_FILE")
  [ "$(jq '.assignees | length' <<<"$issue")" = 0 ] || exit 0
  has_label "$issue" "$IN_PROGRESS" || exit 0
  if other_open_pr "$n" 0 >/dev/null; then exit 0; fi
  remove_label "$n" "$IN_PROGRESS"
  echo "#$n unassigned: free again"
  ;;
issues:labeled)
  # Someone added "status: in progress" by hand without assigning anyone: assign them.
  [ "$(jq -r '.label.name' "$EVENT_FILE")" = "$IN_PROGRESS" ] || exit 0
  event_issue || exit 0
  n=$(jq -r '.issue.number' "$EVENT_FILE")
  issue=$(jq -c '.issue' "$EVENT_FILE")
  if has_label "$issue" "$VERIFY"; then remove_label "$n" "$VERIFY"; fi
  if [ "$(jq '.assignees | length' <<<"$issue")" = 0 ] && [ "$(jq -r '.sender.type' "$EVENT_FILE")" = User ]; then
    gh api "repos/$REPO/issues/$n/assignees" -f "assignees[]=$(jq -r '.sender.login' "$EVENT_FILE")" --silent || true
    echo "#$n labelled in progress: assigned the sender"
  fi
  ;;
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
    # A new PR on an issue someone else has already claimed: say so on the PR, once, when it opens.
    if [ "$ACTION" != edited ] && has_label "$issue" "$IN_PROGRESS"; then
      warn=""
      if other=$(other_open_pr "$n" "$pr"); then
        warn="#$n is already in progress in PR #$other."
      elif jq -e --arg a "$author" '(.assignees | length) > 0 and ([.assignees[].login] | index($a) | not)' <<<"$issue" >/dev/null; then
        warn="#$n is already in progress, assigned to $(jq -r '[.assignees[].login | "@" + .] | join(", ")' <<<"$issue")."
      fi
      if [ -n "$warn" ]; then
        comment "$pr" "Heads-up: $warn Check with them in the issue before going further, so the same work is not done twice."
        echo "#$n: warned PR #$pr about parallel work"
      fi
    fi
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
