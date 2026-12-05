# Boat rider joint trace — November 27

## Evidence from the November 26 local run

`%LOCALAPPDATA%/BlueWake/Coop/LocalTest-20261126-015611-581/players/Player-1/stderr.log`
at retrace 3715 records Link in process `0x89` with ship-riding status
`0x00010000`. The assigned boat owner is 2 and that boat is near Link's root.
The sampled joint 12 matrix has root position `(196549.9, 51.3, -191629.1)`
and joint position `(196821.4, 80.6, -198356.3)`, about 6,732.7 game units
apart. At retrace 3418 in the same run, joint 12 was about 301.5 units from
Link's root. This is a strong symptom of an invalid or mismatched pose in the
boat sequence, but does not identify the writer or prove it is the exact
source of the screenshot artifact.

The same log gives a more specific check. At retraces 3621, 3651, 3681, 3711,
and 3741, the scoped Link callback selected owner 2's boat actor
`0x80AC5D54`; the scope returned successfully (`result=1`). For sampled arm
joint 10, the transform translation changed from
`416D6873,3C9E29B7,00000000` to zero during the callback. The upstream
[zeldaret Wind Waker reconstruction](https://github.com/zeldaret/tww/blob/main/src/d/actor/d_a_player_main.cpp)
describes the retail ship-riding arm path as applying the ship arm angle and
then zeroing that joint's local translation. Therefore this zero alone is not
evidence of the bug. The boat pointer binding succeeded in those samples; the
large joint-12/root separation remains unexplained.

## Retail callback comparison

The [zeldaret `daPy_lk_c::jointBeforeCB` reconstruction](https://github.com/zeldaret/tww/blob/main/src/d/actor/d_a_player_main.cpp)
shows that normal ship-riding arm placement is conditional: the callback must
be processing right-arm joints, player-0 ship-riding status must be set, old
animation-frame data must be available, the global ship actor must exist and
not be in creation, and the ship must be in normal mode. It then calls
`setShipRideArmAngle`, zeros the arm joint's local translation, and blends its
quaternion toward the normalized old-frame quaternion. Separately,
`jointCB0` changes upper-body blend ratios for the head/hat while ship-riding;
it does not perform that arm translation adjustment.

This makes a stale or mismatched ship singleton, ride-status bit, or old-frame
pose a plausible cause of a stretched rider arm. It is still an inference:
the source comparison does not identify which condition differs in the mod's
bad frame. The current opt-in transform-info trace brackets joints 10–12 at
the retail `jointBeforeCB` entry/return addresses, but it has not yet been run
with the rider visual reproduced, and the mapping from those numeric joint
indices to retail right-arm names is not established by this checkout.

## Remote pose-clone path audit

The remote clone's model user area is set to that slot's native remote Link
actor before `J3DModel::calc`. The local ship draw binding is restored after
the local Link draw, before the remote clone calculations. Therefore the
clone's joint callback can observe the process-global ride-status/ship context
for this PC rather than the remote rider's context. However, after `calc`, the
host reapplies the complete owner-synchronized node matrices, rebuilds skinning
envelopes from them, and reapplies matrices again after the material/diff path
before model entry. The context mismatch alone therefore does not prove a bad
final clone pose; the diagnostic already records pose-matrix differences at
these boundaries.

The next useful trace must correlate the same owner pose at local draw return,
snapshot capture, after clone `calc`, after pose reapply, and after viewCalc,
along with the ride-status bit, singleton boat owner, clone user-area actor,
and joint indices. That will show whether corruption starts in local pose
generation or persists in clone drawing. No safe correction is established by
the current source evidence.

The pose trace now enables the existing remote-clone stage-diff sampler, which
is capped at eight reports per slot with a 120-retrace minimum interval. The
packaged `PLAYER1_TRACE_BOAT.bat` through `PLAYER4_TRACE_BOAT.bat` also pass
`--draw-trace` so each brief reproduction logs clone user-area/model-owner
context. Ordinary player launchers continue to force both trace modes off.

The clone sampler now reports matrix-word difference counts separately for
joints 10, 11, and 12 after calc, after owner-pose reapply, after material,
after diff, after the second reapply, after model entry, and after viewCalc.
The same sampled record includes the remote actor/process, clone model owner,
global player status word, authoritative boat owner for that slot, and current
singleton ship owner when identifiable. This narrows where the pose changes;
it remains diagnostic evidence, not a visual fix. Rebuilt client and package
hashes match. Focused Python checks: 114 run, 12 skipped; co-op CTest: 43/43.

## Diagnostic coverage

`BLUEWAKE_COOP_TRACE_POSE=1` retains the joint-12 node-matrix trace around
`0x80103C40` (`jointCB0`). The upstream reconstruction describes that routine
as changing upper-body animation blend ratios; a before/return matrix pair
shows the observed effect on that sampled matrix, but does not expose the
transform-info callback that directly edits joint translation and rotation.

The opt-in pose trace now separately samples transform-info joints 10, 11,
and 12 at the verified `jointBeforeCB` entry/return hooks (`0x80103494` and
`0x80103A84`). Each joint has its own throttle and pending record, so the
earlier arm callback cannot starve joint 12's trace. This is read-only. No
in-game run has exercised this added trace yet.

The remote ship visual and collision paths also now stop if applying the
authenticated snapshot pose fails, rather than continuing from stale actor
coordinates. This fail-closed guard removes an unsafe continuation path; it
does not establish that the stretched-arm/sail visual is fixed.

Source verification after these changes: boat visual source checks 7/7 and
boat snapshot checks 107 total with 12 skipped. The client target rebuilt
successfully. No in-game test was run. The multi-client boat rider visual
remains unresolved.

## Draw-return trace attribution — November 27

The `draw-return-bound` pose trace now runs only when the actor that returned
from Link's draw is the local gameplay Link. The draw-entry trace already had
that guard; the return-side trace previously sampled the local Link's matrices
without proving which actor had just drawn, so remote Link draws could be
misattributed. The guard changes diagnostics only. Focused boat visual source
checks pass 7/7, and the BlueWake client rebuilt. No game was launched; this
does not fix or verify the stretched rider/sail visual.

## Protocol-139 head-joint snapshot follow-up — November 27

The retail `daShip_c::headJointCallBack1` reads the Red Lions actor fields at
GZLE01 `+0x3A0` and `+0x3A2` when building head-model joint transforms. Earlier
co-op snapshots carried sail/tiller angles and movement/display state, but not
these two head-joint inputs. This omission is a source-grounded visual-state
gap; it is a plausible contributor to remote sail/head artifacts, not proof of
the screenshot's exact cause.

Protocol 139 now captures those signed angles from local and published ship
actors, serializes them into ship-only bytes 149–152 of the existing fixed
188-byte actor record, decodes them, and applies them to remote Red Lions
replicas. The protocol round-trip test passed, including non-ship-field
validation. The rebuilt Windows client and server were packaged together; the
ZIP has 479 unique entries and its executable hashes match `BUILD-INFO.txt`.

The focused boat-ownership integration test and four-player admission test
passed. The full server integration executable returned exit code 1 despite
many printed passing scenarios; the failure phase was not isolated, so the
full suite is not counted as passing. No game was launched. Remote boat
appearance still needs an in-game check.

## Door overlap gate source audit — November 27

The suspected door/black-void issue has no retained gameplay log that
reproduces it, so this pass stayed source-only. The upstream Wind Waker
decompilation confirms `overlap_request_class::field_0x4` is set to `1` when
an overlap request begins and cleared to `0` when its request process reaches
the done phase. The overlap manager also tests this same field as the
currently-doing-request condition. BlueWake's `host_coop_scene_overlap_idle`
therefore correctly treats field value `1` as an active transition and does
not mark a transition as idle. The stable loaded-stage/room check is a second
gate before remote transforms or simulator follow changes are accepted.

Sources: upstream [`f_op_overlap_req.cpp`](https://github.com/zeldaret/tww/blob/main/src/f_op/f_op_overlap_req.cpp),
[`f_op_overlap_mng.cpp`](https://github.com/zeldaret/tww/blob/main/src/f_op/f_op_overlap_mng.cpp),
and [`f_op_overlap_req.h`](https://github.com/zeldaret/tww/blob/main/include/f_op/f_op_overlap_req.h).
This confirms the flag's meaning; it does not explain the reported black view
or prove the transition is visually correct. No door code was changed and no
game was launched. A captured transition trace or an in-game reproduction is
still needed before a safe door fix can be chosen.

## Keyed-door integration follow-up — November 27

The relay integration test now labels its keyed-door phase precisely and
checks rejected claims against the exact door entity and event result instead
of a whole-world object count that can change for unrelated reasons. The
cross-shard door fixture was corrected to use Cave02's save-stage slot 12 and
to set the claimant's scene before the room projection. These are test-harness
corrections; production relay behavior was not changed.

The long integration fixture also had stale assumptions: it sent a dirty key
baseline after the award credit had been consumed, reused an inventory sequence
behind the last accepted sample, and encoded Cave02 door spends as save slot 0.
The fixture now reconciles key counts with clean baseline samples, advances its
sequence cursor, and uses Cave02's actual slot 12 for unlock, reconnect, and
stale-sequence cases. It keeps the actual chest-to-door spend assertion in the
dedicated end-to-end fixture, where the server observes the exact award and
subsequent decrement.

Verification after rebuilding the integration executable: the complete relay
integration suite passes all 137 reported scenarios; the cross-shard keyed
door, end-to-end chest/key/door spend, and relay-only wrong-stage/fan-out modes
also pass individually. The changes are test-fixture corrections; no
production relay code changed. No game was launched, so visible door transition
rendering remains unverified.

## Retail ship model order cross-check — November 27

The remote Red Lions refresh follows the same attachment order as retail
`daShip_c::execute`: set the body model base transform, calculate the body,
set the head model base to body joint 4 (`FN_BODY_JNT_J_FN_GATTAI_e`), then
calculate the head. BlueWake does this in `host_coop_remote_ship_visual_begin`
and `COOP_GUEST_CALL_WAIT_REMOTE_SHIP_BODY_CALC` in `runtime/host/src/main.c`.
The upstream reconstruction shows the same order at
[`d_a_ship.cpp`](https://github.com/zeldaret/tww/blob/main/src/d/actor/d_a_ship.cpp#L3708-L3719).

This rules out the ordering itself as a source-supported explanation for the
stretched arm/sail screenshot. It does not prove the actor fields, callback
owner, or final rendered matrices are correct. The boat visual remains
unverified and no production code or game state was changed in this audit.

## Boat draw trace coverage audit — November 28

The existing `--draw-trace` path records the remote boat body/head model
addresses, model flags, base transform, node-matrix pointer and root
translation, plus one-time joint-table/mesh-presence counts. It also records
the auxiliary Link model's structural J3D state. These structural reports are
emitted at the first model entry for each model pointer. An opt-in evaluated
pose sampler now reports the farthest joint from the root for each remote boat
body/head model at draw entry, with an eight-sample cap and a 120-retrace
interval. It uses the already validated model matrix range and is disabled
unless `--draw-trace` is enabled. The trace uses a sixteen-entry actor/model
cache with least-recently-seen replacement and resets a model's sample cap
after it has been unseen for 300 retraces. The sail packet draw itself is still
not associated with a sampled boat pose. A draw-entry sample reads the current
matrix buffer, but does not by itself prove the buffer was recalculated during
that frame.

The separate `BLUEWAKE_COOP_TRACE_POSE=1` path does sample the local gameplay
Link's full evaluated pose, but its summary reports only the farthest joint.
The remote-clone diagnostics compare joints 10–12 at several clone pipeline
stages. Together these traces can distinguish some extreme Link-pose failures
and identify an outlying evaluated boat model joint. They do not yet correlate
a specific sail-packet draw with the rider's evaluated joint positions. That
remains the diagnostic gap; source inspection alone does not identify a safe
runtime fix. The focused source test passed 8/8 and the client rebuilt
successfully. The packaged boat-trace launcher previously referenced a missing
`BlueWakeDrawTrace.exe`; it now runs the rebuilt `BlueWake.exe`, with tracing
still opt-in. The updated package ZIP passed full CRC verification and its
embedded executable hash matches the build. No game was launched and no
gameplay behavior changed.

Cleanup review: current build intermediates, the 0.11.0 package, and sibling
audit worktrees contain active build inputs or unmerged source changes, so they
were retained. The local build has only small generated test fixtures/log
residue beyond the kept host/client/tools; removing those would not materially
recover disk space and they can support future targeted checks.

## Two-client boat reproduction — November 28

The local `TEST_ALL_LOCAL.ps1` boat fixture ran two rendered clients for 180
seconds with both owner simulators. It verified reciprocal boat boarding and
steering, then captured a rendered frame from each client. Both frames showed
the reported long green geometry between Link and the boat/sail area.

The draw-scope trace resolved the correct other-player boat on both clients,
and the joint callback scope returned successfully. However, Link joint 12
drifted progressively away from the root on Player 1: the recorded separation
grew from roughly 200–320 units early in the run to 3,331.9 units at retrace
3247. Player 2 also showed an outlier, reaching 453.3 units at retrace 2110.
The callback's local translation changes on joints 10 and 11 match the retail
ship-riding path described above; they do not explain this growing joint-12
offset. This narrows the defect to pose evaluation or stale joint data around
the rider callback, but does not yet identify which writer causes it or prove
that joint 12 alone makes the visible line.

The run's extracted package, screenshots, and session logs were moved to the
Recycle Bin after review. No source behavior changed in this run. The next
useful fix must establish the exact bad matrix writer before changing the
callback or replacing pose data.

### Matrix trace rerun — November 28

A second muted two-client run completed the same 180-second reciprocal
boarding/steering fixture with pose and callback tracing enabled. The test
harness verified both rendered clients boarded the other player's boat and
both owner simulators recorded native boat movement. The arm callback returned
normally on both players, and the logs showed the expected zeroed local
translations for the two arm joints. Player 1's farthest-joint distance rose
from 71.5 units at retrace 2175 to 3,429.5 at retrace 3255; Player 2's samples
remained between about 95 and 319 units late in the run. The visual stretch is
therefore reproducible with correct boat binding and successful callback
return.

The callback-boundary matrix dump reads the entire J3D node-matrix array while
the skeleton traversal is still in progress, so entries later in traversal
may still be from the previous pass. However, the current joint's own matrix
is fresh: retail `J3DJoint::recursiveCalc` calls `calcIn()` before its In
callback, and `calcIn()` runs the matrix calculator that writes `setAnmMtx`.
Thus joint 12's outlier is already present before `jointBeforeCB` begins, and
its matrix remains unchanged when that callback returns. The corrupting write
is in the current joint calculation or an earlier parent calculation, before
the callback body. [Retail J3DJoint.cpp](https://github.com/zeldaret/tww/blob/main/src/JSystem/J3DGraphAnimator/J3DJoint.cpp#L27-L79)
shows this order and the matrix write.

The separate MCA hook sampled 29 and 36 times on Players 1 and 2 respectively,
but the morf model pointer never matched Link's actor model pointer. It is not
an authoritative trace of the local Link model calculator and is no longer
being used to infer its matrix timing.

The paired draw-boundary diagnostic samples the same four raw matrices and
their model/buffer addresses at Link's boat-bound draw entry and return. It
confirms the outlier exists before drawing and that drawing leaves these
matrices untouched. The next diagnostic must capture the selected J3D matrix
calculator's transform input and resulting joint matrix at its entry/return;
that will distinguish bad calculator input from bad matrix composition.

The paired-draw diagnostic compiled, and the focused source regression passed
109 tests (12 skipped). One attempt used a standalone start-event card that
never reached playable control (`syncControlReady=0` throughout); the harness
correctly marked it inconclusive, and its package/session were recycled. A
corrected run used the package's co-op starting card and completed the
reciprocal boarding fixture: both rendered clients boarded the other player's
boat, both relay assignments and owner-simulator steering were verified, and
remote Link visibility was verified separately.

Across eight paired Player 1 draw samples, joints 10–12 ranged from 45.8 to
2,941.4 units from the root; all eight return matrices exactly matched their
draw-entry matrices. Across nine Player 2 pairs, the range was 42.9 to 309.0,
and all nine pairs matched. During the callback for joint 12, its own matrix
was already displaced by up to 3,000.1 units on Player 1 (33 samples after
retrace 2000) and 421.0 on Player 2 (28 samples). The paired draw plus the
retail traversal order localizes the source to matrix calculation before
`jointBeforeCB`; the precise calculator input/output writer is still unknown.
The corrected run's extracted package and session data were recycled after
recording these measurements.

The temporary extracted package and this run's session directory were
recycled after recording the evidence. The active 0.11.0 source/build and
current distributable ZIP were retained.

### Calculator-hook packaging check — November 28

A further corrected two-client run again verified reciprocal boarding,
relay ownership, and owner-simulator boat movement, and reproduced the large
Player 1 rider-matrix displacement. The newly added matrix-calculator trace
did not fire. Artifact inspection found the cause: the local host executable
was rebuilt on November 28, but the packaged `gGZLE01_recomp.dll` still had a
November 25 timestamp. The matrix-calculator hook sites come from
`mods/betterww/options.txt` and are translated into that game module, so this
run could not exercise the new probes. It is valid boat-reproduction evidence,
but not evidence about calculator input or output. Rebuild the game module
from the current mod options before the next trace run. The temporary
extraction and session directory were recycled after inspection.

### Rebuilt calculator-hook run — November 28

The full Windows builder regenerated the current mod variants, compiled all
885 game-module steps, rebuilt the host/server, and packaged the result. The
new package provenance module hash matches `gGZLE01_recomp.dll`. A fresh
two-client remote-boat run again passed reciprocal boarding, both relay
assignments, both owner-simulator steering checks, and separate remote-Link
visibility. The runtime confirmed option hooks 7, 9, 81, and 85 ran at the
expected calculator addresses, so the fresh translated module contains the
new hook sites. However, the host emitted no `[coop-rider-mtxcalc]` samples,
even while paired draw-boundary samples were recorded. The trace helper is
filtering the calculator calls before recording them; this run does not yet
identify the matrix writer. Next add a narrow gate trace for local actor model,
active J3D model, and joint argument, then rebuild only the host.

### Calculator gate trace — November 28

The rebuilt host gate trace ran in a fresh local two-client test. Both clients
still passed reciprocal boarding, relay boat assignment, owner-simulator boat
movement, and the separate Player 1 remote-Link visibility check. The pose
distortion reproduced: Player 1's draw-bound sample reported joint 12 about
1,177 game units from Link's root while the root remained about 62 units from
the boat; Player 2's latest samples were about 196–206 units from the root.

The calculator hook ran 36 times per client, but the local-Link matrix trace
still recorded zero calls. At the sampled joints, the actor's model pointer
was `0x8161EC00` while J3DSys's active model was `0x81606D74`, so the strict
pointer equality filter rejected these calculator calls. This is a real
pointer/ownership mismatch in the diagnostic's model identification, but it
does not yet prove which model is being calculated or identify the writer that
displaces joint 12. Next resolve the active-model pointer to its owning actor
and sample the calculator input/output without assuming the Link actor's
`+0x32C` pointer equals J3DSys's current model.

The temporary extracted package and test session were recycled after the logs
were recorded. The release ZIP and active build output were retained.

### Active-model owner trace — November 28

The host was rebuilt to select the matrix trace by J3D model user-area owner
and to exclude registered remote-clone models. In another local two-client
boat run, reciprocal boarding, relay ownership, owner-simulator boat movement,
and separate remote-Link visibility all passed. The arm/pose defect reproduced
more severely: Player 1's farthest sampled rider joint reached 4,651.2 units
from the root; Player 2 reached 717.6 units.

The host still captured zero `[coop-rider-mtxcalc]` entries. The calculator
hooks did run, but their active model was owned by other actors (including the
boat), not the local Link. The shared `McaMorf` hook also sampled a model that
did not match Link's `+0x32C` model pointer. These are unrelated model paths and
cannot identify the writer of Link's displaced joint. Next add a bounded,
opt-in trace inside the native matrix-calculator fast path, recording active
model, user-area owner, Link model pointer, joint, transform input, and the
resulting matrix. Use that to confirm whether Link's model reaches the native
path and inspect the actual input/output pair before changing pose behavior.

The extracted package and test session were recycled after recording these
results; the current release ZIP remains unchanged.

### Calculator ownership and matrix-buffer trace — November 28

Static review confirmed that the prior `[coop-rider-mtxcalc]` filter required
the active model user-area owner to equal local Link. That assumption rejected
all calculator calls seen in the latest run, including calls whose matrix
buffer could still alias Link's buffer. The host trace now records the active
model owner, the owner's `+0x32C` model and matrix-buffer pointers, Link's
matrix-buffer pointer, and whether either buffer aliases the calculator's
output. It records the calculator's joint transform input and before/after
matrix around the existing entry/return hooks, with the existing bounded
sampling cadence. Invalid owner pointers are range-checked before reading.

The host executable compiled successfully with this diagnostic. It has not
been run in-game, so there is no new runtime evidence and the boat deformation
is not fixed. The current release ZIP was not replaced. Temporary extracted
packages and session data remain recycled; the workspace inventory found only
the active source, the three focused audit worktrees, build inputs, tests, and
the current distributable package. Fourteen stale memory-card test artifacts
were moved to the Recycle Bin.

### Code-only regression and host rebuild — November 28

The Windows regression targets were enabled temporarily with the project's
Visual Studio 18 Clang 22 environment. Five focused tests were freshly built
and passed: protocol, enemy death, actor animation, ship visual rules, and
world pickup receipts (5/5). These are source-level checks; none launches
BlueWake or proves live multiplayer behavior.

After the checks, their five executable/symbol/object outputs and the CTest log
were sent to the Recycle Bin. Test source files remain in the repository. The
current app and server targets were then rebuilt successfully. The staged
`build/.../BlueWake` package and the public ZIP were not refreshed, and the
boat pose defect remains unresolved pending the next authorized in-game trace.

### Old-frame quaternion trace — November 28

ZeldaRET's `mDoExt_MtxCalcOldFrame` declaration confirms the guest object
layout used by the rider callback: old-frame rate at `+0x0C`, transform-info
array pointer at `+0x1C`, and quaternion-array pointer at `+0x20`; the active
flag is at `+0x00`. The callback uses that rate and the joint's stored
quaternion when applying the ship-riding arm blend. The existing BlueWake trace
only reported the object pointer and active flag, so it could not distinguish a
bad old-frame blend input from ship/status binding.

The opt-in callback trace now range-checks the old-frame object and selected
quaternion address, then records the old-frame rate bits, quaternion pointer,
and four quaternion words at callback entry and return. `BlueWake.exe` rebuilt
successfully from the current 0.11.0 source on November 28; the trace strings
are present in the executable. No game was launched, so this is instrumentation
only, not a pose fix. The server and staged package/ZIP were not changed. The
next gameplay run, when authorized, should compare these values for both arm
joints with ship mode/status and the captured transform before/after callback.

### Current package trace audit — November 28

The current test ZIP and staged package were checked after the earlier rebuild. Their `BlueWake.exe`, `BlueWakeServer.exe`, and `gGZLE01_recomp.dll` copies match byte-for-byte. The packaged client contains the boat-matrix and rider-callback trace strings. `PLAYER1_TRACE_BOAT.bat` enables `BLUEWAKE_COOP_TRACE_POSE=1`, and the matching numbered player launchers are present.

This verifies that the next authorized gameplay trace can collect the needed boat-pose evidence. It is an artifact check only: no game was launched, and it does not demonstrate that the deformation is fixed.

- Test ZIP SHA-256: `9DCABE88DE013603212D2BBCEF75E11BD2CA5596D9620A4F8CB036C190D6D7A6`
- Client SHA-256: `1816CB0AC247EA35889C46AAABC5F988182692DD0DC820A579EEE99E1D105591`
- Server SHA-256: `F07D5D2A21FED4B7BC4E5727C44EFECA9B46A627B16024418A77F0837A2ED97C`
- Module SHA-256: `9A4E73D033DD32E04A9BB0705C6831BFB7D0A24E1B2C7547DB07E2F839294FF6`
