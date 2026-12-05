"""Source regression for opt-in remote-Link offload readiness diagnostics."""

from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")


def main() -> None:
    start = SOURCE.index("static void host_coop_trace_remote_link_readiness(void) {")
    end = SOURCE.index("static u8 g_coop_actor_transform_reports", start)
    trace = SOURCE[start:end]

    assert "!g_coop_link_readiness_trace_enabled && !g_coop_draw_trace_enabled" in trace
    assert "g_coop_link_readiness_trace_reports >= 24u" in trace
    assert "g_coop_link_readiness_trace_last_retrace + 120u" in trace
    for field in (
        "g_coop_frame.transforms[slot].active",
        "host_coop_slot_in_local_room(slot)",
        "remote_pose->joint_count",
        "g_coop_model_joint_count",
        "g_coop_remote_models[slot]",
        "g_coop_remote_actor_pointers[slot]",
        "g_coop_frame.player_boat_owner[slot]",
        "g_coop_frame.player_boat_driver[boat_owner - 1u]",
        "riding_shared_boat ? 1u : 0u",
        "[coop-link-readiness]",
    ):
        assert field in trace, f"missing readiness diagnostic field: {field}"

    exchange = SOURCE.index("bluewake_coop_client_exchange(host_retrace")
    call = SOURCE.index("host_coop_trace_remote_link_readiness();", exchange)
    assert call < SOURCE.index("g_coop_wildlife_trace_enabled", call)
    assert 'getenv("BLUEWAKE_COOP_TRACE_LINK_READINESS")' in SOURCE

    print("coop_link_readiness_trace_test: ok (opt-in client readiness trace)")


if __name__ == "__main__":
    main()
