# Synapse Files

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
build/synapse-files-gui --start "$HOME"

# CLI-only systems and recovery media remain supported.
CORE_ROOT=/path/to/staged/libsynapse-core make BUILD_GUI=0 all test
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
- complete Italian and English catalogs with live language switching;
- keyboard shortcuts and an offscreen/software-rendering test path.

Permanent delete and archive creation/extraction remain available in the guarded
CLI/TUI but are deliberately not exposed by this first GUI slice. Removable-media
mount/eject and PDF rendering remain later, independently gated capabilities.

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
the exact retained backend token. Unknown schema majors fail closed.

User-visible QML text uses stable translation IDs. Machine JSON keys, enums,
action IDs and error IDs are locale-neutral. `it_IT` is complete and `en_US` is
the deterministic fallback.

## Core capabilities

The C runtime provides list/preview/places/open contracts, safe opening,
multi-selection, copy/move/rename, create, Freedesktop Trash/restore, guarded
deletion, rich icon fallbacks and bounded archive list/create/extract through
libarchive.

Runtime dependencies for the core are `libsynapse-core.so.0`, ncursesw and
libarchive. The GUI additionally uses Qt 6 Core, Gui, Qml, Quick and Quick
Controls. Packaging remains owned by `synapse-pkgbuilds/synapse-files` and must
be updated separately after GUI acceptance.

## Safety

Selected paths are never shell-evaluated. Mutations require deterministic plans
and exact confirmation. Copy and archive traversal do not follow symlinks;
archive extraction rejects traversal, escaping links, hardlinks, special files,
overwrite and output beyond bounded limits. GUI subprocess output is size- and
time-bounded, serialized by operation class and treated as structured data only.
