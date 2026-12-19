"""measure.py's frame pacing, on synthetic logs and a fake adb. No phone: what a real SurfaceFlinger prints can differ."""
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts/android"))
import measure  # noqa: E402

LAYER = "SurfaceView[dev.bluewake.BlueWake/dev.bluewake.android.BlueWakeActivity](BLAST)#77"
WAITING = 2**63 - 1

# Answers the shell commands measure.py sends. The log and the display's list both grow with each look.
FAKE_ADB = r'''#!/usr/bin/env python3
import os, sys
from pathlib import Path
state = Path(os.environ["FAKE_ADB_STATE"])
command = " ".join(sys.argv[3:])
def tick(name):
    f = state / name
    n = int(f.read_text()) + 1 if f.exists() else 1
    f.write_text(str(n))
    return n
def log(looks):
    print("[aurora:info:aurora::gpu] Using surface format RGBA8Unorm, present mode Mailbox")
    for s in range(50 * 60, (51 + looks) * 60, 60):
        print(f"12:00:00.000 [perf] retrace={s} rate=59.9 worst_ms=17.0 hitches=0 busy=90%")
        for p in range(s // 2, s // 2 + 30):
            print(f"12:00:00.000 [display-timing] present={p} us={p * 33333}")
if "ls " in command and "main.dol" in command: print("/x/main.dol")
elif command.startswith("shell am start"): (state / "started").touch()
elif command.startswith("shell ls") and command.endswith("/logs"):
    print("session-old.log" + (" session-new.log session-in-progress" if (state / "started").exists() else ""))
elif "tail -c" in command: log(tick("looks"))
elif command.startswith("shell cat") and "session-new.log" in command: log(int((state / "looks").read_text()))
elif "pidof" in command: print(1234)
elif "scaling_max_freq" in command: print("1704000\n2367000\n2914000")
elif "SurfaceFlinger --list" in command: print("StatusBar#1\nRequestedLayerState{@LAYER@ parentId=76 z=-2}")
elif "SurfaceFlinger --latency" in command:
    assert "'@LAYER@'" in command, command
    last = 200 + 40 * tick("polls")
    print(16666667)
    for f in range(last - 127, last): print(f * 33333334 - 5, f * 33333334, f * 33333334 - 9)
    print(5, @WAITING@, 5)
elif "simpleperf" in command:
    import time; time.sleep(4)
    print("  SDLThread 1 2 6,000,000 cpu-cycles\n  SDLThread 1 2 9,000,000 instructions")
'''.replace("@LAYER@", LAYER).replace("@WAITING@", str(WAITING))


class AndroidMeasureTest(unittest.TestCase):
    def test_presents_only_inside_the_count(self):
        log = "\n".join(["[display-timing] present=1 us=0", "[perf] retrace=60 rate=60", "[display-timing] present=2 us=90000",
                         "[display-timing] present=3 us=120000", "[display-timing] present=5 us=500000",
                         "[display-timing] present=6 us=550000", "[perf] retrace=120 rate=60",
                         "[display-timing] present=7 us=900000"])
        self.assertEqual(measure.present_gaps(log, 60, 120), [30000, 50000])

    def test_layers(self):
        listing = "\n".join(["Background for " + LAYER, LAYER.replace("(BLAST)", ""), LAYER,
                             LAYER.replace("BlueWake/", "BlueWakeDev/"),
                             "RequestedLayerState{" + LAYER + " parentId=3 relativeParentId=4}"])
        self.assertEqual(measure.game_layers(listing, "dev.bluewake.BlueWake"),
                         [LAYER, LAYER, LAYER.replace("(BLAST)", "")])

    def test_frames_not_shown_leave_no_gap(self):
        period, frames = measure.shown_frames(f"16666667\n0\t0\t0\n1\t100\t1\n2\t200\t2\n3\t{WAITING}\t3\n4\t400\t4\n")
        self.assertEqual((period, frames), (16666667, {200: 100}))
        self.assertEqual(measure.shown_frames(""), (None, {}))

    def test_held_refreshes(self):
        ms = 1000000
        result = measure.shown_pacing(16666667, {33 * ms: 0, 67 * ms: 33 * ms, 100 * ms: 67 * ms, 150 * ms: 100 * ms})
        self.assertEqual(result["held_refreshes_percent"], {"2": 75.0, "3": 25.0})
        self.assertEqual((result["over_40ms_percent"], result["low_1_percent_fps"]), (25.0, 20.0))

    @unittest.skipIf(os.name == "nt", "the fake adb is a script")
    def test_a_whole_run(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            adb = tmp / "adb"
            adb.write_text(FAKE_ADB)
            adb.chmod(0o755)
            run = subprocess.run([sys.executable, str(ROOT / "scripts/android/measure.py"), "--adb", str(adb), "--serial", "X",
                                  "--card-on-device", "/x/GZLE01.card", "--pacing", "--warm", "0.01", "--seconds", "4",
                                  "--out", str(tmp / "out")], env={**os.environ, "FAKE_ADB_STATE": str(tmp)},
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            result = json.loads((tmp / "out/build-rendered.json").read_text())
            self.assertIn("DOL_AURORA_PRESENT_LOG=1\n", (tmp / "out/build-rendered.env").read_text())
        self.assertEqual(result["present_mode"], "Mailbox")
        self.assertEqual(result["count_start"]["clock_caps"], ["1704000", "2367000", "2914000"])
        self.assertEqual(result["pacing"]["presents"]["mean_ms"], 33.33)
        self.assertEqual(result["pacing"]["shown"]["held_refreshes_percent"], {"2": 100.0})
        # Two more looks after the first, 40 new frames each: what was on the list before the count is left out.
        self.assertEqual(result["pacing"]["shown"]["gaps"] % 40, 0)
        self.assertLess(result["pacing"]["shown"]["gaps"], 128)


if __name__ == "__main__":
    unittest.main()
