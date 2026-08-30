# Synapse Files

License: MIT. See [`docs/LICENSE-PROVENANCE.md`](docs/LICENSE-PROVENANCE.md) for
the first-party provenance and separate dependency/asset release gates.

CLI-first file manager for Synapse. The authoritative C11 runtime provides
versioned JSON contracts, guarded plan/apply mutations and a three-pane ncurses
interface. A separate Qt 6/Qt Quick application now provides the graphical
presentation without moving filesystem authority into QML.

## Interfaces

```bash
# Builds the CLI/TUI and, when the Qt 6 SDK is available, the GUI.
CORE_ROOT=/path/to/staged/libsynapse-core make clean all test

build/synapse-files --version
build/synapse-files tui "$HOME"
build/synapse-files occupation "$HOME" --format json
build/synapse-files-gui --start "$HOME"

# Development preview against an explicit trusted theme provider.
build/synapse-files-gui --theme-provider /absolute/path/to/synapse-theme --start "$HOME"

# Offline advanced workspace: bounded mutable tabs, split panes and saved layout.
build/synapse-files-gui --workspace-preview --start "$HOME"

# CLI-only systems and recovery media remain supported.
CORE_ROOT=/path/to/staged/libsynapse-core make BUILD_GUI=0 all test

# Generate the bounded, non-indexed synthetic search benchmark (not installed).
CORE_ROOT=/path/to/staged/libsynapse-core make benchmark-search
```

The TUI starts with the File pane focused. `Tab`/`Shift+Tab` switch between
**Places** and **Files**, and `Left` from Files also enters Places. Use
`Up`/`Down` (or `j`/`k`) to choose a place and `Enter`/`Right` to open it;
`Esc` returns to Files. File mutation shortcuts are inert while Places owns
focus. On terminals narrower than 58 columns, the sidebar is hidden and `h` or
Backspace remains the parent-directory shortcut.

On 256-color terminals the TUI gives each icon a vivid semantic color while
keeping filenames neutral and readable: folders, links, executables, code,
configuration, documents, PDF, images, archives, audio, video, databases and
fonts use distinct classes. Places and preview icons use the same palette.
Eight-color terminals receive an ANSI fallback. `NO_COLOR` or
`SYNAPSE_FILES_COLORS=never` disables color; `SYNAPSE_FILES_COLORS=ansi`
forces the portable palette and `SYNAPSE_FILES_COLORS=256` requests the vivid
palette when supported. These settings affect presentation only.

The graphical Alpha 2 interface includes:

- Places, back/forward/up navigation and bounded directory loading;
- grid and list views, hidden-file toggle and local filtering;
- multi-selection, copy/cut/paste, create, rename and Trash workflows;
- guarded plan review with exact destructive confirmation;
- text and local image previews plus semantic theme icons;
- direct safe opening through the C backend, including owned routing of
  Markdown/AsciiDoc/reStructuredText to Synapse Doc and `.synchart` bundles to
  the browser-independent Synapse Chart TUI through fixed Foot argv when those
  providers are installed;
- complete Italian and English catalogs selected by the managed session/startup locale, without an application-local language selector;
- keyboard shortcuts and an offscreen/software-rendering test path.

Permanent delete and archive creation/extraction remain available in the guarded
CLI/TUI but are deliberately not exposed by this first GUI slice. Removable-media
mount/eject and PDF rendering remain later, independently gated capabilities.

The offline 0.2.0-alpha.2 candidate also adds guarded batch rename to the legacy
GUI. QML submits only a reviewed rule enum and bounded text; the host resolves
selected records and the C11 core constructs every destination. A before/after
model exposes names only, while the exact revision and backend confirmation token
remain private. Apply uses no-overwrite `renameat2`, directory-fd-relative
identity checks, directory fsync and reverse rollback on partial failure.

The offline 0.2.0-alpha.3 candidate adds `Ctrl+L` Go To and
`Ctrl+Shift+P` command palette surfaces to both graphical modes. Go To combines
Places, recent per-pane history and a bounded C11 absolute-path completion
contract. The palette searches localized labels over ten host-owned opaque action
IDs; QML receives no action ID, executable or argv, and no third-party command or
desktop-global shortcut can enter the model.

