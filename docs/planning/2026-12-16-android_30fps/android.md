# Android at a steady 30 fps

Builds on [#560](https://github.com/chrissotraidis/bluewake/issues/560), [#93](https://github.com/chrissotraidis/bluewake/pull/93),
[#551](https://github.com/chrissotraidis/bluewake/pull/551), [android_gate_fp](../2026-11-04-android_gate_fp/PROGRESS.md) and
[render_scale_cost](../2026-11-05-render_scale_cost/PROGRESS.md). How to build, install and measure: [docs/ANDROID.md](../../ANDROID.md).

## Why

Played on a phone for more than a few minutes, the Android build falls to about 20 fps in heavy scenes, and the
frames arrive unevenly. The goal is the game's own 30 fps, held, and smooth.

## Goal and how it's checked

- **30 game fps sustained for 15 minutes on a warm phone** in three scenes: the busy Outset view, sailing, and the
  prologue's view over Outset.
- **1% lows at 28 fps or better**, and **presents 33.3 ms apart** (small spread, almost none over 40 ms).
- On **three phones**: the Fold 7 (Snapdragon 8 Elite, Adreno 830), the Pixel 8a (Tensor G3, Mali-G715) and one
  older or Mali phone. Every run records the clock caps at its **start and end** (the lesson of #560: a start-only
  reading misled two comparisons).

## What we already know

- **The game thread is the limit, and the phone's temperature sets its clock.** The Fold 7 (#93) and the Pixel 8a
  (#560) both run the game thread 95–98% busy on the prime core. At the card spot, with every cluster at full clock,
  the game runs at 100%; with the prime core capped at 1.885 of 2.914 GHz, at 75–78%. That's 22–23 fps. On the Fold 7 a
  42.7 °C back means about 1.4 GHz and about 21 fps.
- **Pacing turns a slow frame into a slower one.** With the old FIFO present, a frame that missed its vsync waited
  for the next but one: 50 ms, 20 fps. Mailbox is now the Android default. On the Steam Deck, though, Mailbox
  *measured* 30 but *felt* choppier; FIFO with four swapchain images measured 30 and felt smooth
  (render_scale_cost M4-T21, M4-T22). Android hasn't had that comparison.
- **GPU heat costs CPU clock.** The phone renders at 3x by default (`Settings.renderScale()`), with the GPU 72% busy
  at 2x on the Fold 7. On the Deck the GPU's share of the chip's power was measured taking clock from the game
  thread (M4-T23). The effect switches from #586 gave nothing on the Pixel 8a, which wasn't waiting on its GPU, but
  they weren't aiming at its heat.
- **CPU-side changes measured so far:** #551's draw-done overlap gained +3.6% on the Pixel 8a. `-mcpu=cortex-x3`
  showed nothing, but it was only measured while throttled, where every build lands at about 76%. A module trained
  on the device with `--cpu oryon-1` held Outset at 30 on a cool Fold 7 where an untrained one ran 22–28. The
  direct-call gate and FP checks (android_gate_fp M2) have not been measured on a phone.
- **The app does nothing about heat yet.** `BlueWakeActivity` asks for 60 Hz and listens for the thermal status
  (shown in the Performance Panel). There's no performance hint session, no thermal headroom reading, and no
  frame-rate request on the surface.

## Phase 0: a baseline that can be repeated

1. Pin down where 20 fps happens: phone, SoC, scene, render scale, Smooth Motion, and whether the module was
   trained (`--device`, `--train-app`) and for which `--cpu`. (Open question for the first report.)
2. `scripts/android/measure.py` on a card save, alternating a **cool-start** arm (`--cool`) and a **warm-sustained**
   arm (after 10 minutes of play), at least three runs each, recording the caps at start and end.
3. A 15-minute play run with **⋯ → Display → Performance Panel → Full**, saving the session log.
4. Add **frame-pacing numbers** to the Android log, like the Deck's `DOL_AURORA_PRESENT_LOG=1`: present gaps, their
   spread, and the share over 40 ms. "Smooth" is judged by these and by a play test, not by the average fps.

Done when two A/A runs of the same build agree within about 2% (the noise floor found on the Deck).

## Phase 1: frames that arrive evenly

The biggest gain for "feels smooth", and it costs no CPU.

1. **Compare present modes with the present log:** Mailbox (today), FIFO with 3 swapchain images, and FIFO with 4.
   Keep whichever gives even 33.3 ms gaps without losing speed, as on the Deck.
2. **Pace to 30 on a 60 Hz display:** try `VK_GOOGLE_display_timing` (present at a target time), or the Android
   Frame Pacing library (Swappy) if Dawn's swapchain allows it. A 30 fps game on 60 Hz should show each frame for
   exactly two refreshes.
3. **Ask the compositor for a matching rate:** `Surface.setFrameRate(30, FRAME_RATE_COMPATIBILITY_FIXED_SOURCE)`
   (API 30+) beside today's `preferredRefreshRate = 60`, so 90/120 Hz panels choose 60 (or 30 where supported) and
   don't judder.

Done when the present log shows even gaps and a play test on two phones says it's smooth. Then switch it on by
default on Android.

## Phase 2: keep the clocks up

1. **ADPF performance hints** (`PerformanceHintManager`, API 31+, through the NDK's `APerformanceHint`): one session
   for the game thread, the GX worker and the render thread, a target of 33.3 ms, and the actual work time reported
   every frame. This lets the scheduler and the governor place and clock those threads for the frame, instead of
   guessing from load. Keep the guard for API 29–30.
2. **Thermal headroom** (`PowerManager.getThermalHeadroom`, API 30+): read it every few seconds. When it forecasts
   throttling, lower the render scale one step (3x → 2x), and raise it again once the phone recovers. An opt-in
   "Adaptive resolution" setting first.
3. **A lighter default on phones:** measure 2x against 3x on the warm-sustained arm. If 2x holds 30 longer at a
   picture the player accepts, make it the phone default. Tablets and foldables' inner screens keep 3x.
4. **Less GPU memory traffic on tile-based GPUs:** check that Dawn's render passes use `DONT_CARE` load and store ops
   and transient (lazily allocated) attachments where the EFB copies allow, so tiles aren't written out and read
   back each pass. Measure with the GPU vendor's counters (Snapdragon Profiler, Android GPU Inspector).

Done when the warm-sustained arm holds 30 for 15 minutes on the Fold 7 and the Pixel 8a.

## Phase 3: less work per frame

1. **Train on the phone for play:** document `--device` with `--train-app` and a `--cpu` matched to the SoC
   (`oryon-1` for the 8 Elite, `cortex-x3` for Tensor G3) as the way to build for play. Re-measure `cortex-x3` in a
   **full-clock** window.
2. **android_gate_fp M2:** A/B `--direct-gate` and `--no-fp-checks` on the device, alternating, with identical
   checkpoints.
3. **Draw fusion and hidden symbols on Android:** fusion halves the draws there (#93); hidden symbols were slower in
   #93. Measure both again on the current module, with the GX worker's busy time beside the game thread's.
4. **#551:** bring it to a decision for Android (+3.6%), together with the desktop's bit-identical question.
5. **Thread placement:** check which cores the GX worker and the render thread run on, and that they don't share
   the prime core with the game thread (perfetto `sched` and `freq` traces).

Done when instructions per retrace (the number that holds while the phone throttles) are lower at the same spot,
and the gain shows in the warm arm.

## Rules

- Anything that changes rendering, timing or pacing is **off by default** until it passes the phase-0 A/B on a phone
  (alternating runs, identical checkpoints) and a play test. Then it's switched on for Android only.
- Shared changes go in `runtime/host/src` or RecompCore (`bluewake-next`), so Windows and Linux build them too.
- Each phase's results are recorded here with the device, build, scene, settings and caps.

## Progress

- [ ] Phase 0: baseline, present log
- [ ] Phase 1: even frame pacing
- [ ] Phase 2: ADPF hints, thermal headroom, render scale, tile load/store
- [ ] Phase 3: device training and `--cpu`, gate and FP checks, fusion and symbols, #551, thread placement

## Results

All on a Pixel 8a (Tensor G3, Android 17) with the display at 60 Hz, at sea room 44 from a save, Smooth Motion off,
60 seconds per run, untrained `cortex-a78` build, on battery unless it says otherwise. "Held 2" is the share of frames
shown for exactly two refreshes. The figures are from SurfaceFlinger's display times, not from when the app handed the
frames over.

### 2026-12-18, phase 0: cool and warm

Mailbox, three runs each, alternating. "Warm" counts after 10 minutes at the spot.

| | Speed, each run | Held 2 | Over 40 ms | 1% low | Prime core's cap, start to end |
|---|---|---|---|---|---|
| Cool | 98.6 / 97.8 / 94.1% | 54-60% | 21-26% | 12.0-14.5 fps | 2.914 to 1.885 GHz |
| Warm | 74.2 / 71.8 / 76.9% | 35-41% | 50-57% | 11.6-12.0 fps | 1.885 GHz throughout |

- Runs of one kind differ by about 5 points of speed, so **the 2% agreement isn't met yet**.
- Warm, the phone needs about a third more speed for 30 fps. Pacing can't give it that.
- Mailbox and FIFO were the same on a hot, charging phone at the 1.885 GHz cap (74-78% speed, held 2 35-42%).
- Still open: the 15-minute play run, the other scenes and the other phones.

### 2026-12-18, phase 1: pacing the presents

`DOL_AURORA_PRESENT_BEAT` is opt-in, and isn't in a release. 1 hands frames over a steady 1/30 s apart. 2 also lines
them up with Android's frame signal (`AChoreographer`), so the GPU has nearly a whole refresh to finish each one.
Cool starts, averages of three runs each, in a balanced order on one build:

| | Speed | Held 2, each run | Over 40 ms | 1% low |
|---|---|---|---|---|
| Off, Mailbox | 98.2% | 65 / 63 / 58% | 19.4% | 13.6 fps |
| 1, Mailbox | 98.4% | 77 / 76 / 71% | 13.4% | 15.3 fps |
| 2, Mailbox | 99.5% | 86 / 84 / 86% | 7.3% | 16.6 fps |
| 2, FIFO | 98.1% | 87 / 86 / 81% | 8.6% | 15.0 fps |

- The prime core's cap fell during the later runs (to 1.885-2.687 GHz) but not the first four.
- Frames waited 12-14 ms on average with 2, and 8-10 ms with 1. 25 ms and 16 ms are the limits.
- Unpaced frames are handed over when the render worker finishes them, which is early or late around a steady clock.
  After that the GPU took another 0-12 ms, and Android needs the frame about 17-20 ms before it is shown.
- The goal (1% low of 28 fps, almost nothing over 40 ms) isn't met. Not tested: a warm phone, another phone, 3 or 4 FIFO images, and `Surface.setFrameRate`.

### 2026-12-18, phase 1: first play test

The same phone and build, Mailbox, on battery, one player who knew which mode was on: 9.5 minutes with the beat off,
then, after cooling, 3 minutes with 2. The player found 2 "much smoother overall". Handover times, over the seconds at
sea when the game ran at full speed:

| | Seconds | Spread | Over 40 ms | Within 2 ms of 33.37 ms |
|---|---|---|---|---|
| Off | 81 | 6.1 ms | 13.1% | 39% |
| 2 | 73 | 2.6 ms | 1.4% | 91% |

- Slow spot for phases 2 and 3: sea room 37, near a ship that fires cannons. Both sessions fell to 50-60% speed there
  (about 16-18 fps) with the game thread 95-98% busy. The player noticed the slowdown when the cannons fired.
- Still needed: the player's view of the controls' response, a longer session with 2, and a second phone.
