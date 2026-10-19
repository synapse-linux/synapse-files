#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

binary=${1:?synapse-files binary required}
gui=${2:-}
source_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# Public documentation describes Synapse Files independently. Behavioral-research
# product names remain confined to the private wiki and Tasks evidence.
if grep -Eir 'file[[:space:]-]*pilot' \
     "$source_root/README.md" "$source_root/CHANGELOG.md" "$source_root/docs"; then
  echo 'public documentation exposes an internal behavioral-research product' >&2
  exit 1
fi

[[ $($binary --version) == 'synapse-files 0.2.0-alpha.20' ]]
LC_ALL=C.UTF-8 "$binary" --help >"$work/help-c.txt"
LC_ALL=it_IT.UTF-8 "$binary" --help >"$work/help-it.txt"
cmp "$work/help-c.txt" "$work/help-it.txt"
grep -Fq 'Usage:' "$work/help-c.txt"
mkdir -p "$work/files/subdir"
printf 'hello\nworld\n' >"$work/files/readme.txt"
printf '\0binary' >"$work/files/data.bin"
ln -s missing-target "$work/files/broken-link"
"$binary" list "$work/files" --format json >"$work/files.json"
"$binary" list "$work/files" --limit 1 --format json >"$work/files-limited.json"
"$binary" list / --limit 256 --format json >"$work/root-list.json"
"$binary" places --format json >"$work/places.json"
"$binary" preview "$work/files/readme.txt" --format json >"$work/preview.json"
LC_ALL=C.UTF-8 "$binary" list "$work/files" --format text >"$work/list-c.txt"
LC_ALL=it_IT.UTF-8 "$binary" list "$work/files" --format text >"$work/list-it.txt"
cmp "$work/list-c.txt" "$work/list-it.txt"
python - "$work/files.json" "$work/files-limited.json" "$work/root-list.json" "$work/places.json" "$work/preview.json" <<'PY'
import json,sys
listing=json.load(open(sys.argv[1]))
limited=json.load(open(sys.argv[2]))
root_listing=json.load(open(sys.argv[3]))
places=json.load(open(sys.argv[4]))
preview=json.load(open(sys.argv[5]))
assert listing['schema']=='synapse.files.list/v1'
assert listing['returnedCount']==4 and listing['truncated'] is False
assert listing['items'][0]['kind']=='directory'
assert {item['name'] for item in listing['items']}=={'subdir','readme.txt','data.bin','broken-link'}
expected={'name','path','kind','icon','size','sizeBytes','allocatedSize','allocatedBytes',
          'modifiedEpoch','permissions','uid','gid','linkCount','inode','navigable'}
assert all(set(item)==expected for item in listing['items'])
assert all(isinstance(item['modifiedEpoch'],int) and isinstance(item['navigable'],bool) for item in listing['items'])
assert all(len(item['permissions'])==10 and item['inode'].isdigit() for item in listing['items'])
assert all(isinstance(item['allocatedBytes'],int) and item['allocatedBytes']>=0 for item in listing['items'])
assert limited['schema']=='synapse.files.list/v1' and limited['returnedCount']==1 and limited['truncated'] is True
assert root_listing['schema']=='synapse.files.list/v1' and root_listing['path']=='/'
assert all(item['path']=='/'+item['name'] and not item['path'].startswith('//')
           for item in root_listing['items'])
assert places['schema']=='synapse.files.places/v2'
assert isinstance(places['networkTruncated'],bool)
assert {'home','root','trash','temporary'} <= {item['id'] for item in places['items']}
assert all(set(item)=={'id','path','icon','available','labelId','name'} for item in places['items'])
assert all(item['labelId'].startswith('synapse.files.place.') for item in places['items'])
assert all((item['id'].startswith('network-') and item['name']) or not item['name']
           for item in places['items'])
assert preview['schema']=='synapse.files.preview/v1'
assert preview['binary'] is False and preview['preview']=='hello\nworld\n'
assert all(item['icon'] for item in listing['items'])
PY

mkdir -p "$work/occupation/big/sub" "$work/occupation/small"
dd if=/dev/zero of="$work/occupation/big/sub/data.bin" bs=4096 count=1 status=none
ln "$work/occupation/big/sub/data.bin" "$work/occupation/small/hardlink.bin"
printf 'outside-data' >"$work/outside.bin"
ln -s "$work/outside.bin" "$work/occupation/outside-link"
printf 'hidden' >"$work/occupation/.hidden"
LC_ALL=C.UTF-8 "$binary" occupation "$work/occupation" --format json >"$work/occupation-c.json"
LC_ALL=it_IT.UTF-8 "$binary" occupation "$work/occupation" --format json >"$work/occupation-it.json"
cmp "$work/occupation-c.json" "$work/occupation-it.json"
LC_ALL=C.UTF-8 "$binary" occupation "$work/occupation" --format text >"$work/occupation-c.txt"
LC_ALL=it_IT.UTF-8 "$binary" occupation "$work/occupation" --format text >"$work/occupation-it.txt"
cmp "$work/occupation-c.txt" "$work/occupation-it.txt"
"$binary" occupation "$work/occupation" --entry-limit 2 --format json >"$work/occupation-limited.json"
"$binary" occupation "$work/occupation" --hidden --format json >"$work/occupation-hidden.json"
python - "$work/occupation-c.json" "$work/occupation-limited.json" "$work/occupation-hidden.json" <<'PY'
import json,sys
value=json.load(open(sys.argv[1]));limited=json.load(open(sys.argv[2]));hidden=json.load(open(sys.argv[3]))
assert value['schema']=='synapse.files.occupation/v1'
assert value['logicalBytes']==4096, value
assert value['fileCount']==2 and value['directoryCount']==3 and value['otherCount']==1
assert value['entryLimitHit'] is False and value['deadlineHit'] is False
assert [x['allocatedBytes'] for x in value['items']]==sorted((x['allocatedBytes'] for x in value['items']),reverse=True)
assert all(set(x)=={'name','path','kind','logicalBytes','logicalSize','allocatedBytes','allocatedSize','fileCount','directoryCount','otherCount','unreadableCount','navigable','complete'} for x in value['items'])
assert next(x for x in value['items'] if x['name']=='outside-link')['logicalBytes']==0
assert limited['entryLimitHit'] is True and limited['scannedEntries']<=2
assert hidden['logicalBytes']==4102 and any(x['name']=='.hidden' for x in hidden['items'])
PY
if "$binary" open "$work/files/broken-link" --format json >"$work/open-broken.json" 2>/dev/null; then
  echo 'broken link was reported as opened' >&2
  exit 1
fi
python - "$work/open-broken.json" <<'PY'
import json,sys
value=json.load(open(sys.argv[1]))
assert value=={'schema':'synapse.files.open/v1','ok':False,'messageId':'synapse.files.open.broken-link'}
PY

# Owned document/chart types use fixed viewer families through direct argv.
mkdir -p "$work/viewer-bin" "$work/viewers"
cat >"$work/viewer-bin/foot" <<'SH'
#!/usr/bin/env sh
case ${1-} in
  '--title=Synapse Chart') output=$SYNAPSE_TEST_CHART_LOG ;;
  *) output=$SYNAPSE_TEST_DOC_LOG ;;
esac
printf '%s\n' "$@" >"$output"
SH
cat >"$work/viewer-bin/synapse-doc" <<'SH'
#!/usr/bin/env sh
exit 0
SH
cat >"$work/viewer-bin/synapse-chart" <<'SH'
#!/usr/bin/env sh
exit 0
SH
chmod 0755 "$work/viewer-bin/foot" "$work/viewer-bin/synapse-doc" "$work/viewer-bin/synapse-chart"
printf '# Document\n' >"$work/viewers/guide.md"
printf 'bundle\n' >"$work/viewers/architecture.synchart"
PATH="$work/viewer-bin:/usr/bin" SYNAPSE_TEST_DOC_LOG="$work/doc-open.log" \
  "$binary" open "$work/viewers/guide.md" --format json >"$work/doc-open.json"
PATH="$work/viewer-bin:/usr/bin" SYNAPSE_TEST_CHART_LOG="$work/chart-open.log" \
  "$binary" open "$work/viewers/architecture.synchart" --format json >"$work/chart-open.json"
for _ in $(seq 1 100); do [[ -s $work/doc-open.log && -s $work/chart-open.log ]] && break; sleep .02; done
python - "$work/doc-open.json" "$work/chart-open.json" "$work/doc-open.log" "$work/chart-open.log" \
  "$work/viewer-bin/synapse-doc" "$work/viewer-bin/synapse-chart" \
  "$work/viewers/guide.md" "$work/viewers/architecture.synchart" <<'PY'
import json,os,sys
doc,chart,doclog,chartlog,docprovider,chartprovider,docpath,chartpath=sys.argv[1:]
assert json.load(open(doc))=={'schema':'synapse.files.open/v1','ok':True,'messageId':'synapse.files.open.document'}
assert json.load(open(chart))=={'schema':'synapse.files.open/v1','ok':True,'messageId':'synapse.files.open.chart'}
assert open(doclog).read().splitlines()==['--title=Synapse Doc',os.path.realpath(docprovider),'tui',os.path.realpath(docpath),'--input','markdown']
assert open(chartlog).read().splitlines()==['--title=Synapse Chart',os.path.realpath(chartprovider),'tui',os.path.realpath(chartpath)]
PY
mkdir -p "$work/unavailable-bin"
if PATH="$work/unavailable-bin" "$binary" open "$work/viewers/guide.md" --format json >"$work/doc-unavailable.json" 2>/dev/null; then
  echo 'opened a document without Synapse Doc' >&2; exit 1
