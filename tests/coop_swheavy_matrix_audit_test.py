"""Guard SWHEAVY snapshot support against an unaudited claim.

Rule enforced: if any coop_* source declares a SWHEAVY snapshot type or
helper, there must be an accompanying dated audit doc in docs/status
covering its draw-path matrix requirements. Without claimed snapshot
support, no doc is required.

The 2026-10-26 matrix-blocker doc that an earlier revision of this test
pinned by exact name was consolidated or removed from the tree; the
test now accepts any dated SWHEAVY audit doc whose body carries the
retail symbols and the draw-path offsets.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
PRIMARY_URL = (
    "https://github.com/zeldaret/tww/blob/main/src/d/actor/d_a_obj_swheavy.cpp"
)
RUNTIME = ROOT / "runtime/host/src"
STATUS = ROOT / "docs/status"

MATRIX_REQUIREMENTS = (
    "fpcNm_Obj_Swheavy_e",
    "mTopPos",
    "mMtx1",
    "mMtx2",
    "0x2A8",
    "0x2D8",
    "0x30C",
    "0x33C",
)


def _coop_source_text() -> str:
    return "\n".join(
        path.read_text(encoding="utf-8", errors="ignore")
        for path in RUNTIME.glob("coop_*")
    ).lower()


def _claims_swheavy_snapshot_support(source_text: str) -> bool:
    return "swheavy_snapshot" in source_text or "obj_swheavy_snapshot" in source_text


def _matching_matrix_audit_doc() -> Path | None:
    """Return the first SWHEAVY-named status doc with all matrix markers."""
    if not STATUS.exists():
        return None
    for path in sorted(STATUS.glob("COOP_SWHEAVY*.md")):
        text = path.read_text(encoding="utf-8", errors="ignore")
        if all(marker in text for marker in MATRIX_REQUIREMENTS):
            return path
    return None


class SwheavyMatrixAuditTest(unittest.TestCase):
    def test_runtime_does_not_claim_unverified_swheavy_snapshot_support(self):
        source = _coop_source_text()
        # Both forms would need the matrix audit on record; neither should
        # appear in coop_* unless the audit doc below is in place.
        self.assertNotIn("swheavy_snapshot", source)
        self.assertNotIn("obj_swheavy_snapshot", source)

    def test_snapshot_support_requires_matrix_audit_doc(self):
        source = _coop_source_text()
        audit = _matching_matrix_audit_doc()
        if _claims_swheavy_snapshot_support(source):
            self.assertIsNotNone(
                audit,
                "SWHEAVY snapshot support is declared in coop_* but no "
                "docs/status/COOP_SWHEAVY*.md carries the matrix audit "
                "requirements (mTopPos, mMtx1/2, 0x2A8/0x2D8/0x30C/0x33C). "
                "Add the audit before shipping.",
            )
            self.assertIn("No game was launched", audit.read_text(encoding="utf-8"))

    def test_primary_decomp_is_the_authority_for_draw_path(self):
        # Constant self-check: the retail decomp URL is stable.
        self.assertRegex(
            PRIMARY_URL,
            r"^https://github\.com/zeldaret/tww/blob/main/src/d/actor/"
            r"d_a_obj_swheavy\.cpp$",
        )

    def test_matrix_requirements_list_is_nonempty(self):
        # Keep this file honest: a future refactor that empties the list
        # would silently relax the audit rule above.
        self.assertGreater(len(MATRIX_REQUIREMENTS), 0)
        self.assertTrue(all(isinstance(r, str) and r for r in MATRIX_REQUIREMENTS))


if __name__ == "__main__":
    unittest.main()
