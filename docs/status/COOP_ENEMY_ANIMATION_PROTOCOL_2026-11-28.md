# Shared enemy animation protocol coverage — November 28

## Source issue

The actor animation resolver already reads primary MORF frames for Kargaroc,
Morth, and ReDead using profile-specific offsets. The snapshot validator did
not include those profiles in its animation-frame allowlist, so these valid
captures could be rejected before serialization and replication.

## Change

The protocol allowlist now accepts finite animation-frame values for those
three profiles. Regression coverage checks actor-snapshot validation and
simulator-poll encode/decode round trips. The resolver offsets are the ones
already encoded in `coop_actor_animation.c`: Kargaroc `+0x2B4`, Morth `+0x2B4`,
and ReDead `+0x2D0`.

The verified class layouts are in ZeldaRET's [Kargaroc header](https://github.com/zeldaret/tww/blob/main/include/d/actor/d_a_bb.h),
[Morth header](https://github.com/zeldaret/tww/blob/main/include/d/actor/d_a_ks.h),
and [ReDead header](https://github.com/zeldaret/tww/blob/main/include/d/actor/d_a_rd.h).

Boko Baba remains intentionally unsupported for generic animation-frame
capture. The current ZeldaRET `bo_class` layout leaves its internal region
opaque, so there is not enough verified evidence to add a pointer offset.
Magtail is likewise opaque in the current class header. See the [Boko Baba
header](https://github.com/zeldaret/tww/blob/main/include/d/actor/d_a_bo.h) and
[Magtail header](https://github.com/zeldaret/tww/blob/main/include/d/actor/d_a_mt.h).

The resolver now also supports Gyorg's `mpMorf` at `+0x2D4` and Molgera's head
`mpHeadMorf` at `+0x2C0`. Molgera's many body segments have separate animation
controllers; this scalar frame bridge covers only the head. These offsets are
from ZeldaRET's [Gyorg header](https://github.com/zeldaret/tww/blob/main/include/d/actor/d_a_gy.h)
and [Molgera header](https://github.com/zeldaret/tww/blob/main/include/d/actor/d_a_bwd.h).

## Verification and limits

- The Windows client and server built successfully before this addition. After
  adding the two offsets, the focused actor-animation test and BlueWake client
  rebuilt successfully, and the focused test passed.
- The separate ReDead cross-shard tombstone integration test passed on the
  server test target; it does not exercise an in-game enemy encounter.
- No game was launched. These checks prove pointer-layout mapping, memory
  bounds handling, and server tombstone acceptance, not synchronized enemy
  animation or death presentation in live gameplay.

## Current support matrix from source audit — November 28

The current shared-health allowlist contains 17 profiles. The generic animation-frame resolver covers 15 of them; the two without a verified generic frame layout are Boko Baba and Magtail. Their frame bridge stays disabled until their controller offsets are established from a trustworthy layout/source.

The generic terminal-presentation proof currently recognizes Bokoblin, ChuChu, Darknut, Moblin, ReDead, and Stalfos. That is narrower than the shared-health list. The remaining profiles may still receive transform/health snapshots and some have profile-specific animation or action fields, but the generic death predicate does not prove their terminal visual state is replicated. This is a code capability boundary, not a claim that all eleven visibly fail in gameplay.

The next source task is to inspect each remaining profile's retail death transition and decide whether it needs typed terminal state, can safely remove immediately at zero health, or should be excluded from the shared-enemy claim until supported. The current protocol tests do not establish complete in-game enemy behavior synchronization.
