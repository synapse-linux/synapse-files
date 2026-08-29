#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate and measure bounded, non-indexed Synapse Files search fixtures."""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import platform
import shutil
import statistics
import subprocess
import tempfile
from pathlib import Path

SCHEMA = "synapse.files.search-benchmark-report/v1"
PROBE_SCHEMA = "synapse.files.search-benchmark/v1"
PROFILES = (
    ("small", 32, 64),
    ("medium", 128, 128),
    ("large", 256, 256),
)


def create_fixture(root: Path, directories: int, files_per_directory: int) -> int:
    total = 0
    for directory_index in range(directories):
        directory = root / f"d-{directory_index:04d}"
        directory.mkdir()
        for file_index in range(files_per_directory):
            marker = "needle" if file_index % 16 == 0 else "ordinary"
            path = directory / f"{marker}-{directory_index:04d}-{file_index:04d}.dat"
            descriptor = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
            os.close(descriptor)
            total += 1
    return total + directories


def run_probe(probe: Path, root: Path, *, entry_limit: int, result_limit: int,
              depth_limit: int = 4, deadline_ms: int = 0) -> dict:
    command = [
        str(probe), str(root), "needle",
        "--entry-limit", str(entry_limit),
        "--result-limit", str(result_limit),
        "--depth-limit", str(depth_limit),
        "--deadline-ms", str(deadline_ms),
        "--format", "json",
    ]
    environment = os.environ.copy()
    environment.update({"LC_ALL": "C", "LANG": "C"})
    completed = subprocess.run(
        command,
        check=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        timeout=30,
        env=environment,
    )
    value = json.loads(completed.stdout)
    if value.get("schema") != PROBE_SCHEMA:
        raise RuntimeError("probe returned an unsupported schema")
    if value["scannedEntries"] > entry_limit or value["emittedResults"] > result_limit:
        raise RuntimeError("probe exceeded a configured bound")
    if int(value["peakResidentKiB"]) < 0 or int(value["elapsedMicros"]) < 0:
        raise RuntimeError("probe did not provide valid resource metrics")
    return value


