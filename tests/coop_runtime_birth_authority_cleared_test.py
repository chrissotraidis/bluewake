"""Drift-pin the runtime birth-authority tri-state API and validation order.

Captured 2026-12-04 from a fork audit documented in
``docs/status/COOP_RUNTIME_BIRTH_AUTHORITY_CLEARED_2026-12-04.md``.

The audit found that ``coop_runtime_birth_authority.c`` already uses the
tri-state-enum return pattern that the pig-feed-txn doc holds up as the
in-tree fix lane for the bomb/beedle/pig-hit conflation findings. These
drift-pins catch any regression that would re-introduce conflation, drop
validation calls, or leak partial state on a failure return.
"""

from __future__ import annotations

import os
import unittest


_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
_SRC = os.path.join(_ROOT, "runtime", "host", "src",
                    "coop_runtime_birth_authority.c")
_HDR = os.path.join(_ROOT, "runtime", "host", "src",
                    "coop_runtime_birth_authority.h")


def _read(path: str) -> str:
    with open(path, "r", encoding="utf-8") as fh:
        return fh.read()


class RuntimeBirthAuthorityClearedDriftTest(unittest.TestCase):
    """Guard the API shape and validation flow that make this subsystem safe."""

    def test_seven_result_variants_still_distinct(self) -> None:
        hdr = _read(_HDR)
        for variant in (
            "BLUEWAKE_COOP_RUNTIME_BIRTH_GRANTED",
            "BLUEWAKE_COOP_RUNTIME_BIRTH_REPLAYED",
            "BLUEWAKE_COOP_RUNTIME_BIRTH_INVALID",
            "BLUEWAKE_COOP_RUNTIME_BIRTH_TOKEN_CONFLICT",
            "BLUEWAKE_COOP_RUNTIME_BIRTH_ORDINAL_EXHAUSTED",
            "BLUEWAKE_COOP_RUNTIME_BIRTH_CAPACITY_EXHAUSTED",
            "BLUEWAKE_COOP_RUNTIME_BIRTH_ID_COLLISION",
        ):
            self.assertIn(variant, hdr,
                          f"result enum variant {variant} missing — "
                          "conflation may have been re-introduced")

    def test_ledger_is_valid_guards_grant_and_export(self) -> None:
        src = _read(_SRC)
        # Three references: one in init, one in grant, one in export.
        self.assertGreaterEqual(src.count("ledger_is_valid("), 3,
            "ledger_is_valid should be called from init, grant, and export")

    def test_grant_zeroes_outputs_before_any_early_return(self) -> None:
        src = _read(_SRC)
        # The out-param zeroing must appear BEFORE the first `return`.
        zero_idx = src.find("*spawn_ordinal_out = 0u")
        first_return = src.find("return BLUEWAKE_COOP_RUNTIME_BIRTH_INVALID")
        self.assertNotEqual(zero_idx, -1,
                            "spawn_ordinal_out zeroing lost")
        self.assertNotEqual(first_return, -1,
                            "INVALID early-return lost")
        self.assertLess(zero_idx, first_return,
            "out-params must be zeroed before any early return "
            "or a failure path can leak caller-visible state")

    def test_ordinal_exhaustion_uses_uint32_and_uint16_max_guard(self) -> None:
        src = _read(_SRC)
        self.assertIn("uint32_t next_ordinal", src,
            "next_ordinal must be uint32_t so that +1 cannot wrap silently")
        self.assertIn("next_ordinal > UINT16_MAX", src,
            "explicit > UINT16_MAX check lost")

    def test_token_capacity_co_bounded_with_identity_capacity(self) -> None:
        hdr = _read(_HDR)
        self.assertIn(
            "#define BLUEWAKE_COOP_RUNTIME_BIRTH_TOKEN_CAPACITY", hdr)
        self.assertIn("BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY", hdr,
            "token capacity must stay pinned to session-identity capacity "
            "so both limits saturate together")

    def test_replay_lookup_keyed_on_slot_connection_token(self) -> None:
        src = _read(_SRC)
        # The replay branch must gate on all three scoping fields together.
        self.assertIn("prior->slot == slot", src)
        self.assertIn("prior->connection_generation == connection_generation",
                      src)
        self.assertIn("prior->token == token", src,
            "replay lookup must key on (slot, connection_generation, token) "
            "triple — any weaker key reintroduces replay confusion")

    def test_token_conflict_distinct_from_replay(self) -> None:
        src = _read(_SRC)
        # Same scoped token with a different signature must NOT be treated
        # as a replay — the TOKEN_CONFLICT branch must be present.
        self.assertIn("prior->signature_id != signature_id", src)
        self.assertIn("return BLUEWAKE_COOP_RUNTIME_BIRTH_TOKEN_CONFLICT",
                      src)


if __name__ == "__main__":
    unittest.main()
