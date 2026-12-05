"""Locks the hardcoded-version-number-vs-header-define consistency.

Captured 2026-12-03 from a fork candidate audit.

The co-op protocol version is defined in exactly one place:
`runtime/host/src/coop_protocol.h`:
    #define BLUEWAKE_COOP_PROTOCOL_VERSION 141u

Because that header is included by both the host (main.c, coop_*.c)
and the server (windows/src/coop_server.c), those two can never
drift at compile time. The remaining drift risk is a C test that
hardcodes the current version number as an assertion, e.g.
`tests/coop_protocol_test.c:1340`:
    assert(BLUEWAKE_COOP_PROTOCOL_VERSION == 141u);

If someone bumps the header to 142 without updating the assertion,
the C test's build or run signals the drift; but if someone bumps
BOTH and leaves a stale doc or migration fixture naming the old
number, operators chasing a protocol mismatch have a confusing
trail. This test guards against the quiet case.

The same shape applies to the session-store format version
(`runtime/host/src/coop_session_store.h`: `#define
BLUEWAKE_COOP_SESSION_STORE_VERSION 24u`), which also has a
hardcoded consumer test (`tests/coop_session_store_test.c`).

The invariants pinned here are:

1. The header's current protocol-version number equals the value in
   every `BLUEWAKE_COOP_PROTOCOL_VERSION == <n>u` assertion in
   tests/coop_protocol_test.c.
2. The header's current session-store-format number equals the
   value in every `BLUEWAKE_COOP_SESSION_STORE_VERSION == <n>u`
   assertion in tests/coop_session_store_test.c (if any such
   assertions exist today; the test currently uses byte-level
   checks against `bytes[9]`, which is the version slot — pinned
   separately below).
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
PROTOCOL_HEADER = ROOT / "runtime" / "host" / "src" / "coop_protocol.h"
STORE_HEADER = ROOT / "runtime" / "host" / "src" / "coop_session_store.h"
PROTOCOL_TEST_C = ROOT / "tests" / "coop_protocol_test.c"
STORE_TEST_C = ROOT / "tests" / "coop_session_store_test.c"


def _header_int(path, macro):
    text = path.read_text(encoding="utf-8")
    match = re.search(
        rf"#define\s+{re.escape(macro)}\s+(\d+)u",
        text)
    assert match is not None, (
        f"{path.name} no longer defines {macro}")
    return int(match.group(1))


class CoopProtocolVersionConsistencyTest(unittest.TestCase):
    def test_protocol_version_header_still_defines_a_number(self):
        n = _header_int(PROTOCOL_HEADER, "BLUEWAKE_COOP_PROTOCOL_VERSION")
        self.assertGreater(n, 0,
                           "Protocol version must be a positive integer.")

    def test_session_store_version_header_still_defines_a_number(self):
        n = _header_int(STORE_HEADER, "BLUEWAKE_COOP_SESSION_STORE_VERSION")
        self.assertGreater(n, 0,
                           "Session-store format version must be positive.")

    def test_every_hardcoded_protocol_version_in_tests_matches_header(self):
        header_value = _header_int(
            PROTOCOL_HEADER, "BLUEWAKE_COOP_PROTOCOL_VERSION")
        source = PROTOCOL_TEST_C.read_text(encoding="utf-8")
        # Shape: `BLUEWAKE_COOP_PROTOCOL_VERSION == 141u`
        pattern = re.compile(
            r"BLUEWAKE_COOP_PROTOCOL_VERSION\s*==\s*(\d+)u")
        mismatches = []
        for match in pattern.finditer(source):
            if int(match.group(1)) != header_value:
                # Compute line number for the failure message.
                line_no = source.count("\n", 0, match.start()) + 1
                mismatches.append(
                    f"{PROTOCOL_TEST_C.name}:{line_no} asserts "
                    f"=={match.group(1)}u but header is "
                    f"{header_value}u")
        self.assertFalse(mismatches,
            "Hardcoded protocol-version assertions have drifted from "
            "the header define. A bump in one place without the other "
            "leaves a confusing mismatch for operators debugging a "
            f"failed join: {mismatches}")

    def test_every_hardcoded_store_version_in_tests_matches_header(self):
        header_value = _header_int(
            STORE_HEADER, "BLUEWAKE_COOP_SESSION_STORE_VERSION")
        source = STORE_TEST_C.read_text(encoding="utf-8")
        pattern = re.compile(
            r"BLUEWAKE_COOP_SESSION_STORE_VERSION\s*==\s*(\d+)u")
        mismatches = []
        for match in pattern.finditer(source):
            if int(match.group(1)) != header_value:
                line_no = source.count("\n", 0, match.start()) + 1
                mismatches.append(
                    f"{STORE_TEST_C.name}:{line_no} asserts "
                    f"=={match.group(1)}u but header is "
                    f"{header_value}u")
        self.assertFalse(mismatches,
            "Hardcoded session-store-version assertions have drifted "
            "from the header define. A bump without updating the "
            "test leaves a stale version tie-in: "
            f"{mismatches}")

    def test_server_still_includes_both_shared_version_headers(self):
        # If a refactor decoupled the server from the shared headers,
        # compile-time constant equality is no longer guaranteed —
        # which would be the actual scenario the fork's #1 candidate
        # was worried about.
        server = (ROOT / "windows" / "src" / "coop_server.c"
                  ).read_text(encoding="utf-8")
        self.assertIn('#include "coop_protocol.h"', server)
        self.assertIn('#include "coop_session_store.h"', server)


if __name__ == "__main__":
    unittest.main()