The corrected 0.2.0-alpha.4 candidate removes the fixed navy GUI palette. Its Qt
host invokes an absolute trusted `synapse-theme` provider with fixed direct argv,
validates exactly `synapse.theme.current/v3`, and publishes only eight typed colors
plus host-derived contrast colors to QML. Unknown majors, malformed colors,
provider failure, timeout and output beyond 32 KiB fail closed to the last valid
palette or a deterministic startup fallback. Theme paths, descriptions, provider
argv and raw JSON never enter QML. Main, workspace, Go To and local-palette views
now follow dark and light Synapse themes and reload after an atomic theme change.

The 0.2.0-alpha.5 source candidate added bounded adaptive presentation without
changing backend authority. Compact windows start at `560×420`, collapse Places
and Preview into reachable popups, stack split panes vertically, and expose
clipped toolbar actions through local overflow menus. Regular mode keeps Places;
wide mode restores the full three-column hierarchy. Software screenshots qualify
both graphical modes at `560×420`, `640×480`, `900×600`, and `1280×720`.

The 0.2.0-alpha.6 private-review candidate combined those layouts with the
physically selected Semantic Icons `soft` set. The build pins generated index
SHA-256 `5a1b618951382fbb2b75ace355979a106aef736270b1d88c4f28d4cc201e3c62`,
embeds exactly 43 reviewed 96 px assets, and resolves 59 aliases inside the C++
host. It no longer consults system icon themes or draws generic fallback shapes;
QML toolbar actions contain no Unicode glyphs. Semantic identity remains
independent from the current Synapse color theme. Alpha 6 was physically rejected
because the complete presentation did not follow the selected template/theme and
because it exposed an unrequested application-local language selector; seeing its
advanced functions did not constitute whole-candidate acceptance.

The 0.2.0-alpha.7 correction removes every visible language selector and follows
the managed session/startup locale instead. It projects the validated typed theme
into the full Qt Quick Controls palette so responsive overflow menus, menu text,
highlights, placeholders and tooltips follow the same theme as the main surfaces.
It also removes the last fixed tab-text color and activates Go To and
command-palette rows through root-owned methods that survive synchronous model
refresh.

A guarded Alpha 7 launch then exposed an exact environment-boundary defect. The
preview replaced the owner's `XDG_STATE_HOME` with an empty private directory;
`synapse-theme` therefore selected `tokyo-night` while the owner-authoritative
state selected `matte-black`. Guarded launchers must preserve the real owner state
directory read-only rather than substituting empty state for a stateful typed
provider. Alpha 8 also installs theme watches and schedules one bounded post-watch
reload as defense against a genuine setup race.

The 0.2.0-alpha.9 correction incorporates the next physical review: the absence
of the multilingual menu is accepted, while an isolated hidden-files button and
the manually floated preview are not. Both GUI roots now keep hidden visibility
inside their standard always-reachable More menus (and the existing bounded
command palette), rather than scattering a dedicated button across the template.
Guarded previews remain compositor-tiled. Because Semantic Icons is currently
`UNLICENSED`, this candidate may be privately validated but cannot be packaged or
publicly distributed.

The 0.2.0-alpha.10 integration begins functional completion of the opt-in
workspace. It retains at most four tabs and two independently navigable panes per
tab, per-pane history/filter/hidden/view state, tab reorder, pane swap and atomic
layout save. Every pane now uses the same guarded mutation backend as the legacy
GUI. An application-owned clipboard synchronizes only validated host-side paths
between panes; QML receives neither paths nor clipboard payloads. Create,
rename, copy, cut, cross-pane paste, Trash and revision-bound batch rename are
reachable through the accepted toolbar and bounded More menu. One host-owned
operation pane retains each asynchronous plan and confirmation while workspace
structure changes are locked. Each pane also offers Grid, List, Details,
vertical Columns, selected-branch Tree and Miller Columns. The Miller model keeps
canonical paths in C++; QML receives bounded titles and typed item models, then
returns only column/row indexes for navigation, selection and opening. Up to four
ancestor/current columns are loaded through the same capped list contract and
scroll horizontally on narrow windows. The workspace now also provides a cancellable bounded recursive metadata search,
a searchable/pinnable first-party context action surface and opaque-token
internal drag planning. Streaming search stays the fallback contract. When the independently installed
absolute `/usr/bin/synapse-files-index` passes its exact query contract, the host
prefers provider `index`; absence, timeout, nonzero exit, malformed fields,
unknown identity or stale root falls back to streaming without involving QML. Quick Access groups, recent locations and closed-tab recovery persist in a
separate bounded owner-only state contract. Each pane watches only its current
folder and parent with a debounced refresh. The Inspector provides bounded folder
summaries and shader-free image fit/zoom/pan in wide and compact layouts. Archive creation, inspection and extraction plus permanent-delete plans are now
available through the same host-owned confirmation boundary. A bounded in-memory
undo/redo journal covers only verified rename, same-parent move and Trash/restore
round trips; irreversible or identity-unsafe actions are intentionally not
journaled. This remains offline source work: release-gate work and physical
functional acceptance are still required before packaging.

