# Synapse Files JSON contracts

All commands use `--format json`. Keys, enum values, action IDs and message IDs
are locale-neutral. Additive fields may appear within a supported major; clients
must reject an unknown schema name or major and must never parse human text as a
fallback.

## Consumed presentation contract

### `synapse.theme.current/v3`

The GUI host consumes this first-party contract from an absolute trusted
`synapse-theme current --format json` invocation. It is not produced by Files and
never enters QML as JSON.

```json
{
  "schema": "synapse.theme.current/v3",
  "id": "kanagawa",
  "theme": {
    "id": "kanagawa",
    "palette": {
      "background": "#1F1F28",
      "surface": "#17171E",
      "surfaceHover": "#223249",
      "border": "#54546D",
      "accent": "#DCD7BA",
      "text": "#DCD7BA",
      "muted": "#727169",
      "urgent": "#C34043"
    }
  }
}
```

The two IDs must match `[a-z0-9][a-z0-9-]{0,63}` and each of the eight required
colors must be exactly `#RRGGBB`. Additive provider fields are ignored. Unknown
schema majors, malformed JSON, invalid colors, nonzero exit, timeout and output
over 32 KiB are rejected. Failure never authorizes parsing names, descriptions,
wallpaper paths or other human fields as palette or command data.

## Read contracts

### `synapse.files.list/v1`

Produced by `synapse-files list PATH --limit N --format json`.

```json
{
  "schema": "synapse.files.list/v1",
  "path": "/absolute/canonical/path",
  "returnedCount": 2,
  "truncated": false,
  "items": [
    {
      "name": "Documents",
      "path": "/absolute/canonical/path/Documents",
      "kind": "directory",
      "icon": "folder",
      "size": "4.0 KiB",
      "sizeBytes": 4096,
      "allocatedSize": "4.0 KiB",
      "allocatedBytes": 4096,
      "modifiedEpoch": 1787732185,
      "permissions": "drwxr-xr-x",
      "uid": 1001,
      "gid": 1001,
      "linkCount": 2,
      "inode": "123456",
      "navigable": true
    }
  ]
}
```

`--limit` is restricted to 1–4096. Directory scanning is independently capped.
`sizeBytes` is logical length while `allocatedBytes` is the bounded `st_blocks`
projection. The fixed ten-character `permissions` value includes the file type;
owner IDs are locale-neutral integers and inode is decimal text so no JSON number
precision is lost. A client must disclose `truncated=true` rather than treating
the view as complete. Every item path is the normalized direct child of the echoed
canonical directory; root children are `/name`, never `//name`.

### `synapse.files.places/v2`

Produced by `synapse-files places --format json`. Static Place IDs and label IDs
are stable. Already-mounted network shares receive deterministic `network-1` …
`network-32` IDs after byte-sorted canonical paths; only their bounded display
name reaches QML.

```json
{
  "schema": "synapse.files.places/v2",
  "items": [
    {"id":"home","path":"/home/user","icon":"file-home","available":true,
     "labelId":"synapse.files.place.home","name":""},
    {"id":"network-1","path":"/mnt/team","icon":"file-drive","available":true,
     "labelId":"synapse.files.place.network","name":"team"}
  ],
  "networkTruncated": false
}
```

The C11 provider reads at most 4,096 mountinfo lines of 8 KiB, retains at most 32
unique normalized shares, decodes only the kernel-defined mount escapes, and
accepts directly mounted NFS, CIFS/SMB, SSHFS and WebDAV types without touching
the remote filesystem during enumeration. The contract never accepts credentials
or exposes mount/eject actions; GVfs aggregation, MTP, camera, cloud and removable
entries are excluded. The GUI also accepts v1 for backward-compatible static
Places, but the Alpha 19 CLI emits v2.

### `synapse.files.completion/v1`

Produced by `synapse-files complete ABSOLUTE-PREFIX --limit N --format json`.
The query must be a control-free absolute path without empty, `.` or `..`
components; one trailing slash is allowed. `--limit` is restricted to 1–128 and
the provider scans at most 4,096 directory entries. Only directories and
symlinks resolving to directories are returned.

```json
{
  "schema": "synapse.files.completion/v1",
  "query": "/home/user/Do",
  "base": "/home/user",
  "returnedCount": 1,
  "truncated": false,
  "items": [
    {"name": "Documents", "path": "/home/user/Documents"}
  ]
}
```

Items are sorted by UTF-8 name bytes, paths are canonical-base direct children,
and `truncated=true` discloses either a result cap or scan ceiling. The GUI
accepts at most 64 results and rejects query, base, ordering, count, name or path
mismatches.

