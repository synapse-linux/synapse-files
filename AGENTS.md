# Synapse Files agent contract

- The authoritative runtime core is C11 and remains useful through CLI and
  ncurses without Wayland or Quickshell.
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
- Pass strict GCC/Clang, ASan/UBSan, analyzer, JSON, hostile-input and PTY gates.
- Packaging lives only in `synapse-pkgbuilds/synapse-files`; OS composition pins
  a signed package and never builds this mutable branch directly.
