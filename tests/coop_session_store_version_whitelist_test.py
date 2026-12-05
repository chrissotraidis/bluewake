"""Locks the session-store decoder's version whitelist against drift.

Captured 2026-12-03 from a fork audit.

`runtime/host/src/coop_session_store.c` keeps two mirrors of the
current session-store version number:

- `BLUEWAKE_COOP_SESSION_STORE_VERSION` in
  `runtime/host/src/coop_session_store.h` — the write side; the
  encoder stamps this into `output[9]` (line 1307).
- The read side enumerates every historical version in the
  `decode_session_store_into` whitelist around line 1353–1365:
  `data[9] != STORE_VERSION_1 && ... && data[9] != STORE_VERSION_24`.

Adding a new version requires THREE coordinated edits:

1. Bump `BLUEWAKE_COOP_SESSION_STORE_VERSION` in the header.
2. Add a new `#define STORE_VERSION_N` at the top of the .c file.
3. Add `&& data[9] != STORE_VERSION_N` to the whitelist clause.

If step 3 is forgotten, the next server boot writes
`output[9] = N` but the decoder rejects it, `server_session_store_
load` discards the store, and co-op progress silently resets to a
cold session. There is no error line naming the cause.

This test enforces the three-way consistency: for every integer
`N` from 1 through the header's current value, the .c file must
contain both a `#define STORE_VERSION_N` and a matching
`STORE_VERSION_N` token inside the decoder body.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / "runtime" / "host" / "src" / "coop_session_store.h"
SOURCE = ROOT / "runtime" / "host" / "src" / "coop_session_store.c"


def _header_version():
    text = HEADER.read_text(encoding="utf-8")
    match = re.search(
        r"#define\s+BLUEWAKE_COOP_SESSION_STORE_VERSION\s+(\d+)u",
        text)
    assert match is not None
    return int(match.group(1))


def _decoder_body():
    text = SOURCE.read_text(encoding="utf-8")
    start = text.index("decode_session_store_into")
    # Walk braces to balance.
    brace_start = text.index("{", start)
    depth = 0
    end = len(text)
    for i in range(brace_start, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                end = i + 1
                break
    return text, text[start:end]


_FULL, _DECODER = _decoder_body()


class CoopSessionStoreVersionWhitelistTest(unittest.TestCase):
    def test_every_version_up_to_current_has_a_store_version_define(self):
        version = _header_version()
        missing = []
        for n in range(1, version + 1):
            pattern = rf"#define\s+STORE_VERSION_{n}\s+{n}u\b"
            if not re.search(pattern, _FULL):
                missing.append(f"STORE_VERSION_{n}")
        self.assertFalse(missing,
            "A bumped BLUEWAKE_COOP_SESSION_STORE_VERSION is "
            "missing one or more STORE_VERSION_N defines at the "
            "top of coop_session_store.c. Without the define, "
            "the decoder whitelist clause below cannot even be "
            f"written and the next boot would discard the store: "
            f"{missing}")

    def test_every_version_up_to_current_appears_in_decoder_whitelist(self):
        version = _header_version()
        missing = []
        for n in range(1, version + 1):
            token = f"STORE_VERSION_{n}"
            # The whitelist pattern is `data[9] != STORE_VERSION_N`,
            # with surrounding whitespace variable. Just check that
            # the token appears in the decoder body — a `#define`
            # for it in the .c file wouldn't be inside this slice
            # since the defines live above the function.
            if token not in _DECODER:
                missing.append(token)
        self.assertFalse(missing,
            "The decoder's data[9] whitelist does not cover every "
            "version up to today's BLUEWAKE_COOP_SESSION_STORE_"
            "VERSION. A future encoded store at the missing "
            "version will be silently discarded on load, resetting "
            f"progress to a cold session: {missing}")

    def test_header_and_encoder_write_the_same_byte(self):
        # The encoder at line ~1307 writes `output[9] = <macro>;`
        # Make sure the macro it writes is the header's.
        encoder_write = re.search(
            r"output\[9\]\s*=\s*BLUEWAKE_COOP_SESSION_STORE_VERSION\b",
            _FULL)
        self.assertIsNotNone(encoder_write,
            "The encoder no longer writes output[9] from "
            "BLUEWAKE_COOP_SESSION_STORE_VERSION; the three-way "
            "consistency this test guards relies on the header "
            "being the single source of truth. Update the test "
            "and the root-cause reasoning together if this is "
            "intentional.")


if __name__ == "__main__":
    unittest.main()