fi
python - "$work/doc-unavailable.json" <<'PY'
import json,sys
assert json.load(open(sys.argv[1]))=={'schema':'synapse.files.open/v1','ok':False,'messageId':'synapse.files.open.document-unavailable'}
PY
if PATH="$work/unavailable-bin" "$binary" open "$work/viewers/architecture.synchart" \
     --format json >"$work/chart-unavailable.json" 2>/dev/null; then
  echo 'opened a chart without Synapse Chart and Foot' >&2; exit 1
fi
python - "$work/chart-unavailable.json" <<'PY'
import json,sys
assert json.load(open(sys.argv[1]))=={'schema':'synapse.files.open/v1','ok':False,'messageId':'synapse.files.open.chart-unavailable'}
PY
mkdir -p "$work/providers-without-terminal"
cp "$work/viewer-bin/synapse-doc" "$work/viewer-bin/synapse-chart" \
  "$work/providers-without-terminal/"
if PATH="$work/providers-without-terminal" "$binary" open "$work/viewers/architecture.synchart" \
     --format json >/dev/null 2>&1; then
  echo 'opened a chart without the owned terminal launcher' >&2; exit 1
fi

if "$binary" list "$work/files" --limit 0 >/dev/null 2>&1; then
  echo 'zero list limit was accepted' >&2
  exit 1
fi
if "$binary" list "$work/files" --limit 4097 >/dev/null 2>&1; then
  echo 'oversized list limit was accepted' >&2
  exit 1
fi
LC_ALL=C "$binary" list "$work/files" --format json >"$work/list-locale-c.json"
LC_ALL=it_IT.UTF-8 "$binary" list "$work/files" --format json >"$work/list-locale-it.json"
cmp "$work/list-locale-c.json" "$work/list-locale-it.json"

mkdir -p "$work/completion/Alpha" "$work/completion/Beta"
printf file >"$work/completion/Alpha-file.txt"
ln -s Beta "$work/completion/Beta-link"
LC_ALL=C "$binary" complete "$work/completion/" --limit 2 --format json \
  >"$work/completion-c.json"
LC_ALL=it_IT.UTF-8 "$binary" complete "$work/completion/" --limit 2 --format json \
  >"$work/completion-it.json"
cmp "$work/completion-c.json" "$work/completion-it.json"
"$binary" complete "$work/completion/A" --limit 64 --format json \
  >"$work/completion-prefix.json"
python - "$work/completion-c.json" "$work/completion-prefix.json" "$work/completion" <<'PY'
import json,os,sys
limited,prefix=(json.load(open(path)) for path in sys.argv[1:3])
root=os.path.realpath(sys.argv[3])
assert limited['schema']=='synapse.files.completion/v1'
assert limited['query']==sys.argv[3]+'/' and limited['base']==root
assert limited['returnedCount']==2 and limited['truncated'] is True
assert [item['name'] for item in limited['items']]==['Alpha','Beta']
assert all(set(item)=={'name','path'} and item['path']==root+'/'+item['name'] for item in limited['items'])
assert prefix['returnedCount']==1 and prefix['truncated'] is False
assert prefix['items']==[{'name':'Alpha','path':root+'/Alpha'}]
PY
if "$binary" complete relative/path --format json >/dev/null 2>&1; then
  echo 'relative completion query was accepted' >&2; exit 1
fi
if "$binary" complete "$work/completion/../completion/" --format json >/dev/null 2>&1; then
  echo 'non-normalized completion query was accepted' >&2; exit 1
fi
if "$binary" complete "$work/completion/" --limit 129 --format json >/dev/null 2>&1; then
  echo 'oversized completion limit was accepted' >&2; exit 1
fi

export HOME="$work/home" XDG_DATA_HOME="$work/data"
mkdir -p "$HOME" "$work/operations/source/nested" "$work/operations/destination"
printf 'copy me\n' >"$work/operations/source/document.txt"
printf 'nested\n' >"$work/operations/source/nested/value.txt"
ln -s document.txt "$work/operations/source/document-link"
file_apply() {
  local action=$1
  shift
  local plan token
  plan=$("$binary" plan "$action" "$@" --format json)
  token=$(python -c 'import json,sys; print(json.load(sys.stdin)["confirmation"])' <<<"$plan")
  "$binary" apply "$action" "$@" --confirm "$token" --format json
}
mkdir_apply=$(file_apply mkdir "$work/operations/created")
touch_apply=$(file_apply touch "$work/operations/created/new.txt")
rename_apply=$(file_apply rename "$work/operations/created/new.txt" --to renamed.txt)
copy_apply=$(file_apply copy "$work/operations/source" --to "$work/operations/destination")
[[ -f $work/operations/destination/source/nested/value.txt ]]
[[ -L $work/operations/destination/source/document-link ]]
move_apply=$(file_apply move "$work/operations/created/renamed.txt" --to "$work/operations/destination")
trash_apply=$(file_apply trash "$work/operations/destination/renamed.txt" "$work/operations/created")
"$binary" trash-list --format json >"$work/trash.json"
restore_id=$(python -c 'import json,sys; print(json.load(sys.stdin)["trashIds"][0])' <<<"$trash_apply")
restore_apply=$(file_apply restore "$restore_id")
[[ -f $work/operations/destination/renamed.txt ]]
delete_apply=$(file_apply delete "$work/operations/destination/source")
[[ ! -e $work/operations/destination/source ]]

# Batch rename plans are deterministic, revision-bound and no-overwrite.
mkdir -p "$work/batch" "$work/batch-other"
printf one >"$work/batch/report-one.txt"
printf two >"$work/batch/report-two.txt"
LC_ALL=C "$binary" plan batch-rename "$work/batch/report-two.txt" "$work/batch/report-one.txt" \
  --rule prefix --text 'review-' --format json >"$work/batch-plan-c.json"
LC_ALL=it_IT.UTF-8 "$binary" plan batch-rename "$work/batch/report-two.txt" \
  "$work/batch/report-one.txt" --rule prefix --text 'review-' --format json \
  >"$work/batch-plan-it.json"
cmp "$work/batch-plan-c.json" "$work/batch-plan-it.json"
python - "$work/batch-plan-c.json" <<'PY'
import json,re,sys
value=json.load(open(sys.argv[1]))
assert value['schema']=='synapse.files.batch-rename.plan/v1'
assert value['phase']=='plan' and value['action']=='batch-rename'
assert value['destructive'] is True and value['appliedCount']==0
assert value['rollbackPerformed'] is False
assert value['rule']=={'kind':'prefix','text':'review-','match':None,'replacement':None}
assert re.fullmatch(r'[0-9a-f]{16}',value['revision'])
assert value['confirmation']==f"batch-rename:2:{value['revision']}"
assert [row['sourceName'] for row in value['rows']]==['report-one.txt','report-two.txt']
assert [row['destinationName'] for row in value['rows']]==['review-report-one.txt','review-report-two.txt']
PY
batch_token=$(python -c 'import json,sys; print(json.load(open(sys.argv[1]))["confirmation"])' \
  "$work/batch-plan-c.json")
"$binary" apply batch-rename "$work/batch/report-two.txt" "$work/batch/report-one.txt" \
  --rule prefix --text 'review-' --confirm "$batch_token" --format json \
  >"$work/batch-apply.json"
python - "$work/batch-plan-c.json" "$work/batch-apply.json" <<'PY'
import json,sys
plan,applied=(json.load(open(path)) for path in sys.argv[1:])
assert applied['schema']=='synapse.files.batch-rename.apply/v1'
assert applied['revision']==plan['revision'] and applied['rows']==plan['rows']
assert applied['confirmation']==plan['confirmation']
assert applied['appliedCount']==2 and applied['rollbackPerformed'] is False
PY
[[ -f $work/batch/review-report-one.txt && -f $work/batch/review-report-two.txt ]]

printf stale >"$work/batch/stale.txt"
"$binary" plan batch-rename "$work/batch/stale.txt" --rule suffix --text '-old' \
  --format json >"$work/batch-stale-plan.json"
stale_token=$(python -c 'import json,sys; print(json.load(open(sys.argv[1]))["confirmation"])' \
  "$work/batch-stale-plan.json")
printf changed >>"$work/batch/stale.txt"
if "$binary" apply batch-rename "$work/batch/stale.txt" --rule suffix --text '-old' \
    --confirm "$stale_token" --format json >/dev/null 2>&1; then
  echo 'batch rename accepted a stale source revision' >&2
  exit 1
fi
[[ -f $work/batch/stale.txt && ! -e $work/batch/stale-old.txt ]]

printf collision >"$work/batch/review-stale.txt"
if "$binary" plan batch-rename "$work/batch/stale.txt" --rule prefix --text 'review-' \
    --format json >/dev/null 2>&1; then
  echo 'batch rename accepted an existing destination' >&2
  exit 1
fi
printf other >"$work/batch-other/other.txt"
if "$binary" plan batch-rename "$work/batch/stale.txt" "$work/batch-other/other.txt" \
    --rule prefix --text 'x-' --format json >/dev/null 2>&1; then
  echo 'batch rename accepted sources from different directories' >&2
  exit 1
fi
if "$binary" plan batch-rename "$work/batch/stale.txt" --rule replace --match absent \
    --replacement value --format json >/dev/null 2>&1; then
  echo 'batch rename accepted a no-op replacement' >&2
  exit 1
