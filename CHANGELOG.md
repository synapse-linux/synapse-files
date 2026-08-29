# Changelog

## 0.2.0-alpha.1 (unreleased)

- Add an opt-in, read-only tabs and split-panes workspace preview without changing
  the accepted CLI/TUI or Alpha 2 graphical mutation surface.
- Bound workspaces to four tabs, two panes per tab and 32 history entries per
  pane; keep location, local filter, hidden-file state and grid/list mode
  independent for every pane.
- Add tab reordering, pane swapping, shared Places and inspector presentation,
  and an atomically saved `synapse.files.layout/v1` workspace contract.
- Reject unknown layout majors, malformed paths, excessive histories and layouts
  over 256 KiB; store accepted layouts with owner-only file permissions.
- Enforce read-only workspace panes in the Qt host so presentation cannot invoke
  create, rename, copy, move, Trash or apply operations.
- Stop outstanding bounded backend processes safely when tabs or workspaces are
  closed, eliminating destruction-time process races.

## 0.1.0-alpha.2

- Add a polished Qt 6/Qt Quick graphical file browser while retaining the C11
  CLI/TUI as the filesystem authority.
- Add guarded graphical create, rename, copy, move and Trash plan/apply flows.
- Add grid/list navigation, Places, bounded search, text and image previews,
  semantic theme icons and safe opening.
- Route Markdown, AsciiDoc and reStructuredText to Synapse Doc and `.synchart`
  bundles to the native Synapse Chart TUI through fixed direct-argv Foot viewer
  families, without requiring a browser.
- Add locale-neutral `places`, bounded `list` and structured `open` contracts.
- Add complete Italian and English ID-based catalogs with live switching.
- Add exact schema validation, bounded direct-argv subprocesses, hostile-schema
  rejection, offscreen QML gates and GUI backend mutation tests.
- Make the TUI Places pane keyboard-accessible with explicit focus, Tab/Shift+Tab
  and Left transitions, safe focus-scoped shortcuts and a usable compact layout.
- Add a theme-safe semantic icon palette with vivid 256-color and portable ANSI
  modes for folders, code, documents, media, archives and other data classes.

## 0.1.0-alpha.1

- Publish the standalone CLI-first `synapse-files` source repository.
- Provide guarded file mutation and Freedesktop Trash contracts.
- Provide the three-pane ncurses manager, rich icon fallbacks and bounded opener.
- Add guarded ZIP/TAR archive list, creation, extraction and preview.
