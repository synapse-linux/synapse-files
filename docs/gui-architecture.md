# Graphical architecture

## Boundary

The GUI is not a second file-operation implementation.

```text
Qt Quick/QML presentation
        │ typed properties and opaque row indexes
        ▼
synapse-files-gui (unprivileged Qt host)
        │ QProcess, direct argv, bounded JSON
        ▼
synapse-files (authoritative C11 CLI/core)
        ▼
filesystem / libarchive / Freedesktop Trash
```

QML cannot receive the backend executable path, raw confirmation token or an API
that accepts arbitrary command argv. It asks the host to act on a model row or a
validated leaf name. The host resolves row-to-path mappings from previously
validated list JSON and constructs a fixed command family.

## Process controls

Each backend request has:

- an absolute validated executable;
- a fixed command and direct argument list;
- `C.UTF-8` machine-contract environment;
- a command-specific timeout;
- a command-specific stdout cap and bounded discarded stderr;
- exact JSON-object parsing and schema-major validation;
- stale list/preview revision rejection.

Directory output is capped at 4096 items/8 MiB for the GUI. Preview is capped at
256 KiB transport and 64 KiB text. Ordinary plan/apply output is capped at 1 MiB.
Batch-rename plans are capped at 8 MiB to cover at most 256 pairs of maximum-length
escaped paths.

## Theme boundary

The GUI host, never QML, invokes the absolute managed `/usr/bin/synapse-theme`
provider as `current --format json`. A development-only option may select another
absolute executable. The host supplies only `HOME`, `XDG_CONFIG_HOME`,
`XDG_STATE_HOME` and deterministic `C.UTF-8`; it uses no shell or `PATH` lookup,
waits at most 1.5 seconds and accepts at most 32 KiB of stdout. `XDG_STATE_HOME`
is provider authority and must remain the real owner's read-only state directory
inside a sandbox. Replacing it with an empty private directory changes the typed
provider result and is rejected as environment substitution, not isolation.

Only exact `synapse.theme.current/v3` is accepted. The root and nested theme IDs
must match a bounded stable-ID grammar, and all eight palette fields must be exact
opaque `#RRGGBB` values. The provider's paths, wallpapers, prose, source labels,
raw JSON and executable never enter QML. QML receives a typed `FilesTheme` object
with background, surface, hover, border, accent, text, muted and urgent colors,
plus host-derived contrast and translucent colors.

An owner theme-config file and its parent are watched to survive atomic
replacement. Changes are debounced for 120 ms and trigger the same bounded query.
Watch setup itself also schedules one reload after the watches are installed: a
replacement between the initial query and watch installation therefore converges
without requiring a later filesystem event. A failed update retains the last
valid palette and exposes only a reviewed bounded reason ID; startup failure uses
a deterministic internal fallback. Unknown majors never fall back to parsing
prose or untyped fields.

Typography is intentionally outside this color-theme contract. Before the QML
engine is created, the native host replaces only the application font family
with generic Fontconfig `monospace`, retaining the platform point size, weight
and other scale attributes. Qt therefore resolves the owner/system font choice
for every default Text, Control, Dialog and Popup. Themes cannot inject a font
name, file or path; Semantic Icons remain image resources and technical symbol
glyphs retain their separately packaged fallback.

## Mutation flow

1. QML passes an opaque selected row or a candidate leaf name.
2. The host validates the name or resolves selected host records.
3. The C CLI emits `synapse.files.plan/v1`.
4. The host checks action, sources, destination, destructive flag and token.
5. QML displays localized consequences but never receives the backend token.
6. Destructive plans require the exact displayed action/count phrase.
7. The host invokes apply with the retained token and verifies
   `synapse.files.apply/v1` before refreshing.

No shell is involved. Permanent delete is intentionally absent from Alpha 2 GUI.

### Batch rename

