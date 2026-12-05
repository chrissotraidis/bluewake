"""Pins the current ship/boat fields in BlueWakeCoopActorSnapshot.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_BOAT_RIDER_DEFORMATION_ROOT_CAUSE_2026-12-03.md`).

The audit concluded that the "remote boat rider arm / sail
deformation" symptom is a MISSING DRIVER on the peer side (the
retail animation code that consumes these fields is suppressed
with the rest of daShip_c::Execute), not missing data in the
schema. The peer-side reconstruction fix therefore does NOT need a
protocol bump — all the values the IK and joint callbacks read are
already carried in the snapshot.

This test pins the current ship-field set so any future author who
decides to add an arm-IK or tiller field has to change this test
deliberately. That protects against a silent protocol-version bump
slipping in under a "small" visual fix.

If a ship field is renamed or widened intentionally, update the
list below and bump BLUEWAKE_COOP_PROTOCOL_VERSION in the same
commit. The protocol-version consistency test will then force every
hardcoded consumer assertion to be updated in the same change.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / "runtime" / "host" / "src" / "coop_protocol.h"

# The nine ship-visuals fields the schema carries today, with their
# C type and the retail daShip_c byte offset they mirror. Order is
# the declaration order in coop_protocol.h.
EXPECTED_SHIP_FIELDS = (
    ("int16_t",  "ship_sail_angle",         "0x364"),
    ("int16_t",  "ship_steering_angle",     "0x366"),
    ("int16_t",  "ship_head_angle_3a0",     "0x3A0"),
    ("int16_t",  "ship_head_angle_3a2",     "0x3A2"),
    ("uint32_t", "ship_state_flags",        "0x358"),
    ("uint32_t", "ship_target_speed_bits",  "0x3E0"),
    ("uint8_t",  "ship_mode",               "0x34C"),
    ("uint8_t",  "ship_next_mode",          "0x34D"),
    ("uint8_t",  "ship_part",               "0x34E"),
    # ship_attention_flags is derived from retail +0x280 & 0x80;
    # listed last because it is not a direct byte mirror.
    ("uint8_t",  "ship_attention_flags",    "derived"),
)


class CoopShipSnapshotSchemaPinTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = HEADER.read_text(encoding="utf-8")

    def test_every_expected_ship_field_is_declared(self):
        missing = []
        for ctype, name, _offset in EXPECTED_SHIP_FIELDS:
            pattern = rf"\b{re.escape(ctype)}\s+{re.escape(name)}\s*;"
            if not re.search(pattern, self.header):
                missing.append(f"{ctype} {name}")
        self.assertFalse(missing,
            "Expected ship-visuals snapshot fields missing from "
            "coop_protocol.h — if this is a deliberate schema change "
            "update EXPECTED_SHIP_FIELDS in this test AND bump "
            f"BLUEWAKE_COOP_PROTOCOL_VERSION in the same commit: "
            f"{missing}")

    def test_no_new_ship_prefixed_fields_slipped_in(self):
        # Walk every `<ctype> ship_<name>;` declaration in the header
        # and assert it is in the expected set. A new field here is a
        # real schema widening; it must bump the protocol version.
        declared = set()
        for match in re.finditer(
                r"\b(int16_t|uint8_t|uint16_t|uint32_t|int8_t|int32_t)\s+"
                r"(ship_[a-z0-9_]+)\s*;", self.header):
            declared.add((match.group(1), match.group(2)))
        expected = {(ctype, name)
                    for ctype, name, _o in EXPECTED_SHIP_FIELDS}
        extra = declared - expected
        self.assertFalse(extra,
            "A new ship_* field was added to BlueWakeCoopActorSnapshot "
            "without updating this schema-pin test. If the addition is "
            "deliberate, add it to EXPECTED_SHIP_FIELDS AND bump "
            "BLUEWAKE_COOP_PROTOCOL_VERSION in the same commit: "
            f"{sorted(extra)}")

    def test_no_arm_or_tiller_ik_field_appeared(self):
        # The root-cause doc argues that an arm/IK field is NOT needed
        # because the retail IK is parameterised by the ship state
        # already in the snapshot. If someone later adds such a field,
        # they are taking the "widen the schema" fix lane instead of
        # the "reconstruct on peer" fix lane, and should bump the
        # protocol version AND update the root-cause doc.
        banned_tokens = ("rider_arm", "tiller_ik", "link_hand",
                         "elbow_angle", "arm_joint")
        found = [t for t in banned_tokens if t in self.header]
        self.assertFalse(found,
            "A field name associated with a schema-widening fix lane "
            "appeared in the snapshot. If the project is deliberately "
            "switching lanes, update "
            "docs/status/COOP_BOAT_RIDER_DEFORMATION_ROOT_CAUSE_"
            f"2026-12-03.md and this test: {found}")


if __name__ == "__main__":
    unittest.main()
