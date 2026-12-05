"""Keep focused carry traces from enabling unrelated high-volume tracing."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
HARNESS = ROOT / "tests" / "fixtures" / "TEST_ALL_LOCAL.ps1"


class CarryTraceScopeTest(unittest.TestCase):
    def test_carry_trace_does_not_enable_global_actor_trace(self):
        source = HARNESS.read_text(encoding="utf-8")
        diagnostics = source.split("$coopDiagnosticsRequested =", 1)[1].split(
            "$coopTrace =", 1)[0]
        transport = source.split("$coopTraceTransport =", 1)[1].split(
            "$server =", 1)[0]

        self.assertNotIn("$TraceCarry", diagnostics)
        self.assertNotIn("$TraceCarry", transport)
        self.assertIn("BLUEWAKE_COOP_TRACE_CARRY = $(if ($TraceCarry)", source)
        self.assertIn("BLUEWAKE_COOP_ITEM_TRACE = $(if ($TraceCarry)", source)


if __name__ == "__main__":
    unittest.main()
