"""Locks the guest-register save/restore pairing invariant.

Captured 2026-12-03 from a fork test-coverage audit. In
`runtime/host/src/main.c`, `host_coop_guest_save_registers(cpu)`
sets `g_coop_guest_call_stage` to a non-IDLE value (via either a
nearby `g_coop_guest_call_stage = COOP_GUEST_CALL_WAIT_*` assignment
or a transition the restore logic later clears).
`host_coop_guest_restore_registers(cpu)` resets the stage back to
IDLE on the return side.

If a save ever ships without a matching restore path, the host wedges
in a non-IDLE stage. 27+ downstream guards of the form
`g_coop_guest_call_stage != COOP_GUEST_CALL_IDLE` then block every
remote visual refresh — silent multiplayer freeze of all remote
actor draws.

The current invariant is:

1. `restore_count >= save_count` at the file level: there are enough
   restore sites to cover every save site. (Today: 85 vs 47.)
2. Every function that calls `host_coop_guest_save_registers` also
   has, downstream in the same function, either a
   `host_coop_guest_restore_registers` call or a
   `COOP_GUEST_CALL_WAIT_*` stage assignment — the two legitimate
   exit shapes.

The second check protects against a save that leaks out of its
function without landing in a known wait-stage; without it, the
function-level count alone can mask a bad local shape.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"


class CoopGuestRegisterPairingTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = MAIN.read_text(encoding="utf-8")

    def test_file_has_at_least_as_many_restores_as_saves(self):
        save_count = self.source.count("host_coop_guest_save_registers")
        restore_count = self.source.count("host_coop_guest_restore_registers")
        self.assertGreaterEqual(restore_count, save_count,
            f"{restore_count} restore sites < {save_count} save sites — "
            "every save must have a matching restore path or the host "
            "wedges in a non-IDLE guest-call stage.")

    def test_every_saving_function_has_a_legitimate_exit_shape(self):
        # A legitimate exit shape is any of:
        #  - a host_coop_guest_restore_registers call, OR
        #  - a g_coop_guest_call_stage = COOP_GUEST_CALL_WAIT_* stage
        #    assignment (the save's purpose is to park the host in a
        #    wait stage; the restore fires on the return boundary),
        #    OR
        #  - a tail-ish call to another host_coop_*_call or
        #    host_coop_*_start helper that is responsible for the
        #    wait-stage assignment (save-then-delegate pattern used by
        #    ship/pig collision entries).
        wait_assign_re = re.compile(
            r"g_coop_guest_call_stage\s*=\s*COOP_GUEST_CALL_WAIT_\w+")
        delegate_re = re.compile(
            r"return\s+host_coop_remote_\w+_(call|start)\s*\(")

        # Walk function bodies by splitting on top-level `static ` and
        # non-static top-level signatures that start at column 0.
        func_opener = re.compile(
            r"^(?:static\s+)?[A-Za-z_][\w\s\*]*\w+\s*\([^;]*?\)\s*\{",
            re.MULTILINE | re.DOTALL)
        openers = [m for m in func_opener.finditer(self.source)]
        # Append EOF as a sentinel for the last function's end.
        boundaries = [m.start() for m in openers] + [len(self.source)]
        offending = []
        for i, start in enumerate(boundaries[:-1]):
            end = boundaries[i + 1]
            body = self.source[start:end]
            # Extract the function name once for the exclusion check
            # below and for the failure message.
            header = body.split("{", 1)[0]
            name_match = re.search(r"(\w+)\s*\(", header)
            name = name_match.group(1) if name_match else "<unknown>"
            # Exclude the save function's own definition from the walk —
            # its body contains the function name, not a call to it.
            if name == "host_coop_guest_save_registers":
                continue
            if "host_coop_guest_save_registers" not in body:
                continue
            if "host_coop_guest_restore_registers" in body:
                continue
            if wait_assign_re.search(body):
                continue
            if delegate_re.search(body):
                continue
            offending.append(name)
        self.assertFalse(offending,
            "These functions call host_coop_guest_save_registers but "
            "have no restore call or COOP_GUEST_CALL_WAIT_* stage "
            "assignment in the same body — a save that escapes its "
            "function without landing in a wait stage leaves the host "
            f"wedged in a non-IDLE guest-call stage: {offending}")


if __name__ == "__main__":
    unittest.main()
