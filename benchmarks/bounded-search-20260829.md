# Bounded streaming search benchmark

Generated: `2026-08-29T06:52:49.608466Z`

This is a warm-cache synthetic metadata benchmark. It authorizes neither an index provider nor unbounded whole-disk search.

| Profile | Entries | Full p95 | Full RSS max | Result-cap p95 |
|---|---:|---:|---:|---:|
| small | 2080 | 1009 µs | 2080 KiB | 481 µs |
| medium | 16512 | 13085 µs | 2092 KiB | 497 µs |
| large | 65792 | 56789 µs | 2104 KiB | 934 µs |

## Bound checks

- Result cap 64: `True`
- Entry cap 500: `True`
- 1 ms cancellation deadline: `True`
- Cancellation p95: `1008 µs`

## Decision

`defer-index-streaming-baseline-passes` — Synthetic bounded streaming meets the provisional latency, memory, cap, and cancellation budgets.

An optional index remains deferred until representative physical trees, cold-cache behavior, cancellation under concurrent I/O and explicit storage/privacy budgets are qualified.
