from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")


def main() -> None:
    start = SOURCE.index("static bool host_coop_sample(CPUState* cpu")
    end = SOURCE.index("enum {\n    COOP_GUEST_CALL_IDLE", start)
    sample = SOURCE[start:end]

    assert 'getenv("BLUEWAKE_COOP_SAMPLE_PROFILE")' in sample
    disabled = sample.index("if (!profile_enabled)")
    first_clock = sample.index("perf_now_us(CLOCK_MONOTONIC)")
    assert disabled < first_clock
    assert "[coop-sample-perf]" in sample
    for field in (
        "wall_share=%.2f%%",
        "actors_avg=%.1f",
        "actors_max=%u",
        "role=%s",
        "slot=%u",
    ):
        assert field in sample, f"missing sample profiler field: {field}"
    assert "window_actor_total = 0u;" in sample
    assert "window_actor_max = 0u;" in sample
    assert "perf_thread_cpu_now_us()" not in sample
    assert "thread_cpu_share" not in sample
    assert 'getenv("BLUEWAKE_COOP_PROFILE_ACTOR_INDEX")' in SOURCE
    assert "[coop-actor-index-perf]" in SOURCE
    assert "actor_index_start_ns = g_coop_actor_index_profile_enabled" in SOURCE
    assert "avg_wall_us=%.2f max_wall_us=%.2f" in SOURCE
    assert "clock=monotonic-wall" in SOURCE

    timer_start = SOURCE.index("static u64 perf_thread_cpu_now_us(void)")
    timer_end = SOURCE.index("/* For the iOS shell's FPS display", timer_start)
    timer = SOURCE[timer_start:timer_end]
    assert "GetThreadTimes" in timer
    assert "CLOCK_THREAD_CPUTIME_ID" in timer

    lookup_start = SOURCE.index(
        "static const BlueWakeCoopActorSnapshot* host_coop_authoritative_actor_internal("
    )
    lookup = SOURCE[lookup_start:]
    assert 'getenv("BLUEWAKE_COOP_PROFILE_ACTOR_LOOKUP")' in SOURCE
    assert "SAMPLE_STRIDE = 64u" in lookup
    assert "const u64 start_ns = perf_now_ns();" in lookup
    assert "const u64 end_ns = perf_now_ns();" in lookup
    assert "estimated-wall-ms=%.3f" in lookup
    assert "avg-call-wall-ns=%.1f" in lookup
    assert "estimated-cpu-ms" not in lookup

    print("coop_sample_perf_source_test: ok (opt-in sample, actor index and lookup wall timing)")


if __name__ == "__main__":
    main()
