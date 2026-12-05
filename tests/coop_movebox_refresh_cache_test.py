"""Source contract for content-based Movebox replica refresh deduplication."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
    encoding="utf-8"
)


class MoveboxRefreshCacheTests(unittest.TestCase):
    def test_replica_refresh_cache_uses_movebox_state_not_frame_revision(self):
        start = MAIN.index("typedef struct BlueWakeCoopMoveboxReplicaRefresh {")
        end = MAIN.index("} BlueWakeCoopMoveboxReplicaRefresh;", start)
        cache_type = MAIN[start:end]
        self.assertIn("BlueWakeCoopActorSnapshot state;", cache_type)
        self.assertNotIn("revision", cache_type)

        start = MAIN.index("static u32 host_coop_movebox_replica_refresh_begin(")
        end = MAIN.index("static u32 host_coop_guest_call_kamome_set_anm(", start)
        refresh = MAIN[start:end]
        self.assertIn("bluewake_coop_movebox_refresh_state_equal(", refresh)
        self.assertNotIn("applied->revision", refresh)
        self.assertIn("g_coop_movebox_refresh_pending_state = *snapshot;", refresh)

        start = MAIN.index(
            "if (g_coop_guest_call_stage ==\n"
            "                COOP_GUEST_CALL_WAIT_MOVEBOX_SET_MTX ||"
        )
        end = MAIN.index(
            "if (g_coop_guest_call_stage ==\n"
            "                COOP_GUEST_CALL_WAIT_SWHEAVY_SET_MTX",
            start,
        )
        completion = MAIN[start:end]
        self.assertIn("applied->state = g_coop_movebox_refresh_pending_state;",
                      completion)


if __name__ == "__main__":
    unittest.main()