fi
if "$binary" plan batch-rename "$work/batch/stale.txt" --rule prefix \
    --text "$(printf 'x%.0s' {1..129})" --format json >/dev/null 2>&1; then
  echo 'batch rename accepted oversized rule text' >&2
  exit 1
fi

mkdir -p "$work/archive-source/nested"
printf 'archive value\n' >"$work/archive-source/nested/value.txt"
ln -s nested/value.txt "$work/archive-source/value-link"
archive_apply=$(file_apply archive "$work/archive-source" --to "$work/bundle.tar.zst")
"$binary" archive-list "$work/bundle.tar.zst" --format json >"$work/archive-list.json"
LC_ALL=C.UTF-8 "$binary" archive-list "$work/bundle.tar.zst" --format text >"$work/archive-text-c.txt"
LC_ALL=it_IT.UTF-8 "$binary" archive-list "$work/bundle.tar.zst" --format text >"$work/archive-text-it.txt"
cmp "$work/archive-text-c.txt" "$work/archive-text-it.txt"
extract_apply=$(file_apply extract "$work/bundle.tar.zst" --to "$work/extracted")
[[ $(<"$work/extracted/archive-source/nested/value.txt") == 'archive value' ]]
[[ -L $work/extracted/archive-source/value-link ]]
zip_apply=$(file_apply archive "$work/archive-source/nested/value.txt" --to "$work/value.zip")
zip_extract_apply=$(file_apply extract "$work/value.zip" --to "$work/value-extracted")
[[ $(<"$work/value-extracted/value.txt") == 'archive value' ]]
python - "$work/archive-list.json" <<'PY'
import json,sys
value=json.load(open(sys.argv[1]))
assert value['schema']=='synapse.files.archive/v1'
assert value['entryCount']>=4 and value['unsafeCount']==0
PY

python - "$work/malicious.zip" <<'PY'
import sys,zipfile
with zipfile.ZipFile(sys.argv[1],'w') as value:
    value.writestr('../escaped.txt','must not escape')
PY
"$binary" archive-list "$work/malicious.zip" --format json >"$work/malicious-list.json"
python - "$work/malicious-list.json" <<'PY'
import json,sys
value=json.load(open(sys.argv[1]))
assert value['unsafeCount']==1 and value['items'][0]['safe'] is False
PY
malicious_plan=$("$binary" plan extract "$work/malicious.zip" --to "$work/malicious-output" --format json)
malicious_token=$(python -c 'import json,sys; print(json.load(sys.stdin)["confirmation"])' <<<"$malicious_plan")
if "$binary" apply extract "$work/malicious.zip" --to "$work/malicious-output" \
     --confirm "$malicious_token" --format json >/dev/null 2>&1; then
  echo 'archive traversal was accepted' >&2
  exit 1
fi
[[ ! -e $work/malicious-output && ! -e $work/escaped.txt ]]

python - "$work/unsafe-links.tar" <<'PY'
import sys,tarfile
with tarfile.open(sys.argv[1],'w') as value:
    link=tarfile.TarInfo('link'); link.type=tarfile.SYMTYPE; link.linkname='../outside'; value.addfile(link)
    hard=tarfile.TarInfo('hard'); hard.type=tarfile.LNKTYPE; hard.linkname='link'; value.addfile(hard)
PY
unsafe_plan=$("$binary" plan extract "$work/unsafe-links.tar" --to "$work/unsafe-output" --format json)
unsafe_token=$(python -c 'import json,sys; print(json.load(sys.stdin)["confirmation"])' <<<"$unsafe_plan")
if "$binary" apply extract "$work/unsafe-links.tar" --to "$work/unsafe-output" \
     --confirm "$unsafe_token" --format json >/dev/null 2>&1; then
  echo 'unsafe archive link was accepted' >&2
  exit 1
fi
[[ ! -e $work/unsafe-output && ! -e $work/outside ]]

if "$binary" plan archive "$work/archive-source" --to "$work/archive-source/inside.tar" >/dev/null 2>&1; then
  echo 'inside-source archive destination was accepted' >&2
  exit 1
fi
if "$binary" plan archive "$work/archive-source" --to "$work/unsupported.rar" >/dev/null 2>&1; then
  echo 'unsupported archive creation format was accepted' >&2
  exit 1
fi
if "$binary" apply touch "$work/operations/wrong.txt" --confirm wrong >/dev/null 2>&1; then
  echo 'wrong confirmation was accepted' >&2
  exit 1
fi

python - "$work/trash.json" <<'PY'
import json,sys
value=json.load(open(sys.argv[1]))
assert value['schema']=='synapse.files.trash/v1' and len(value['items'])==2
PY
for document in "$mkdir_apply" "$touch_apply" "$rename_apply" "$copy_apply" "$move_apply" \
                "$trash_apply" "$restore_apply" "$delete_apply" "$archive_apply" \
                "$extract_apply" "$zip_apply" "$zip_extract_apply"; do
  python -c 'import json,sys; v=json.load(sys.stdin); assert v["schema"]=="synapse.files.apply/v1" and v["appliedCount"]>=1' <<<"$document"
done

# caratterizzazione del TUI: rete minima prima di spostare codice
if [[ -z ${ASAN_OPTIONS:-} ]]; then
  here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
  python3 -B "$here/test_tui_characterization.py" "$binary"
fi

if command -v script >/dev/null && [[ -z ${ASAN_OPTIONS:-} ]]; then
  mkdir -p "$work/tui-home" "$work/tui-root"
  printf 'hidden\n' >"$work/tui-root/.hidden-test"
  printf 'int main(void) { return 0; }\n' >"$work/tui-root/example.c"
  printf 'ncreated\nCREATE 1\nq' | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
    LANG=C.UTF-8 LC_ALL=C.UTF-8 SYNAPSE_FILES_ICONS=nerd TERM=xterm-256color \
    script -qfec "'$binary' tui '$work/tui-root' --hidden" /dev/null \
    >"$work/tui.log" 2>&1
  [[ -d $work/tui-root/created ]]
  grep -aFq '.hidden-test' "$work/tui.log"
  grep -aFq '' "$work/tui.log"
  if grep -aEiq 'Cartella|Luoghi|Aiuto|Nessun|Archivio|Cestino|selezione' "$work/tui.log"; then
    echo 'TUI emitted non-en_US presentation text' >&2
    exit 1
  fi

  # The codeset is a capability gate, not a preference: when the session
  # cannot carry UTF-8 every style must degrade to the same clean ASCII
  # output. ncursesw replaces non-ASCII bytes with garbage under a non-UTF-8
  # locale, so emitting a requested glyph there would corrupt the listing.
  icon_c_style() {
    printf 'q' | env HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
      LC_ALL=C ${1:+SYNAPSE_FILES_ICONS=$1} TERM=xterm-256color \
      timeout 60 script -qfec "'$binary' tui '$work/tui-root' --hidden" /dev/null 2>&1
  }
  icon_c_style nerd  >"$work/icon-c-nerd.log"
  icon_c_style ascii >"$work/icon-c-ascii.log"
  icon_c_style ""    >"$work/icon-c-default.log"
  grep -aqF '.hidden-test' "$work/icon-c-nerd.log"
  cmp "$work/icon-c-nerd.log" "$work/icon-c-ascii.log"
  cmp "$work/icon-c-nerd.log" "$work/icon-c-default.log"
  python - "$work/icon-c-nerd.log" <<'PY'
import sys
value = open(sys.argv[1], "rb").read()
assert b".hidden-test" in value, "icon degradation probe rendered nothing"
assert not any(byte > 0x7F for byte in value), \
    "a non-UTF-8 session emitted raw high bytes instead of clean ASCII"
PY

  mkdir -p "$work/tui-sidebar-start"
  printf 'must remain\n' >"$work/tui-sidebar-start/selected.txt"
  printf 'reached through Places\n' >"$work/tui-home/left-column.txt"
  printf '\td\nq' | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
    LANG=C.UTF-8 LC_ALL=C.UTF-8 SYNAPSE_FILES_ICONS=ascii TERM=xterm-256color \
    script -qfec "stty cols 100 rows 30; '$binary' tui '$work/tui-sidebar-start'" /dev/null \
    >"$work/tui-sidebar.log" 2>&1
  [[ -f $work/tui-sidebar-start/selected.txt ]]
  grep -aFq 'left-column.txt' "$work/tui-sidebar.log"
  printf '\033OD\nq' | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
    LANG=C.UTF-8 LC_ALL=C.UTF-8 SYNAPSE_FILES_ICONS=ascii TERM=xterm-256color \
    script -qfec "stty cols 100 rows 30; '$binary' tui '$work/tui-sidebar-start'" /dev/null \
    >"$work/tui-sidebar-left.log" 2>&1
  grep -aFq 'left-column.txt' "$work/tui-sidebar-left.log"

  mkdir -p "$work/tui-colors/folder"
  printf code >"$work/tui-colors/code.c"
  printf config >"$work/tui-colors/config.json"
  printf document >"$work/tui-colors/notes.md"
  printf pdf >"$work/tui-colors/report.pdf"
  printf image >"$work/tui-colors/photo.png"
  printf archive >"$work/tui-colors/bundle.zip"
  printf audio >"$work/tui-colors/song.mp3"
  printf video >"$work/tui-colors/movie.mp4"
  printf database >"$work/tui-colors/data.sqlite"
  printf font >"$work/tui-colors/font.ttf"
  printf other >"$work/tui-colors/plain.unknown"
  ln -s code.c "$work/tui-colors/link"
  printf q | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
    LANG=C.UTF-8 LC_ALL=C.UTF-8 SYNAPSE_FILES_ICONS=ascii SYNAPSE_FILES_COLORS=256 \
    TERM=xterm-256color \
    script -qfec "stty cols 140 rows 35; '$binary' tui '$work/tui-colors'" /dev/null \
    >"$work/tui-colors.log" 2>&1
  python - "$work/tui-colors.log" <<'PY'
