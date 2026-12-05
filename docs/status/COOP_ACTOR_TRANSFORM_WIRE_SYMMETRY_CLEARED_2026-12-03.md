# Actor transform wire-format symmetry — cleared 2026-12-03

## Positive finding

The byte layout of `write_transform` at
`runtime/host/src/coop_protocol.c:2844-2866` and `read_transform`
at `coop_protocol.c:2868-2890` is perfectly symmetric. Every
writer byte has a matching reader read; no fields written-but-
not-read; no fields read-but-not-written.

Layout: 43 bytes = `BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE`.

| Offset | Field                             |
|--------|-----------------------------------|
| 0-11   | `position_bits[0..2]` (3×f32)     |
| 12-15  | `yaw` + `shape_yaw` (2×s16)       |
| 16     | `room`                            |
| 17     | `active`                          |
| 18-25  | `stage_name`                      |
| 26-37  | `speed_bits[0..2]` (3×f32)        |
| 38-41  | `speed_f_bits` (1×f32)            |
| 42     | `sea_floor_group`                 |

`coop_actor_transform.c` has no module-level globals, so no
reconnect-reset gap exists.

## Validation footprint

`transform_valid` at `coop_protocol.c:307-317` checks:

- `active > 1u` → reject.
- NaN/Inf on `position_bits[0..2]`, `speed_bits[0..2]`,
  `speed_f_bits` → reject.

It does NOT check `room`, `yaw`, `shape_yaw`, `stage_name`, or
`sea_floor_group`. All five legitimately span their full range
or are downstream-guarded:

- `yaw`, `shape_yaw`, `room` span their full 8/16-bit range.
- `stage_name` is always memcmp'd downstream, never strcmp'd —
  no C-string overflow surface.
- `sea_floor_group` is consumed only as a `!= 0u` boolean and
  as a `== 1u` comparison; never indexes an array.

## What a future refactor must preserve

If `stage_name` ever becomes an index key or is strcmp'd, the
missing null-terminator validation would become exploitable.
If `sea_floor_group` is ever used to index a lookup table, the
unchecked wire byte must be bounds-checked at
`transform_valid`.

Today neither is used that way. No fix needed.

## Related

- `COOP_SMALL_KEY_AUTHORIZATION_CLEARED_2026-12-03.md`.
  Both positive-finding cleared docs, same pattern.

## Status

Captured from a fork audit on 2026-12-03. No change needed.
