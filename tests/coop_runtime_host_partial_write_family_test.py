"""Family drift-pinner for partial-write-on-error findings in runtime/host.

See docs/status/COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md.

This test does NOT re-express the vulnerable shape of each banked
instance (each has its own fix-contract test). It asserts:

  1. Each banked partial-write-on-error site in runtime/host/src
     still has a corresponding fix-contract test file. A future
     refactor cannot silently delete a fix-contract test.

  2. Each of the three safe disciplines (pre-init-to-sentinel,
     tail-write, staged tmp) still appears somewhere in the
     audited files. If a future regression swaps a helper to the
     vulnerable shape and drops the safe discipline from its
     file, the inventory shrinks and this test fires.
"""

from __future__ import annotations

import pathlib
import re
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC_DIR = REPO_ROOT / "runtime" / "host" / "src"
TESTS_DIR = REPO_ROOT / "tests"
DOCS_DIR = REPO_ROOT / "docs" / "status"


# Banked partial-write-on-error findings: (doc, test).
BANKED_SITES = [
    (
        "COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md",
        "coop_protocol_read_pose_partial_write_test.py",
    ),
    (
        "COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md",
        "coop_protocol_decode_partial_write_test.py",
    ),
    (
        "COOP_PROTOCOL_DECODE_INPUT_PARTIAL_WRITE_2026-12-03.md",
        "coop_protocol_decode_input_partial_write_test.py",
    ),
    (
        "COOP_ACTOR_TRANSFORM_PARTIAL_WRITE_ON_ERROR_2026-12-04.md",
        "coop_actor_transform_partial_write_on_error_test.py",
    ),
]


# Files in scope for the 2026-12-04 sweep.
SWEPT_FILES = [
    "coop_actor_animation.c",
    "coop_actor_birth.c",
    "coop_actor_input.c",
    "coop_actor_lifecycle.c",
    "coop_actor_parent.c",
    "coop_beedle_outbox.c",
    "coop_client.c",
    "coop_crab_effect.c",
    "coop_enemy_death.c",
    "coop_pickup_state.c",
    "coop_pig_feed_txn.c",
    "coop_runtime_birth_authority.c",
    "coop_runtime_identity_index.c",
    "coop_save_progress.c",
    "coop_session_store.c",
    "coop_ship_binding.c",
    "coop_tbox_reward.c",
    "coop_world_state.c",
]


def _read(path: pathlib.Path) -> str:
    return path.read_text(encoding="utf-8")


class BankedSitesHaveFixContractTests(unittest.TestCase):
    """Each banked partial-write finding must retain its doc + test."""

    def test_doc_and_test_still_present(self) -> None:
        for doc_name, test_name in BANKED_SITES:
            with self.subTest(doc=doc_name):
                self.assertTrue(
                    (DOCS_DIR / doc_name).is_file(),
                    f"missing doc: {doc_name}",
                )
                self.assertTrue(
                    (TESTS_DIR / test_name).is_file(),
                    f"missing fix-contract test: {test_name}",
                )


class SafeDisciplinesStillPresent(unittest.TestCase):
    """Each of the three safe disciplines must still appear in-tree.

    If a refactor swaps every helper in one of these files to the
    vulnerable shape without flagging the family doc, the discipline
    inventory shrinks below the expected threshold and this fires.
    """

    def test_pre_init_sentinel_pattern_present(self) -> None:
        """At least three files must pre-init a *_out to a sentinel."""
        # Pattern: *foo_out = 0u;   or   *foo_out = UINT16_MAX;
        rx = re.compile(
            r"\*\w+_out\s*=\s*"
            r"(?:0u?|UINT16_MAX|UINT32_MAX|UINT64_MAX|false|BW_INVALID_SOCKET)\s*;",
        )
        hits = 0
        for name in SWEPT_FILES:
            path = SRC_DIR / name
            if not path.is_file():
                continue
            if rx.search(_read(path)):
                hits += 1
        self.assertGreaterEqual(
            hits,
            3,
            f"pre-init-to-sentinel discipline has thinned to {hits} files",
        )

    def test_staged_tmp_pattern_present_in_session_store(self) -> None:
        """coop_session_store.c must still stage into a *_tmp before commit."""
        src = _read(SRC_DIR / "coop_session_store.c")
        # Three or more tmp-stage malloc + copy-on-success idioms.
        self.assertGreaterEqual(
            len(re.findall(r"malloc\s*\(\s*sizeof\s*\(\s*\*\w+_tmp\s*\)", src)),
            3,
            "session-store outer wrappers lost their staged-tmp pattern",
        )
        self.assertIn("*reducer_out = *reducer_tmp;", src)
        self.assertIn("*world_out = *world_tmp;", src)

    def test_tail_write_pattern_present_in_animation(self) -> None:
        """coop_actor_animation.c helpers must still write *_out only at tail."""
        src = _read(SRC_DIR / "coop_actor_animation.c")
        # Each *_out write must be immediately followed by return true,
        # not preceded by any assignment to *_out earlier in the function.
        # We check a weaker invariant: every "*frame_address_out = ...;"
        # line has "return true;" within the next 2 lines.
        for m in re.finditer(r"\*(?:frame_address|frame_bits|address)_out\s*=", src):
            tail = src[m.end(): m.end() + 200]
            self.assertIn(
                "return true",
                tail,
                "tail-write discipline broken in coop_actor_animation.c near "
                f"byte {m.start()}",
            )


class SweptFilesStillExist(unittest.TestCase):
    """If a swept file is deleted or renamed, the family inventory is stale."""

    def test_all_swept_files_present(self) -> None:
        missing = [n for n in SWEPT_FILES if not (SRC_DIR / n).is_file()]
        self.assertEqual(
            missing,
            [],
            f"swept files no longer present: {missing} — re-sweep "
            "runtime/host/src for partial-write-on-error and refresh "
            "COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md",
        )


if __name__ == "__main__":
    unittest.main()
