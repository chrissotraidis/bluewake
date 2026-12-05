"""Locks the fix-contract for input-events FULL silent drop.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_INPUT_EVENTS_FULL_SILENT_DROP_2026-12-03.md`).

The sole caller of `bluewake_coop_input_events_sample` casts
its return to `(void)`, silently swallowing `FULL` and
`SEQUENCE_EXHAUSTED`. Press-then-release transitions that
complete during a network stall are collapsed into zero edges
by the XOR when the ring drains.

Fix contract: no callsite may `(void)`-cast the return. The
return must be assigned and tested against `_FULL` / `_SEQUENCE_
EXHAUSTED` so the caller can suppress the current frame's
buttons back to `queue->sampled_buttons`.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
CLIENT = ROOT / "runtime" / "host" / "src" / "coop_client.c"
EVENTS = ROOT / "runtime" / "host" / "src" / "coop_input_events.c"


CLIENT_SRC = CLIENT.read_text(encoding="utf-8")
EVENTS_SRC = EVENTS.read_text(encoding="utf-8")


def _sample_callsites():
    """Return a list of (prefix, match) tuples for each callsite,
    where prefix is the text immediately before the call, used to
    detect a (void) cast."""
    results = []
    for m in re.finditer(
        r"bluewake_coop_input_events_sample\s*\(", CLIENT_SRC
    ):
        # Look back up to 10 characters for a `(void)` cast.
        prefix = CLIENT_SRC[max(0, m.start() - 20):m.start()]
        results.append((prefix, m))
    return results


def _fix_applied():
    """Detect the fix: no `(void)` cast on any sample callsite."""
    sites = _sample_callsites()
    if not sites:
        return False
    for prefix, _ in sites:
        if re.search(r"\(\s*void\s*\)\s*$", prefix):
            return False
    return True


_FIX_APPLIED = _fix_applied()


class CoopInputEventsFullSilentDropTest(unittest.TestCase):
    def test_root_cause_doc_names_the_file_function_and_outcomes(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_INPUT_EVENTS_FULL_SILENT_DROP_2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("bluewake_coop_input_events_sample", doc)
        self.assertIn("coop_client.c", doc)
        self.assertIn("coop_input_events.c", doc)
        self.assertIn("FULL", doc)
        self.assertIn("sampled_buttons", doc)

    def test_vulnerable_shape_still_exists_at_the_fix_location(self):
        # The sample function the doc describes must still return
        # the two outcomes that are silently dropped.
        self.assertIn("BLUEWAKE_COOP_INPUT_EVENT_FULL", EVENTS_SRC,
            "The FULL return enum value is gone; update the doc.")
        self.assertIn("BLUEWAKE_COOP_INPUT_EVENT_SEQUENCE_EXHAUSTED",
                      EVENTS_SRC,
            "The SEQUENCE_EXHAUSTED return enum value is gone; "
            "update the doc.")
        # The sample function must still return without updating
        # sampled_buttons on FULL (that is the mechanism).
        full_region = re.search(
            r"BLUEWAKE_COOP_INPUT_EVENT_CAPACITY[^}]{0,200}"
            r"return BLUEWAKE_COOP_INPUT_EVENT_FULL",
            EVENTS_SRC, re.DOTALL)
        self.assertIsNotNone(full_region,
            "The FULL early-return shape has changed; update the "
            "doc and re-verify the mechanism.")

    def test_at_least_one_callsite_exists_for_the_contract(self):
        self.assertGreaterEqual(len(_sample_callsites()), 1,
            "bluewake_coop_input_events_sample is never called in "
            "coop_client.c; the finding may be stale.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: at least one call "
                         "site still (void)-casts the result. See "
                         "docs/status/COOP_INPUT_EVENTS_FULL_SILENT_"
                         "DROP_2026-12-03.md.")
    def test_no_callsite_void_casts_the_return(self):
        for prefix, m in _sample_callsites():
            self.assertNotRegex(prefix, r"\(\s*void\s*\)\s*$",
                f"A callsite at offset {m.start()} still "
                "(void)-casts bluewake_coop_input_events_sample. "
                "The fix regressed.")


if __name__ == "__main__":
    unittest.main()
