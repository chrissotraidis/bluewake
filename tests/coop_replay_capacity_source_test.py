import pathlib
import re
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class ReplayCapacitySourceTest(unittest.TestCase):
    def test_client_mailbox_uses_the_maximum_durable_replay_bound(self):
        source = (ROOT / "runtime/host/src/coop_client.c").read_text()
        self.assertRegex(
            source,
            re.compile(
                r"g_pending_world_events\s*\[\s*"
                r"BLUEWAKE_COOP_CLIENT_REPLAY_EVENT_CAPACITY\s*\]"
            ),
        )


if __name__ == "__main__":
    unittest.main()
