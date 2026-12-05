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


def _fix_applied() -> bool:
    """Detect a staged-write fix in either helper.

    For pose_spawn_offset: a staged `BlueWakeCoopPose`
    local that is assigned to the output pointer only
    after the joint loop.

    For attachment_compose: a prevalidation pass over all
    three axes before any output store, OR a local float
    buffer committed to the output after the loop ends.
    """
    src = _read_src()
    pose_body = _slice("bluewake_coop_pose_spawn_offset", src)
    compose_body = _slice("bluewake_coop_actor_attachment_compose", src)

    pose_staged = (
        re.search(r"BlueWakeCoopPose\s+staged\b", pose_body) is not None
        or re.search(r"\*offset_pose_out\s*=\s*staged\b", pose_body) is not None
    )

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

    return pose_staged or compose_prevalidated or compose_staged_local


_FIX_APPLIED = _fix_applied()


class PoseSpawnOffsetPartialWriteTest(unittest.TestCase):
    @unittest.skipIf(
        _FIX_APPLIED,
        "staged-write fix detected — partial-write surface gone",
    )
    def test_pose_output_assigned_before_per_joint_offset_loop(self) -> None:
        body = _slice("bluewake_coop_pose_spawn_offset", _read_src())
        self.assertIn("*offset_pose_out = *pose;", body)

    @unittest.skipIf(
        _FIX_APPLIED,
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
        _FIX_APPLIED,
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
        _FIX_APPLIED,
        "staged-write fix detected — partial-write surface gone",
    )
    def test_finite_check_follows_the_store(self) -> None:
        body = _slice("bluewake_coop_actor_attachment_compose", _read_src())
        store = body.find("world_position_bits_out[axis] =")
        self.assertGreater(store, 0)
        after = body[store:]
        self.assertIn("coop_actor_float_bits_finite(world_position_bits_out[axis])", after)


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