Batch rename remains the same authority flow with a stricter projection. QML
passes one fixed rule enum (`prefix`, `suffix` or `replace`) plus bounded literal
text; it never constructs a destination path. The host resolves 1–256 selected
records, invokes `plan batch-rename` through direct argv and validates the exact
schema, echoed rule, source set, canonical same-parent rows, deterministic byte
ordering, bounded leaf names, independently recomputed rule mapping, revision and
confirmation shape.

Only source and destination leaf names enter the `BatchRenameModel`. Full paths,
the 16-hex revision and `batch-rename:N:REVISION` backend token remain private to
the host. QML displays a host-generated `BATCH RENAME N` phrase. Apply requires
that phrase, reuses the retained fixed rule and sources, and validates an exact
apply response before refreshing.

The C11 authority opens the verified parent directory and uses directory-fd
relative `renameat2(RENAME_NOREPLACE)`. It rechecks source identities and absent
destinations before each move, verifies the moved inode, fsyncs the directory and
rolls back completed rows in reverse order if a later row fails. Existing targets,
hard-linked sources and unsupported kernels fail closed.

## Go To and application-local commands

`Ctrl+L` opens one Go To surface for the active pane. With an empty query the
host projects already validated Places plus recent canonical history, deduplicated
and capped at 64 entries. A non-empty query must be a control-free absolute path
without empty, `.` or `..` components. The host invokes the fixed C11 `complete`
command with direct argv, accepts at most 64 sorted same-base directory results
and exposes only typed name/path labels. QML activates a host-owned result row or
submits the typed path to guarded directory loading; it never turns a path into a
command.

Completion requests are serialized: at most one backend process runs and one
latest valid query waits. Each query advances a revision; stale output is ignored,
and closing Go To prevents any outstanding result from being published. The C
provider independently scans at most 4,096 entries and advertises truncation.

`Ctrl+Shift+P` opens an application-local command palette. `CommandModel` owns ten
reviewed IDs for back, forward, up, Home, refresh, grid, list, hidden visibility,
safe open and selection clearing. Search compares the localized label plus the
internal ID, but model roles expose only `labelId`, fixed shortcut text and
enabled state. QML invokes a visible row index; the host resolves it to a fixed
method. There is no executable, arbitrary argv, script, third-party extension or
desktop-global shortcut-guide bridge.

## Presentation and localization

`Main.qml` provides one adaptive three-region window: Places, grid/list browser
and Preview. `Main.qml`, `Workspace.qml`, Go To and the local palette consume only
the typed `FilesTheme` colors; a static gate rejects embedded six/eight-digit QML
palette literals. Both roots also project those typed values into the complete Qt
Quick Controls palette, so overflow menus, menu text, highlights, placeholders
and tooltips cannot silently fall back to an unrelated platform palette. Local
image preview is decoded by the host from an explicit
raster-format allowlist with input, pixel, allocation, dimension and
encoded-output limits, scaled to at most 1024×1024 and exposed as an in-memory
image URL. QML never receives the source image path and never converts paths into
commands.

### Semantic icon boundary

Alpha 6 removes both `QIcon::fromTheme` and procedural fallback drawing. The
build-time consumer accepts only generated Semantic Icons index SHA-256
`5a1b618951382fbb2b75ace355979a106aef736270b1d88c4f28d4cc201e3c62`,
source catalogue SHA-256 `5335858c759f428d762af54f5c2a444a923baa7b90507d0e162401f342fb88ed`
and effect recipe SHA-256
`213c19a078d014680035d4500382982ed7bd1c422faa92ac55182a5453260714`.
It verifies the exact `soft`/96 px path, PNG dimensions and per-asset hashes,
then embeds 43 assets into the GUI resource section. Missing, unknown, symlinked,
oversized or modified inputs fail the build.

The host maps 59 exact provider aliases to canonical IDs; unknown runtime labels
fall back only to the embedded `file-document` asset. QML requests reviewed
semantic IDs and never constructs filesystem paths. All toolbar, tabs, pane,
empty-state, Go To and palette glyphs are images from this boundary. Their
identity and colors do not mutate when the Synapse theme changes. The external
icon project remains `UNLICENSED`, so package and public distribution gates stay
closed even though private physical review is permitted.

