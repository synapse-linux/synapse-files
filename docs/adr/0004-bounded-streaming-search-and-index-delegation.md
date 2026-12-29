<!-- SPDX-License-Identifier: MIT -->
# ADR-0004: Bounded Streaming Search Baseline and Optional Index Delegation

- **Status:** Accepted
- **Date:** 2026-08-29
- **Deciders:** Synapse Files maintainers

## Context

Recursive metadata search across large directory trees can stall interactive UIs or exhaust memory if unbounded, while introducing a mandatory background indexer adds daemon lifecycle, stale-index consistency, storage, and privacy risks.

## Decision

1. Establish bounded, non-indexed C11 streaming traversal (`synapse-files search`, `synapse.files.search/v1`) as the authoritative baseline. It walks one canonical root via directory descriptors (`O_DIRECTORY|O_NOFOLLOW`), stays on one mount device, matches metadata names only, and enforces explicit result, entry, depth, and monotonic-deadline caps.
2. Qualify the streaming baseline first via an uninstalled probe (`tools/bounded-search-probe.c`, decision ID `defer-index-streaming-baseline-passes`: 65,792 warm-cache entries at 56,789 µs p95, 2,104 KiB peak RSS, 1,008 µs 1 ms deadline cancellation).
3. Allow the GUI host to prefer an independently installed absolute `/usr/bin/synapse-files-index` binary using fixed `query` argv and the same `synapse.files.search/v1` schema (`provider: "index"`). Absence, timeout, nonzero exit, malformed JSON, schema/provider mismatch, or stale root fails closed and automatically falls back to `synapse-files search` (`provider: "streaming"`).

## Consequences

- **Positive:** Zero persistent daemon or background index storage is required for full functionality; memory usage stays near ~2.1 MiB during large streaming scans.
- **Positive:** Optional index acceleration can be deployed and qualified independently without coupling QML or breaking offline installations.
- **Negative:** Cold-cache searches on very large physical directory trees remain bounded by the 2-second / 65,536-entry GUI cap and disclose truncation rather than returning exhaustive results.
