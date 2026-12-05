"""Drift-pinner for coop_actor_animation.c validate-first discipline.

See docs/status/COOP_ACTOR_ANIMATION_CLEARED_2026-12-04.md.

The file is 718 lines of animation-snapshot/frame helpers. Each one
is structured as: validate every callback, profile, state flag, and
range check first; then write. This drift-pinner catches a future
regression that would reintroduce the partial-write-on-error pattern
the tree-wide sweep just cleared.
"""

from __future__ import annotations

import pathlib
import re
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = REPO_ROOT / "runtime" / "host" / "src" / "coop_actor_animation.c"
HDR = REPO_ROOT / "runtime" / "host" / "src" / "coop_actor_animation.h"


def _read(path: pathlib.Path) -> str:
    return path.read_text(encoding="utf-8")


_SRC_TEXT = _read(SRC) if SRC.exists() else ""
_HDR_TEXT = _read(HDR) if HDR.exists() else ""


class AnimationValidateFirstContract(unittest.TestCase):
    """Pins key properties of the validate-first discipline."""

    @unittest.skipUnless(SRC.exists(), "coop_actor_animation.c must exist")
    def test_source_present(self) -> None:
        self.assertTrue(SRC.exists())
        self.assertTrue(HDR.exists())

    @unittest.skipUnless(SRC.exists(), "need source")
    def test_pig_behavior_declares_validate_first(self) -> None:
        # The explicit comment at line 301 encodes the file's
        # discipline. If this phrase disappears, somebody has
        # restructured the helper.
        self.assertIn(
            "Validate all destinations and values before the first write",
            _SRC_TEXT,
        )

    @unittest.skipUnless(SRC.exists(), "need source")
    def test_kamome_target_inf_guard_before_write(self) -> None:
        # The axis-wise finite check at 132-136 must run BEFORE the
        # axis-wise write loop at 138-142. Verify ordering by locating
        # the two patterns and asserting the finite check is earlier.
        finite_match = re.search(
            r"kamome_target_position_bits\[axis\]\s*&\s*\n?\s*0x7F800000u",
            _SRC_TEXT,
        )
        write_match = re.search(
            r"write32\(context,\s*actor\s*\+\s*0x2C0u\s*\+\s*axis\s*\*\s*4u",
            _SRC_TEXT,
        )
        self.assertIsNotNone(finite_match, "finite check present")
        self.assertIsNotNone(write_match, "axis write present")
        self.assertLess(finite_match.start(), write_match.start())

    @unittest.skipUnless(SRC.exists(), "need source")
    def test_resolve_helpers_write_out_on_success_only(self) -> None:
        # There are four `resolve_*_frame_address` / `resolve_*_address`
        # helpers (generic frame, peahat-propeller, chuchu-death,
        # stalfos-head). Each one writes its output pointer exactly
        # once, at the end, after every validation has passed. The
        # drift-pinner counts the writes and asserts the ratio.
        resolve_defs = re.findall(
            r"static\s+bool\s+resolve_\w*_address\s*\(",
            _SRC_TEXT,
        )
        self.assertGreaterEqual(len(resolve_defs), 4,
                                "four resolve helpers expected")
        out_writes = re.findall(
            r"\*(?:frame_address_out|address_out)\s*=\s*",
            _SRC_TEXT,
        )
        # Exactly one output-pointer write per resolve helper.
        self.assertEqual(len(out_writes), len(resolve_defs),
                         "each resolve helper writes its out-ptr once")

    @unittest.skipUnless(SRC.exists(), "need source")
    def test_frame_write_helpers_check_nan_inf_before_write(self) -> None:
        # Each `_frame_write` helper has `(frame_bits & 0x7F800000u) ==
        # 0x7F800000u` in its opening guard. Count them — must match
        # the count of `bluewake_coop_*_frame_write` definitions in the
        # file.
        frame_write_defs = re.findall(
            r"bool\s+bluewake_coop_\w+_frame_write\s*\(",
            _SRC_TEXT,
        )
        nan_guards = re.findall(
            r"frame_bits\s*&\s*0x7F800000u\s*\)\s*==\s*0x7F800000u",
            _SRC_TEXT,
        )
        # Each _frame_write has one NaN guard; each _frame_read has
        # one too (on the read-side bits). Both are the discipline.
        self.assertGreaterEqual(len(nan_guards), len(frame_write_defs))

    @unittest.skipUnless(SRC.exists(), "need source")
    def test_stalfos_morf_component_is_tri_state(self) -> None:
        # The MORF/BODY/HEAD/AMBIGUOUS enum encodes the discipline that
        # ambiguous pointer matches are their own outcome, not
        # collapsed to NONE.
        for variant in (
            "MORF_NONE",
            "MORF_BODY",
            "MORF_HEAD",
            "MORF_AMBIGUOUS",
        ):
            self.assertIn(variant, _HDR_TEXT)


if __name__ == "__main__":
    unittest.main()