The 0.2.0-alpha.11 correction responds to the Alpha 10 physical review. Tree is
now a connected directory hierarchy projected from host-private paths, with
branch rails, bounded depth and explicit plus/minus expansion rather than a flat
ancestor card. Miller Columns no longer append arrow icons. Details is a
horizontally reachable typed table that includes type, logical and allocated
size, modification time, permissions, numeric owner, hard-link count and inode.
Internal drag no longer moves a delegate; drag sources and pane drop targets are
restricted to Grid and List so Details, Columns, Tree and Miller retain their own
selection/navigation behavior. Folder Occupation is a seventh, separate typed
view: a bounded C scanner compares logical and allocated bytes per direct child,
accounts hard links once, exposes descendant counts and explicit partial status,
and never follows symlinks or crosses the root device. QML receives only per-mille
shares and display roles for its proportional band and bars; selection reconciles
into the ordinary Inspector without exposing paths.

The 0.2.0-alpha.12 correction keeps the physically improved Details table but
removes its arbitrary fixed projection. A field chooser controls ten reviewed
optional IDs while Name remains mandatory; visibility is automatically persisted
in the owner-only workspace state and unknown, duplicate, excessive or missing-Name
sets fail closed. The standard reset selects Name, Type, logical size, allocated
size and modification time. Folder Occupation is no longer a seventh view. It and
recursive Contents are opt-in Details fields backed by the same bounded C11
scanner. The host reconciles results to item rows by private canonical identity;
QML receives only logical/allocated display sizes, per-mille share, descendant
counts and complete/partial state. Scanning occurs only while Details and either
occupation field are active and is cancelled on disable, navigation or view
change.

The 0.2.0-alpha.13 correction isolates empty-folder presentation by interaction
family. Grid, List, Details and Columns may show the generic empty-folder state
using their own active model counts. Tree and Miller never receive that overlay:
their host-owned hierarchy/column projections remain legible even when the
current directory has no direct children. The placeholder is clipped to the
content host so compact compositor tiling and split panes cannot paint it over
the navigation or view controls.

The 0.2.0-alpha.14 candidate also corrects the Tree row hit area's typed anchor
binding. Its left edge is bound to `treeIcon.left`, never to the Image object;
live Tree startup must remain free of incompatible-anchor diagnostics.

The 0.2.0-alpha.15 Tree projection shows both directories and file leaves. Only
directories expose expansion controls or change the current location; a file leaf
uses its typed semantic icon and opens through the host's existing fixed-argv
contract. Parent-level continuation rails remain visible through an expanded
branch whenever later siblings follow, and every expanded node draws an outgoing
stem only when the next projected row is a real child. If a hidden, truncated or
still-loading listing omits a directory already present in the validated current
path chain, the host synthesizes that directory node so the ancestry stays
connected without exposing its path to QML.

The 0.2.0-alpha.16 Tree keeps the full row transparent. Its persistent
current-folder indicator and transient hover treatment are bounded to a compact
capsule around the expansion node, semantic icon and visible label. Branch rails
and unused row space therefore remain neutral and immediately distinguishable
from the current location.

The 0.2.0-alpha.17 tab strip uses bottom-aligned fixed-height tab bodies with an
attached lower edge, active underline and neutral separators rather than detached
pills. Tree and Miller refreshes are generation-atomic: all bounded columns must
validate before one complete snapshot is published. A stale or failed generation
keeps the previous complete view, and an unchanged generation causes no model
reset, avoiding partial redraw and scroll/delegate churn.

