<!-- SPDX-License-Identifier: MIT -->
# ADR-0001: Authoritative C11 Core and Unprivileged QML Boundary

- **Status:** Accepted
- **Date:** 2026-08-29
- **Deciders:** Synapse Files maintainers

## Context

Synapse Files serves both recovery/headless terminal sessions and desktop Wayland sessions. Embedding filesystem mutation logic, shell commands, or arbitrary process spawning inside a Qt Quick / QML layer would duplicate safety guards, enlarge the attack surface, couple core operations to Qt/Wayland availability, and risk turning UI strings or file paths into executable input.

## Decision

1. Keep all filesystem, archive, Trash, search, occupation, mountinfo, and safe-opening authority inside the standalone C11 binary `synapse-files`.
2. Build `synapse-files-gui` as a thin unprivileged C++17 / Qt 6 host plus presentation-only QML (`gui/qml/*.qml`).
3. The Qt host invokes the sibling `synapse-files` executable (and `/usr/bin/synapse-theme`, optional `/usr/bin/synapse-files-index`) exclusively through `QProcess` with fixed direct argument arrays, `C.UTF-8` machine environment, per-command timeouts, stdout byte caps, and strict schema-major validation.
4. QML receives only typed display roles, semantic icon IDs, opaque row/action indexes, and localized `qsTrId` strings. Canonical paths, backend executable paths, confirmation tokens, clipboard payloads, and raw JSON never enter QML.

## Consequences

- **Positive:** CLI and 3-pane `ncursesw` TUI remain 100% functional without Qt, Wayland, or GPU acceleration (`BUILD_GUI=0`).
- **Positive:** Hostile filenames, untrusted archives, and UI state reloads cannot synthesize commands, alter argv, or bypass mutation guards.
- **Negative:** Every GUI backend action pays subprocess spawn and JSON parsing overhead, bounded by explicit revision tracking and request serialization.