import sys
value=open(sys.argv[1],'rb').read()
for color in (33,37,70,127,172,160,35,30,136,99,162,244):
    assert any(form.encode() in value for form in (f'38;5;{color}m',f'38:5:{color}m')), color
PY
  printf q | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
    LANG=C.UTF-8 LC_ALL=C.UTF-8 SYNAPSE_FILES_ICONS=ascii SYNAPSE_FILES_COLORS=ansi \
    TERM=xterm-256color \
    script -qfec "stty cols 140 rows 35; '$binary' tui '$work/tui-colors'" /dev/null \
    >"$work/tui-ansi-colors.log" 2>&1
  python - "$work/tui-ansi-colors.log" <<'PY'
import sys
value=open(sys.argv[1],'rb').read()
assert b'38;5;' not in value and b'38:5:' not in value
assert any(code in value for code in (b'\x1b[31m',b'\x1b[32m',b'\x1b[33m',b'\x1b[35m',b'\x1b[36m'))
PY
  printf q | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
    LANG=C.UTF-8 LC_ALL=C.UTF-8 NO_COLOR=1 SYNAPSE_FILES_ICONS=ascii \
    TERM=xterm-256color \
    script -qfec "stty cols 140 rows 35; '$binary' tui '$work/tui-colors'" /dev/null \
    >"$work/tui-no-color.log" 2>&1
  python - "$work/tui-no-color.log" <<'PY'
import re,sys
value=open(sys.argv[1],'rb').read()
assert b'38;5;' not in value and b'38:5:' not in value
assert not re.search(rb'\x1b\[(?:3[0-7]|9[0-7])m',value)
PY

  mkdir -p "$work/tui-create" "$work/tui-extract"
  printf 'payload\n' >"$work/tui-create/payload.txt"
  printf 'abundle.tar.zst\nARCHIVE 1\nq' | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
    TERM=xterm-256color script -qfec "'$binary' tui '$work/tui-create'" /dev/null >"$work/tui-create.log" 2>&1
  cp "$work/tui-create/bundle.tar.zst" "$work/tui-extract/bundle.tar.zst"
  printf 'eEXTRACT 1\nq' | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
    TERM=xterm-256color script -qfec "'$binary' tui '$work/tui-extract'" /dev/null >"$work/tui-extract.log" 2>&1
  [[ $(<"$work/tui-extract/bundle/payload.txt") == 'payload' ]]
  grep -aFq 'Archive:' "$work/tui-extract.log"

  mkdir -p "$work/fake-bin" "$work/open-text" "$work/open-binary"
  cat >"$work/fake-bin/foot" <<'SH'
#!/usr/bin/env bash
printf '%s\n' "$*" >"$SYNAPSE_TEST_OPEN_LOG"
SH
  cat >"$work/fake-bin/xdg-open" <<'SH'
#!/usr/bin/env bash
printf 'stderr must stay out of ncurses\n' >&2
exit 3
SH
  chmod +x "$work/fake-bin/foot" "$work/fake-bin/xdg-open"
  printf 'text\n' >"$work/open-text/note.txt"
  printf '\nq' | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
    SYNAPSE_TEST_OPEN_LOG="$work/open.log" PATH="$work/fake-bin:$PATH" TERM=xterm-256color \
    script -qfec "'$binary' tui '$work/open-text'" /dev/null >"$work/open-text.log" 2>&1
  for _ in $(seq 1 40); do [[ -s $work/open.log ]] && break; sleep .05; done
  grep -Fq -- '--title=Synapse Editor nano --' "$work/open.log"
  printf '\0binary\n' >"$work/open-binary/blob.bin"
  printf '\nq' | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" PATH="$work/fake-bin:$PATH" \
    TERM=xterm-256color script -qfec "'$binary' tui '$work/open-binary'" /dev/null >"$work/open-binary.log" 2>&1
  grep -aFq 'No associated application' "$work/open-binary.log"
  if grep -aFq 'stderr must stay out of ncurses' "$work/open-binary.log"; then
    echo 'TUI leaked opener stderr into ncurses output' >&2
    exit 1
  fi
fi

summary_root="$work/summary-tree"
mkdir -p "$summary_root/folder"
printf '1234' >"$summary_root/file.txt"
printf 'hidden' >"$summary_root/.hidden.txt"
"$binary" directory-summary "$summary_root" --limit 16 --format json >"$work/summary.json"
python - "$work/summary.json" "$summary_root" <<'PY'
import json,os,sys
value=json.load(open(sys.argv[1],encoding='utf-8'))
assert value['schema']=='synapse.files.directory-summary/v1'
assert value['path']==os.path.realpath(sys.argv[2])
assert value['scannedCount']==2 and value['fileCount']==1
assert value['directoryCount']==1 and value['otherCount']==0
assert value['totalFileBytes']==4 and value['truncated'] is False
PY

search_root="$work/search-tree"
mkdir -p "$search_root/alpha/deep" "$search_root/beta" "$work/search-outside"
printf 'one\n' >"$search_root/alpha/needle-report.md"
printf 'two\n' >"$search_root/alpha/deep/NeedleNotes.txt"
printf 'three\n' >"$search_root/beta/unrelated.txt"
printf 'hidden\n' >"$search_root/.needle-hidden.txt"
printf 'outside\n' >"$work/search-outside/needle-secret.txt"
ln -s "$work/search-outside" "$search_root/external-link"
"$binary" search "$search_root" needle --limit 8 --entry-limit 128 \
  --depth-limit 8 --deadline-ms 5000 --format json >"$work/search.json"
python - "$work/search.json" "$search_root" <<'PY'
import json,os,sys
path,root=sys.argv[1:]
value=json.load(open(path,encoding='utf-8'))
assert value['schema']=='synapse.files.search/v1'
assert value['provider']=='streaming'
assert value['root']==os.path.realpath(root)
assert value['query']=='needle'
assert value['returnedCount']==len(value['items'])==2
assert value['scannedEntries']>=5
assert not value['deadlineHit']
assert all(item['path'].startswith(value['root']+'/') for item in value['items'])
assert all('search-outside' not in item['path'] for item in value['items'])
assert all(not item['name'].startswith('.') for item in value['items'])
assert [(-item['score'],item['path']) for item in value['items']]==sorted(
       (-item['score'],item['path']) for item in value['items'])
assert all(set(item)=={'name','path','kind','icon','size','sizeBytes','modifiedEpoch','score'}
           for item in value['items'])
PY
"$binary" search "$search_root" needle --extension md --type file --limit 8 \
  --entry-limit 128 --depth-limit 8 --deadline-ms 5000 --hidden --format json \
  >"$work/search-filtered.json"
python - "$work/search-filtered.json" <<'PY'
import json,sys
value=json.load(open(sys.argv[1],encoding='utf-8'))
assert [item['name'] for item in value['items']]==['needle-report.md']
PY
if "$binary" search "$search_root" 'bad/query' --format json >/dev/null 2>&1; then
  echo 'search accepted a path-bearing query' >&2
  exit 1
fi
if "$binary" search "$search_root" needle --limit 257 --format json >/dev/null 2>&1; then
  echo 'search accepted an excessive result limit' >&2
  exit 1
fi

python - "$source_root/gui/qml/Workspace.qml" "$source_root/gui/backend.cpp" <<'PY'
import sys
value=open(sys.argv[1],encoding='utf-8').read()
backend=open(sys.argv[2],encoding='utf-8').read()
assert 'id: viewHost' in value and 'id: flatEmptyState' in value
start=value.index('id: flatEmptyState')
end=value.index('spacing: 8',start)
block=value[start:end]
for mode,view in (('grid','gridView'),('list','listView'),('details','detailsView'),('columns','columnsView')):
    assert f'pane.viewMode === "{mode}" && {view}.count === 0' in block