### `synapse.files.preview/v1`

Produced by `synapse-files preview PATH --format json`. Text is capped at 64 KiB.
Binary content is never embedded.

### `synapse.files.open/v1`

Produced by `synapse-files open PATH --format json` after the bounded direct-argv
opener finishes.

```json
{
  "schema": "synapse.files.open/v1",
  "ok": true,
  "messageId": "synapse.files.open.requested"
}
```

`messageId` is presentation data, not an action or command. Owned viewer
families use stable outcomes `synapse.files.open.document`,
`synapse.files.open.document-unavailable`, `synapse.files.open.chart` and
`synapse.files.open.chart-unavailable`. Markdown, AsciiDoc and
reStructuredText route to Synapse Doc; `.synchart` routes through fixed Foot
arguments to the native Synapse Chart TUI. Provider and Foot paths are resolved and canonicalized by the C authority and
never enter QML.

## Mutation contracts

`plan ACTION ... --format json` produces `synapse.files.plan/v1`. `apply ACTION
... --confirm TOKEN --format json` produces `synapse.files.apply/v1`. The GUI
verifies the phase, action, exact normalized source list, destination,
destructive flag and bounded token before showing a plan. It retains the token
outside QML and reconstructs apply argv from host-owned records only.

Supported core actions are `mkdir`, `touch`, `rename`, `copy`, `move`, `trash`,
`restore`, `delete`, `extract` and `archive`. The Alpha 2 GUI deliberately exposes
only create, rename, copy, move and Trash.

### `synapse.files.batch-rename.{plan,apply}/v1`

Batch rename uses the generic `plan` and `apply` verbs with action
`batch-rename`. It accepts 1–256 existing sources from one canonical directory
and exactly one typed rule:

```text
plan batch-rename PATH... --rule prefix|suffix --text TEXT --format json
plan batch-rename PATH... --rule replace --match TEXT --replacement TEXT --format json
apply batch-rename ...same rule... --confirm TOKEN --format json
```

Rule text is valid control-free UTF-8, excludes `/` and is limited to 128 bytes.
`prefix` prepends text; `suffix` inserts it before the last non-leading extension;
`replace` substitutes every non-overlapping literal match. Every row must change.

```json
{
  "schema": "synapse.files.batch-rename.plan/v1",
  "phase": "plan",
  "action": "batch-rename",
  "destructive": true,
  "rule": {
    "kind": "prefix",
    "text": "review-",
    "match": null,
    "replacement": null
  },
  "revision": "0123456789abcdef",
  "rows": [
    {
      "source": "/home/user/a.txt",
      "sourceName": "a.txt",
      "destination": "/home/user/review-a.txt",
      "destinationName": "review-a.txt"
    }
  ],
  "confirmation": "batch-rename:1:0123456789abcdef",
  "appliedCount": 0,
  "rollbackPerformed": false
}
```

Rows are sorted by canonical source-path bytes. The revision covers the rule,
canonical parent, ordered paths and stable source/parent identities including
inode, ownership, mode, size, links, mtime and ctime. Apply reconstructs the
plan; any intervening source or directory revision changes the required token.
Destinations must not exist, sources and destinations must be unique, and
hard-linked source aliases are rejected.

A successful apply changes the schema/phase to `apply`, retains the exact rule,
revision, rows and confirmation, reports the full `appliedCount` and keeps
`rollbackPerformed=false`. A failed transaction emits no success contract. The
core uses no-overwrite directory-fd-relative renames and attempts reverse-order
rollback before returning failure.

Trash inventory uses `synapse.files.trash/v1`; archive inventory uses
`synapse.files.archive/v1`. The GUI validates all archive items, `entryCount`,
`unsafeCount`, declared bytes, member kind/safety/path-truncation and provider
metadata before projecting at most 256 rows. Archive member paths remain display
data and cannot become apply operands.

Undo/redo has no separate machine schema. The Qt host retains at most 32 private
forward/reverse recipes for rename, same-parent move and Trash/restore only. Each
request reconstructs a new ordinary `synapse.files.plan/v1`; apply remains
`v1`, revision-bound and exactly confirmed. Returned Trash IDs are validated and
private. Unsupported actions do not enter the journal.

## Recursive search contract

`synapse-files search ROOT QUERY --format json` emits
`synapse.files.search/v1`. `provider` is exactly `streaming` or `index`; the
format-neutral index provider may replace the scan only after its independent
health contract passes. The response echoes one canonical root and bounded query,
contains at most 256 ranked metadata items and reports scanned/matched/opened/
skipped counts, maximum depth and entry/result/deadline truncation flags.

