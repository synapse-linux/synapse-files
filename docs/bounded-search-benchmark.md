# Bounded streaming search benchmark

Status: **synthetic warm-cache baseline passes; indexing remains deferred**

This benchmark evaluates a bounded, non-indexed metadata traversal before any
search provider or index format is designed. It does not add whole-disk search to
the installed application and does not authorize an index, daemon or persistent
catalog.

## Probe

`tools/bounded-search-probe.c` is an uninstalled C11 measurement authority. It:

- opens one canonical absolute root with `O_DIRECTORY|O_NOFOLLOW`;
- recursively visits directories without following symbolic links;
- caps entries, conceptual results, depth and monotonic deadline;
- keeps no result paths and builds no index;
- reports integer-only `synapse.files.search-benchmark/v1` metrics;
- reads process-local peak resident memory from `/proc/self/status` `VmHWM`.

The Python harness only creates deterministic fixtures, invokes the probe through
fixed argv, validates every bound and aggregates seven runs. No shell is used.

## Method

The authoritative run used `SOURCE_DATE_EPOCH=1787732185` tooling on the local
CachyOS host and generated zero-byte metadata fixtures beneath `/var/tmp`:

| Profile | Directories | Files per directory | Total entries |
|---|---:|---:|---:|
| small | 32 | 64 | 2,080 |
| medium | 128 | 128 | 16,512 |
| large | 256 | 256 | 65,792 |

Every sixteenth filename matched the literal query. One warm-up was excluded,
then seven runs measured full traversal, result cap 64 and entry cap 500. Seven
large-profile runs used a 1 ms deadline. Measurements are warm-cache synthetic
metadata results, not claims about cold disks or arbitrary user trees.

## Results

| Profile | Full p95 | Peak RSS max | Result-cap-64 p95 |
|---|---:|---:|---:|
| small | 1,009 µs | 2,080 KiB | 481 µs |
| medium | 13,085 µs | 2,092 KiB | 497 µs |
| large | 56,789 µs | 2,104 KiB | 934 µs |

All result-cap runs stopped at exactly 64 conceptual results. All entry-cap runs
stopped at exactly 500 scanned entries. All 1 ms cancellation runs reported the
deadline; cancellation p95 was 1,008 µs.

Authoritative generated evidence:

- [`benchmarks/bounded-search-20260829.json`](../benchmarks/bounded-search-20260829.json)
  SHA-256: `a800296d0c928fcde221559a8cd7a410c01aa5d8074dc7ba5ba7939d1adc863e`
- [`benchmarks/bounded-search-20260829.md`](../benchmarks/bounded-search-20260829.md)
  SHA-256: `7b636fe3820289d685a9db4a53a0df1aef93a09e57a2bac0b130d7f9c903e603`

## Corrected memory methodology

An earlier run used `getrusage(RUSAGE_SELF).ru_maxrss`. Linux retained the Python
parent's high-water RSS across fork/exec, yielding a constant 20,116 KiB for
every probe size. That measurement was rejected. The final probe reads its own
post-exec `VmHWM`, producing size-stable values near 2.1 MiB. The superseded run
is retained only as local ignored evidence.

## Decision

Decision ID: `defer-index-streaming-baseline-passes`.

Bounded streaming meets provisional synthetic budgets of 250 ms full-traversal
p95, 16 MiB peak RSS, exact result/entry caps and 50 ms cancellation p95.
Therefore no index is justified by this baseline. An optional index remains
deferred until representative physical trees, cold-cache behavior, concurrent
I/O, cancellation under pressure, storage limits, update consistency and privacy
budgets are separately measured and approved.
