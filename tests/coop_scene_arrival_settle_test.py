"""Source regression for same-stage room-arrival remote-Link settling."""

from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")


def main() -> None:
    start = SOURCE.index("static void host_coop_link_scene_update(")
    end = SOURCE.index("static ", start + len("static void "))
    update = SOURCE[start:end]

    stage_start = update.index("} else if (stage_changed) {")
    room_start = update.index("} else if (room_changed) {")
    stage_change = update[stage_start:room_start]
    room_change_end = update.index("\n    }\n\n    memcpy(g_coop_link_scene_stage", room_start)
    room_change = update[room_start:room_change_end]

    gate_arm = "g_coop_scene_change_retrace = g_host_retrace_count;"
    assert gate_arm in stage_change, "stage transition must arm the arrival gate"
    assert gate_arm in room_change, "same-stage room transition must arm the arrival gate"
    assert room_change.index(gate_arm) < room_change.index("for (u8 slot = 0u;")

    spawn_start = SOURCE.index("static u32 host_coop_start_remote_actor(")
    spawn_end = SOURCE.index("\nstatic ", spawn_start + len("static u32 "))
    spawn = SOURCE[spawn_start:spawn_end]
    assert "g_host_retrace_count - g_coop_scene_change_retrace < 360u" in spawn
    assert '"scene-arrival-settle"' in spawn

    print("coop_scene_arrival_settle_test: ok (stage and room transitions gate remote Link creation)")


if __name__ == "__main__":
    main()
