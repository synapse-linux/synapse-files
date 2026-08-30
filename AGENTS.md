# Synapse Files agent contract

- The authoritative runtime core is C11 and remains useful through CLI and
  ncurses without Wayland, Qt or Quickshell.
- The Qt Quick GUI is an unprivileged presentation client. QML receives typed
  models, never executable paths or mutation argv; the host uses direct QProcess
  argument arrays and rejects unknown schema majors.
- Keep all user-visible QML text behind stable translation IDs. JSON keys,
  enums, action IDs and error codes remain locale-neutral; `it_IT` and `en_US`
  catalogs must stay complete and cross-locale JSON must remain identical.
- Keep `--format text|json`, versioned schema majors, bounded operands and
  deterministic plan/apply confirmations stable.
- Never shell-evaluate paths, labels, archive members, desktop entries or
  confirmation values.
- Preserve symlinks without following them. Keep root, overwrite,
  destination-inside-source and duplicate guards.
- Archive extraction must fail closed on absolute/parent traversal, escaping
  symlinks, hardlinks, special files and declared output limits. Publication is
  staged and no-replace.
- Build against the released `libsynapse-core` ABI; do not copy its source into
  this repository.
- Pass strict GCC/Clang, ASan/UBSan, analyzer, JSON, hostile-input, PTY,
  offscreen QML, translation coverage and guarded GUI-backend gates.
- Public project documentation describes Synapse Files on its own terms and must
  not identify external products consulted during internal behavioral research.
  Those research references belong only in the private wiki or Tasks records.
- This documentation policy never permits copying proprietary code, binaries,
  assets, branding, screenshots or product-specific expression. Implement only
  independently specified behavior and preserve private provenance evidence.
- Packaging lives only in `synapse-pkgbuilds/synapse-files`; OS composition pins
  a signed package and never builds this mutable branch directly.
