<!-- SPDX-License-Identifier: MIT -->
# ADR-0003: Guarded `plan`/`apply` and Atomic Batch Rename

- **Status:** Accepted
- **Date:** 2026-08-29
- **Deciders:** Synapse Files maintainers

## Context

File managers execute destructive or irreversible operations (rename, move, Trash, permanent delete, archive extraction, multi-file batch rename) across concurrent filesystems where symlinks, race conditions, existing targets, or stale UI selections can cause silent data loss.

## Decision

1. Split every mutation into two deterministic phases: `synapse-files plan <action> ...` (emits `synapse.files.plan/v1` with normalized operands, destructive flag, and exact confirmation token) and `synapse-files apply <action> ... --confirm TOKEN` (revalidates and emits `synapse.files.apply/v1`).
2. Never follow symlinks during copy, move, or archive traversal; enforce root, overwrite, destination-inside-source, and duplicate guards.
3. For `batch-rename` (`synapse.files.batch-rename.{plan,apply}/v1`), accept 1–256 same-parent sources and one fixed rule (`prefix`, `suffix`, or `replace`), compute a 16-hex revision covering rule, canonical parent, and source/parent inode/ownership/mode/size/link/mtime/ctime metadata, and apply via directory-fd-relative `renameat2(RENAME_NOREPLACE)` with pre/post inode checks, directory `fsync`, and reverse-order rollback on partial failure.
4. Keep backend tokens private in the Qt host; require the user to enter a host-generated human phrase (e.g., `BATCH RENAME N`, `DELETE N`) for destructive confirmation, and lock workspace tab/split changes while an operation pane holds an active plan.

## Consequences

- **Positive:** Intervening filesystem edits invalidate the revision token before `apply` executes; existing targets and hard-linked source aliases fail closed.
- **Positive:** Partial batch-rename failures roll back cleanly rather than leaving half-renamed directories.
- **Negative:** Requires Linux kernel support for `renameat2(RENAME_NOREPLACE)` (unsupported kernels fail closed) and adds a second process invocation per GUI mutation.
