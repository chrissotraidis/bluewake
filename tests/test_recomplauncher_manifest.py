#!/usr/bin/env python3
"""Validate recomplauncher.json against BlueWake's settings, CLI flags, and packaging."""
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "recomplauncher.json"
SETTINGS_TABLE = ROOT / "runtime/host/src/settings_table.h"
WIN_ENTRY = ROOT / "windows/src/win_entry.c"
LINUX_ENTRY = ROOT / "linux/src/linux_entry.c"
WIN_PACKAGE = ROOT / "scripts/windows/package_release.py"
LINUX_APPIMAGE = ROOT / "scripts/linux/make_appimage.sh"


def check_data_path(path, label):
    assert isinstance(path, str) and path, f"{label}: empty path"
    assert ".." not in path.split("/"), f"{label}: path climbs out with ..: {path!r}"
    assert path.startswith(("{data}", "{install}")), f"{label}: path outside {{data}}/{{install}}: {path!r}"


def main():
    assert MANIFEST.is_file(), "recomplauncher.json missing"
    doc = json.loads(MANIFEST.read_text(encoding="utf-8"))

    assert doc.get("$schema") == "https://recomplauncher.com/schema/recomplauncher.json"
    assert doc.get("format") == 1
    assert doc.get("repo") == "chrissotraidis/bluewake"
    assert "game" not in doc, "use inputs[] rather than deprecated top-level game"

    # Inputs: single GameCube USA disc copy checked by disc ID GZLE01.
    inputs = doc.get("inputs")
    assert isinstance(inputs, list) and len(inputs) == 1
    game = inputs[0]
    assert game["id"] == "game"
    assert game["check"]["ids"] == ["GZLE01"]
    assert "dumps" not in game, "never invent unverified Redump sizes/CRC32s"
    exts = {ext for fmt in game["formats"] for ext in fmt.get("extensions", [])}
    assert {"iso", "gcm"}.issubset(exts)

    # Start: Windows exe and Linux AppImage, passing --disc {input:game} and {data} env vars.
    start = doc["start"]
    assert "BlueWake.exe" in start["program"]
    assert any(p.endswith(".AppImage") for p in start["program"])
    assert start["args"] == ["--disc", "{input:game}"]
    win_src = WIN_ENTRY.read_text(encoding="utf-8")
    linux_src = LINUX_ENTRY.read_text(encoding="utf-8")
    assert '"--disc"' in win_src, "Windows entry must accept --disc"
    assert '"--disc"' in linux_src, "Linux entry must accept --disc"
    assert "RECOMPLAUNCHER_DATA" in win_src, "Windows entry must honor RECOMPLAUNCHER_DATA"
    assert "RECOMPLAUNCHER_DATA" in linux_src, "Linux entry must honor RECOMPLAUNCHER_DATA"

    env = start.get("env", {})
    assert env.get("BLUEWAKE_DATA_DIR") == "{data}"
    assert env.get("BLUEWAKE_SETTINGS") == "{data}/settings.ini"
    assert env.get("DOL_AURORA_CACHE_DIR") == "{data}/cache"
    for k, v in env.items():
        assert not k.startswith("RECOMPLAUNCHER_"), f"must not set launcher env {k}"
        check_data_path(v, f"start.env.{k}")

    # Config, folders, saves stay strictly under {data}.
    configs = doc.get("config", [])
    assert len(configs) == 1 and configs[0]["format"] == "ini"
    for place in configs[0]["file"]:
        check_data_path(place["path"], "config[0].file")
    for folder_name, places in doc.get("folders", {}).items():
        assert isinstance(places, list) and places
        for place in places:
            check_data_path(place["path"], f"folders.{folder_name}")
    saves = doc.get("saves", [])
    assert saves, "saves must be declared"
    for entry in saves:
        check_data_path(entry, "saves")

    # Every setting key referenced in recomplauncher.json must exist in settings_table.h.
    table_text = SETTINGS_TABLE.read_text(encoding="utf-8")
    known_keys = set(re.findall(r'\.key\s*=\s*"([^"]+)"', table_text))
    seen_ids = set()
    for setting in doc.get("settings", []):
        sid = setting["id"]
        assert sid not in seen_ids, f"duplicate setting id: {sid}"
        seen_ids.add(sid)
        for key in setting.get("defaults", {}):
            assert key in known_keys, f"unknown setting default key {key!r} in {sid}"
        for choice in setting.get("choices", []):
            for key in choice.get("set", {}):
                assert key in known_keys, f"unknown setting choice key {key!r} in {sid}"

    # Packaging scripts must ship recomplauncher.json in both Windows zip and Linux AppImage.
    assert "recomplauncher.json" in WIN_PACKAGE.read_text(encoding="utf-8")
    assert "recomplauncher.json" in LINUX_APPIMAGE.read_text(encoding="utf-8")

    print("recomplauncher manifest contract: PASS")


if __name__ == "__main__":
    main()
