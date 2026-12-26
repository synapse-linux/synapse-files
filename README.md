<!-- SPDX-License-Identifier: MIT -->
# Synapse Files

[![License: MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)
[![Version](https://img.shields.io/badge/version-0.2.0--alpha.20-informational)](CHANGELOG.md)
[![Status](https://img.shields.io/badge/status-offline%20alpha-orange)](docs/arc42/src/11_technical_risks.adoc)

CLI-first file manager for Synapse Linux. An authoritative C11 runtime provides
versioned, locale-neutral JSON contracts, guarded `plan`/`apply` mutations, and
a three-pane `ncursesw` TUI, while a separate unprivileged Qt 6 / Qt Quick host
delivers the graphical interface without moving filesystem or process authority
into QML.

> **Alpha & Packaging Notice:** `0.2.0-alpha.20` is an offline source candidate.
> Packaging and public distribution remain blocked until physical Wayland
> acceptance, dynamic-link license alignment (`libsynapse-core`), and a
> compatible license decision for the pinned Semantic Icons pack are complete
> (see [LICENSE-PROVENANCE.md](docs/LICENSE-PROVENANCE.md) and
> [Risks & Technical Debt](docs/arc42/src/11_technical_risks.adoc)).

## Key Features

- **Authoritative C11 CLI & 3-pane TUI** — Standalone `synapse-files` binary
  working without Qt or Wayland, with semantic 256-color / ANSI / `NO_COLOR`
  palettes and deterministic `en_US` human output.
- **Guarded `plan`/`apply` Mutations** — Deterministic plans, host-retained
  confirmation tokens, Freedesktop Trash/restore, no-symlink-following copies,
  and atomic directory-fd `renameat2` batch rename with reverse rollback.
- **Bounded Archives & Disk Occupation** — Fail-closed `libarchive` listing,
  creation, and staged no-replace extraction; hard-link-deduplicated folder
  occupation scanning (`synapse.files.occupation/v1`).
- **Bounded Streaming Search & Optional Index** — Descriptor-relative fuzzy
  metadata search (`synapse.files.search/v1`) with automatic fail-closed
  fallback when optional `/usr/bin/synapse-files-index` is absent or unhealthy.
- **Unprivileged Qt 6 / QML GUI & Workspace Preview** — Standard window plus
  opt-in `--workspace-preview` offering up to 4 tabs, 2 split panes per tab,
  6 typed views (Grid, List, Details with chooser, Columns, Tree, Miller
  Columns), `Ctrl+L` Go To, `Ctrl+Shift+P` Command Palette, and managed
  application-local shortcuts.
- **Managed Theming, Typography & Mounted Network Places** — Consumes
  `synapse.theme.current/v3` from `/usr/bin/synapse-theme`, aligns UI text to
  Fontconfig `monospace`, and discovers already-mounted NFS, SMB/CIFS, SSHFS,
  and WebDAV shares via `/proc/self/mountinfo` (`synapse.files.places/v2`).
- **64-Locale GUI Catalog Framework** — Embeds 64 pinned `.qm` catalogs
  (272 message IDs each; `en_US` and `it_IT` authored, 62 explicit `en_US`
  development fallbacks, `productionComplete: false`) selected from the managed
  session locale.

## Quick Start

### Prerequisites

- **Core (CLI/TUI):** C11 compiler (GCC or Clang), `pkg-config`,
  `libsynapse-core` (`CORE_ROOT` if staged), `ncursesw`, `libarchive`, Python 3.
- **GUI (optional):** Qt 6 (`Core`, `Gui`, `Qml`, `Quick`, `QuickControls2`,
  `Test`, `moc`, `rcc`, `lrelease6`), `/usr/bin/synapse-theme`, and the pinned
  Semantic Icons pack via `SEMANTIC_ICONS_ROOT` (SHA-256
  `5a1b618951382fbb2b75ace355979a106aef736270b1d88c4f28d4cc201e3c62`).

### Build & Run

```sh
# CLI/TUI only (recovery media & headless systems)
CORE_ROOT=/path/to/staged/libsynapse-core make BUILD_GUI=0 clean all test

# Full CLI/TUI + GUI build (requires Qt 6 and pinned Semantic Icons pack)
CORE_ROOT=/path/to/staged/libsynapse-core \
  SEMANTIC_ICONS_ROOT=/path/to/semantic-icons \
  make clean all test

# Run CLI, TUI, and GUI surfaces
build/synapse-files --version
build/synapse-files tui "$HOME"
build/synapse-files list "$HOME" --format json
build/synapse-files-gui --start "$HOME"
build/synapse-files-gui --workspace-preview --start "$HOME"
```

## Documentation

- **[User Manual](docs/usermanual/index.adoc)** — End-user guide for the CLI,
  three-pane TUI, and Qt Quick GUI (`--workspace-preview`, views, guarded
  mutations, search, archives, shortcuts, and troubleshooting).
- **[Architecture (arc42)](docs/arc42/arc42-template.adoc)** — Official
  12-section system architecture, C4 views, Architecture Decision Records
  ([`docs/adr/`](docs/adr/)), quality scenarios, risks, and Appendices indexing
  all supporting technical references (JSON contracts, GUI security boundary,
  bounded search benchmark, license provenance, and changelog).

## Contributing

Follow the repository engineering contract in [AGENTS.md](AGENTS.md) and the
Git Flow workflow (`feature/*` branches off `develop`). Verify changes against
strict GCC/Clang warnings, sanitizers, `make i18n-check`, and `make test`.
Packaging is maintained separately in `synapse-pkgbuilds/synapse-files`.

## License

First-party Synapse Files source code is licensed under the **MIT License** —
see [LICENSE](LICENSE). Third-party dependencies and external icon assets
retain their own licenses and release gates; see
[docs/LICENSE-PROVENANCE.md](docs/LICENSE-PROVENANCE.md).