def percentile95(values: list[int]) -> int:
    ordered = sorted(values)
    return ordered[max(0, (95 * len(ordered) + 99) // 100 - 1)]


def summarize(runs: list[dict]) -> dict:
    elapsed = [int(run["elapsedMicros"]) for run in runs]
    rss = [int(run["peakResidentKiB"]) for run in runs]
    scanned = [int(run["scannedEntries"]) for run in runs]
    return {
        "runs": len(runs),
        "elapsedMicros": {
            "minimum": min(elapsed),
            "median": int(statistics.median(elapsed)),
            "p95": percentile95(elapsed),
            "maximum": max(elapsed),
        },
        "peakResidentKiB": {
            "minimum": min(rss),
            "median": int(statistics.median(rss)),
            "maximum": max(rss),
        },
        "scannedEntries": {
            "minimum": min(scanned),
            "median": int(statistics.median(scanned)),
            "maximum": max(scanned),
        },
        "matchedEntriesMedian": int(statistics.median(
            [int(run["matchedEntries"]) for run in runs]
        )),
        "emittedResultsMedian": int(statistics.median(
            [int(run["emittedResults"]) for run in runs]
        )),
        "entryLimitHit": all(bool(run["entryLimitHit"]) for run in runs),
        "resultLimitHit": all(bool(run["resultLimitHit"]) for run in runs),
        "deadlineHit": all(bool(run["deadlineHit"]) for run in runs),
    }


def markdown(report: dict) -> str:
    lines = [
        "# Bounded streaming search benchmark",
        "",
        f"Generated: `{report['generatedAt']}`",
        "",
        "This is a warm-cache synthetic metadata benchmark. It authorizes neither an index "
        "provider nor unbounded whole-disk search.",
        "",
        "| Profile | Entries | Full p95 | Full RSS max | Result-cap p95 |",
        "|---|---:|---:|---:|---:|",
    ]
    for profile in report["profiles"]:
        full = profile["scenarios"]["full"]
        capped = profile["scenarios"]["resultCap64"]
        lines.append(
            f"| {profile['id']} | {profile['entryCount']} | "
            f"{full['elapsedMicros']['p95']} µs | "
            f"{full['peakResidentKiB']['maximum']} KiB | "
            f"{capped['elapsedMicros']['p95']} µs |"
        )
    cancellation = report["cancellation"]
    lines.extend([
        "",
        "## Bound checks",
        "",
        f"- Result cap 64: `{report['bounds']['resultCapPassed']}`",
        f"- Entry cap 500: `{report['bounds']['entryCapPassed']}`",
        f"- 1 ms cancellation deadline: `{report['bounds']['deadlinePassed']}`",
        f"- Cancellation p95: `{cancellation['elapsedMicros']['p95']} µs`",
        "",
        "## Decision",
        "",
        f"`{report['decision']['id']}` — {report['decision']['reason']}",
        "",
        "An optional index remains deferred until representative physical trees, cold-cache "
        "behavior, cancellation under concurrent I/O and explicit storage/privacy budgets are "
        "qualified.",
    ])
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--probe", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--repetitions", type=int, default=7)
    parser.add_argument("--keep-fixture", action="store_true")
    arguments = parser.parse_args()
    probe = arguments.probe.resolve(strict=True)
    if not os.access(probe, os.X_OK):
        parser.error("--probe must be executable")
    if not 3 <= arguments.repetitions <= 15:
        parser.error("--repetitions must be between 3 and 15")
    output = arguments.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    fixture = Path(tempfile.mkdtemp(prefix="synapse-files-search-", dir="/var/tmp"))
    profiles = []
    try:
        for profile_id, directory_count, files_per_directory in PROFILES:
            root = fixture / profile_id
            root.mkdir()
            entry_count = create_fixture(root, directory_count, files_per_directory)
            full_limit = entry_count + 1
            # One warm-up run is deliberately excluded from measurement.
            run_probe(probe, root, entry_limit=full_limit,
                      result_limit=entry_count + 1)
            full_runs = [
                run_probe(probe, root, entry_limit=full_limit,
                          result_limit=entry_count + 1)
                for _ in range(arguments.repetitions)
            ]
            capped_runs = [
                run_probe(probe, root, entry_limit=full_limit, result_limit=64)
                for _ in range(arguments.repetitions)
            ]
            entry_capped_runs = [
                run_probe(probe, root, entry_limit=500,
                          result_limit=entry_count + 1)
                for _ in range(arguments.repetitions)
            ]
            profiles.append({
                "id": profile_id,
                "directoryCount": directory_count,
                "filesPerDirectory": files_per_directory,
                "entryCount": entry_count,
                "scenarios": {
                    "full": summarize(full_runs),
                    "resultCap64": summarize(capped_runs),
                    "entryCap500": summarize(entry_capped_runs),
                },
            })

        large_root = fixture / "large"
        large_entries = profiles[-1]["entryCount"]
        cancellation_runs = [
            run_probe(probe, large_root, entry_limit=large_entries + 1,
                      result_limit=large_entries + 1, deadline_ms=1)
            for _ in range(arguments.repetitions)
        ]
        cancellation = summarize(cancellation_runs)
        result_cap_passed = all(
            profile["scenarios"]["resultCap64"]["resultLimitHit"]
            and profile["scenarios"]["resultCap64"]["emittedResultsMedian"] == 64
            for profile in profiles
        )
        entry_cap_passed = all(
            profile["scenarios"]["entryCap500"]["entryLimitHit"]
            and profile["scenarios"]["entryCap500"]["scannedEntries"]["maximum"] == 500
            for profile in profiles
        )
        deadline_passed = cancellation["deadlineHit"] and (
            cancellation["elapsedMicros"]["p95"] <= 50_000
        )
        large_full = profiles[-1]["scenarios"]["full"]
        streaming_sufficient = (
            large_full["elapsedMicros"]["p95"] <= 250_000
            and large_full["peakResidentKiB"]["maximum"] <= 16_384
            and result_cap_passed and entry_cap_passed and deadline_passed
        )
        decision = {
            "id": "defer-index-streaming-baseline-passes" if streaming_sufficient
                  else "defer-index-more-streaming-qualification-needed",
            "reason": "Synthetic bounded streaming meets the provisional latency, memory, cap, "
                      "and cancellation budgets."
                      if streaming_sufficient else
                      "At least one provisional streaming budget did not pass.",
            "indexImplementationAuthorized": False,
        }
        report = {
            "schema": SCHEMA,
            "generatedAt": dt.datetime.now(dt.timezone.utc).isoformat().replace("+00:00", "Z"),
            "probeVersion": "0.1.0",
            "environment": {
                "architecture": platform.machine(),
                "kernel": platform.release(),
                "cacheMode": "warm-synthetic-metadata",
                "fixtureStorage": "/var/tmp",
                "memoryMetric": "/proc/self/status:VmHWM",
            },
            "profiles": profiles,
            "cancellation": cancellation,
            "bounds": {
                "resultCapPassed": result_cap_passed,
                "entryCapPassed": entry_cap_passed,
                "deadlinePassed": deadline_passed,
            },
            "decision": decision,
        }
        (output / "benchmark.json").write_text(
            json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8"
        )
        (output / "RESULT.md").write_text(markdown(report), encoding="utf-8")
    finally:
        if arguments.keep_fixture:
            (output / "fixture-path.txt").write_text(str(fixture) + "\n", encoding="utf-8")
        else:
            shutil.rmtree(fixture)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
