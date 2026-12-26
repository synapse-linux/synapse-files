<!-- SPDX-License-Identifier: MIT -->
# ADR-0002: Layered `core/`, `cli/`, and `tui/` Split

- **Status:** Accepted
- **Date:** 2026-10-17
- **Deciders:** Synapse Files maintainers

## Context

Early versions kept CLI subcommands, ncurses rendering, and filesystem logic closely coupled in a flat source layout. As guarded mutations, bounded search, occupation scanning, mountinfo parsing, and unit tests for TUI geometry/scroll/colors expanded, separating domain logic from presentation and command dispatch became necessary to test each layer cleanly without requiring a live terminal or Qt SDK.

## Decision

Divide the C11 codebase into three strict source layers built into `synapse-files`:

- `core/`: Domain authority (`files_core`, `synapse_files_ops`, `synapse_files_archive`, `synapse_files_batch_rename`, `synapse_files_search`, `synapse_files_occupation`, `synapse_files_mounts`). Zero `ncursesw` or Qt dependencies.
- `cli/`: Deterministic `en_US` command-line argument parser and text/JSON serializer (`cli/main.c`) invoking `core/` and `tui/`.
- `tui/`: Three-pane `ncursesw` interactive browser (`tui/tui.c`, `tui/tui.h`) consuming `core/` without duplicating filesystem rules, structured so mouse geometry, scrolling, and directory color classification are unit-testable without a PTY or GUI build gate.

## Consequences

- **Positive:** Domain tests (`test_batch_rename`, `test_network_mounts`) and pure TUI tests (`test_tui_mouse`, `test_tui_scroll`, `test_tui_dir_color`) run fast without Qt or `SEMANTIC_ICONS_ROOT`.
- **Positive:** Clear ownership boundaries keep the MIT licensing and SPDX hygiene verifiable per layer.
- **Negative:** Shared internal headers (`-Icore -Itui`) must stay minimal so TUI-only types never leak into `core/`.
