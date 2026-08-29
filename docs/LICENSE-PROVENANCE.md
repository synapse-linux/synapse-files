# Synapse Files MIT provenance

The project owner selected MIT for Synapse Files on 2026-08-29. This branch
aligns the project license and every first-party source SPDX identifier to that
decision.

Provenance review at alignment time:

- all 25 reachable commits were authored by Mario Giustiniani
  `<mariogiustiniani@gmail.com>`;
- the C11 core, Qt host, QML presentation, tests and tooling were authored in the
  Synapse workspaces;
- File Pilot was observed only through public behavior as a clean-room UX
  reference; no File Pilot code, binary, icon, screenshot, video, branding or
  asset is present;
- Qt, ncurses, libarchive and other system libraries remain independent runtime
  dependencies under their own licenses;
- `libsynapse-core` is dynamically linked and remains a separately released
  project. Its current license must be made distribution-compatible with the
  owner-selected MIT policy before a combined binary/package is published;
- generated Semantic Icons are an independent project and are not relicensed by
  this document. Until that project receives an explicit compatible license,
  Files packages embedding those assets remain blocked.

This record does not grant trademark rights and does not override third-party
license obligations.
