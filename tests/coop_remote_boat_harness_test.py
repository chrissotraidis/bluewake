import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "windows_builder_coop_package", ROOT / "scripts/windows/build.py")
BUILDER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(BUILDER)


@unittest.skipUnless(
    (ROOT / "windows/coop-launchers/TEST_ALL_LOCAL.ps1").is_file(),
    "local boat automation harness is not included in this source checkout",
)
class RemoteBoatHarnessFixtureTest(unittest.TestCase):
    def test_package_includes_met_korl_card_helper_and_harness_wires_it(self):
        with tempfile.TemporaryDirectory() as temp:
            package = Path(temp)
            BUILDER.Builder.copy_coop_launchers(package, 101)
            self.assertTrue((package / "card_set_event_flag.py").is_file())
            self.assertTrue((package / "card_container.py").is_file())
            self.assertTrue((package / "save_set_restart.py").is_file())

        harness = (ROOT / "windows/coop-launchers/TEST_ALL_LOCAL.ps1").read_text(
            encoding="utf-8")
        self.assertIn("if ($TestRemoteBoatBoarding) {\n    # Red Lions' retail create handler requires MET_KORL", harness)
        self.assertIn("remote-boat-starting-card-MET_KORL.card", harness)
        self.assertIn("& py -3 $boatCardTool $StartingCard $boatCardFixture 0x0F80 1", harness)
        self.assertIn("$StartingCard = $boatCardFixture", harness)

    def test_remote_boat_check_requires_reciprocal_rendered_visibility(self):
        harness = (ROOT / "windows/coop-launchers/TEST_ALL_LOCAL.ps1").read_text(
            encoding="utf-8")
        self.assertIn("function Get-RemoteBoatVisualEvidence(", harness)
        self.assertIn("-Lines $playerOneClientLines.ToArray() -ExpectedBoatOwner 2", harness)
        self.assertIn("-Lines $playerTwoClientDiagnostics -ExpectedBoatOwner 1", harness)
        self.assertIn("$playerTwoRemoteBoatVisuals.HasRemoteCollisionRegistration", harness)
        self.assertIn("$playerTwoRemoteBoatVisuals.HasRemoteBoatNativeDraw", harness)
        self.assertIn("$playerTwoRemoteBoatVisuals.HasDistinctRemoteHorizontalPoses", harness)
        self.assertIn("Rendered Player 2 client: remote boat native visibility proof", harness)


if __name__ == "__main__":
    unittest.main()
