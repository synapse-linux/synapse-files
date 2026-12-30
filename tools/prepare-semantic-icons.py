#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Validate and stage the pinned Semantic Icons soft consumer set."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import struct
from pathlib import Path

INDEX_SHA256 = "8477f31d6163055bac49c61e304024b66ed0adb5393d43f75f2727d6afce49f8"
CATALOG_SHA256 = "7157cf999bb2bed14e20067a1dc6c03fc75ae149a7648b15d0b23f281f0bbfad"
RECIPE_SHA256 = "b2fe056a6d811d9546af529cebecdc270ba9e748cb897c23cd567f327eb5dd01"
SOURCE_DATE_EPOCH = 1787732185
SET_ID = "soft"
SIZE = 96
MAX_INDEX_BYTES = 2 * 1024 * 1024
MAX_ASSET_BYTES = 512 * 1024
ID = re.compile(r"^[a-z0-9]+(?:-[a-z0-9]+)*$")
REQUIRED_IDS = (
    "action-back", "action-batch-rename", "action-close", "action-command-palette",
    "action-copy", "action-cut", "action-forward", "action-go-to", "action-grid-view",
    "action-hidden-hide", "action-hidden-show", "action-language", "action-list-view",
    "action-more", "action-new-file", "action-new-folder", "action-new-tab",
    "action-next-tab", "action-paste", "action-preview", "action-previous-tab",
    "action-refresh", "action-rename", "action-save-layout", "action-search",
    "action-sidebar", "action-split-pane", "action-swap-panes", "action-trash",
    "action-up", "file-archive", "file-audio", "file-code", "file-config",
    "file-document", "file-drive", "file-executable", "file-folder",
    "file-folder-open", "file-home", "file-image", "file-trash", "file-video",
)


def sha256_bytes(value: bytes) -> str:
    return hashlib.sha256(value).hexdigest()


def bounded_regular(path: Path, limit: int) -> bytes:
    if path.is_symlink() or not path.is_file():
        raise ValueError(f"not a regular file: {path}")
    size = path.stat().st_size
    if size <= 0 or size > limit:
        raise ValueError(f"file outside size bound: {path}")
    return path.read_bytes()


def png_dimensions(value: bytes) -> tuple[int, int]:
    if len(value) < 24 or value[:8] != b"\x89PNG\r\n\x1a\n" or value[12:16] != b"IHDR":
        raise ValueError("invalid PNG signature")
    return struct.unpack(">II", value[16:24])


def validate_document(document: object) -> dict[str, object]:
    if not isinstance(document, dict) or set(document) != {
        "aliases", "catalogSha256", "imageMagickVersion", "outputs", "recipeSha256",
        "schema", "sourceDateEpoch",
    }:
        raise ValueError("invalid generated index fields")
    if document.get("schema") != "semantic.icons.generated/v1":
        raise ValueError("unsupported generated index")
    if document.get("sourceDateEpoch") != SOURCE_DATE_EPOCH:
        raise ValueError("unexpected source date epoch")
    version = document.get("imageMagickVersion")
    if not isinstance(version, str) or not version.startswith("Version: ImageMagick 7.1.2-39 "):
        raise ValueError("unqualified ImageMagick version")
    if document.get("catalogSha256") != CATALOG_SHA256 \
            or document.get("recipeSha256") != RECIPE_SHA256:
        raise ValueError("unreviewed source catalog or effect recipe")
    aliases = document.get("aliases")
    if not isinstance(aliases, dict) or len(aliases) != 59:
        raise ValueError("invalid alias inventory")
    if any(not isinstance(alias, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,95}", alias)
           or not isinstance(owner, str) or owner not in REQUIRED_IDS
           for alias, owner in aliases.items()):
        raise ValueError("invalid alias mapping")
    outputs = document.get("outputs")
    if not isinstance(outputs, list) or len(outputs) != 903:
        raise ValueError("invalid generated output inventory")
    return document


def atomic_write(path: Path, value: bytes) -> None:
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_bytes(value)
    os.chmod(temporary, 0o644)
    os.replace(temporary, path)


def prepare(source_root: Path, output_root: Path) -> None:
    source = source_root.expanduser().resolve(strict=True)
    if source_root.is_symlink() or not source.is_dir():
        raise ValueError("invalid generated root")
    index_path = source / "index.json"
    index_bytes = bounded_regular(index_path, MAX_INDEX_BYTES)
    if sha256_bytes(index_bytes) != INDEX_SHA256:
        raise ValueError("generated index hash does not match the reviewed authority")
    document = validate_document(json.loads(index_bytes.decode("utf-8")))
    selected: dict[str, dict[str, object]] = {}
    for value in document["outputs"]:
        if not isinstance(value, dict) or set(value) != {"id", "path", "set", "sha256", "size"}:
            raise ValueError("invalid generated output row")
        icon_id = value.get("id")
        set_id = value.get("set")
        size = value.get("size")
        path = value.get("path")
        digest = value.get("sha256")
        if not isinstance(icon_id, str) or not ID.fullmatch(icon_id) \
                or set_id not in {"plain", "soft", "glass"} \
                or size not in {16, 24, 32, 48, 64, 96, 128} \
                or path != f"{set_id}/{size}/{icon_id}.png" \
                or not isinstance(digest, str) or not re.fullmatch(r"[0-9a-f]{64}", digest):
            raise ValueError("invalid generated output contract")
        if set_id == SET_ID and size == SIZE:
            if icon_id in selected:
                raise ValueError("duplicate selected icon")
            selected[icon_id] = value
    if tuple(sorted(selected)) != REQUIRED_IDS:
        raise ValueError("reviewed icon inventory is incomplete")

    output_candidate = output_root.expanduser()
    if output_candidate.is_symlink():
        raise ValueError("unsafe output root")
    output = output_candidate.resolve()
    if output == Path("/") or output == source or source in output.parents \
            or output in source.parents:
        raise ValueError("unsafe output root")
    if output.exists():
        if not output.is_dir():
            raise ValueError("output root is not a directory")
        shutil.rmtree(output)
    output.mkdir(parents=True, mode=0o755)
    copied = []
    for icon_id in REQUIRED_IDS:
        row = selected[icon_id]
        source_path = source / str(row["path"])
        if source_path.resolve(strict=True).parent != (source / SET_ID / str(SIZE)).resolve(strict=True):
            raise ValueError("generated asset escaped its set directory")
        content = bounded_regular(source_path, MAX_ASSET_BYTES)
        if sha256_bytes(content) != row["sha256"] or png_dimensions(content) != (SIZE, SIZE):
            raise ValueError(f"generated asset integrity failure: {icon_id}")
        destination = output / f"{icon_id}.png"
        atomic_write(destination, content)
        copied.append({"id": icon_id, "path": destination.name, "sha256": row["sha256"]})
    consumer = {
        "schema": "synapse.files.icons/v1",
        "sourceIndexSha256": INDEX_SHA256,
        "set": SET_ID,
        "size": SIZE,
        "aliases": document["aliases"],
        "icons": copied,
    }
    atomic_write(output / "consumer-index.json",
                 (json.dumps(consumer, indent=2, sort_keys=True) + "\n").encode("utf-8"))
    print(f"Prepared {len(copied)} pinned {SET_ID} Semantic Icons at {SIZE}px.")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    arguments = parser.parse_args()
    prepare(arguments.input, arguments.output)


if __name__ == "__main__":
    main()