assert 'tree' not in block and 'miller' not in block
host=value[value.rfind('Item {',0,value.index('id: viewHost')):value.index('StackLayout {',value.index('id: viewHost'))]
assert 'clip: true' in host
assert 'anchors.left: treeIcon.left' in value
assert 'anchors.left: treeIcon\n' not in value
assert 'required property bool branchContinues' in value
assert 'visible: treeNode.branchContinues' in value
assert 'visible: !treeNode.expandable' in value
assert 'visible: treeNode.expandable' in value
assert 'id: treeNodeHighlight' in value
assert 'color: "transparent"\n\n                            Rectangle {\n                                id: treeNodeHighlight' in value
assert 'treeNode.width - x - 4' in value
assert 'Math.min(treeLabel.implicitWidth, treeLabel.width) + 10' in value
assert 'color: treeNode.currentNode ? window.accentSoft : window.panelRaised' in value
assert 'color: currentNode ? window.accentSoft' not in value
assert 'id: tabStrip' in value
assert 'height: tabView.height' in value
assert 'anchors.bottom: parent.bottom\n                            height: 42' in value
assert 'height: tabSlot.active ? 3 : 1' in value
assert 'color: tabSlot.active ? window.accent : window.border' in value
assert 'color: tabButton.active ? window.accentSoft' not in value
assert 'visible: filesWorkspace.startupFinished' in value
assert 'visible: pane && pane.treeReady' in value
tree_view=value[value.index('id: directoryTree'):value.index('delegate: Rectangle {',value.index('id: directoryTree'))]
assert 'currentIndex: -1' in tree_view
assert 'onCurrentIndexChanged:' not in tree_view
assert 'onTreeRevealRequested(row)' in tree_view
assert 'positionViewAtIndex(row, ListView.Contain)' in tree_view
assert 'pendingMillerSnapshot_.remaining != 0' in backend
assert 'millerColumns_.replaceComplete' in backend
assert 'sameTreeRecords(records_, records)' in backend
assert 'beginRemoveRows(QModelIndex(), prefix, oldSuffix - 1)' in backend
assert 'beginInsertRows(QModelIndex(), prefix, newSuffix - 1)' in backend
assert 'loadTreeExpansion(const QString &path)' in backend
assert 'kMaximumTreeExpandedDirectories = 32' in backend
assert 'kMaximumTreeCachedItems = 8192' in backend
assert 'childMask |= quint32(1) << (depth - 1);' in backend
assert 'record.expandable = source.navigable;' in backend
assert 'rows[index].branchContinues' in backend
assert 'const int firstColumn = std::max(0, columnCount - kMaximumTreeDepth);' in backend
toggle=backend[backend.index('void FilesBackend::toggleTreeItem'):backend.index('void FilesBackend::activateTreeItem')]
assert 'loadTreeExpansion(path);' in toggle
assert 'loadDirectory(path, HistoryMode::Push)' not in toggle
PY

if [[ -n $gui ]]; then
  mkdir -p "$work/gui-cache"
  export XDG_CACHE_HOME="$work/gui-cache"
  [[ $(QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software "$gui" --version) == 'synapse-files-gui 0.2.0-alpha.20' ]]
  LC_ALL=C.UTF-8 "$gui" --help >"$work/gui-help-c.txt"
  LC_ALL=it_IT.UTF-8 "$gui" --help >"$work/gui-help-it.txt"
  cmp "$work/gui-help-c.txt" "$work/gui-help-it.txt"
  grep -Fq 'Usage:' "$work/gui-help-c.txt"
  if grep -Fq 'Utilizzo:' "$work/gui-help-it.txt"; then
    echo 'GUI help changed with the process locale' >&2
    exit 1
  fi
  hostile="$work/gui;touch pwn"
  mkdir -p "$hostile/subfolder" "$hostile/empty"
  mkdir -p "$work/tree-branch/alpha/child/deep" "$work/tree-branch/omega"
  printf 'branch leaf\n' >"$work/tree-branch/alpha/child/leaf.txt"
  printf 'later sibling\n' >"$work/tree-branch/zeta.txt"
  cp "$work/value.zip" "$hostile/archive.zip"
  mkdir -p "$work/archive-preview-root"
  cp "$work/value.zip" "$work/archive-preview-root/archive.zip"
  set +e
  QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software timeout 5s \
      "$gui" --backend "$binary" --layout "$work/layout.json" --start "$hostile" \
      >/dev/null 2>&1
  invalid_layout_rc=$?
  QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software timeout 5s \
      "$gui" --backend "$binary" --workspace-preview --layout relative-layout.json \
      --start "$hostile" >/dev/null 2>&1
  relative_layout_rc=$?
  set -e
  if [[ $invalid_layout_rc -ne 2 ]]; then
    echo 'GUI accepted --layout without the workspace preview' >&2
    exit 1
  fi
  if [[ $relative_layout_rc -ne 2 ]]; then
    echo 'GUI accepted a relative workspace layout path' >&2
    exit 1
  fi
  printf 'graphical preview\n' >"$hostile/note.txt"
  python - "$hostile/pixel.png" <<'PY'
import base64,sys
open(sys.argv[1],'wb').write(base64.b64decode('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII='))
PY
  cat >"$work/theme-dark" <<'SH'
#!/bin/sh
printf '%s\n' '{"schema":"synapse.theme.current/v3","id":"kanagawa","theme":{"id":"kanagawa","palette":{"background":"#1F1F28","surface":"#17171E","surfaceHover":"#223249","border":"#54546D","accent":"#DCD7BA","text":"#DCD7BA","muted":"#727169","urgent":"#C34043"}}}'
SH
  cat >"$work/theme-light" <<'SH'
#!/bin/sh
printf '%s\n' '{"schema":"synapse.theme.current/v3","id":"white","theme":{"id":"white","palette":{"background":"#FFFFFF","surface":"#F5F5F5","surfaceHover":"#C0C0C0","border":"#808080","accent":"#6E6E6E","text":"#000000","muted":"#606060","urgent":"#A42A2A"}}}'
SH
  chmod 0700 "$work/theme-dark" "$work/theme-light"
  for locale in it_IT en_US; do
    (cd "$work" && XDG_CONFIG_HOME="$work/config-legacy-$locale" \
      QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --start "$hostile" --locale "$locale" \
      --test-ready-timeout 8000 --test-screenshot "$work/gui-$locale.png" \
      >"$work/gui-$locale.log" 2>&1)
    if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|is not a type|module .* is not installed' "$work/gui-$locale.log"; then
      cat "$work/gui-$locale.log" >&2
      exit 1
    fi
    (cd "$work" && XDG_CONFIG_HOME="$work/config-batch-$locale" \
      QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --start "$hostile" --locale "$locale" \
      --test-ready-timeout 10000 --test-batch-rename-preview \
      --test-screenshot "$work/batch-rename-$locale.png" \
      >"$work/batch-rename-$locale.log" 2>&1)
    if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|is not a type|module .* is not installed|required propert' "$work/batch-rename-$locale.log"; then
      cat "$work/batch-rename-$locale.log" >&2
      exit 1
    fi
    for overlay in goto command-palette; do
      option="--test-${overlay}-preview"
      (cd "$work" && XDG_CONFIG_HOME="$work/config-$overlay-$locale" \
        QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
        "$gui" --backend "$binary" --start "$hostile" --locale "$locale" \
        --test-ready-timeout 10000 "$option" \
        --test-screenshot "$work/$overlay-$locale.png" \
        >"$work/$overlay-$locale.log" 2>&1)
      if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|is not a type|module .* is not installed|required propert' "$work/$overlay-$locale.log"; then
        cat "$work/$overlay-$locale.log" >&2
        exit 1
      fi
    done
    (cd "$work" && XDG_CONFIG_HOME="$work/config-workspace-$locale" \
      QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --start "$hostile" --locale "$locale" \
      --workspace-preview --layout "$work/config-workspace-$locale/layout-v1.json" \
      --test-ready-timeout 8000 --test-screenshot "$work/workspace-$locale.png" \
      >"$work/workspace-$locale.log" 2>&1)
    if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|is not a type|module .* is not installed|required propert' "$work/workspace-$locale.log"; then
      cat "$work/workspace-$locale.log" >&2
      exit 1
    fi
    mkdir -p "$work/config-split-$locale"
    python - "$hostile" "$work/config-split-$locale/layout-v1.json" <<'PY'
import json,sys
root,output=sys.argv[1:]
pane=lambda path,history,index,view: {
  'path':path,'history':history,'historyIndex':index,'filter':'',
  'hidden':False,'view':view,
}
value={'schema':'synapse.files.layout/v1','activeTab':0,'tabs':[{'panes':[
  pane(root,[root],0,'grid'),
  pane(root+'/subfolder',[root,root+'/subfolder'],1,'list'),
]}]}
open(output,'w',encoding='utf-8').write(json.dumps(value,separators=(',',':'))+'\n')
PY
    (cd "$work" && XDG_CONFIG_HOME="$work/config-split-$locale" \
      QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --start "$hostile" --locale "$locale" \
      --workspace-preview --layout "$work/config-split-$locale/layout-v1.json" \
      --test-ready-timeout 8000 --test-screenshot "$work/workspace-split-$locale.png" \
      >"$work/workspace-split-$locale.log" 2>&1)
    if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|is not a type|module .* is not installed|required propert' "$work/workspace-split-$locale.log"; then
      cat "$work/workspace-split-$locale.log" >&2
      exit 1
    fi
    for mode in legacy workspace; do
      extra=()
      if [[ $mode == workspace ]]; then
        extra=(--workspace-preview --layout "$work/config-split-$locale/layout-v1.json")
      fi
      (cd "$work" && XDG_CONFIG_HOME="$work/config-menu-$mode-$locale" \
        QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
        "$gui" --backend "$binary" --theme-provider "$work/theme-dark" \
        --start "$hostile" --locale "$locale" "${extra[@]}" \
        --test-window-size 560x420 --test-ready-timeout 10000 \
        --test-more-menu-preview --test-screenshot "$work/more-menu-$mode-$locale.png" \
        >"$work/more-menu-$mode-$locale.log" 2>&1)
      if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert' \
          "$work/more-menu-$mode-$locale.log"; then
        cat "$work/more-menu-$mode-$locale.log" >&2
        exit 1
      fi
    done
  done

  # Pinned catalog smoke: every GUI locale sampled from the pinned inventory
  # must load, render without QML diagnostics and produce a real frame.
  # Unreviewed fallbacks are required to render byte-identically to en_US,
  # which is what makes them honest placeholders rather than claimed
  # translations. The authored it_IT catalog must change pixels, proving the
  # catalogs are actually applied rather than merely present.
  "python" - "$source_root/gui/i18n/locales.json" >"$work/pinned-sample.txt" <<'PY'