All prose uses `qsTrId`. Signed packages carry complete `it_IT` and `en_US`
catalogs, and the engine can retranslate when directed by the trusted host. The
visible application has no locale selector: it follows the managed session or
validated startup locale. Machine contracts do not change with UI locale.

### Responsive presentation

Both graphical modes expose three explicit width states without changing the C
contract. Compact begins at the guarded `560×420` minimum, regular retains the
persistent Places column, and wide restores Places plus Preview. When a column
collapses, a bounded local popup exposes the same typed model; it is not removed
or replaced by an external command. Hidden visibility and other secondary
actions remain reachable through reviewed local More menus and the bounded
command palette. Neither GUI root exposes a standalone hidden-files button; the
More menu itself remains reachable in compact, regular and wide modes. Those
menus are separately captured under dark and light typed palettes in the software
scene graph. The application requests no floating state, and guarded physical
previews must leave compositor tiling unchanged.

The workspace stacks two panes vertically below 980 px and restores a two-column
split when space permits. Grid cell, search field, popup and mutation-dialog
geometry adapts without changing item caps, path elision or confirmation text.
The action toolbar keeps essential operations visible and nests the remaining
fixed actions inside the standard More menu; hidden visibility remains there.
Screenshot tests set only a bounded testing size and cover both graphical roots
at `560×420`, `640×480`, `900×600` and `1280×720` under the software scene graph.

## Failure behavior

Unknown schemas, malformed fields, oversized output, timeouts, source/destination
mismatch and stale responses fail closed with a generic localized status. The
CLI/TUI remains available if Qt, Wayland or graphical acceleration is absent.
Software-rendered offscreen startup is a required image gate.

## Guarded workspace

The opt-in `--workspace-preview` surface owns a bounded collection of host-side
`FilesBackend` sessions: at most four tabs, two panes per tab and 32 history
entries per pane. Every pane has an independent typed item model, canonical
location, local filter, history, hidden-file state and exact
`grid|list|details|columns|tree|miller` presentation enum. The active pane alone feeds Places and the inspector. Reordering tabs or
swapping panes changes only host-owned references. The tab strip uses one shared
48-pixel baseline: every fixed-height tab body is bottom-aligned, its lower corners
join the strip instead of forming a detached pill, and an active underline plus
neutral separators distinguish tab identity without changing tab semantics.
Flat-view presentation additionally retains a per-pane `none|kind` grouping,
`compact|comfortable|spacious` density and exact `48|64|80` thumbnail size.
The item model publishes only group ID/start roles, sorts groups deterministically,
and keeps path/selection authority private. Tree and Miller ignore flat grouping.

Workspace panes use the same guarded mutation authority as the legacy GUI. A
host-only clipboard publisher distributes at most 256 already validated absolute
paths to peer backends; it is neither a QML property nor a Qt signal visible to
presentation. Pasting always uses the destination pane's canonical host-owned
path. One operation pane is retained while a backend request, plan or batch plan
is active. Tab switching, reordering, split changes and layout persistence fail
closed during that interval, while QML displays only typed plan fields and the
host-derived confirmation phrase. The direct `FilesBackend` read-only constructor
mode remains tested for callers that deliberately need a non-mutating session.

Details is a horizontally reachable typed table over the current item model.
Name is mandatory; the user selects any subset of ten reviewed optional fields:
type, logical size, allocated size, modified time, permissions, numeric owner,
hard-link count, inode, Folder Occupation and recursive Contents. The host keeps a
stable semantic order and accepts no arbitrary field ID. The chosen set persists
owner-only and is shared across panes; canonical paths remain private. Vertical
Columns reuses the same typed item model. Tree is a connected, flattened
filesystem hierarchy with bounded depth, explicit host-owned directory expansion,
parent-level guide masks and a typed `branchContinues` role. Directories expose
plus/minus controls; file leaves expose their semantic icon without an expansion
control and activate only through the host's fixed-argv open contract. A selected
current-path directory omitted by a hidden, truncated or still-loading parent
listing is synthesized from the already validated private ancestry so the visible
spine never disconnects. The delegate row itself stays transparent: current-node
and hover presentation is clipped to a width-bounded capsule around the expansion
control, semantic icon and visible label, leaving branch rails and unused row
space neutral. QML receives name/icon/depth/guide/branch roles and row indexes,
never a node path. The workspace remains unmapped until the active pane's initial
structural generation includes its connected Tree and current row, preventing a
late ancestry materialization in the first visible frame. Tree retains a stable
host-owned root while navigation stays within a 12-level bounded scope. Disclosure
loads and expands only the requested directory in place; it never navigates or
rebases the current location. Explicitly collapsed nodes remain collapsed across
manual and watched refreshes. Expansion state is capped at 32 directories and
8,192 cached records.

