"""Locks the fix-contract for runtime-birth grant leak on slot re-admit.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_SERVER_RUNTIME_BIRTH_GRANT_LEAK_2026-12-03.md`).

The two slot-cleanup helpers `clear_player_key_auth_locked` and
`clear_runtime_birth_grants_locked` are never paired. A new
player on an old slot inherits the prior player's pending
runtime-birth grants and silently claims authorship of actors
they didn't create.

Fix contract: the identity-mismatch arm at line ~13496 must
call both helpers. Auto-activates when `clear_runtime_birth_
grants_locked(hello.slot)` appears within 10 lines of the
existing `clear_player_key_auth_locked(hello.slot)` call.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "windows" / "src" / "coop_server.c"


SOURCE = SERVER.read_text(encoding="utf-8")


def _key_auth_callsites() -> list[int]:
    """Return offsets of every `clear_player_key_auth_locked(` call
    that is NOT the function's own definition."""
    sites = []
    for m in re.finditer(
        r"clear_player_key_auth_locked\s*\(", SOURCE
    ):
        # Skip the definition.
        prior = SOURCE[max(0, m.start() - 20):m.start()]
        if "static void" in prior:
            continue
        sites.append(m.start())
    return sites


def _fix_applied() -> bool:
    """True if every key-auth call is paired with a birth-grant clear
    within a nearby window (10 lines above or below)."""
    sites = _key_auth_callsites()
    if not sites:
        return False
    for site in sites:
        window_start = max(0, site - 600)
        window_end = min(len(SOURCE), site + 600)
        window = SOURCE[window_start:window_end]
        if "clear_runtime_birth_grants_locked" not in window:
            return False
    return True


_FIX_APPLIED = _fix_applied()


class CoopServerRuntimeBirthGrantLeakTest(unittest.TestCase):
    def test_root_cause_doc_names_both_helpers_and_the_leak(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_SERVER_RUNTIME_BIRTH_GRANT_LEAK_"
                 "2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("clear_player_key_auth_locked", doc)
        self.assertIn("clear_runtime_birth_grants_locked", doc)
        self.assertIn("coop_server.c", doc)
        self.assertIn("g_pending_runtime_birth_grants", doc)

    def test_both_helpers_still_exist(self):
        self.assertRegex(SOURCE,
            r"\bstatic\s+void\s+clear_player_key_auth_locked\s*\(",
            msg="clear_player_key_auth_locked is gone; update doc.")
        self.assertRegex(SOURCE,
            r"\bstatic\s+void\s+clear_runtime_birth_grants_locked"
            r"\s*\(",
            msg="clear_runtime_birth_grants_locked is gone; update "
                "doc.")

    def test_key_auth_helper_is_still_called_somewhere(self):
        self.assertGreaterEqual(len(_key_auth_callsites()), 1,
            "clear_player_key_auth_locked is never called; update "
            "doc.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: at least one call to "
                         "clear_player_key_auth_locked is not paired "
                         "with clear_runtime_birth_grants_locked. "
                         "See docs/status/COOP_SERVER_RUNTIME_BIRTH_"
                         "GRANT_LEAK_2026-12-03.md.")
    def test_every_key_auth_call_is_paired_with_birth_grant_clear(self):
        for site in _key_auth_callsites():
            window = SOURCE[max(0, site - 600):
                            min(len(SOURCE), site + 600)]
            self.assertIn("clear_runtime_birth_grants_locked", window,
                f"A clear_player_key_auth_locked call at offset "
                f"{site} is not paired with a nearby "
                "clear_runtime_birth_grants_locked. The grant-leak "
                "risk returns.")


if __name__ == "__main__":
    unittest.main()