Each item contains `name`, canonical `path`, `kind`, semantic `icon`, formatted
`size`, numeric `sizeBytes`, `modifiedEpoch` and positive integer `score`.
Results are ordered by descending score and canonical path. The streaming
provider searches file names only, never content, follows no symlink and remains
on the root device. CLI bounds are result `1..256`, entries `1..1,000,000`, depth
`0..64`, deadline `0..60,000 ms` and an optional 32-byte validated extension.
The GUI uses stricter fixed values: 128 results, 65,536 entries, depth 64 and a
2-second deadline.

## Directory inspector contract

`directory-summary PATH --limit 1..4096` emits
`synapse.files.directory-summary/v1`: canonical directory path, scanned/file/
directory/other counts, immediate regular-file byte total and formatted size,
plus a truncation flag. It opens one canonical directory descriptor, uses
`fstatat(..., AT_SYMLINK_NOFOLLOW)` and never descends.

## Folder occupation contract

`synapse-files occupation ROOT --format json` emits
`synapse.files.occupation/v1`. The first-party C scanner resolves one canonical
directory, opens it with `O_NOFOLLOW`, and accounts direct children recursively
through directory descriptors. It never follows symlinks, never reads file
content and never crosses the root device. Regular-file hard links are charged
once through a bounded device/inode set.

The root object reports logical and allocated bytes/sizes, scanned/file/directory/
other/unreadable counts, skipped mounts and exact entry/result/depth/deadline/
overflow flags. Each of at most 512 direct-child rows contains a private canonical
path, kind, logical/allocated bytes and formatted sizes, descendant counts,
`navigable` and `complete`. Rows sort by descending allocated bytes, then logical
bytes and name. The GUI accepts at most 256 rows, removes paths from its QML
projection and derives an integer per-mille share. Its fixed scan uses 65,536
entries, depth 64 and a 2.5-second deadline. It runs only when Details plus the
allow-listed `occupation` or `contents` field is enabled; disabling both,
navigating or leaving Details cancels the owned process. Partial data is labeled
rather than represented as exact.

## Workspace state contract

`synapse.files.workspace-state/v1` is separate from layout geometry. It contains
1–8 Quick Access groups with at most 16 normalized paths each, up to 64 unique
recent paths and up to eight closed tabs with one or two bounded pane snapshots.
An optional `detailColumns` array stores a unique subset, always including
`name`, of `name|type|logical-size|allocated|modified|permissions|owner|links|inode|occupation|contents`.
An optional `shortcutChoices` object maps only 21 reviewed application-local
action IDs to `alternate` or `disabled`; missing/default entries use the fixed
standard sequence. Unknown IDs, unknown choices or duplicate effective sequences
reject the state. The host restores fields in canonical semantic order. Quick Access models
expose name/group/icon only; stored paths remain host-private. The whole state is
capped at 256 KiB and written via owner-only `QSaveFile` without direct-write
fallback. Unknown major, duplicate/invalid fields, excess counts, missing `name`,
non-normalized paths and symlinked state reject the entire state and open safe
defaults.

## Workspace layout contract

The opt-in advanced GUI workspace persists `synapse.files.layout/v1` as local
configuration data. It is not emitted by the CLI, is never executable and cannot
carry action IDs, commands, confirmation tokens or arbitrary argv.

```json
{
  "schema": "synapse.files.layout/v1",
  "activeTab": 0,
  "tabs": [
    {
      "panes": [
        {
          "path": "/home/user/Documents",
          "history": ["/home/user", "/home/user/Documents"],
          "historyIndex": 1,
          "filter": "report",
          "hidden": false,
          "view": "grid",
          "group": "kind",
          "density": "comfortable",
          "thumbnail": 64
        }
      ]
    }
  ]
}
```

A layout contains 1–4 tabs and 1–2 panes per tab. Each history contains 1–32
normalized absolute paths and `history[historyIndex]` must equal `path`. Filters
are limited to 255 UTF-8 bytes and `view` is exactly `grid`, `list`, `details`,
`columns`, `tree` or `miller`. `group` is `none|kind`, `density` is
`compact|comfortable|spacious`, and `thumbnail` is exactly `48|64|80`; older
layout files default these fields safely. The whole file is capped at 256 KiB.
Unknown schema majors and malformed or excessive
values discard the entire layout and open one safe default pane. Saving uses an
atomic no-fallback replacement and owner-only file permissions.
