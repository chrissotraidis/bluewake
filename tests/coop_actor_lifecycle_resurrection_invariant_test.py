"""Pins the resurrection guard inside bluewake_coop_actor_revision_update.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_ACTOR_LIFECYCLE_RESURRECTION_INVARIANT_2026-12-03.md`).

The function handles a same-revision tombstone → live transition
by relying on `guest_actor != entry->guest_actor` as the local
evidence of a new incarnation. That guard is load-bearing: it
depends on the retail allocator not recycling a just-freed slot
within the same retrace for an identical-signature respawn.

The guard is not tested anywhere. If a future refactor drops or
loosens the `guest_actor != entry->guest_actor` check without a
replacement, a legitimate respawn would be silently refused and
peers would see an invisible actor until its next-retrace revision
bump.

This test pins the current guard shape. It is an ACTIVE test (not
a fix-contract auto-skipper) because the current code is the one
the doc declares correct; a refactor that changes the shape has
to update this test deliberately.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
LIFECYCLE = ROOT / "runtime" / "host" / "src" / "coop_actor_lifecycle.c"


class CoopActorLifecycleResurrectionInvariantTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = LIFECYCLE.read_text(encoding="utf-8")
        # Find the definition (not the forward declaration) by
        # locating the signature followed by `{`.
        sig_match = re.search(
            r"^[^\n]*bluewake_coop_actor_revision_update\s*\("
            r"[^;{]*\)\s*\{",
            cls.source, re.MULTILINE)
        assert sig_match is not None, (
            "bluewake_coop_actor_revision_update definition not found")
        start = sig_match.start()
        # Walk braces from the first `{` to balance.
        brace_start = cls.source.index("{", sig_match.end() - 1)
        depth = 0
        end = len(cls.source)
        for i in range(brace_start, len(cls.source)):
            ch = cls.source[i]
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0:
                    end = i + 1
                    break
        cls.body = cls.source[start:end]

    def test_function_is_still_the_revision_tracker(self):
        # Sanity: if the function is renamed or deleted, this test
        # file needs to be updated with the doc.
        self.assertIn("bluewake_coop_actor_revision_update",
                      self.source,
                      "The revision tracker function was renamed or "
                      "removed; update the root-cause doc and this "
                      "test file together.")

    def test_resurrection_guard_still_checks_distinct_guest_actor(self):
        # The exact guard shape the root-cause doc pins:
        #   entry->active == 0u && active == 1u &&
        #   guest_actor != entry->guest_actor
        # followed by an `accept_revision` or equivalent success tag.
        # Match flexibly on whitespace but require all three terms in
        # one logical block.
        guard_re = re.compile(
            r"entry->active\s*==\s*0u\s*&&\s*"
            r"active\s*==\s*1u\s*&&\s*"
            r"guest_actor\s*!=\s*entry->guest_actor",
            re.DOTALL,
        )
        self.assertRegex(
            self.body, guard_re,
            "The resurrection guard "
            "`entry->active==0u && active==1u && "
            "guest_actor != entry->guest_actor` has been changed. If "
            "this is deliberate, update the root-cause doc at "
            "docs/status/COOP_ACTOR_LIFECYCLE_RESURRECTION_"
            "INVARIANT_2026-12-03.md AND add replacement evidence "
            "that distinguishes a new incarnation from a stale "
            "tombstone.")

    def test_guard_is_followed_by_the_accept_tag_or_equivalent(self):
        # The `goto accept_revision` on success — flag if the goto
        # vanishes without being replaced by a labelled success return
        # inside the same guard block.
        guard_start = re.search(
            r"entry->active\s*==\s*0u\s*&&\s*active\s*==\s*1u\s*&&\s*"
            r"guest_actor\s*!=\s*entry->guest_actor",
            self.body, re.DOTALL)
        self.assertIsNotNone(guard_start)
        tail = self.body[guard_start.end():guard_start.end() + 200]
        # Expect either `goto accept_revision` or an explicit early
        # true return inside the same block.
        self.assertTrue(
            "goto accept_revision" in tail or "return true" in tail,
            "The resurrection guard no longer reaches an accept path. "
            "That means legitimate respawns would be refused.")


if __name__ == "__main__":
    unittest.main()