import json,sys
locales=[entry['synapseId'] for entry in json.load(open(sys.argv[1],encoding='utf-8'))['locales']]
assert len(locales)==64, len(locales)
authored={'en_US','it_IT'}
fallbacks=[loc for loc in locales if loc not in authored]
# Bare base, region variant, script modifier and an RTL language are sampled.
wanted=[loc for loc in ('ar','de','sr@latin','zh_TW') if loc in fallbacks]
assert len(wanted)==4, wanted
print('\n'.join(['en_US','it_IT']+wanted+['zz']))
PY
  while read -r locale; do
    (cd "$work" && XDG_CONFIG_HOME="$work/config-catalog/$locale" \
      QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --start "$hostile" --locale "$locale" \
      --test-ready-timeout 10000 --test-window-size 1280x800 \
      --test-screenshot "$work/catalog-$locale.png" \
      >"$work/catalog-$locale.log" 2>&1) || {
        echo "pinned catalog $locale exited non-zero" >&2
        cat "$work/catalog-$locale.log" >&2; exit 1; }
    if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|is not a type|module .* is not installed|required propert' "$work/catalog-$locale.log"; then
      cat "$work/catalog-$locale.log" >&2
      exit 1
    fi
    [[ $(stat -c%s "$work/catalog-$locale.png" 2>/dev/null || echo 0) -gt 20000 ]] || {
      echo "pinned catalog $locale produced no usable frame" >&2; exit 1; }
  done <"$work/pinned-sample.txt"
  while read -r locale; do
    case "$locale" in en_US|it_IT) continue ;; esac
    cmp -s "$work/catalog-en_US.png" "$work/catalog-$locale.png" || {
      echo "locale $locale did not render the declared en_US fallback" >&2; exit 1; }
  done <"$work/pinned-sample.txt"
  if cmp -s "$work/catalog-en_US.png" "$work/catalog-it_IT.png"; then
    echo 'authored it_IT catalog rendered identical to en_US; catalogs are not applied' >&2
    exit 1
  fi
  echo 'pinned catalog smoke: sampled the 64-locale inventory; fallbacks byte-identical, authored catalog applied'
  for dimensions in 560x420 640x480 900x600 1280x720; do
    for mode in legacy workspace; do
      extra=()
      if [[ $mode == workspace ]]; then
        extra=(--workspace-preview --layout "$work/config-split-en_US/layout-v1.json")
      fi
      (cd "$work" && XDG_CONFIG_HOME="$work/config-responsive-$mode-$dimensions" \
        QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
        "$gui" --backend "$binary" --start "$hostile" --locale en_US \
        "${extra[@]}" --test-window-size "$dimensions" --test-ready-timeout 10000 \
        --test-screenshot "$work/responsive-$mode-$dimensions.png" \
        >"$work/responsive-$mode-$dimensions.log" 2>&1)
      if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert' \
          "$work/responsive-$mode-$dimensions.log"; then
        cat "$work/responsive-$mode-$dimensions.log" >&2
        exit 1
      fi
      python - "$work/responsive-$mode-$dimensions.png" "$dimensions" <<'PY'
import struct,sys
path,expected=sys.argv[1:]
data=open(path,'rb').read(24)
assert data[:8]==b'\x89PNG\r\n\x1a\n'
width,height=struct.unpack('>II',data[16:24])
assert f'{width}x{height}'==expected,(width,height,expected)
PY
    done
  done
  for view_mode in grid list details columns tree miller; do
    mkdir -p "$work/config-view-$view_mode"
    (cd "$work" && XDG_CONFIG_HOME="$work/config-view-$view_mode" \
      QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --start "$hostile/subfolder" --locale en_US \
      --workspace-preview --layout "$work/config-view-$view_mode/layout-v1.json" \
      --test-view-mode "$view_mode" --test-window-size 900x600 \
      --test-ready-timeout 12000 --test-screenshot "$work/view-$view_mode.png" \
      >"$work/view-$view_mode.log" 2>&1)
    if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert|Unable to assign' \
        "$work/view-$view_mode.log"; then
      cat "$work/view-$view_mode.log" >&2
      exit 1
    fi
    [[ -s "$work/view-$view_mode.png" ]]
  done
  for view_mode in grid list details columns tree miller; do
    mkdir -p "$work/config-empty-view-$view_mode"
    (cd "$work" && XDG_CONFIG_HOME="$work/config-empty-view-$view_mode" \
      QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --start "$hostile/empty" --locale en_US \
      --workspace-preview --layout "$work/config-empty-view-$view_mode/layout-v1.json" \
      --test-view-mode "$view_mode" --test-window-size 560x420 \
      --test-ready-timeout 12000 --test-screenshot "$work/empty-view-$view_mode.png" \
      >"$work/empty-view-$view_mode.log" 2>&1)
    if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert|Unable to assign' \
        "$work/empty-view-$view_mode.log"; then
      cat "$work/empty-view-$view_mode.log" >&2
      exit 1
    fi
    [[ -s "$work/empty-view-$view_mode.png" ]]
  done
  mkdir -p "$work/config-tree-branch"
  (cd "$work" && XDG_CONFIG_HOME="$work/config-tree-branch" \
    QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
    "$gui" --backend "$binary" --start "$work/tree-branch/alpha" --locale en_US \
    --workspace-preview --layout "$work/config-tree-branch/layout-v1.json" \
    --test-view-mode tree --test-window-size 560x420 \
    --test-ready-timeout 12000 --test-screenshot "$work/tree-branch-files.png" \
    >"$work/tree-branch-files.log" 2>&1)
  if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert|Unable to assign' \
      "$work/tree-branch-files.log"; then
    cat "$work/tree-branch-files.log" >&2
    exit 1
  fi
  [[ -s "$work/tree-branch-files.png" ]]
  mkdir -p "$work/config-details-custom"
  cat >"$work/config-details-custom/workspace-state-v1.json" <<'JSON'
{"schema":"synapse.files.workspace-state/v1","quickAccess":[{"name":"favorites","paths":[]}],"recents":[],"closedTabs":[],"detailColumns":["name","type","logical-size","modified","occupation","contents"]}
JSON
  chmod 0600 "$work/config-details-custom/workspace-state-v1.json"
  (cd "$work" && XDG_CONFIG_HOME="$work/config-details-custom" \
    QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
    "$gui" --backend "$binary" --start "$hostile" --locale en_US \
    --workspace-preview --layout "$work/config-details-custom/layout-v1.json" \
    --test-view-mode details --test-window-size 900x600 \
    --test-ready-timeout 12000 --test-screenshot "$work/details-custom-fields.png" \
    >"$work/details-custom-fields.log" 2>&1)
  if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert|Unable to assign' \
      "$work/details-custom-fields.log"; then
    cat "$work/details-custom-fields.log" >&2
    exit 1
  fi
  [[ -s "$work/details-custom-fields.png" ]]
  (cd "$work" && XDG_CONFIG_HOME="$work/config-details-custom" \
    QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
    "$gui" --backend "$binary" --start "$hostile" --locale en_US \
    --workspace-preview --layout "$work/config-details-custom/layout-v1.json" \
    --test-details-fields-preview --test-window-size 900x600 \
    --test-ready-timeout 12000 --test-screenshot "$work/details-field-chooser.png" \
    >"$work/details-field-chooser.log" 2>&1)
  if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert|Unable to assign' \
      "$work/details-field-chooser.log"; then
    cat "$work/details-field-chooser.log" >&2
    exit 1
  fi
  [[ -s "$work/details-field-chooser.png" ]]
  mkdir -p "$work/config-presentation"
  python - "$hostile" "$work/config-presentation/layout-v1.json" <<'PY'
import json,sys
root,output=sys.argv[1:]
pane={'path':root,'history':[root],'historyIndex':0,'filter':'','hidden':False,
      'view':'grid','group':'kind','density':'compact','thumbnail':80}
