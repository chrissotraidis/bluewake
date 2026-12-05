"""Drift-pinner for save-progress apply-side invariants.

See docs/status/COOP_SAVE_PROGRESS_APPLY_GATES_CLEARED_2026-12-04.md.

This test does NOT re-express the specific control flow of
each gate; targeted C unit tests already cover those. It
pins a short list of non-obvious disciplines that, if
silently relaxed by a future edit, would re-open corruption
surfaces that are currently closed.

If any of these invariants genuinely need to change, the
failing assertion should be updated together with an
explicit replacement discipline in a status doc.
"""

from __future__ import annotations

import pathlib
import re
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = REPO_ROOT / "runtime" / "host" / "src" / "coop_save_progress.c"
HDR = REPO_ROOT / "runtime" / "host" / "src" / "coop_save_progress.h"


def _read(path: pathlib.Path) -> str:
    return path.read_text(encoding="utf-8")


SRC_TEXT = _read(SRC)
HDR_TEXT = _read(HDR)


class SaveProgressApplyGatesClearedTest(unittest.TestCase):

    def test_letter_register_mask_is_still_two_bits(self) -> None:
        """LETTER_REGISTER_MASK stays 0x03 (bits 0-1 only)."""
        self.assertRegex(
            SRC_TEXT,
            r"LETTER_REGISTER_MASK\s*=\s*0x03u",
            "LETTER_REGISTER_MASK moved away from 0x03. Letter registers "
            "are scalar lifecycle states; widening the mask admits bits "
            "beyond the two documented lifecycle bits and lets remote "
            "state corrupt local byte-adjacent save data. Update the "
            "status doc if this is intentional.",
        )

    def test_letter_apply_is_idle_and_ready_gated(self) -> None:
        """apply_letter_registers still bails unless idle and ready."""
        m = re.search(
            r"void\s+bluewake_coop_progress_apply_letter_registers\s*\(.*?\n\}",
            SRC_TEXT,
            re.DOTALL,
        )
        self.assertIsNotNone(m, "apply_letter_registers helper not found")
        body = m.group(0)
        self.assertIn(
            "canonical->ready != 1u",
            body,
            "apply_letter_registers no longer gates on canonical->ready; "
            "an uninitialized snapshot can now force letter state.",
        )
        self.assertIn(
            "!gameplay_idle",
            body,
            "apply_letter_registers no longer gates on gameplay_idle; "
            "letter writes can race retail event/demo/message state.",
        )

    def test_event_flag_precondition_gates_present(self) -> None:
        """apply_event_flags still gates risky Story bits on local state."""
        body_m = re.search(
            r"static\s+uint32_t\s+apply_event_flags\s*\(.*?\n\}",
            SRC_TEXT,
            re.DOTALL,
        )
        self.assertIsNotNone(body_m, "apply_event_flags helper not found")
        body = body_m.group(0)
        # Local Met-Korl gate on 0x08:0x09 and 0x24:0x01.
        self.assertIn("!local_met_korl", body)
        # Master Sword equip gate on 0x2D:0x10.
        self.assertIn("!local_master_sword_equipped", body)
        # Zelda-awakened gate on 0x38:0x04.
        self.assertIn("!local_zelda_awakened", body)

    def test_zone_slot_does_not_evict(self) -> None:
        """apply_stage_switches returns false rather than evicting a room."""
        body_m = re.search(
            r"bool\s+bluewake_coop_progress_apply_stage_switches\s*\(.*?\n\}",
            SRC_TEXT,
            re.DOTALL,
        )
        self.assertIsNotNone(
            body_m, "apply_stage_switches helper not found"
        )
        body = body_m.group(0)
        self.assertRegex(
            body,
            r"free_entry\s*==\s*32u\s*\)\s*\n?\s*return\s+false",
            "apply_stage_switches no longer bails when the 32-slot zone "
            "table is full; a future regression may now overwrite an "
            "occupied room.",
        )

    def test_toggle_apply_gates_on_toggle_not_latching(self) -> None:
        """apply_authoritative_switch_value is toggle-only."""
        body_m = re.search(
            r"bool\s+bluewake_coop_progress_apply_authoritative_switch_value"
            r"\s*\(.*?\n\}",
            SRC_TEXT,
            re.DOTALL,
        )
        self.assertIsNotNone(
            body_m, "apply_authoritative_switch_value helper not found"
        )
        body = body_m.group(0)
        self.assertIn(
            "bluewake_coop_progress_switch_is_toggle",
            body,
            "apply_authoritative_switch_value no longer gates on the "
            "SWHEAVY toggle whitelist; latching switches could be "
            "written through a toggle API that is not meant to clear bits.",
        )

    def test_source_epoch_saturates(self) -> None:
        """set_source_epoch still saturates at UINT32_MAX."""
        body_m = re.search(
            r"void\s+bluewake_coop_progress_set_source_epoch\s*\(.*?\n\}",
            SRC_TEXT,
            re.DOTALL,
        )
        self.assertIsNotNone(
            body_m, "set_source_epoch helper not found"
        )
        body = body_m.group(0)
        self.assertRegex(
            body,
            r"epoch\s*>\s*UINT32_MAX",
            "set_source_epoch no longer saturates to UINT32_MAX; a 64-bit "
            "epoch can wrap the high half of snapshot_sequence back behind "
            "an older receipt.",
        )

    def test_movebox_rejects_identical_switch_pair(self) -> None:
        """apply_movebox_path_switch_pair rejects switch1 == switch2."""
        body_m = re.search(
            r"bool\s+bluewake_coop_progress_apply_movebox_path_switch_pair"
            r"\s*\(.*?\n\}",
            SRC_TEXT,
            re.DOTALL,
        )
        self.assertIsNotNone(
            body_m, "apply_movebox_path_switch_pair helper not found"
        )
        body = body_m.group(0)
        self.assertIn(
            "switch1 == switch2",
            body,
            "apply_movebox_path_switch_pair no longer rejects "
            "switch1 == switch2; a Movebox write that lists the same "
            "switch twice can double-apply or self-cancel with no gate.",
        )


if __name__ == "__main__":
    unittest.main()
