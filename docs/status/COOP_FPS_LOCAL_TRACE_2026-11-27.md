# Co-op FPS evidence — November 27

## Retained local run

The source is the local run at
`%LOCALAPPDATA%/BlueWake/Coop/LocalTest-20261126-015611-581/`. It contains
Player 1 and Player 2 logs plus a `Simulator-1` process log; this was not a
two-PC measurement.

Filtering each player's `[fps-dip]` records to `stage=sea` gives:

| Client | Samples | Median shown FPS | Range | Median game-thread busy | Median GPU wait |
| --- | ---: | ---: | ---: | ---: | ---: |
| Player 1 | 165 | 9.0 | 6.3–22.0 | 87% | 0 ms |
| Player 2 | 162 | 8.3 | 2.7–13.8 | 86% | 0 ms |

The game thread was the reported limiter, while GPU wait was zero in the
median sample. The remote-Link offload mask showed the expected peer bit in
134/165 Player 1 records (`0x2`) and 140/162 Player 2 records (`0x1`). A zero
mask only means there was no recent skip event in the mask's 120-retrace
window; it does not by itself prove duplicate Link simulation caused a given
FPS dip.

Neither `BLUEWAKE_COOP_SAMPLE_PROFILE` nor
`BLUEWAKE_COOP_PROFILE_ACTOR_LOOKUP` was enabled in this run, so there is no
timing evidence assigning the slowdown to scene sampling, actor lookups, or
another co-op path. The old claim that repeated remote-actor scans caused the
drop is not supported by these logs. The client has an actor ID index for the
normal authority lookup path, and the existing logs do not measure its cost.

## Next measurement

No game was launched for this analysis. When another local run is authorized,
compare the same sea scene with one player client, then two player clients,
and record each client and simulator's `[fps-dip]` output. For a diagnostic
pass, start the player launcher with `BLUEWAKE_COOP_SAMPLE_PROFILE=1` and
`BLUEWAKE_COOP_PROFILE_ACTOR_LOOKUP=1` inherited in its environment. The first
flag times co-op frame sampling; the second samples authority lookups once in
64 calls. Those flags are diagnostic and should be disabled for normal FPS
comparisons.

## November 23 two-player trace review

The available Player 1 log at
`%LOCALAPPDATA%/BlueWake/Coop/Player-1/logs/session-20261123-091720-31808.log`
adds a more specific CPU-side lead. During the initial sea-scene drop, `[fps-dip]`
records show `gx-worker` taking 77–97% of worker time while GPU wait stays near
1 ms. The same interval contains repeated `[gx-slow]` batches taking 51–75 ms
to translate about 0.29–0.38 MB; those batches report zero new pipelines and
mostly zero texture uploads. This points to CPU-side GX FIFO/render-command
translation during that interval, rather than shader compilation or GPU wait.

The actor-update counter also rises from 4,956 per 600 retraces before the
second player to about 14,000 per 600 after. But it remains near 14,000 while
the same session later recovers to roughly 25–28 FPS. Therefore that counter
is not sufficient to explain the FPS change and is not a defensible isolated
optimization target yet. The log has no exchange, actor-lookup, or actor-index
timing samples, and it records an older build/session; it does not prove the
specific 7 FPS report or establish the current 0.11.0 bottleneck.

The next decisive profile, when in-game profiling is allowed again, is a
matched one-player/two-player run in the same sea scene with GX-batch
translation timing alongside the existing exchange/actor lookup timers. The
current evidence supports the CPU GX worker as the strongest lead, but does
not yet identify which commands or actor draws dominate it.
