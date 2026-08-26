# Synapse Files JSON contracts

All commands use `--format json`. Keys, enum values, action IDs and message IDs
are locale-neutral. Additive fields may appear within a supported major; clients
must reject an unknown schema name or major and must never parse human text as a
fallback.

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
      "modifiedEpoch": 1787732185,
      "navigable": true
    }
  ]
}
```

`--limit` is restricted to 1–4096. Directory scanning is independently capped.
A client must disclose `truncated=true` rather than treating the view as complete.

### `synapse.files.places/v1`

Produced by `synapse-files places --format json`. Place IDs are stable and are
translated only by presentation.

```json
{
  "schema": "synapse.files.places/v1",
  "items": [
    {"id":"home","path":"/home/user","icon":"user-home","available":true}
  ]
}
```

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

Trash inventory uses `synapse.files.trash/v1`; archive inventory uses
`synapse.files.archive/v1`.