value={'schema':'synapse.files.layout/v1','activeTab':0,'tabs':[{'panes':[pane]}]}
open(output,'w',encoding='utf-8').write(json.dumps(value,separators=(',',':'))+'\n')
PY
  (cd "$work" && XDG_CONFIG_HOME="$work/config-presentation" \
    QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
    "$gui" --backend "$binary" --start "$hostile" --locale en_US \
    --workspace-preview --layout "$work/config-presentation/layout-v1.json" \
    --test-window-size 900x600 --test-ready-timeout 10000 \
    --test-screenshot "$work/grouped-density-thumbnails.png" \
    >"$work/grouped-density-thumbnails.log" 2>&1)
  if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert|Unable to assign' \
      "$work/grouped-density-thumbnails.log"; then
    cat "$work/grouped-density-thumbnails.log" >&2
    exit 1
  fi
  [[ -s "$work/grouped-density-thumbnails.png" ]]
  mkdir -p "$work/config-shortcuts"
  (cd "$work" && XDG_CONFIG_HOME="$work/config-shortcuts" \
    QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
    "$gui" --backend "$binary" --start "$hostile" --locale en_US \
    --workspace-preview --layout "$work/config-shortcuts/layout-v1.json" \
    --test-shortcuts-preview --test-window-size 900x600 \
    --test-ready-timeout 10000 --test-screenshot "$work/managed-shortcuts.png" \
    >"$work/managed-shortcuts.log" 2>&1)
  if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert|Unable to assign' \
      "$work/managed-shortcuts.log"; then
    cat "$work/managed-shortcuts.log" >&2
    exit 1
  fi
  [[ -s "$work/managed-shortcuts.png" ]]
  mkdir -p "$work/config-context-actions"
  (cd "$work" && XDG_CONFIG_HOME="$work/config-context-actions" \
    QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
    "$gui" --backend "$binary" --start "$hostile" --locale en_US \
    --workspace-preview --layout "$work/config-context-actions/layout-v1.json" \
    --test-context-actions-preview --test-window-size 900x600 \
    --test-ready-timeout 10000 --test-screenshot "$work/context-actions.png" \
    >"$work/context-actions.log" 2>&1)
  if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert|Unable to assign' \
      "$work/context-actions.log"; then
    cat "$work/context-actions.log" >&2
    exit 1
  fi
  [[ -s "$work/context-actions.png" ]]
  mkdir -p "$work/config-archive-preview"
  (cd "$work" && XDG_CONFIG_HOME="$work/config-archive-preview" \
    QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
    "$gui" --backend "$binary" --start "$work/archive-preview-root" --locale en_US \
    --workspace-preview --layout "$work/config-archive-preview/layout-v1.json" \
    --test-archive-preview --test-window-size 900x600 \
    --test-ready-timeout 10000 --test-screenshot "$work/archive-preview.png" \
    >"$work/archive-preview.log" 2>&1)
  if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert|Unable to assign' \
      "$work/archive-preview.log"; then
    cat "$work/archive-preview.log" >&2
    exit 1
  fi
  [[ -s "$work/archive-preview.png" ]]
  mkdir -p "$work/config-recursive-search"
  (cd "$work" && XDG_CONFIG_HOME="$work/config-recursive-search" \
    QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
    "$gui" --backend "$binary" --start "$hostile" --locale en_US \
    --workspace-preview --layout "$work/config-recursive-search/layout-v1.json" \
    --test-recursive-search-preview --test-window-size 900x600 \
    --test-ready-timeout 10000 --test-screenshot "$work/recursive-search.png" \
    >"$work/recursive-search.log" 2>&1)
  if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert|Unable to assign' \
      "$work/recursive-search.log"; then
    cat "$work/recursive-search.log" >&2
    exit 1
  fi
  [[ -s "$work/recursive-search.png" ]]
  for inspector_size in 560x420 1280x720; do
    mkdir -p "$work/config-inspector-$inspector_size"
    (cd "$work" && XDG_CONFIG_HOME="$work/config-inspector-$inspector_size" \
      QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --start "$hostile" --locale en_US \
      --workspace-preview --layout "$work/config-inspector-$inspector_size/layout-v1.json" \
      --test-inspector-preview --test-window-size "$inspector_size" \
      --test-ready-timeout 10000 --test-screenshot "$work/inspector-$inspector_size.png" \
      >"$work/inspector-$inspector_size.log" 2>&1)
    if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|Binding loop|is not a type|module .* is not installed|required propert|Unable to assign' \
        "$work/inspector-$inspector_size.log"; then
      cat "$work/inspector-$inspector_size.log" >&2
      exit 1
    fi
    [[ -s "$work/inspector-$inspector_size.png" ]]
  done
  if QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --start "$hostile" --locale en_US \
      --test-view-mode grid --test-ready-timeout 1000 >/dev/null 2>&1; then
    echo 'GUI accepted view testing outside a workspace' >&2
    exit 1
  fi
  if QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --start "$hostile" --locale en_US \
      --workspace-preview --layout "$work/invalid-view-layout.json" \
      --test-view-mode unsupported --test-ready-timeout 1000 >/dev/null 2>&1; then
    echo 'GUI accepted an unsupported workspace view' >&2
    exit 1
  fi
  for bad_size in 559x480 640x419 3841x720 640x2161 invalid; do
    if QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
        "$gui" --backend "$binary" --start "$hostile" --locale en_US \
        --test-window-size "$bad_size" --test-ready-timeout 1000 >/dev/null 2>&1; then
      echo "GUI accepted invalid responsive test size: $bad_size" >&2
      exit 1
    fi
  done
  (cd "$work" && QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
    "$gui" --backend "$binary" --locale en_US --test-ready-timeout 8000 "$hostile" \
    >"$work/gui-positional.log" 2>&1)
  [[ -s $work/gui-it_IT.png && -s $work/gui-en_US.png ]]
  [[ -s $work/batch-rename-it_IT.png && -s $work/batch-rename-en_US.png ]]
  [[ -s $work/goto-it_IT.png && -s $work/goto-en_US.png ]]
  [[ -s $work/command-palette-it_IT.png && -s $work/command-palette-en_US.png ]]
  [[ -s $work/workspace-it_IT.png && -s $work/workspace-en_US.png ]]
  [[ -s $work/workspace-split-it_IT.png && -s $work/workspace-split-en_US.png ]]
  [[ -s $work/more-menu-legacy-it_IT.png && -s $work/more-menu-legacy-en_US.png ]]
  [[ -s $work/more-menu-workspace-it_IT.png && -s $work/more-menu-workspace-en_US.png ]]
  for variant in dark light; do
    (cd "$work" && XDG_CONFIG_HOME="$work/config-theme-$variant" \
      QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --theme-provider "$work/theme-$variant" \
      --start "$hostile" --locale en_US --test-ready-timeout 8000 \
      --test-screenshot "$work/theme-$variant.png" >"$work/theme-$variant.log" 2>&1)
    if grep -Eq 'qrc:/qml/|ReferenceError|TypeError|QML Shortcut|is not a type|module .* is not installed' "$work/theme-$variant.log"; then
      cat "$work/theme-$variant.log" >&2
      exit 1
    fi
    expected_theme=$([[ $variant == dark ]] && printf kanagawa || printf white)
    grep -Fxq "synapse-files-gui: theme=$expected_theme valid=true reason=none" \
      "$work/theme-$variant.log"
  done
  [[ -s $work/theme-dark.png && -s $work/theme-light.png ]]
  [[ $(sha256sum "$work/theme-dark.png" | cut -d' ' -f1) != $(sha256sum "$work/theme-light.png" | cut -d' ' -f1) ]]
  if QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --theme-provider relative-provider --start "$hostile" \
      --test-ready-timeout 2000 >/dev/null 2>&1; then
    echo 'GUI accepted a relative theme provider' >&2
    exit 1
  fi
  if QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$binary" --index-provider relative-provider --start "$hostile" \
      --test-ready-timeout 2000 >/dev/null 2>&1; then
    echo 'GUI accepted a relative index provider' >&2
    exit 1
  fi
  [[ $(sha256sum "$work/gui-it_IT.png" | cut -d' ' -f1) != $(sha256sum "$work/gui-en_US.png" | cut -d' ' -f1) ]]
  [[ $(sha256sum "$work/batch-rename-it_IT.png" | cut -d' ' -f1) != $(sha256sum "$work/batch-rename-en_US.png" | cut -d' ' -f1) ]]
  [[ $(sha256sum "$work/goto-it_IT.png" | cut -d' ' -f1) != $(sha256sum "$work/goto-en_US.png" | cut -d' ' -f1) ]]
  [[ $(sha256sum "$work/command-palette-it_IT.png" | cut -d' ' -f1) != $(sha256sum "$work/command-palette-en_US.png" | cut -d' ' -f1) ]]
  [[ $(sha256sum "$work/workspace-it_IT.png" | cut -d' ' -f1) != $(sha256sum "$work/workspace-en_US.png" | cut -d' ' -f1) ]]
  [[ ! -e "$work/pwn" ]]

  cat >"$work/invalid-backend" <<'SH'
#!/bin/sh
if [ "$1" = places ]; then
  printf '%s\n' '{"schema":"synapse.files.places/v1","items":[]}'
else
  printf '%s\n' '{"schema":"synapse.files.list/v2","path":"/","returnedCount":0,"truncated":false,"items":[]}'
fi
SH
  chmod 0700 "$work/invalid-backend"
  if QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
      "$gui" --backend "$work/invalid-backend" --start / --locale en_US \
      --test-ready-timeout 5000 >/dev/null 2>&1; then
    echo 'GUI accepted unknown list schema major' >&2
    exit 1
  fi

  python - "$source_root/gui/qml/Main.qml" \
      "$source_root/gui/qml/Workspace.qml" \
      "$source_root/gui/qml/GoTo.qml" \
      "$source_root/gui/qml/CommandPalette.qml" \
      "$source_root/gui/qml/ContextActions.qml" \
      "$source_root/gui/qml/RecursiveSearch.qml" \
      "$source_root/gui/i18n/synapse-files_en_US.ts" \
      "$source_root/gui/i18n/synapse-files_it_IT.ts" <<'PY'