Tree projection changes use path-keyed row insert/remove and typed data-change
notifications instead of a model reset. QML initializes its keyboard row once and
relies on those structural notifications to preserve row identity and viewport.
The host emits a row-only reveal request after explicit canonical navigation, but
never for a refresh, watcher completion or expansion. Canonical paths remain
private.

Miller Columns owns at most four visible host-side ancestor/current columns, each
loaded through the same 4,096-item/8 MiB exact-major list boundary. A
revision-owned pending generation collects every column away from the exposed
models; only after all columns validate does one model reset publish the complete
snapshot and rebuild Tree once. Failed or stale generations retain the previous
complete snapshot. Field-equivalent refreshes emit no Miller reset. Column
canonical paths and selected paths are private C++ fields; roles expose only a
bounded title, an `ItemModel` and loading state. QML returns column/row indexes to
fixed invokables. Folder
selection performs canonical navigation, while file selection/opening is
reconciled into the authoritative active-pane model before preview or fixed
viewer routing. Compact layouts keep horizontal scrolling rather than removing
hierarchy context.

## Mounted network Places

The CLI derives `synapse.files.places/v2` from `/proc/self/mountinfo` through a
bounded C11 parser: at most 4,096 lines, 8 KiB per line and 32 retained shares.
Only mounted NFS, CIFS/SMB, SSHFS and WebDAV filesystem types are admitted.
Kernel mount escapes are decoded from a fixed allowlist, normalized paths are
byte-sorted and deduplicated without touching the remote filesystem. GVfs
aggregation, MTP, camera and cloud entries remain excluded. QML gets
label/name/icon/availability/active roles
and a row index; canonical paths stay in `PlaceModel`. No credentials, provider
labels, mount argv, mount/eject API or device lifecycle enters presentation.

## Recursive search, context actions and internal drag

The C11 `search` command and independent C17 index provider both emit exact
`synapse.files.search/v1`. The host invokes only a validated absolute
`synapse-files-index` executable with fixed `query`, root/query operands and
fixed bound options. It accepts provider `index` only from that attempt. Any
absence, timeout, nonzero exit, schema/provider mismatch or invalid item starts
the fixed streaming request; raw provider errors and argv never enter QML.
Streaming walks
one canonical root through directory descriptors, never follows symlinks, does
not cross mount devices by default, and enforces result, entry, depth and
monotonic-deadline caps. It searches metadata names only, applies optional exact
type/extension filters, retains the best bounded fuzzy matches and sorts by score
then canonical path. The Qt host accepts only providers `streaming` or `index`,
revalidates every item/root/order/count, stores full result paths privately and
publishes a typed display model. Closing or replacing a query destroys the owned
process and invalidates its revision.

The local context surface consumes the same `CommandModel` as the command
palette. QML sees localized label IDs, host-validated shortcut text, enabled state and an
in-memory pin bit, never the opaque action ID. Copy, cut, paste and Trash resolve
to fixed host methods and retain the normal plan/apply boundary. Windows/system
handlers and third-party actions are absent.

Internal pointer drag publishes only a one-use opaque UUID token. `FilesWorkspace`
retains the selected validated paths, checks the exact token and target pane,
then creates the same copy/move clipboard plan used by keyboard operations.
Both source handlers and pane drop targets are enabled only in Grid and List;
handlers have no visual target and therefore never translate or displace a view
delegate. Details, Columns, Tree and Miller preserve their own navigation and
selection gestures. Tokens are cleared after drop, cancellation or any workspace
structural change; raw paths never enter drag MIME data or QML.

