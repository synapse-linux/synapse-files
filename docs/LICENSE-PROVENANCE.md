# License and provenance — synapse-files

Status: **MIT**.

The owner selected MIT for Synapse Files on **2026-08-29** (`00ef419
chore(release): align MIT and deterministic en_US contracts`), and the GPL
markers found on the `feature/gui` line were an agent error rather than an
owner decision. The same decision was applied to that line on 2026-10-17, so
both lines now converge on one text. `main` still carries the older license and
is untouched.

## Authority check performed before changing any file

| Check | Method | Result |
|---|---|---|
| Authority to reclassify | `git log` author and committer | Accepted line: 25 reachable commits, all `Mario Giustiniani <mariogiustiniani@gmail.com>`. `feature/gui` line: 9 commits, sole author and committer. No other contributor. |
| Commit signing | `%G?` per commit | `N` (unsigned) — authority rests on identity consistency, not on a key |
| Vendored third-party code | search for `vendor`, `third_party`, `bundled`, `external` | absent |
| Foreign copyright lines | search for `Copyright`, `SPDX-FileCopyrightText` in sources | none |
| License text | SHA-256 of `LICENSE` | `f83d3e90e0ee9f98f04a46a0dd0cf4aae4846a61f145d1ffbc4501b8ab2a1dda`, the canonical MIT text required by the composition license gate |
| Holder | `LICENSE` header | `Synapse Linux contributors` |

Both MIT migrations produced **byte-identical** `LICENSE` files with the same
holder, so the merge introduced no divergence.

## Licenses that stay third-party and are not touched

MIT applies only to first-party source in this repository. Dependencies keep
their own licenses, which are neither replaced nor implied:

- `libsynapse-core` — MIT, first-party, separately released, dynamically linked
- `libarchive` — BSD-2-Clause
- `ncursesw` — MIT-style
- Qt 6 — LGPLv3 / GPLv3, used dynamically

## Release blockers recorded at alignment time

These are constraints, not descriptions of the current build:

- `libsynapse-core` is dynamically linked and remains a separately released
  project. Its license must be confirmed distribution-compatible with the
  owner-selected MIT policy **before a combined binary or package is
  published**.
- Generated Semantic Icons are an independent project and are **not relicensed
  by this document**. Until that project carries an explicit compatible
  license, **Files packages embedding those assets remain blocked**.

## Effect of the layered reorganisation

After this migration the source was divided into `core/`, `cli/` and `tui/`.
The files listed above are the same files, moved: the split changed no function
body and no license. The new translation units created by the split
(`core/files_core.c`, `core/files_core.h`, `cli/main.c`, `tui/tui.c`,
`tui/tui.h`) and the modules that arrived with the accepted typography line
(`core/synapse_files_search.*`, `core/synapse_files_occupation.*`,
`core/synapse_files_mounts.*`, `core/synapse_files_batch_rename.*`) carry the
MIT marker. SPDX coverage is complete over the files that support comments and
no active GPL marker remains in first-party source.