import re,sys,xml.etree.ElementTree as ET
legacy=open(sys.argv[1],encoding='utf-8').read()
workspace=open(sys.argv[2],encoding='utf-8').read()
goto=open(sys.argv[3],encoding='utf-8').read()
palette=open(sys.argv[4],encoding='utf-8').read()
context=open(sys.argv[5],encoding='utf-8').read()
recursive=open(sys.argv[6],encoding='utf-8').read()
qml='\n'.join((legacy,workspace,goto,palette,context,recursive))
static=set(re.findall(r'qsTrId\("([^"]+)"\)',qml))
dynamic={
  *(f'synapse.files.action.{x}' for x in ('back','forward','up','refresh','list-view','grid-view','more','close','new-folder','new-file','rename','copy','cut','paste','trash','open','batch-rename','goto','command-palette')),
  *(f'synapse.files.place.{x}' for x in ('home','desktop','documents','downloads','pictures','root','trash','temporary')),
  *(f'synapse.files.plan.{x}' for x in ('mkdir','touch','rename','copy','move','trash','restore','delete','archive','extract')),
  *(f'synapse.files.kind.{x}' for x in ('directory','file','symlink','character-device','block-device','fifo','socket','other')),
  *(f'synapse.files.status.{x}' for x in ('applied','apply-failed','backend-error','confirmation-mismatch','contract-error','copied','cut','invalid-name','invalid-operation','items','plan-failed','plan-stale','truncated','batch-rename-invalid','batch-rename-plan-failed','batch-rename-apply-failed','batch-rename-applied','goto-invalid','goto-failed','goto-results','goto-truncated','search-invalid','search-failed','search-results','search-truncated','archive-invalid','archive-list-failed','occupation-failed','occupation-partial','occupation-complete')),
  *(f'synapse.files.batch-rename.rule.{x}' for x in ('prefix','suffix','replace')),
  *(f'synapse.files.command.{x}' for x in ('back','forward','up','home','refresh','undo','redo','grid','list','hidden-toggle','open','copy','cut','paste','trash','delete','archive-list','clear-selection')),
  *(f'synapse.files.open.{x}' for x in ('broken-link','editor','editor-unavailable','requested','timeout','unassociated','failed')),
  *(f'synapse.files.workspace.{x}' for x in ('layout-saved','layout-invalid','layout-unavailable','layout-unready','layout-too-large')),
  *(f'synapse.files.view.{x}' for x in ('grid','list','details','columns','tree','miller')),
  *(f'synapse.files.recursive-search.provider.{x}' for x in ('streaming','index')),
}
required=static|dynamic
catalogs=[]
for path in sys.argv[7:]:
    root=ET.parse(path).getroot()
    messages=[m for m in root.findall('.//message') if 'id' in m.attrib]
    ids={m.attrib['id'] for m in messages}
    assert all(m.findtext('source')==m.attrib['id'] for m in messages), path
    missing=required-ids
    assert not missing, (path, sorted(missing))
    catalogs.append(ids)
assert catalogs[0]==catalogs[1]
assert not re.search(r'#[0-9A-Fa-f]{6,8}',qml), 'hard-coded GUI palette literal'
assert 'filesTheme.' in legacy and 'filesTheme.' in workspace
assert 'localization.setLocale' not in qml
assert 'action-language' not in qml
assert 'synapse.files.action.language' not in qml
assert 'id: hiddenButton' not in qml
assert legacy.count('onTriggered: filesBackend.toggleHidden()') == 1
assert workspace.count('onTriggered: if (window.activePane) window.activePane.toggleHidden()') == 1
assert 'id: actionMoreButton' in legacy and 'visible: window.compactLayout\n                    iconId: "action-more"' not in legacy
assert 'id: moreButton' in workspace and 'visible: !window.wideLayout\n                iconId: "action-more"' not in workspace
assert 'function activateCompletion(index)' in goto
assert 'onClicked: popup.activateCompletion(index)' in goto
assert 'function activateCommand(index)' in palette
assert 'onClicked: popup.activateCommand(index)' in palette
assert 'objectName: "synapseFilesContextActions"' in context
assert 'toggleCommandPinned(' in context
assert 'backend.invokeCommand(index)' in context
assert 'objectName: "synapseFilesRecursiveSearch"' in recursive
assert 'requestRecursiveSearch(' in recursive
assert 'activateRecursiveResult(' in recursive
assert 'function openReviewContextActions()' in workspace
assert 'function openReviewRecursiveSearch()' in workspace
assert 'function openReviewInspector()' in workspace
assert 'function openReviewDetailsFields()' in workspace
assert 'function openReviewShortcuts()' in workspace
assert 'function openReviewArchive()' in workspace
for source in (legacy,workspace):
    for binding in ('palette.window:', 'palette.windowText:', 'palette.base:',
                    'palette.text:', 'palette.button:', 'palette.buttonText:',
                    'palette.highlight:', 'palette.highlightedText:',
                    'palette.placeholderText:', 'palette.toolTipBase:',
                    'palette.toolTipText:'):
        assert binding in source, (binding, source[:40])
    assert 'minimumWidth: 560' in source and 'minimumHeight: 420' in source
    assert 'readonly property string layoutMode:' in source
    assert 'readonly property bool persistentPlaces:' in source
    assert 'readonly property bool persistentPreview:' in source
    assert 'id: placesPopup' in source and 'id: previewPopup' in source
    assert 'synapse.files.action.more' in source
    assert 'function openReviewMoreMenu()' in source
assert 'readonly property bool verticalSplit:' in workspace
assert 'columns: filesWorkspace.split && !window.verticalSplit ? 2 : 1' in workspace
assert 'model: ["grid", "list", "details", "columns", "tree", "miller"]' in workspace
assert 'model: ["grid", "list", "details", "columns", "tree", "miller", "occupation"]' not in workspace
assert 'model: ["none", "kind"]' in workspace
assert 'model: ["compact", "comfortable", "spacious"]' in workspace
assert 'model: [48, 64, 80]' in workspace
assert 'pane.setGroupMode(' in workspace
assert 'pane.setDensityMode(' in workspace
assert 'pane.setThumbnailSize(' in workspace
assert 'synapse.files.view.occupation' not in qml
assert 'pane.millerColumns' in workspace
assert 'pane.selectMillerItem(' in workspace
assert 'pane.openMillerItem(' in workspace
assert 'pane.treeRows' in workspace
assert 'pane.toggleTreeItem(' in workspace
assert 'pane.activateTreeItem(' in workspace
assert 'filesWorkspace.detailColumns.indexOf(' in workspace
assert 'filesWorkspace.setDetailColumnVisible(' in workspace
assert 'filesWorkspace.resetDetailColumns()' in workspace
assert 'detailRow.occupationAllocatedSize' in workspace
assert 'detailRow.occupationSharePermille' in workspace
assert 'source: window.iconSource("action-forward", 30)' not in workspace
assert workspace.count('target: null') == 2
assert 'enabled: pane && pane.viewMode === "grid"' in workspace
assert 'enabled: pane && pane.viewMode === "list"' in workspace
assert 'enabled: pane && (pane.viewMode === "grid" || pane.viewMode === "list")' in workspace
assert 'parent.width - 24' in goto and 'parent.height - 24' in goto
assert 'parent.width - 24' in palette and 'parent.height - 24' in palette
assert not re.search(r'\bsequence\s*:\s*StandardKey\.',qml), 'ambiguous standard-key binding'
assert not re.search(r'\bsequences\s*:', workspace), 'unmanaged shortcut sequence list'
assert 'filesWorkspace.shortcutActionIds' in workspace
assert 'filesWorkspace.setShortcutChoice(' in workspace
assert 'filesWorkspace.resetShortcuts()' in workspace
assert 'function managedShortcut(shortcutId)' in workspace
assert not re.search(r'\b(?:text|title|placeholderText)\s*:\s*"[A-Za-z]{2}',qml), 'hard-coded UI prose'
assert 'synapse.files.workspace.read-only' not in workspace
assert 'filesWorkspace.operationLocked' in workspace
assert 'synapse.files.action.file-actions' in workspace
for required_call in ('requestCreateFolder(', 'requestCreateFile(', 'requestRename(',
                      'requestTrash(', 'copySelected(', 'cutSelected(', 'pasteClipboard(',
                      'applyPendingPlan(', 'requestBatchRename(',
                      'applyPendingBatchRename(', 'requestPermanentDelete(',
                      'requestCreateArchive(', 'requestExtractArchive(',
                      'requestArchiveList(', 'requestUndo(', 'requestRedo('):
    assert required_call in workspace, required_call
for private_name in ('batchRenameConfirmationToken', 'batchRenameRevision', 'actionId',
                     'clipboardPaths'):
    assert private_name not in qml, private_name
PY
fi

python - "$source_root" <<'PY'
from pathlib import Path
import sys
root=Path(sys.argv[1])
assert (root/'LICENSE').read_text().startswith('MIT License\n')
suffixes={'.c','.h','.cpp','.qml','.py','.sh'}
for path in root.rglob('*'):
    if not path.is_file() or '.work' in path.parts or any(p.startswith('build') for p in path.parts):
        continue
    if path.name=='Makefile' or path.suffix in suffixes:
        head='\n'.join(path.read_text(errors='replace').splitlines()[:3])
        assert 'SPDX-License-Identifier: MIT' in head,path
        assert ('GPL-' + '3.0-or-later') not in path.read_text(errors='replace'),path
PY

# La geometria del mouse del TUI va affermata qui: un terminale disponibile dai
# test non recapita KEY_MOUSE, quindi nessun flusso pty pu' coprirla.
for tui_test in test-tui-mouse test-tui-scroll test-tui-dir-color; do
  if [ -f "$source_root/Makefile" ] && make -C "$source_root" -n "$tui_test" >/dev/null 2>&1; then
    make -C "$source_root" "$tui_test" >"$work/$tui_test.log" 2>&1 || {
      echo "TUI $tui_test failed" >&2
      tail -20 "$work/$tui_test.log" >&2
      exit 1
    }
  fi
done

puts='synapse-files tests: PASS'
printf '%s\n' "$puts"
