"""Pin that WORLD_FULL has no recovery lane in the server tree.

See docs/status/COOP_SERVER_WORLD_FULL_NO_RECOVERY_PATH_2026-12-04.md.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path


REPO = Path(__file__).resolve().parents[1]
SERVER = REPO / "windows" / "src" / "coop_server.c"
WORLD_STATE = REPO / "runtime" / "host" / "src" / "coop_world_state.c"


def _read(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace")


def _fix_applied() -> bool:
    """Treat the doc as retired when either a RETRY_LATER wire variant is
    used in the generic dispatcher, or a world-state rebroadcast lane
    appears anywhere in the server tree."""
    server = _read(SERVER)
    if re.search(r"BLUEWAKE_COOP_WORLD_EVENT_RESULT_RETRY_LATER", server):
        return True
    recovery_patterns = (
        r"\bworld_resync\b",
        r"\brepublish_world\b",
        r"\bworld_state_broadcast\b",
        r"\bsend_world_state\b",
        r"\bfull_state_sync\b",
        r"\bworld_objects_broadcast\b",
    )
    return any(re.search(pat, server) for pat in recovery_patterns)


_FIX_APPLIED = _fix_applied()


@unittest.skipUnless(
    not _FIX_APPLIED,
    "WORLD_FULL recovery lane present; drift-pinner retired.",
)
class CoopServerWorldFullNoRecoveryPathTest(unittest.TestCase):
    def test_three_world_full_return_sites(self) -> None:
        """Exactly three `return BLUEWAKE_COOP_WORLD_FULL` sites exist."""
        server = _read(SERVER)
        world_state = _read(WORLD_STATE)
        pattern = re.compile(r"return\s+BLUEWAKE_COOP_WORLD_FULL\s*;")
        self.assertEqual(
            len(pattern.findall(server)),
            1,
            "coop_server.c must have exactly one WORLD_FULL return "
            "(pending-pickup at :2333); new ones need a recovery lane.",
        )
        self.assertEqual(
            len(pattern.findall(world_state)),
            2,
            "coop_world_state.c must have exactly two WORLD_FULL returns "
            "(TRANSIENT_SWITCH + generic new-object); new ones need "
            "a recovery lane.",
        )

    def test_ack_advances_on_any_nondurable_result(self) -> None:
        """The generic dispatcher still advances world_event_acknowledged
        on any non-durable-failure path (including WORLD_FULL)."""
        server = _read(SERVER)
        self.assertRegex(
            server,
            r"!durable_commit_failure\s*&&\s*proposal\.event_id\s*>\s*"
            r"g_shared_frame\.world_event_acknowledged\[slot\]",
            "Generic dispatcher must still gate ack-advance on "
            "durable_commit_failure only — adding a RETRY_LATER branch "
            "that skips ack-advance will trip _FIX_APPLIED and retire "
            "this test.",
        )

    def test_rejected_covers_world_full(self) -> None:
        """Non-APPLIED/non-DUPLICATE results still map to REJECTED."""
        server = _read(SERVER)
        self.assertRegex(
            server,
            r"apply_result\s*==\s*BLUEWAKE_COOP_WORLD_APPLIED\s*\|\|\s*"
            r"apply_result\s*==\s*BLUEWAKE_COOP_WORLD_DUPLICATE",
            "ACCEPTED/REJECTED fork at coop_server.c:~12507 must still "
            "collapse WORLD_FULL into the REJECTED side.",
        )

    def test_no_resync_or_rebroadcast_identifiers(self) -> None:
        """No client-triggered re-observe lane exists today."""
        server = _read(SERVER)
        forbidden = (
            "world_resync",
            "republish_world",
            "world_state_broadcast",
            "send_world_state",
            "full_state_sync",
            "world_objects_broadcast",
        )
        for ident in forbidden:
            # Allow the identifier only if it appears as an isolated word
            # in a comment line. The simpler safeguard: if present, the
            # whole test class skips via _FIX_APPLIED.
            self.assertNotRegex(
                server,
                rf"\b{ident}\b",
                f"Found `{ident}` in coop_server.c — a recovery lane "
                "may have landed. Retire this test by verifying "
                "_FIX_APPLIED detects the new identifier.",
            )


if __name__ == "__main__":
    unittest.main()