## Folder Occupation

Folder Occupation is an opt-in Details field rather than a separate view or
Inspector shortcut. The C authority scans at most 65,536 metadata entries to depth 64 with a 2.5-second
monotonic deadline, descriptor-relative traversal, no symlink following and no
mount crossing. A bounded device/inode set prevents hard-linked file extents from
being charged twice. Logical length and allocated `st_blocks` bytes remain
separate, which makes sparse files visible rather than conflating apparent and
physical usage.

The host validates exact `synapse.files.occupation/v1`, retains each direct-child
path privately and reconciles records into the ordinary item model by canonical
identity. QML receives only formatted logical/allocated sizes, descendant counts,
per-mille share and completeness. It uses an ordinary clipped Rectangle for the
optional per-folder bar and has no scan arguments or path roles. The scan starts
only when Details and either Occupation or Contents is selected. Disabling both,
navigating or leaving Details kills the owned process and invalidates its
revision. Entry, result, depth, deadline, unreadable, mount or overflow conditions
are explicitly shown as partial.

## Persistent workspace and inspector lifecycle

A separate `synapse.files.workspace-state/v1` persists bounded Quick Access
groups, recent canonical locations, closed-tab pane snapshots, the allow-listed
Details field set and application-local shortcut choices. The 21 reviewed actions
accept only `default|alternate|disabled`; unknown actions/choices and duplicate
effective sequences reject the whole state. QML cannot submit an arbitrary key
sequence, command or argv. Name must be present; unknown, duplicate or excessive
field IDs reject the whole state. Paths are private `QuickAccessModel::Record` fields;
roles expose only name, group and semantic icon. State parsing is all-or-nothing,
and owner-only atomic save rejects symlink/file-type substitution.

Each backend watches at most its current canonical directory and parent. Events
are debounced for 120 ms and reload through the ordinary exact-major list
contract. Keeping the parent watch allows recreation of a removed current
directory to trigger recovery; watcher events never authorize mutation.

Directory selection invokes fixed `directory-summary` argv and accepts only exact
`v1` counts/bytes/path. The command inspects at most 4,096 immediate entries with
no symlink following. Image inspector fit/zoom/pan is ordinary clipped
Image/Flickable presentation over the already bounded in-memory PNG URL; it uses
no shader or source path.

## Archive, permanent-delete and reversible-operation boundary

Archive create/extract and permanent delete enter the existing C plan/apply
contract. QML supplies only a bounded leaf name or selection row and displays
host-projected consequences. Archive inspection validates the complete exact v1
array (up to the C limit), unsafe/path-truncation counts and provider metadata,
then exposes at most 256 member/kind/size/safety display records. Member paths
never become filesystem operands.

Permanent delete is available only behind the standard More/context surfaces and
requires the exact host phrase `DELETE N`; the backend token remains private.

The per-pane journal retains at most 32 host-only entries and records only
operations with a reconstructable safe reverse plan: rename, same-parent move and
Trash IDs. Undo and redo always ask the C authority for a fresh plan against the
current filesystem and keep its normal confirmation/staleness checks. Redo of a
Trash operation replaces old consumed IDs with the newly returned IDs. Create,
copy, batch rename, archive, extract and permanent delete are not advertised as
reversible.

Explicit save writes `synapse.files.layout/v1` through `QSaveFile`, without a
direct-write fallback, then restricts the file to owner read/write permissions.
Input and output are limited to 256 KiB. Unknown majors, more than four tabs,
more than two panes, histories longer than 32 entries, non-normalized paths,
invalid indexes, NULs and filters beyond 255 UTF-8 bytes fail closed to a single
safe default pane. Each pane additionally accepts only the fixed grouping,
density and thumbnail values described above; older layouts receive safe defaults.
Layout paths are direct data operands and are never evaluated as commands.
