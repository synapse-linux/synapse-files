#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

binary=${1:?synapse-files binary required}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

[[ $($binary --version) == 'synapse-files 0.1.0-alpha.1' ]]
mkdir -p "$work/files/subdir"
printf 'hello\nworld\n' >"$work/files/readme.txt"
printf '\0binary' >"$work/files/data.bin"
"$binary" list "$work/files" --format json >"$work/files.json"
"$binary" preview "$work/files/readme.txt" --format json >"$work/preview.json"
python - "$work/files.json" "$work/preview.json" <<'PY'
import json,sys
listing=json.load(open(sys.argv[1]))
preview=json.load(open(sys.argv[2]))
assert listing['schema']=='synapse.files.list/v1'
assert listing['items'][0]['kind']=='directory'
assert {item['name'] for item in listing['items']}=={'subdir','readme.txt','data.bin'}
assert preview['schema']=='synapse.files.preview/v1'
assert preview['binary'] is False and preview['preview']=='hello\nworld\n'
assert all(item['icon'] for item in listing['items'])
PY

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

mkdir -p "$work/archive-source/nested"
printf 'archive value\n' >"$work/archive-source/nested/value.txt"
ln -s nested/value.txt "$work/archive-source/value-link"
archive_apply=$(file_apply archive "$work/archive-source" --to "$work/bundle.tar.zst")
"$binary" archive-list "$work/bundle.tar.zst" --format json >"$work/archive-list.json"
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

if command -v script >/dev/null && [[ -z ${ASAN_OPTIONS:-} ]]; then
  mkdir -p "$work/tui-home" "$work/tui-root"
  printf 'hidden\n' >"$work/tui-root/.hidden-test"
  printf 'int main(void) { return 0; }\n' >"$work/tui-root/example.c"
  printf 'ncreated\nCREA 1\nq' | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
    SYNAPSE_FILES_ICONS=nerd TERM=xterm-256color script -qfec "'$binary' tui '$work/tui-root' --hidden" /dev/null \
    >"$work/tui.log" 2>&1
  [[ -d $work/tui-root/created ]]
  grep -aFq '.hidden-test' "$work/tui.log"
  grep -aFq '' "$work/tui.log"

  mkdir -p "$work/tui-create" "$work/tui-extract"
  printf 'payload\n' >"$work/tui-create/payload.txt"
  printf 'abundle.tar.zst\nARCHIVIA 1\nq' | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
    TERM=xterm-256color script -qfec "'$binary' tui '$work/tui-create'" /dev/null >"$work/tui-create.log" 2>&1
  cp "$work/tui-create/bundle.tar.zst" "$work/tui-extract/bundle.tar.zst"
  printf 'eESTRAI 1\nq' | HOME="$work/tui-home" XDG_DATA_HOME="$work/tui-data" \
    TERM=xterm-256color script -qfec "'$binary' tui '$work/tui-extract'" /dev/null >"$work/tui-extract.log" 2>&1
  [[ $(<"$work/tui-extract/bundle/payload.txt") == 'payload' ]]
  grep -aFq 'Archivio:' "$work/tui-extract.log"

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
  grep -aFq 'Nessuna applicazione associata' "$work/open-binary.log"
  ! grep -aFq 'stderr must stay out of ncurses' "$work/open-binary.log"
fi

puts='synapse-files tests: PASS'
printf '%s\n' "$puts"
