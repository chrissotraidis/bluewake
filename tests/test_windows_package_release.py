#!/usr/bin/env python3
"""Verify scripts/windows/package_release.py resolves sibling _deps for versioned builds."""
import importlib.util
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "windows_package_release", ROOT / "scripts/windows/package_release.py"
)
PKG = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PKG)


class WindowsPackageReleaseDepsTest(unittest.TestCase):
    def test_resolve_deps_dir_prefers_sibling_versioned_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            app = base / "windows-0.14.0" / "BlueWake"
            sibling_deps = base / "windows-0.14.0" / "app" / "_deps"
            app.mkdir(parents=True)
            sibling_deps.mkdir(parents=True)
            self.assertEqual(PKG.resolve_deps_dir(app), sibling_deps.resolve())

    def test_resolve_deps_dir_falls_back_when_no_sibling(self):
        with tempfile.TemporaryDirectory() as tmp:
            app = Path(tmp) / "standalone" / "BlueWake"
            app.mkdir(parents=True)
            self.assertEqual(PKG.resolve_deps_dir(app), PKG.DEPS)

    def test_stage_app_uses_sibling_deps_licenses(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            app = base / "windows-0.14.0" / "BlueWake"
            (app / "dsp").mkdir(parents=True)
            (app / "stage_select").mkdir(parents=True)
            (app / "BlueWake.exe").write_bytes(b"stub")
            (app / "gGZLE01_recomp.dll").write_bytes(b"stub")
            (app / "BuilderProvenance.json").write_text("{}\n", encoding="utf-8")
            (app / "dsp" / "dsp_rom.bin").write_bytes(b"rom")
            (app / "dsp" / "dsp_coef.bin").write_bytes(b"coef")
            (app / "stage_select" / "names.tsv").write_text("sea\tGreat Sea\n", encoding="utf-8")

            sibling_deps = base / "windows-0.14.0" / "app" / "_deps"
            sdl_lic = sibling_deps / "sdl3_prebuilt-src" / "licenses" / "SDL3" / "LICENSE.txt"
            sdl_lic.parent.mkdir(parents=True)
            sdl_lic.write_text("SDL3 versioned license\n", encoding="utf-8")
            extra_lic = sibling_deps / "zstd-src" / "LICENSE"
            extra_lic.parent.mkdir(parents=True)
            extra_lic.write_text("Zstd versioned license\n", encoding="utf-8")

            stage = base / "stage"
            stub_lic = base / "stub-license.txt"
            stub_lic.write_text("stub license\n", encoding="utf-8")
            orig_static = PKG.STATIC_LICENSES
            PKG.STATIC_LICENSES = {k: stub_lic for k in orig_static}
            try:
                PKG.stage_app(app, stage, "0.14.0")
            finally:
                PKG.STATIC_LICENSES = orig_static

            self.assertEqual(
                (stage / "licenses" / "SDL3-zlib.txt").read_text(encoding="utf-8"),
                "SDL3 versioned license\n",
            )
            self.assertEqual(
                (stage / "licenses" / "zstd-LICENSE").read_text(encoding="utf-8"),
                "Zstd versioned license\n",
            )
            self.assertTrue((stage / "recomplauncher.json").is_file())


if __name__ == "__main__":
    unittest.main()
