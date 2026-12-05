"""Source-level guard for keeping local play alive during relay recovery."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
CLIENT = ROOT / "runtime" / "host" / "src" / "coop_client.c"


class CoopClientReconnectRecoveryTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = CLIENT.read_text(encoding="utf-8")

    def test_transient_timeout_remains_retryable(self):
        start = self.source.index("static ClientJoinResult join_server_bounded(")
        end = self.source.index("static bool reconnect_client_transport(", start)
        join = self.source[start:end]
        self.assertIn("g_last_error = \"server is temporarily unavailable", join)
        self.assertIn("return CLIENT_JOIN_RETRY;", join)

        start = self.source.index("static bool reconnect_client_transport(")
        end = self.source.index("#if defined(_WIN32)\nstatic DWORD WINAPI network_worker", start)
        reconnect = self.source[start:end]
        self.assertIn("while (atomic_load_explicit(&g_worker_running", reconnect)
        retry = reconnect.index("if (result == CLIENT_JOIN_RETRY)")
        retry_end = reconnect.index("if (!set_timeouts", retry)
        self.assertIn("keeping local play active and retrying", reconnect[retry:retry_end])
        self.assertIn("continue;", reconnect[retry:retry_end])
        self.assertIn("if (result == CLIENT_JOIN_PERMANENT)\n            return false;", reconnect)

    def test_reconnect_requeues_only_latest_absolute_swheavy_state(self):
        start = self.source.index("static bool reconnect_client_transport(")
        end = self.source.index("#if defined(_WIN32)\nstatic DWORD WINAPI network_worker", start)
        reconnect = self.source[start:end]
        self.assertIn("g_next_frame = 0u;", reconnect)
        self.assertIn("memset(&g_pending_input, 0, sizeof(g_pending_input));", reconnect)
        self.assertIn("client_requeue_swheavy_events_locked();", reconnect)
        self.assertLess(
            reconnect.index("client_requeue_swheavy_events_locked();"),
            reconnect.index("client_queue_beedle_replay_locked()"),
        )
        self.assertIn("g_suppress_input_until_neutral = true;", reconnect)
        self.assertIn("g_reconnect_in_progress, false", reconnect)

        start = self.source.index("static void client_requeue_swheavy_events_locked(")
        end = self.source.index("static void client_cache_beedle_trade_result_locked(", start)
        requeue = self.source[start:end]
        self.assertIn(
            "pending->kind != BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE", requeue
        )
        self.assertIn("retained[match] = *pending;", requeue)
        self.assertIn("retained[i].event_id = g_next_world_event_id++;", requeue)
        self.assertIn("retained[i].origin_slot = g_slot;", requeue)
        self.assertIn("pending->source_parameters", requeue)
        self.assertIn("pending->stage_name", requeue)

    def test_game_thread_keeps_ticking_while_reconnect_handshake_runs(self):
        start = self.source.index("bool bluewake_coop_client_exchange(")
        end = self.source.index("bool bluewake_coop_client_connected(", start)
        exchange = self.source[start:end]
        self.assertIn("if (atomic_load_explicit(&g_reconnect_in_progress", exchange)
        self.assertIn("*frame_out = local_frame;", exchange)
        self.assertIn("return true;", exchange)

    def test_initial_join_still_uses_success_enum_and_does_not_require_worker(self):
        self.assertIn(
            "join_server_bounded(address, port, hello, 0u, false, &g_socket,\n"
            "                            &ready) != CLIENT_JOIN_OK",
            self.source,
        )

    def test_one_shot_transport_drop_hook_is_opt_in_and_reconnect_is_reported(self):
        self.assertIn("BLUEWAKE_COOP_TEST_DROP_AFTER_FRAMES", self.source)
        self.assertIn("if (!test_drop_done && test_drop_after_frames != 0u", self.source)
        self.assertIn("const bool transport_ok = !test_forced_disconnect", self.source)
        self.assertIn("[coop] reconnected as player %u", self.source)


if __name__ == "__main__":
    unittest.main()
