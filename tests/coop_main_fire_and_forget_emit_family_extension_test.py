"""Drift-pin for the extended main.c fire-and-forget emit family.

See docs/status/COOP_MAIN_FIRE_AND_FORGET_EMIT_FAMILY_EXTENSION_2026-12-04.md.
"""

from __future__ import annotations

import pathlib
import re
import unittest


_REPO = pathlib.Path(__file__).resolve().parent.parent
_MAIN = _REPO / "runtime" / "host" / "src" / "main.c"
_CLIENT = _REPO / "runtime" / "host" / "src" / "coop_client.c"


def _read(p: pathlib.Path) -> str:
    return p.read_text(encoding="utf-8", errors="replace")


# Fix detection: a retry-queue helper, a RETRY_LATER variant surfaced to the
# caller path, or every site switched to capture-and-route-on-false.
_FIX_APPLIED = False
try:
    main_src = _read(_MAIN)
    client_src = _read(_CLIENT)
    if (
        re.search(r"host_coop_retry_submit_|bluewake_coop_retry_queue_push",
                  main_src + client_src)
        or ("RETRY_LATER" in main_src or "RETRY_LATER" in client_src)
    ):
        _FIX_APPLIED = True
except Exception:
    pass


# 4 banked direct sites (world-event submit) + 10 wrapper discards found
# on 2026-12-04. Each entry is (line_number, expected_substring).
_DIRECT_SITES = [
    (25426, "(void)bluewake_coop_client_submit_world_event(&event);"),
    (25580, "(void)bluewake_coop_client_submit_world_event(&event);"),
    (26038, "(void)bluewake_coop_client_submit_world_event(&event);"),
    (30981, "(void)bluewake_coop_client_submit_world_event(&result);"),
]

_WRAPPER_SITES = [
    # host_coop_pickup_submit_reservation call sites
    (24713, "(void)host_coop_pickup_submit_reservation(txn);"),
    (24828, "(void)host_coop_pickup_submit_reservation(txn);"),
    (25008, "(void)host_coop_pickup_submit_reservation(txn);"),
    (25100, "(void)host_coop_pickup_submit_reservation(txn);"),
    # host_coop_pickup_submit_final_claim call sites
    (24715, "(void)host_coop_pickup_submit_final_claim(txn, canonical);"),
    (24872, "(void)host_coop_pickup_submit_final_claim(txn, reservation);"),
    (25102, "(void)host_coop_pickup_submit_final_claim(txn, canonical);"),
    (26246, "(void)host_coop_pickup_submit_final_claim(match, reservation);"),
    # bluewake_coop_client_finish_bomb call site
    (27106, "(void)bluewake_coop_client_finish_bomb("),
    # host_coop_submit_transient_switch call site
    (28918, "(void)host_coop_submit_transient_switch(cpu, false);"),
]


class MainFireAndForgetEmitFamilyExtensionDrift(unittest.TestCase):
    """Each known discard site still discards; wrappers still exist."""

    def setUp(self):
        self.lines = _read(_MAIN).splitlines()

    def _assert_site(self, line_no: int, needle: str):
        self.assertGreaterEqual(len(self.lines), line_no,
            f"main.c truncated above expected site {line_no}")
        line = self.lines[line_no - 1]
        self.assertIn(needle, line,
            f"main.c line {line_no} drifted; expected substring "
            f"{needle!r}, got {line!r}")

    @unittest.skipIf(_FIX_APPLIED,
        "retry wrapper or RETRY_LATER landed; drift-pin retired")
    def test_four_direct_sites_still_fire_and_forget(self):
        for line_no, needle in _DIRECT_SITES:
            self._assert_site(line_no, needle)

    @unittest.skipIf(_FIX_APPLIED,
        "retry wrapper or RETRY_LATER landed; drift-pin retired")
    def test_ten_wrapper_sites_still_fire_and_forget(self):
        for line_no, needle in _WRAPPER_SITES:
            self._assert_site(line_no, needle)

    @unittest.skipIf(_FIX_APPLIED,
        "retry wrapper or RETRY_LATER landed; drift-pin retired")
    def test_wrapper_functions_still_return_submit_result(self):
        src = _read(_MAIN)
        for name in (
            "host_coop_pickup_submit_reservation",
            "host_coop_pickup_submit_final_claim",
            "host_coop_submit_transient_switch",
        ):
            self.assertIsNotNone(
                re.search(
                    rf"static bool {name}\s*\(", src),
                f"wrapper {name} lost its `static bool` signature")
        client_src = _read(_CLIENT)
        self.assertIsNotNone(
            re.search(r"bool bluewake_coop_client_finish_bomb\s*\(",
                      client_src),
            "bluewake_coop_client_finish_bomb lost its bool return")

    @unittest.skipIf(_FIX_APPLIED,
        "retry wrapper or RETRY_LATER landed; drift-pin retired")
    def test_pickup_reservation_still_ends_in_submit_world_event(self):
        src = _read(_MAIN)
        start = src.find(
            "static bool host_coop_pickup_submit_reservation")
        self.assertNotEqual(start, -1,
            "pickup reservation wrapper no longer present")
        # First submit call within ~400 chars of the signature.
        window = src[start:start + 800]
        self.assertIn(
            "return bluewake_coop_client_submit_world_event(&event);",
            window,
            "wrapper body no longer ends in the fire-and-forget submit")


if __name__ == "__main__":
    unittest.main()
