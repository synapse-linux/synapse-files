# Synapse Files

CLI-first C11 file manager for Synapse. It provides versioned JSON contracts,
guarded plan/apply file mutations and a three-pane ncurses interface with
Places, Files and Preview.

Features include list/preview, safe opening, multi-selection, copy/move/rename,
create, Freedesktop Trash/restore, guarded deletion, rich icon fallbacks and
bounded archive list/create/extract through libarchive.

```bash
PKG_CONFIG_PATH=../libsynapse-core/build make clean all test
build/synapse-files --version
build/synapse-files tui "$HOME"
```

Runtime dependencies are `libsynapse-core.so.0`, ncursesw and libarchive.
Packaging is owned separately by `synapse-pkgbuilds/synapse-files`.

## Safety

Selected paths are never shell-evaluated. Mutations require deterministic plans
and exact confirmation. Copy and archive traversal do not follow symlinks;
archive extraction rejects traversal, escaping links, hardlinks, special files,
overwrite and output beyond bounded limits.
