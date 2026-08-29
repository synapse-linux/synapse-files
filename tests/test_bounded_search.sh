#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

probe=${1:?bounded search probe required}
work=$(mktemp -d /var/tmp/synapse-search-test.XXXXXX)
trap 'rm -rf "$work"' EXIT
root=$work/root
outside=$work/outside
mkdir -p "$root/a/nested" "$root/b" "$outside"
printf outside >"$outside/needle-outside.txt"
ln -s "$outside" "$root/outside-link"
for index in $(seq -w 0 199); do
  if (( 10#$index % 10 == 0 )); then
    : >"$root/a/needle-$index.dat"
  else
    : >"$root/a/ordinary-$index.dat"
  fi
done
for index in $(seq -w 0 99); do : >"$root/b/value-$index.dat"; done
: >"$root/a/nested/needle-nested.dat"

[[ $($probe --version) == 'bounded-search-probe 0.1.0' ]]
"$probe" "$root" needle --entry-limit 1000 --result-limit 100 \
  --depth-limit 4 --deadline-ms 0 --format json >"$work/full.json"
"$probe" "$root" needle --entry-limit 1000 --result-limit 5 \
  --depth-limit 4 --deadline-ms 0 --format json >"$work/result-cap.json"
"$probe" "$root" impossible --entry-limit 50 --result-limit 100 \
  --depth-limit 4 --deadline-ms 0 --format json >"$work/entry-cap.json"
LC_ALL=it_IT.UTF-8 "$probe" "$root" needle --entry-limit 1000 --result-limit 100 \
  --depth-limit 4 --deadline-ms 0 --format json >"$work/locale.json"
python - "$work/full.json" "$work/result-cap.json" "$work/entry-cap.json" \
  "$work/locale.json" <<'PY'
import json,sys
full,capped,entries,localized=(json.load(open(path)) for path in sys.argv[1:])
for value in (full,capped,entries,localized):
    assert value['schema']=='synapse.files.search-benchmark/v1'
    assert value['probeVersion']=='0.1.0'
    assert isinstance(value['elapsedMicros'],int) and value['elapsedMicros']>=0
    assert isinstance(value['peakResidentKiB'],int) and value['peakResidentKiB']>=0
assert full['matchedEntries']==21 and full['emittedResults']==21
assert full['resultLimitHit'] is False and full['entryLimitHit'] is False
assert full['deadlineHit'] is False and full['maximumDepth']==2
assert capped['emittedResults']==5 and capped['resultLimitHit'] is True
assert capped['scannedEntries']<=1000
assert entries['scannedEntries']==50 and entries['entryLimitHit'] is True
assert entries['resultLimitHit'] is False
for key in ('scannedEntries','matchedEntries','emittedResults','openedDirectories',
            'skippedDirectories','maximumDepth','entryLimitHit','resultLimitHit','deadlineHit'):
    assert localized[key]==full[key], key
# The outside symlink itself is counted, but its target is never traversed.
assert full['matchedEntries']==21
PY

"$probe" "$root" needle --entry-limit 1000 --result-limit 100 --depth-limit 4 \
  --format text >"$work/text.txt"
grep -Fxq 'Matched: 21' "$work/text.txt"
grep -Eq '^Elapsed us: [0-9]+$' "$work/text.txt"

if "$probe" relative needle --entry-limit 10 --result-limit 10 --depth-limit 2 \
    --format json >/dev/null 2>&1; then
  echo 'relative root accepted' >&2; exit 1
fi
if "$probe" "$root" bad/query --entry-limit 10 --result-limit 10 --depth-limit 2 \
    --format json >/dev/null 2>&1; then
  echo 'slash-containing query accepted' >&2; exit 1
fi
assert_invalid_bound() {
  if "$probe" "$root" needle "$@" --format json >/dev/null 2>&1; then
    echo 'invalid search bound accepted' >&2
    exit 1
  fi
}
assert_invalid_bound --entry-limit 0 --result-limit 10 --depth-limit 2
assert_invalid_bound --entry-limit 10 --result-limit 0 --depth-limit 2
assert_invalid_bound --entry-limit 10 --result-limit 10 --depth-limit 65
assert_invalid_bound --entry-limit 10 --result-limit 10 --depth-limit 2 --deadline-ms 60001

printf '%s\n' 'bounded search probe tests: PASS'
