# Co-op protocol decode_input partial-write-on-error — 2026-12-03

## Finding

`bluewake_coop_decode_input` at
`runtime/host/src/coop_protocol.c:4062-4110` is the input-packet
sibling of the banked frame-decoder partial-write finding (see
`COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md`). It has
eight out-parameters:

- `uint64_t* frame_out`
- `uint8_t* slot_out`
- `BlueWakeCoopInput* input_out`
- `BlueWakeCoopTransform* transform_out`
- `uint64_t* game_info_hash_out`
- `BlueWakeCoopPose* pose_out`
- `BlueWakeCoopProgress* progress_out`
- `uint64_t* simulator_ack_out`
- `uint8_t* boat_owner_player_out` (optional)

After the up-front validation clause, writes happen in order:

```c
*frame_out = read_u64(...);         // 4082
*slot_out  = packet[kHeaderSize+8]; // 4083
read_input(..., input_out);         // 4084
if (!read_transform(..., transform_out)) return false;    // 4085
*game_info_hash_out = read_u64(...);                       // 4086
if (!read_pose(...) || size-check) return false;           // 4088-4092
if (!read_progress(...) || !ready) return false;           // 4093-4095
if (!read_input_events(...)) return false;                 // 4096-4099
*simulator_ack_out = read_u64(...);                        // 4101
if (boat_owner range-check fails) return false;            // 4102-4104
if (boat_owner_player_out != NULL) *boat_owner_player_out = ...; // 4105-4106
return true;
```

Five `return false` sites land after at least one out-parameter
has been written. On any bail, `*frame_out`, `*slot_out`,
`*input_out`, and possibly `*transform_out` / `*game_info_hash_out`
hold this-packet values while the remaining out-parameters hold
whatever the caller passed in.

## Soft edge

Known callers today (server input dispatch, client replay
harness) all discard the out-parameters on `false`. The bug is
latent, same shape as the frame-decoder sibling.

A new caller written against "fills the out-parameters,
returns success/failure" could reasonably read `*slot_out` or
`*input_out` after `false` for a log line and get a mix of
this-packet and caller-prior values.

## Fix lane

Same documentation-contract lane as the frame-decoder sibling:
one comment block at the function header stating that **all
`*_out` parameters are left in an undefined state on
`return false`** and callers MUST NOT read from them after the
function returns `false`. Lock the comment with a source-pattern
test.

## Related

- `COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md` covers
  `bluewake_coop_decode_frame`. Same anti-pattern; same fix
  lane; different function.

**Encode side is clean.** Audited: `bluewake_coop_encode_frame`,
`encode_frame_page_impl`, `bluewake_coop_encode_input`,
`encode_hello`, `encode_ready`, `encode_simulator_poll`,
`encode_world_event`, `encode_reject`, `encode_stop`. All
validate-all-up-front, return `0u` with zero bytes touched on
failure. No symmetric partial-write bug on the write side.

## Shipping lane

RecompCore. Same lane as the frame-decoder doc.

## Status

Captured from a fork audit on 2026-12-03. No runtime code
change today; the doc + fix-contract test lock the contract so
a RecompCore PR adding the header comment auto-activates the
pin.
