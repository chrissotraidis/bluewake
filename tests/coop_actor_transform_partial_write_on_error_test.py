"""Pin partial-write-on-error pair in coop_actor_transform.c.

See docs/status/COOP_ACTOR_TRANSFORM_PARTIAL_WRITE_ON_ERROR_2026-12-04.md.
"""

from __future__ import annotations

import pathlib
import re
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = REPO_ROOT / "runtime" / "host" / "src" / "coop_actor_transform.c"


def _read_src() -> str:
    return SRC.read_text(encoding="utf-8")


def _slice(fn_name: str, src: str) -> str:
    """Return the body of the named function."""
    m = re.search(
        rf"^bool\s+{re.escape(fn_name)}\b[^{{]*\{{",
        src,
        re.MULTILINE,
    )
    if not m:
        return ""
    start = m.end()
    depth = 1
    i = start
    while i < len(src) and depth > 0:
        if src[i] == "{":
            depth += 1
        elif src[i] == "}":
            depth -= 1
        i += 1
    return src[start:i]


def _pose_fix_applied() -> bool:
    """Detect a staged-write fix in bluewake_coop_pose_spawn_offset:
    a staged `BlueWakeCoopPose`, a staged matrix buffer, or an
    output-pointer assignment that sources `staged` after the loop.
    """
    pose_body = _slice("bluewake_coop_pose_spawn_offset", _read_src())
    return (
        re.search(r"BlueWakeCoopPose\s+staged\b", pose_body) is not None
        or re.search(r"\*offset_pose_out\s*=\s*staged\b", pose_body) is not None
        or re.search(r"uint32_t\s+staged\s*\[", pose_body) is not None
    )


def _compose_fix_applied() -> bool:
    """Detect a staged-write fix in bluewake_coop_actor_attachment_compose:
    a prevalidation pass over all three axes before any output store, OR
    a local buffer committed to the output after the loop ends.
    """
    compose_body = _slice("bluewake_coop_actor_attachment_compose", _read_src())

    compose_prevalidated = (
        re.search(
            r"for\s*\([^)]*axis[^)]*\)\s*\{[^}]*finite[^}]*\}\s*"
            r"for\s*\([^)]*axis[^)]*\)\s*\{[^}]*world_position_bits_out",
            compose_body,
            re.DOTALL,
        )
        is not None
    )

    compose_staged_local = (
        re.search(r"uint32_t\s+staged\s*\[", compose_body) is not None
        and re.search(
            r"world_position_bits_out\s*\[\s*\d\s*\]\s*=\s*staged\s*\[",
            compose_body,
        )
        is not None
    )

    return compose_prevalidated or compose_staged_local


_POSE_FIX_APPLIED = _pose_fix_applied()
_COMPOSE_FIX_APPLIED = _compose_fix_applied()
# Legacy alias: the staged-fix regression guard's positive contract test
# uses the compose detector.
_FIX_APPLIED = _COMPOSE_FIX_APPLIED


class PoseSpawnOffsetPartialWriteTest(unittest.TestCase):
    @unittest.skipIf(
        _POSE_FIX_APPLIED,
        "staged-write fix detected — partial-write surface gone",
    )
    def test_pose_output_assigned_before_per_joint_offset_loop(self) -> None:
        body = _slice("bluewake_coop_pose_spawn_offset", _read_src())
        self.assertIn("*offset_pose_out = *pose;", body)

    @unittest.skipIf(
        _POSE_FIX_APPLIED,
        "staged-write fix detected — partial-write surface gone",
    )
    def test_per_joint_write_precedes_finite_check(self) -> None:
        body = _slice("bluewake_coop_pose_spawn_offset", _read_src())
        write_idx = body.find("offset_pose_out->matrices[joint][3] =")
        self.assertGreater(write_idx, 0)
        trailing = body[write_idx:]
        # The inner finite check on the newly-written output
        # follows the write — this is the partial-write window.
        self.assertRegex(
            trailing,
            r"offset_pose_out->matrices\[joint\]\[3\]\s*&\s*0x7F800000u",
        )


class AttachmentComposePartialWriteTest(unittest.TestCase):
    @unittest.skipIf(
        _COMPOSE_FIX_APPLIED,
        "staged-write fix detected — partial-write surface gone",
    )
    def test_output_written_inside_axis_loop(self) -> None:
        body = _slice("bluewake_coop_actor_attachment_compose", _read_src())
        self.assertRegex(
            body,
            r"for\s*\([^)]*axis[^)]*\)\s*\{[^}]*"
            r"world_position_bits_out\[axis\]\s*=",
            msg="axis loop no longer writes output in-line",
        )

    @unittest.skipIf(
        _COMPOSE_FIX_APPLIED,
        "staged-write fix detected — partial-write surface gone",
    )
    def test_finite_check_follows_the_store(self) -> None:
        body = _slice("bluewake_coop_actor_attachment_compose", _read_src())
        store = body.find("world_position_bits_out[axis] =")
        self.assertGreater(store, 0)
        after = body[store:]
        self.assertIn("coop_actor_float_bits_finite(world_position_bits_out[axis])", after)


class AttachmentComposeStagedFixContractTest(unittest.TestCase):
    """When the staged-local fix is applied, every finite check must
    precede every store into world_position_bits_out. Regression guard:
    a future refactor that drops a finite check back into the store loop
    would re-open the partial-write window.
    """

    @unittest.skipUnless(
        _COMPOSE_FIX_APPLIED,
        "pin applies only once the staged-local fix is in place",
    )
    def test_all_finite_checks_precede_every_output_store(self) -> None:
        body = _slice("bluewake_coop_actor_attachment_compose", _read_src())
        last_finite = 0
        for m in re.finditer(r"coop_actor_float_bits_finite\s*\(\s*staged\s*\[",
                             body):
            last_finite = max(last_finite, m.end())
        self.assertGreater(last_finite, 0, "no finite-check-on-staged found")
        first_store = re.search(
            r"world_position_bits_out\s*\[\s*\d\s*\]\s*=\s*staged\s*\[",
            body,
        )
        self.assertIsNotNone(first_store, "no store from staged[] found")
        self.assertLess(
            last_finite,
            first_store.start(),
            "a finite check on staged[] falls after an output store — "
            "partial-write window has been re-opened",
        )


class DocExistsTest(unittest.TestCase):
    def test_doc_banked(self) -> None:
        doc = REPO_ROOT / "docs" / "status" / (
            "COOP_ACTOR_TRANSFORM_PARTIAL_WRITE_ON_ERROR_2026-12-04.md"
        )
        self.assertTrue(doc.exists(), "doc missing")
        text = doc.read_text(encoding="utf-8")
        self.assertIn("pose_spawn_offset", text)
        self.assertIn("attachment_compose", text)


if __name__ == "__main__":
    unittest.main()
