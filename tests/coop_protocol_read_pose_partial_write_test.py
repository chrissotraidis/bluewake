"""Locks the fix-contract for read_pose partial-write on NaN/Inf bail.

Captured 2026-12-04 from a fork audit (see
`docs/status/COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md`).

`read_pose` at coop_protocol.c:3008-3030 writes
`pose->joint_count = count;` BEFORE the matrix-decode loop, and
writes `pose->matrices[joint][word] = bits;` BEFORE testing the
word's Inf/NaN bit pattern. On a NaN/Inf hit the function
returns false with a half-populated `*pose`.

Fix: decode into a local staging struct, then publish on
success.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
PROTO = ROOT / "runtime" / "host" / "src" / "coop_protocol.c"

SOURCE = PROTO.read_text(encoding="utf-8")


def _read_pose_slice() -> str | None:
    """Return the full body of `read_pose`, brace-walked from the
    function's opening `{`."""
    m = re.search(
        r"static\s+bool\s+read_pose\s*\([^)]*\)\s*\{",
        SOURCE)
    if m is None:
        return None
    depth = 0
    start = m.end() - 1  # at the `{`
    for i in range(start, len(SOURCE)):
        c = SOURCE[i]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return SOURCE[start:i + 1]
    return None


def _vulnerable_shape_present(slice_text: str) -> bool:
    """The vulnerable shape writes `pose->joint_count = count;`
    somewhere in the slice AND writes `pose->matrices[...][...] = ...;`
    textually before the NaN-check `return false;`.
    """
    if slice_text is None:
        return False
    if not re.search(r"pose\s*->\s*joint_count\s*=\s*count\s*;",
                     slice_text):
        return False
    nan_check = re.search(
        r"0x7F800000u\s*\)\s*==\s*0x7F800000u\s*\)\s*\n?\s*return\s+false\s*;",
        slice_text, re.DOTALL)
    if nan_check is None:
        return False
    before = slice_text[:nan_check.start()]
    return bool(re.search(
        r"pose\s*->\s*matrices\s*\[[^\]]+\]\s*\[[^\]]+\]\s*=",
        before))


def _fix_applied_shape(slice_text: str) -> bool:
    """Detect the staged-write fix shape:

    - a local `BlueWakeCoopPose` staging struct declared inside
      the function
    - a final `*pose = <staging-name>;` assignment
    - the NaN check now precedes the only write to `<staging-name>.matrices[...]`
      (i.e. no `pose->matrices` writes anywhere in the slice)
    """
    if slice_text is None:
        return False
    staging = re.search(
        r"BlueWakeCoopPose\s+(\w+)\s*;",
        slice_text)
    if staging is None:
        return False
    name = staging.group(1)
    if not re.search(
            rf"\*\s*pose\s*=\s*{re.escape(name)}\s*;",
            slice_text):
        return False
    if re.search(
            r"pose\s*->\s*matrices\s*\[",
            slice_text):
        return False
    return True


_SLICE = _read_pose_slice()
_FIX_APPLIED = _SLICE is not None and _fix_applied_shape(_SLICE)


class CoopProtocolReadPosePartialWriteTest(unittest.TestCase):
    def test_root_cause_doc_names_the_function_and_lines(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_"
                 "2026-12-04.md"
               ).read_text(encoding="utf-8")
        self.assertIn("read_pose", doc)
        self.assertIn("coop_protocol.c:3008", doc)
        self.assertIn("0x7F800000u", doc)

    def test_read_pose_function_is_still_present(self):
        self.assertIsNotNone(_SLICE,
            "read_pose function body not found in coop_protocol.c; "
            "update doc and test.")

    def test_nan_check_is_still_the_bail_pattern(self):
        self.assertIsNotNone(_SLICE)
        self.assertIn("0x7F800000u", _SLICE,
            "The IEEE-754 Inf/NaN bit-pattern check at the heart "
            "of this finding is gone; re-verify the mechanism.")

    @unittest.skipUnless(not _FIX_APPLIED,
                         "Fix applied: staged-write pattern "
                         "detected; the vulnerable-shape check "
                         "is no longer meaningful.")
    def test_vulnerable_shape_still_exists_at_the_fix_location(self):
        self.assertTrue(_vulnerable_shape_present(_SLICE),
            "The vulnerable partial-write shape is no longer at "
            "the documented location. If this is because the fix "
            "landed, _FIX_APPLIED should have caught it; if the "
            "function was rewritten, update the doc and test.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: read_pose still "
                         "writes pose->joint_count and "
                         "pose->matrices before the NaN check. "
                         "See docs/status/COOP_PROTOCOL_READ_POSE_"
                         "PARTIAL_WRITE_2026-12-04.md.")
    def test_read_pose_stages_writes_before_publishing(self):
        self.assertFalse(_vulnerable_shape_present(_SLICE),
            "Fix regressed: read_pose is writing through *pose "
            "again before the NaN check can bail. Partial-write "
            "contract violation returns.")


if __name__ == "__main__":
    unittest.main()
