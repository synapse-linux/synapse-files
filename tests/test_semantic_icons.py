#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Validate the pinned Semantic Icons consumer and Unicode-free QML boundary."""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PREPARE = ROOT / "tools" / "prepare-semantic-icons.py"


def tree_hashes(root: Path) -> dict[str, str]:
    return {
        path.relative_to(root).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
        for path in sorted(root.rglob("*")) if path.is_file()
    }


def load_module():
    specification = importlib.util.spec_from_file_location("files_semantic_icons", PREPARE)
    assert specification and specification.loader
    module = importlib.util.module_from_spec(specification)
    specification.loader.exec_module(module)
    return module


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--pack", type=Path, required=True)
    arguments = parser.parse_args()
    module = load_module()
    pack = arguments.pack.resolve(strict=True)

    with tempfile.TemporaryDirectory(prefix="synapse-files-icons-") as temporary:
        root = Path(temporary)
        outputs = [root / "one", root / "two"]
        for output in outputs:
            module.prepare(pack, output)
        assert tree_hashes(outputs[0]) == tree_hashes(outputs[1])
        consumer = json.loads((outputs[0] / "consumer-index.json").read_text())
        assert consumer["schema"] == "synapse.files.icons/v1"
        assert consumer["sourceIndexSha256"] == module.INDEX_SHA256
        assert consumer["set"] == "soft" and consumer["size"] == 96
        assert len(consumer["icons"]) == 43 and len(consumer["aliases"]) == 59
        assert {value["id"] for value in consumer["icons"]} == set(module.REQUIRED_IDS)
        assert len(list(outputs[0].glob("*.png"))) == 43

        hostile = root / "hostile"
        hostile.mkdir()
        document = json.loads((pack / "index.json").read_text())
        document["sourceDateEpoch"] = 0
        (hostile / "index.json").write_text(json.dumps(document))
        try:
            module.prepare(hostile, root / "rejected")
        except ValueError:
            pass
        else:
            raise AssertionError("tampered generated index was accepted")

        linked = root / "linked-pack"
        linked.symlink_to(pack, target_is_directory=True)
        try:
            module.prepare(linked, root / "linked-output")
        except ValueError:
            pass
        else:
            raise AssertionError("symlink generated root was accepted")
        output_target = root / "output-target"
        output_target.mkdir()
        output_link = root / "output-link"
        output_link.symlink_to(output_target, target_is_directory=True)
        try:
            module.prepare(pack, output_link)
        except ValueError:
            pass
        else:
            raise AssertionError("symlink output root was accepted")

    main_cpp = (ROOT / "gui" / "main.cpp").read_text(encoding="utf-8")
    assert "QIcon::fromTheme" not in main_cpp
    assert "ThemeIconProvider" not in main_cpp
    assert ":/semantic-icons/soft/96/" in main_cpp
    for icon_id in module.REQUIRED_IDS:
        assert f'QStringLiteral("{icon_id}")' in main_cpp
    source_index = json.loads((pack / "index.json").read_text())
    for alias, owner in source_index["aliases"].items():
        pair = f'{{QStringLiteral("{alias}"), QStringLiteral("{owner}")}}'
        assert pair in main_cpp
    qml = "\n".join(path.read_text(encoding="utf-8")
                      for path in sorted((ROOT / "gui" / "qml").glob("*.qml")))
    assert "property string glyph" not in qml and "glyph:" not in qml
    assert all(ord(character) < 128 for character in qml)
    for icon_id in ("action-back", "action-command-palette", "action-new-folder",
                    "action-split-pane", "action-hidden-show", "action-preview"):
        assert icon_id in qml
    assert "action-language" not in qml
    assert "localization.setLocale" not in qml
    for binding in ("palette.window:", "palette.base:", "palette.text:",
                    "palette.highlight:", "palette.highlightedText:"):
        assert qml.count(binding) == 2
    print("Synapse Files Semantic Icons consumer tests: PASS")


if __name__ == "__main__":
    main()