The 0.2.0-alpha.18 Tree also preserves spatial identity. The workspace does not
map until the active pane's first complete structural generation is ready. Later
refreshes update path-keyed rows incrementally and never request current-node
recentering; only an explicit navigation may reveal a new current row. The Tree
root stays fixed while navigation remains inside its bounded scope. Plus/minus
controls expand or collapse the requested directory in place without navigating,
and a collapsed branch remains closed across manual and watched refreshes.
Expanded-branch records remain host-private and are capped independently by
directory and aggregate-item limits.

The 0.2.0-alpha.19 workspace closes its remaining declared controls. Flat views
can group items by a stable typed kind, choose compact/comfortable/spacious row
density, and select 48, 64 or 80 px grid thumbnails per pane; explicit layout
save preserves only those allow-listed values. Places v2 adds already-mounted
NFS, SMB/CIFS, SSHFS and WebDAV shares through a bounded C11 mountinfo parser.
It does not accept credentials or expose mounting, unmounting, cloud, MTP or
removable-device lifecycle. Application-local keyboard customization offers only
reviewed standard, alternate or disabled bindings for 21 semantic actions,
rejects conflicts and unknown values, and persists owner-only choices without
creating commands or argv in QML.

The 0.2.0-alpha.20 GUI requests the desktop-wide Fontconfig `monospace` family
before loading QML. This aligns controls, plain text and popups with the shell
and terminal while retaining Files-specific sizes and weights. The palette-only
theme v3 contract still cannot select a concrete family; Semantic Icons and the
Symbols Nerd Font Mono fallback remain independent from the primary text font.

## Architecture

`synapse-files-gui` is a thin unprivileged C++/Qt host plus
`gui/qml/Main.qml`. It invokes the sibling `synapse-files` executable through
`QProcess` with direct argument arrays, bounded output and timeouts. It accepts
only the exact supported schema majors and validates item names, paths, kinds,
icons, counts, plan sources, destinations and confirmation tokens before
publishing typed models to QML.

QML receives no executable path and cannot construct shell commands or mutation
argv. Item paths remain private to the host model; QML receives display roles and
opaque row selection. Every mutation is planned by the C core and applied with
the exact retained backend token. Unknown schema majors fail closed. Workspace
layout uses `synapse.files.layout/v1`, is limited to 256 KiB, and contains only
bounded paths, histories, filters and presentation enums; it is never executable.
Owner-only `synapse.files.workspace-state/v1` additionally stores bounded
allow-listed Details fields and shortcut choices alongside Quick Access, recents
and closed tabs.

User-visible QML text uses stable translation IDs. Machine JSON keys, enums,
action IDs and error IDs are locale-neutral. `it_IT` is complete and `en_US` is
the deterministic fallback. CLI/TUI prose and both executable help contracts are
deterministic en_US regardless of process locale; GUI locale remains managed and
has no application-local selector.

## Core capabilities

The C runtime provides list/preview/places/open contracts, safe opening,
multi-selection, copy/move/rename, create, Freedesktop Trash/restore, guarded
deletion, deterministic revision-bound batch rename, bounded directory-prefix
completion, rich icon fallbacks and bounded archive list/create/extract through
libarchive.

The uninstalled bounded-search probe and benchmark are documented in
[`docs/bounded-search-benchmark.md`](docs/bounded-search-benchmark.md). The
65,792-entry warm-cache baseline completed at 56,789 µs p95 with 2,104 KiB peak
RSS; exact result/entry caps and a 1 ms deadline passed. This supports bounded
streaming as the current baseline and explicitly does not authorize an index.

Runtime dependencies for the core are `libsynapse-core.so.0`, ncursesw and
libarchive. The GUI additionally uses Qt 6 Core, Gui, Qml, Quick and Quick
Controls and requires the first-party `/usr/bin/synapse-theme` contract for
managed theme integration. `/usr/bin/synapse-files-index` is an optional
independent metadata provider; streaming remains functional without it. A GUI build must also pass `SEMANTIC_ICONS_ROOT` for
the exact generated index pinned above; the build copies no source SVG and
rejects any other generated pack. Packaging remains owned by
`synapse-pkgbuilds/synapse-files`, but cannot be updated until GUI acceptance and
a compatible Semantic Icons license decision.

## Safety

Selected paths are never shell-evaluated. Mutations require deterministic plans
and exact confirmation. Copy and archive traversal do not follow symlinks;
archive extraction rejects traversal, escaping links, hardlinks, special files,
overwrite and output beyond bounded limits. GUI subprocess output is size- and
time-bounded, serialized by operation class and treated as structured data only.
