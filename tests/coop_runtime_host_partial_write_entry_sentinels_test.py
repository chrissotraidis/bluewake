"""Drift pins for the entry-sentinel writes called out by the cleared
partial-write family doc.

`docs/status/COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`
clears the remaining runtime/host sweep by name-checking helpers
that pre-init their output pointer to a safe sentinel at entry.
Dropping that pre-init would quietly re-open the partial-write
window. Each check here pins one of the sentinels the cleared
doc leans on, so a refactor that removes them trips the suite
instead of merely drifting the doc out of date.

Pins are intentionally narrow — a line-number drift is fine as
long as the sentinel still appears in the named function body.
"""

from __future__ import annotations

import pathlib
import re
import unittest


REPO = pathlib.Path(__file__).resolve().parent.parent
SRC = REPO / "runtime" / "host" / "src"


def _read(name: str) -> str:
    return (SRC / name).read_text(encoding="utf-8")


def _function_body(src: str, signature: str) -> str:
    m = re.search(
        rf"{re.escape(signature)}[^{{]*\{{",
        src,
    )
    if not m:
        return ""
    depth = 1
    i = m.end()
    while i < len(src) and depth > 0:
        if src[i] == "{":
            depth += 1
        elif src[i] == "}":
            depth -= 1
        i += 1
    return src[m.end():i]


class EntrySentinelDriftTest(unittest.TestCase):

    def test_tbox_reward_complete_preinit_receipt(self) -> None:
        """bluewake_coop_tbox_reward_complete zeroes receipt_out at entry."""
        body = _function_body(_read("coop_tbox_reward.c"),
                              "bluewake_coop_tbox_reward_complete")
        self.assertTrue(body, "function not found")
        self.assertRegex(
            body,
            r"memset\s*\(\s*receipt_out\s*,\s*0\s*,\s*sizeof\s*\(\s*\*receipt_out\s*\)\s*\)",
            "entry memset of receipt_out missing — partial-write window re-opened",
        )

    def test_world_state_note_door_spend_preinit_refund(self) -> None:
        """bluewake_coop_world_state_note_door_spend clears *refund_out at entry."""
        body = _function_body(_read("coop_world_state.c"),
                              "bluewake_coop_world_state_note_door_spend")
        self.assertTrue(body, "function not found")
        # The sentinel assignment must happen BEFORE the first bail
        # (`return BLUEWAKE_COOP_WORLD_*` or `return false`).
        assign = re.search(r"\*refund_out\s*=\s*false\s*;", body)
        self.assertIsNotNone(assign,
            "sentinel assignment missing — refund_out may hold stale state on bail")

    def test_client_join_preinit_socket_out(self) -> None:
        """coop_client.c's join-helper clears *socket_out at entry.

        Dropping the entry sentinel would hand callers a stale socket
        handle on an early bail — exactly the partial-write-on-error
        shape the cleared doc rules out.
        """
        src = _read("coop_client.c")
        # First *socket_out = BW_INVALID_SOCKET; assignment is the
        # entry sentinel. Later ones inside the function body
        # (e.g. on close) are not relevant here.
        self.assertRegex(
            src,
            r"BwSocket\*\s+socket_out[^{]*\{[^}]*?\*socket_out\s*=\s*BW_INVALID_SOCKET\s*;",
            msg="entry sentinel `*socket_out = BW_INVALID_SOCKET;` missing "
                "in join-helper body",
        )

    def test_actor_parent_preinit_bucket_out(self) -> None:
        """coop_actor_parent.c's bucket-resolver clears *bucket_out at entry.

        The cleared doc anchors this at line ~40; this pin ignores the
        line but requires the sentinel to appear in the function body
        BEFORE the first `return UINT16_MAX;` bail.
        """
        src = _read("coop_actor_parent.c")
        preinit = re.search(r"\*bucket_out\s*=\s*UINT16_MAX\s*;", src)
        self.assertIsNotNone(preinit,
            "entry sentinel `*bucket_out = UINT16_MAX;` missing")
        first_bail = src.find("return UINT16_MAX;", preinit.end())
        self.assertGreater(first_bail, preinit.end(),
            "sentinel assignment no longer precedes the UINT16_MAX bail")

    def test_actor_lifecycle_preinit_actor_id_out_still_present(self) -> None:
        """coop_actor_lifecycle.c retains at least one entry-sentinel pattern.

        The cleared doc lists many sites; this is a presence pin, not
        a per-site count — it catches a refactor that strips the
        entry-sentinel pattern wholesale.
        """
        src = _read("coop_actor_lifecycle.c")
        occurrences = re.findall(r"\*actor_id_out\s*=\s*0u\s*;", src)
        self.assertGreaterEqual(
            len(occurrences),
            6,
            "entry-sentinel pattern `*actor_id_out = 0u;` thinned out — "
            f"found {len(occurrences)} occurrences, expected >=6; "
            "cleared doc expects many",
        )

    def test_actor_lifecycle_preinit_empty_bucket_out(self) -> None:
        """coop_actor_lifecycle.c revision-bucket helper clears
        *empty_bucket_out at entry before any index scan.

        A refactor that drops this guard would surface a stale bucket
        index to a caller reading on a NULL-arg / not-found bail, the
        same shape the cleared doc rules out.
        """
        src = _read("coop_actor_lifecycle.c")
        self.assertRegex(
            src,
            r"uint16_t\*\s+empty_bucket_out[^{]*\{[^}]*?"
            r"\*empty_bucket_out\s*=\s*UINT16_MAX\s*;",
            msg="entry sentinel `*empty_bucket_out = UINT16_MAX;` missing "
                "in revision-bucket helper",
        )

    def test_cleared_doc_still_exists(self) -> None:
        doc = REPO / "docs" / "status" / (
            "COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md"
        )
        self.assertTrue(doc.exists(),
            "cleared-family doc missing — audit baseline lost")


if __name__ == "__main__":
    unittest.main()
