#!/usr/bin/env bash
set -euo pipefail

mode="$1"
shift
subject_pattern='^(feat|fix|perf|refactor|test|docs|build|ci|chore|data)(\([a-z0-9-]+\))?!?: [^A-Z].{0,70}[^.]$'
banned_identity='claude|anthropic'
banned_trailer='^(co-authored-by|claude-session|generated-by):'
fail=0

while IFS=$'\t' read -r hash an ae cn ce subject; do
  for who in "$an <$ae>" "$cn <$ce>"; do
    if grep -Eiq "$banned_identity" <<<"$who"; then
      echo "::error::$hash has a tool identity, not a member's: $who"
      fail=1
    fi
  done
  if [[ "$mode" == "pr" ]] && ! grep -Eq "$subject_pattern" <<<"$subject"; then
    echo "::error::$hash subject is not Conventional Commits: $subject"
    fail=1
  fi
  if git log -1 --format=%B "$hash" | grep -Eiq "$banned_trailer"; then
    echo "::error::$hash has an attribution trailer"
    fail=1
  fi
done < <(git log --no-merges --format='%h%x09%an%x09%ae%x09%cn%x09%ce%x09%s' "$@")

exit $fail
