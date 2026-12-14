#!/usr/bin/env python3
"""BlueWake Builder for Linux: turn your own game disc into your own game, on your PC.

    python scripts/linux/build.py DISC [--out build/linux] [options]

DISC is your own The Wind Waker (GameCube, USA GZLE01 revision 0) image, an
uncompressed .iso or .gcm. (Compressed Dolphin images are not converted here;
convert them to ISO in Dolphin first.)

The Linux counterpart of scripts/windows/build.py. It reads the bluewake
profile's pins (RecompCore, DolRecomp) and verified source digest, so every
builder translates the same code; docs/LINUX.md explains the port.

Steps, each logged under OUT/logs:
  1 tools        clang + lld + llvm-profdata, CMake 3.25+, Ninja, git, Python 3.10+
  2 dependencies the pinned RecompCore and DolRecomp sources (ref/recompcore)
  3 disc         check the disc id and revision (the disc is verified on extract)
  4 extract      main.dol and the 415 RELs from the disc
  5 translate    the game's PowerPC code to C (DolRecomp)
  6 generate     the composite source, compared with the verified digest
  7 mods         widescreen 16:9, 16:10 and 21:9 and Better Wind Waker's options (--no-mods skips)
  8 prepare      the certified native accelerators, fixed CPU, direct calls and
                 gather pipe (--conservative skips them)
  9 train        local optimization profile from headless playbacks (--no-train skips;
                 --host-only keeps the last build's)
 10 compile      the game module, gGZLE01_recomp.so (the long step)
 11 app          bluewake, Aurora (Vulkan/OpenGL through Dawn), SDL3 and the DSP
 12 package      the app folder OUT/BlueWake, ready to run
 13 AppImage     optional with --appimage; package and audit the personal image

The app folder holds no part of your disc: the first launch's setup window
checks your disc and prepares main.dol and the RELs from it into the install
folder. What is in the folder is code translated from YOUR disc (the game
module, and the host that runs it): it is yours alone, never share or upload
it. Your saves live in ~/.local/share/BlueWake, outside the build, so
rebuilding never touches them.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import tempfile
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
PROFILE = ROOT / "scripts/builder/profiles/bluewake.sh"
MODULE = "gGZLE01_recomp.so"
GC_MAGIC = 0xC2339F3D
CI_CONTAINER_IMAGE = "bluewake-linux-ci:local"
CI_CONTAINER_ENV = "BLUEWAKE_CI_CONTAINER"
LLVM18_BIN = Path("/usr/lib/llvm-18/bin")


class BuildError(Exception):
    pass


def die(message):
    raise BuildError(message)


def step(title):
    print(f"\n==> {title}", flush=True)


def default_jobs():
    """All cores, but no more parallel compiles than memory allows: the large
    translated chunks take 1 to 3 GB each in clang, and running out of commit
    kills the compiler ("LLVM ERROR: out of memory"; compile_module retries)."""
    cores = os.cpu_count() or 8
    try:
        with open("/proc/meminfo") as mem:
            for line in mem:
                if line.startswith("MemAvailable:"):
                    available = int(line.split()[1]) * 1024
                    return max(1, min(cores, int(available // (2.5 * 2**30))))
    except OSError:
        pass
    return cores


def profile_value(name):
    """A NAME=value pin from the bluewake profile, the builders' one source."""
    match = re.search(rf"^{name}=(\S+)$", PROFILE.read_text(), re.M)
    if not match:
        die(f"{PROFILE} has no {name}")
    return match.group(1)


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1 << 22), b""):
            digest.update(block)
    return digest.hexdigest()


def seventh_native_sources():
    """The seventh set (leaf compute) and the replay headers it compiles with.
    Joins a fingerprint only when --native-entries is on."""
    names = ["native_replay.h", "native_gx_run.h", "native_leaf_run.h", "native_leaf_group.inc"]
    for group in ("libm", "bgblk", "rot", "calc", "geom", "jas"):
        for suffix in (".c", ".h", "_list.h"):
            names.append(f"native_{group}{suffix}")
    return names


def gx_native_sources():
    """The fifth set (GX FIFO writers). Joins a fingerprint only when --native-gx is on."""
    return ["native_gx.c", "native_gx.h", "native_gx_list.h"]


def set4_native_sources():
    """The fourth set. Joins a fingerprint only when --native-set4 is on."""
    names = []
    for group in ("kankyo", "anim", "cc"):
        names.append(f"native_{group}.c")
        names.append(f"native_{group}.h")
    return names


def sync_tree(new, current):
    """Make `current` the same tree as `new`, replacing only files that differ,
    so the unchanged ones keep their timestamps and Ninja does not recompile
    them. `new` is removed."""
    current.mkdir(parents=True, exist_ok=True)
    wanted = set()
    for source in new.rglob("*"):
        rel = source.relative_to(new)
        target = current / rel
        wanted.add(rel)
        if source.is_dir():
            target.mkdir(exist_ok=True)
            continue
        if (target.is_file() and target.stat().st_size == source.stat().st_size
                and target.read_bytes() == source.read_bytes()):
            continue
        if target.is_dir():
            shutil.rmtree(target)
        target.parent.mkdir(parents=True, exist_ok=True)
        os.replace(source, target)
    for target in sorted(current.rglob("*"), reverse=True):
        if target.relative_to(current) not in wanted:
            if target.is_dir():
                shutil.rmtree(target)
            else:
                target.unlink()
    shutil.rmtree(new)


def file_times(root):
    """Each file's content hash and modification time under `root` (see keep_unchanged_times)."""
    times = {}
    if root.exists():
        for path in root.rglob("*"):
            if path.is_file():
                times[path.relative_to(root)] = (hashlib.sha256(path.read_bytes()).digest(), path.stat().st_mtime_ns)
    return times


def keep_unchanged_times(root, before):
    """Give every file whose content is what it was before regenerating its old
    modification time back. The composite source is regenerated whole and then
    rewritten by the mods and the prepared optimizations, so every file is new on
    disk even when its final content is not; Ninja then recompiles only the files
    that really changed. Returns (changed, total)."""
    changed = total = 0
    for path in root.rglob("*"):
        if not path.is_file():
            continue
        total += 1
        old = before.get(path.relative_to(root))
        if old is not None and hashlib.sha256(path.read_bytes()).digest() == old[0]:
            os.utime(path, ns=(path.stat().st_atime_ns, old[1]))
        else:
            changed += 1
    return changed, total


def watched_inputs():
    """What the prepared composite source takes from the app's own code: the
    guest addresses it names, as the preparation scripts read them
    (direct_calls.py, which native_entries.py and native_game_math.py share,
    and inline_save_restore_gpr.py). An app change that names no new address
    leaves the source as it is, so --host-only goes straight to compiling."""
    import importlib.util
    digest = hashlib.sha256()
    for name in ("direct_calls", "inline_save_restore_gpr"):
        spec = importlib.util.spec_from_file_location(f"bw_{name}", ROOT / "scripts/windows" / f"{name}.py")
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        addresses = ",".join(f"{a:08X}" for a in sorted(module.watched_addresses()))
        digest.update(f"{name}:{addresses};".encode())
    return digest.digest()


def saved_times(path):
    """The times file_times() recorded before an unfinished regeneration, or None."""
    try:
        data = json.loads(path.read_text())
        return {Path(rel): (bytes.fromhex(digest), int(mtime)) for rel, (digest, mtime) in data.items()}
    except (OSError, ValueError, TypeError):
        return None


def save_times(path, times):
    """Kept on disk until keep_unchanged_times() has used them: if a build stops
    between regenerating the source and that, the next one still restores the
    unchanged files' times instead of recompiling them all."""
    pending = path.with_name(path.name + ".tmp")
    pending.write_text(json.dumps({rel.as_posix(): [digest.hex(), mtime] for rel, (digest, mtime) in times.items()}))
    os.replace(pending, path)


def tree_digest(root):
    """scripts/ios/composite_manifest.py's digest of a generated tree."""
    out = subprocess.check_output([sys.executable, str(ROOT / "scripts/ios/composite_manifest.py"), str(root)],
                                  text=True)
    return out.split()[0]


def _inside(path, parent):
    try:
        path.relative_to(parent)
        return True
    except ValueError:
        return False


def _git_metadata_paths():
    """Git worktrees keep their metadata outside ROOT; expose it read-only."""
    paths = []
    for query in ("--git-dir", "--git-common-dir"):
        value = subprocess.check_output(["git", "rev-parse", query], cwd=ROOT, text=True).strip()
        path = Path(value)
        if not path.is_absolute():
            path = (ROOT / path).resolve()
        if not _inside(path, ROOT) and path not in paths:
            paths.append(path)
    return paths


def container_mounts(disc, out):
    """Ordered bind mounts; later mounts narrow access granted by parents."""
    disc = disc.resolve()
    out = out.resolve()
    mounts = [(ROOT, "rw")]
    mounts.extend((path, "ro") for path in _git_metadata_paths())
    if not _inside(out, ROOT):
        mounts.append((out, "rw"))
    # The exact file is over-mounted read-only even if its parent is writable.
    mounts.append((disc, "ro"))
    return mounts


def run_in_ci_container(args):
    """Re-run this exact builder invocation in the Linux CI environment."""
    if shutil.which("git") is None:
        die("--ci-container requires Git on the host so worktree paths can be mounted")
    docker = shutil.which("docker")
    if docker is None:
        die("--ci-container requires Docker; install it and start the Docker daemon")
    if not args.disc.resolve().is_file():
        die(f"disc image not found: {args.disc.resolve()}")

    daemon = subprocess.run([docker, "info"], capture_output=True, text=True)
    if daemon.returncode:
        detail = (daemon.stderr or daemon.stdout).strip().splitlines()
        die("Docker is installed but its daemon is unavailable"
            + (f": {detail[-1]}" if detail else ""))

    step("build the Linux CI container")
    dockerfile = ROOT / "scripts/linux/Dockerfile"
    context = dockerfile.parent
    # BlueWake and its AppImage are x86-64 artifacts. Declaring the platform
    # also lets Docker Desktop emulate this same image on an Arm host instead
    # of silently building an incompatible Arm image.
    image = subprocess.run([docker, "build", "--platform", "linux/amd64", "--file", dockerfile,
                            "--tag", CI_CONTAINER_IMAGE, context])
    if image.returncode:
        die(f"Docker could not build {CI_CONTAINER_IMAGE} (exit {image.returncode})")

    args.out.resolve().mkdir(parents=True, exist_ok=True)
    command = [docker, "run", "--rm", "--init", "--platform", "linux/amd64",
               "--user", f"{os.getuid()}:{os.getgid()}",
               "--env", "HOME=/tmp", "--env", f"{CI_CONTAINER_ENV}=1"]
    for path, mode in container_mounts(args.disc, args.out):
        command.extend(["--volume", f"{path}:{path}:{mode}"])
    command.extend(["--workdir", str(Path.cwd().resolve()), CI_CONTAINER_IMAGE,
                    "python3", str(Path(__file__).resolve()), *sys.argv[1:]])
    step("run the Linux build in the CI container")
    return subprocess.run(command).returncode


def select_container_toolchain(args):
    """The shared image puts LLVM 22 first (#437); --clang18 opts back into LLVM 18."""
    if not args.clang18:
        return
    if not LLVM18_BIN.is_dir():
        die(f"--clang18 requested, but {LLVM18_BIN} is missing from the container")
    os.environ["PATH"] = f"{LLVM18_BIN}{os.pathsep}{os.environ.get('PATH', '')}"


class Builder:
    def __init__(self, args):
        self.args = args
        self.out = args.out
        self.logs = self.out / "logs"
        self.env = os.environ
        self.recompcore = ROOT / "ref/recompcore"
        self.iso = None
        self.profile = None
        self.clang = None
        self.clang_version = None
        self.llvm_profdata = None

    # --- helpers -------------------------------------------------------
    def run(self, name, command, *, env=None, cwd=None, ninja=False):
        """Run a command with a complete log and progress every 15 seconds."""
        self.logs.mkdir(parents=True, exist_ok=True)
        log = self.logs / f"{name}.log"
        environment = dict(env or self.env or os.environ)
        if ninja:
            environment["NINJA_STATUS"] = "[%f/%t] "
        start = time.monotonic()
        print(f"  {name} (log: {log})", flush=True)
        with open(log, "wb") as stream:
            process = subprocess.Popen([str(c) for c in command], cwd=cwd or ROOT, stdout=stream,
                                       stderr=subprocess.STDOUT, env=environment)
            last = start
            while True:
                try:
                    status = process.wait(timeout=5)
                    break
                except subprocess.TimeoutExpired:
                    pass
                except KeyboardInterrupt:
                    process.terminate()
                    raise
                now = time.monotonic()
                if now - last >= 15:
                    last = now
                    detail = ""
                    try:
                        with open(log, "rb") as recent:
                            recent.seek(max(0, log.stat().st_size - 16384))
                            units = re.findall(rb"\[(\d+/\d+)\]", recent.read())
                        if units:
                            detail = f", {units[-1].decode()}"
                    except OSError:
                        pass
                    elapsed = int(now - start)
                    print(f"  {name}: {elapsed // 60}m {elapsed % 60:02d}s{detail}", flush=True)
        if status != 0:
            tail = log.read_bytes()[-4000:].decode(errors="replace")
            print(tail, file=sys.stderr)
            die(f"{name} failed (exit {status}); full log {log}")
        elapsed = int(time.monotonic() - start)
        if elapsed >= 60:
            print(f"  {name}: done in {elapsed // 60}m {elapsed % 60:02d}s", flush=True)
        return log

    def git(self, *args, cwd=None):
        return subprocess.check_output(["git", *args], cwd=cwd or ROOT, text=True,
                                       stderr=subprocess.DEVNULL).strip()

    # --- 1 tools -----------------------------------------------------
    def extractor_only_mode(self):
        return bool(getattr(self.args, "module_sources", False) or getattr(self.args, "source_only", False))

    def check_tools(self):
        if platform.system() != "Linux":
            die("this builder is for Linux; on Windows use scripts/windows/build.py")
        machine = platform.machine().lower()
        extractor_only = self.extractor_only_mode()
        if extractor_only:
            if machine not in ("x86_64", "amd64", "aarch64", "arm64"):
                die(f"an x86-64 or ARM64 Linux PC is required (this is {platform.machine()})")
        elif machine not in ("x86_64", "amd64"):
            die(f"an x86-64 Linux PC is required (this is {platform.machine()})")
        if sys.version_info < (3, 10):
            die("Python 3.10 or newer is required")
        if extractor_only:
            for tool in ("git", "cmake", "ninja"):
                if shutil.which(tool) is None:
                    die(f"missing {tool}: install Git, CMake 3.25+ and Ninja")
            version = subprocess.check_output(["cmake", "--version"], text=True).split()[2]
            if tuple(int(x) for x in version.split(".")[:2]) < (3, 25):
                die(f"CMake 3.25 or newer is required (found {version})")
            cc = shutil.which("cc") or shutil.which("clang") or shutil.which("gcc")
            cxx = shutil.which("c++") or shutil.which("clang++") or shutil.which("g++")
            if cc is None or cxx is None:
                die("missing a host C/C++ compiler for DolRecomp and the disc extractor "
                    "(for example: sudo apt install build-essential)")
            print(f"{Path(cc).name}; cmake {version}; ninja "
                  f"{subprocess.check_output(['ninja', '--version'], text=True).strip()}; "
                  f"{self.args.jobs} jobs ({platform.machine()}, module sources)")
            return
        for tool in ("git", "cmake", "ninja", "pkg-config", "clang++", "ld.lld"):
            if shutil.which(tool) is None:
                die(f"missing {tool}: install the Linux build dependencies listed in docs/LINUX.md "
                    "or rerun with --ci-container")
        version = subprocess.check_output(["cmake", "--version"], text=True).split()[2]
        if tuple(int(x) for x in version.split(".")[:2]) < (3, 25):
            die(f"CMake 3.25 or newer is required (found {version})")
        clang = shutil.which("clang")
        self.clang = clang
        if clang is None:
            die("missing clang: the host and the game module need it (sudo apt install clang)")
        clang_version = subprocess.check_output([clang, "--version"], text=True).splitlines()[0]
        major = int(re.search(r"version (\d+)", clang_version).group(1))
        if major < 17:
            die(f"clang 17 or newer is required ({clang_version})")
        self.clang_version = clang_version
        # Prefer llvm-profdata beside clang (they travel together in a normal
        # LLVM install), but fall back to PATH so distros that package it
        # separately (NixOS, Homebrew, split distro packages) work unchanged.
        self.llvm_profdata = shutil.which("llvm-profdata")
        beside = str(Path(clang).with_name("llvm-profdata"))
        if self.llvm_profdata is None and Path(beside).is_file():
            self.llvm_profdata = beside
        if self.llvm_profdata is None:
            die("llvm-profdata is missing; install it (sudo apt install llvm)")
        if self.args.appimage:
            self.check_appimage_tools()
        self.check_march()
        print(f"{clang_version}; cmake {version}; ninja "
              f"{subprocess.check_output(['ninja', '--version'], text=True).strip()}; "
              f"{self.args.jobs} jobs; -march={self.args.march}")

    def check_appimage_tools(self):
        """Fail before the long build when optional packaging tools are absent."""
        appimagetool = os.environ.get("APPIMAGETOOL", "appimagetool")
        required = (appimagetool, "desktop-file-validate", "zsyncmake", "readelf")
        missing = [tool for tool in required if shutil.which(tool) is None]
        if shutil.which("magick") is None and shutil.which("convert") is None:
            missing.append("ImageMagick (magick or convert)")
        runtime = os.environ.get("APPIMAGE_RUNTIME_FILE")
        if runtime and not Path(runtime).is_file():
            die(f"APPIMAGE_RUNTIME_FILE is not a file: {runtime}")
        if missing:
            die("--appimage is missing packaging tools: " + ", ".join(missing)
                + "; install the packages listed in docs/LINUX.md or use --ci-container")

    def check_march(self):
        """The game module is compiled for --march; refuse a level this CPU lacks."""
        levels = {"x86-64": set(), "x86-64-v2": {"sse4.2", "popcnt"},
                  "x86-64-v3": {"sse4.2", "popcnt", "avx", "avx2", "fma", "bmi", "bmi2", "movbe", "lzcnt"}}
        if self.args.march not in levels:
            return
        probe = self.out / "tools/march_probe.c"
        probe.parent.mkdir(parents=True, exist_ok=True)
        in_ci_container = self.args.ci_container and os.environ.get(CI_CONTAINER_ENV) == "1"
        boolean = "!!" if in_ci_container else ""
        probe.write_text(f"""#include <stdio.h>
int main(void) {{
    printf("sse4.2=%d popcnt=%d movbe=%d fma=%d avx=%d avx2=%d bmi=%d bmi2=%d lzcnt=%d\\n",
           {boolean}__builtin_cpu_supports("sse4.2"), {boolean}__builtin_cpu_supports("popcnt"),
           {boolean}__builtin_cpu_supports("movbe"), {boolean}__builtin_cpu_supports("fma"),
           {boolean}__builtin_cpu_supports("avx"), {boolean}__builtin_cpu_supports("avx2"),
           {boolean}__builtin_cpu_supports("bmi"), {boolean}__builtin_cpu_supports("bmi2"),
           {boolean}__builtin_cpu_supports("lzcnt"));
    return 0;
}}
""")
        exe = probe.with_suffix("")
        # LLVM releases differ on the accepted spellings here (Clang 18 rejects
        # movbe and lzcnt). Keep the shared image's probe on Ubuntu's system cc;
        # this selects only -march, while every BlueWake artifact still uses the
        # Clang selected above. Native builds retain their existing Clang probe.
        probe_compiler = shutil.which("cc") if in_ci_container else self.clang
        subprocess.run([probe_compiler, "-O1", str(probe), "-o", str(exe)],
                       check=True, capture_output=True)
        report = subprocess.check_output([str(exe)], text=True).split()
        have = {name for name, bit in (item.split("=") for item in report) if bit == "1"}
        if not levels[self.args.march] <= have:
            fallback = "x86-64-v2" if levels["x86-64-v2"] <= have else "x86-64"
            print(f"this CPU lacks {self.args.march} ({', '.join(sorted(levels[self.args.march] - have))}); "
                  f"using -march={fallback}")
            self.args.march = fallback

    # --- 2 dependencies ------------------------------------------------
    def dependencies(self):
        sha = profile_value("RECOMPCORE_SHA")
        dolrecomp_sha = profile_value("DOLRECOMP_SHA")
        url = profile_value("RECOMPCORE_URL")
        rc = self.recompcore
        if not (rc / ".git").exists():
            if rc.exists() and any(rc.iterdir()):
                die(f"{rc} exists but is not a git checkout: move it aside and rerun")
            rc.mkdir(parents=True, exist_ok=True)
            subprocess.check_call(["git", "init", "-q"], cwd=rc)
        head = subprocess.run(["git", "rev-parse", "HEAD"], cwd=rc, capture_output=True, text=True).stdout.strip()
        if head != sha:
            if self.git("status", "--porcelain", "--untracked-files=no", cwd=rc):
                die(f"{rc} has local changes and is not at {sha}: move it aside and rerun")
            print(f"fetching RecompCore {sha}")
            subprocess.run(["git", "remote", "remove", "bluewake"], cwd=rc, capture_output=True)
            subprocess.check_call(["git", "remote", "add", "bluewake", url], cwd=rc)
            self.run("recompcore-fetch", ["git", "-C", rc, "fetch", "--recurse-submodules=no", "--depth", "1",
                                          "bluewake", sha])
            subprocess.check_call(["git", "checkout", "-q", "--detach", "FETCH_HEAD"], cwd=rc)
        if self.git("rev-parse", "HEAD", cwd=rc) != sha:
            die(f"{rc} is not at {sha}")
        subprocess.check_call(["git", "submodule", "sync", "-q", "--", "DolRecomp"], cwd=rc)
        sub = rc / "DolRecomp"
        current = subprocess.run(["git", "rev-parse", "HEAD"], cwd=sub, capture_output=True, text=True).stdout.strip() \
            if (sub / ".git").exists() else ""
        if current != dolrecomp_sha:
            self.run("dolrecomp-fetch", ["git", "-C", rc, "submodule", "update", "--init", "--depth", "1", "--",
                                         "DolRecomp"])
        if self.git("rev-parse", "HEAD", cwd=sub) != dolrecomp_sha:
            die(f"{sub} is not at {dolrecomp_sha}")
        if self.git("status", "--porcelain", "--untracked-files=no", cwd=rc) or \
                self.git("status", "--porcelain", "--untracked-files=no", cwd=sub):
            die(f"{rc} has local changes; the build must use the pinned source exactly")
        print(f"RecompCore {sha}, DolRecomp {dolrecomp_sha}")

    # --- 3 disc ----------------------------------------------------------
    def disc(self):
        source = self.args.disc.resolve()
        if not source.is_file():
            die(f"disc image not found: {source}")
        if source.suffix.lower() not in (".iso", ".gcm"):
            die(f"this builder reads an uncompressed .iso or .gcm; convert {source.name} "
                "to ISO in Dolphin first (right-click the game, Convert File -> ISO)")
        with open(source, "rb") as disc:
            header = disc.read(0x20)
        if len(header) < 0x20 or int.from_bytes(header[0x1C:0x20], "big") != GC_MAGIC:
            die(f"{source} is not a GameCube disc image")
        if header[:6] != b"GZLE01":
            die(f"this is a GameCube disc, but not The Wind Waker (USA, GZLE01): its id is "
                f"{header[:6].decode(errors='replace')}")
        if header[7] != 0:
            die(f"this is GZLE01 revision {header[7]}; BlueWake supports revision 0 only")
        self.iso = source
        print(f"disc: {self.iso} (GZLE01 revision 0)")

    # --- tools built from source ---------------------------------------
    def build_dolrecomp(self):
        build = self.out / "dolrecomp"
        self.run("dolrecomp-configure", ["cmake", "-S", self.recompcore / "DolRecomp", "-B", build, "-G", "Ninja",
                                         "-DCMAKE_BUILD_TYPE=Release", "-DDOLRECOMP_WARNINGS_AS_ERRORS=OFF"])
        self.run("dolrecomp-build", ["cmake", "--build", build, "--target", "dolrecomp", "-j", self.args.jobs],
                 ninja=True)
        return build / "dolrecomp"

    def configure_app(self, build=None, *, extractor_only=False):
        """The app (host) build: Aurora on Dawn (Vulkan/OpenGL) with vendored SDL3,
        compiled with clang at the same CPU level as the game module (the FIFO
        worker's matrix work for Smooth Motion needs AVX2 and FMA to keep up).

        --appimage builds the app as Linux CI does: LLVM libc++, which the AppImage carries, and Dawn
        built from source with it. The prebuilt Dawn package is compiled against libstdc++, so an app
        linked with it needs the player's own libstdc++ (GLIBCXX_*), which check_appimage_abi.py
        rejects. It has its own build folder, so a folder build keeps the faster prebuilt Dawn.

        extractor_only builds only bluewake_disc_extract without Aurora, Dawn, SDL3 or x86-64
        tuning flags, so --module-sources and --source-only work on both x86-64 and ARM64 Linux."""
        if extractor_only:
            self.app_build = build or self.out / "extractor"
            self.run("app-configure", [
                "cmake", "-S", ROOT / "linux", "-B", self.app_build, "-G", "Ninja",
                "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=OFF",
                "-DBLUEWAKE_LINUX_EXTRACTOR_ONLY=ON"])
            return
        appimage = getattr(self.args, "appimage", False)
        self.app_build = build or self.out / ("app-appimage" if appimage else "app")
        cxx_flags = f"-march={self.args.march} -g"
        runtime = ["-DAURORA_DAWN_PROVIDER=package", "-DAURORA_DAWN_LINKAGE=static"]
        if appimage:
            cxx_flags += " -stdlib=libc++"
            runtime = ["-DCMAKE_EXE_LINKER_FLAGS=-stdlib=libc++", "-DCMAKE_SHARED_LINKER_FLAGS=-stdlib=libc++",
                       "-DCMAKE_CXX_STANDARD_LIBRARIES=", "-DCMAKE_DISABLE_FIND_PACKAGE_SQLite3=TRUE",
                       "-DCMAKE_DISABLE_FIND_PACKAGE_absl=TRUE", "-DDAWN_USE_GLFW=OFF",
                       "-DAURORA_DAWN_PROVIDER=vendor", "-DAURORA_DAWN_LINKAGE=static"]
        self.run("app-configure", [
            "cmake", "-S", ROOT / "linux", "-B", self.app_build, "-G", "Ninja",
            "-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++",
            "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=OFF",
            f"-DCMAKE_C_FLAGS=-march={self.args.march} -g",
            f"-DCMAKE_CXX_FLAGS={cxx_flags}", *runtime,
            "-DAURORA_SDL3_PROVIDER=vendor", "-DAURORA_SDL3_LINKAGE=static"])

    # --- 4 extract -------------------------------------------------------
    def extract(self, iso, game):
        self.run("disc-extract-build", ["cmake", "--build", self.app_build, "--target", "bluewake_disc_extract"],
                 ninja=True)
        self.run("disc-extract", [self.app_build / "bluewake_disc_extract", iso, game])
        rels = len(list((game / "rels").glob("*.rel")))
        if rels != 415:
            die(f"expected 415 RELs in {game / 'rels'}, found {rels}")

    # --- 5 translate -------------------------------------------------------
    def translate(self, dol, out, rels=None, name="translate", sites=()):
        pending = out.with_name(out.name + ".new")
        shutil.rmtree(pending, ignore_errors=True)
        pending.mkdir(parents=True)
        self.run(f"{name}-dol", [self.dolrecomp, "--gamecube", "--backend", "c", "--cpu", "gekko",
                                 "--partition-instructions", "4096", *sites, dol, pending / "dol", "-j", self.args.jobs])
        if rels is not None:
            rels_arg = rels.as_posix().rstrip("/") + "/" if sites else rels
            self.run(f"{name}-rels", [self.dolrecomp, "--gamecube", "--backend", "c", "--cpu", "gekko",
                                      "--rel-base", "0xC0400000", *sites, rels_arg, pending / "rels",
                                      "-j", self.args.jobs])
        shutil.rmtree(out, ignore_errors=True)
        os.replace(pending, out)

    def composite(self, dol_dir, rels_dir, rels_bin, main_dol, out, name):
        shutil.rmtree(out, ignore_errors=True)
        self.run(name, [sys.executable, ROOT / "scripts/generate_composite.py", "--dol-dir", dol_dir,
                        "--rels-dir", rels_dir, "--rels-bin-dir", rels_bin, "--main-dol", main_dol,
                        "--output-dir", out])

    # --- 6 generate ------------------------------------------------------
    def generate(self):
        o = self.out
        new = o / "composite-src.new"
        self.composite(o / "translated/dol/generated", o / "translated/rels/generated/rels", o / "game/rels",
                       o / "game/main.dol", new, "composite-generate")
        expected = profile_value("COMPOSITE_DIGEST")
        digest = tree_digest(new)
        if digest == expected:
            print(f"composite source digest {digest}: the verified tree")
        elif self.args.accept_new_composite:
            print(f"composite source digest {digest} differs from the verified {expected} (accepted)")
        else:
            die(f"composite source digest {digest} differs from the verified {expected} (wrong disc revision "
                f"or translator?); --accept-new-composite overrides")
        # Keep an identical tree in place: rewriting 750 files would make the
        # compile start over. Mods and the prepared optimizations are part of
        # the recorded inputs.
        inputs = hashlib.sha256()
        inputs.update((f"{digest}\n{int(self.mods)}\n{int(self.args.prepared_blocks)}\n"
                       f"{int(self.args.fixed_cpu)}\n{int(self.args.fixed_mem1)}\n{int(self.args.inline_fp)}\n{int(self.args.gather_pipe)}\n{int(getattr(self.args, 'gather_pipe_profile', False))}\n{int(self.args.direct_calls)}\n{int(self.args.inline_gpr)}\n{int(self.args.native_j3d)}\n{int(self.args.native_vec)}\n{int(self.args.native_math)}\n{int(self.args.native_skin)}\n{int(self.args.native_game_math)}\n"
                       f"{int(self.args.gather_alias_cache)}\n"
                       f"{int(self.args.lean_memory)}\n{int(self.args.native_entries)}\n"
                       f"{int(getattr(self.args, 'cache_ops', False))}\n"
                       + ("lean_blocks\n" if getattr(self.args, "lean_blocks", False) else "")
                       + ("lean_deadlines\n" if getattr(self.args, "lean_deadlines", False) else "")
                       + ("behaviour_timing\n" if getattr(self.args, "behaviour_timing", False) else "")).encode())
        for f in (sorted((ROOT / "scripts/mods").glob("*")) + sorted((ROOT / "mods/widescreen").glob("*.gecko"))
                  + [ROOT / "mods/betterww/options.txt", ROOT / "mods/moduleart/options.txt",
                     ROOT / "scripts/windows/fast_blocks.py",
                     ROOT / "scripts/windows/return_ranges.py",
                     ROOT / "scripts/windows/global_guest_cpu.py", ROOT / "scripts/windows/chunk_headers.py",
                     ROOT / "cmake/composite/inline_fp.h", ROOT / "cmake/composite/gather_pipe.h",
                     ROOT / "cmake/composite/gather_pipe.c", ROOT / "cmake/composite/gather_pipe_batch.h",
                     ROOT / "scripts/windows/direct_calls.py", ROOT / "cmake/composite/direct_calls.c",
                     ROOT / "cmake/composite/direct_calls.h", ROOT / "cmake/composite/inline_gpr.h",
                     ROOT / "cmake/composite/native_j3d.c", ROOT / "cmake/composite/native_j3d.h",
                     ROOT / "cmake/composite/native_vec.c", ROOT / "cmake/composite/native_vec.h",
                     ROOT / "scripts/windows/native_game_math.py", ROOT / "cmake/composite/native_game_math.c",
                     ROOT / "cmake/composite/native_game_math.h", ROOT / "scripts/windows/native_skin.py",
                     ROOT / "cmake/composite/native_skin.c", ROOT / "cmake/composite/native_skin.h",
                     ROOT / "cmake/composite/native_math.c", ROOT / "cmake/composite/native_math.h",
                     ROOT / "cmake/composite/native_work_pool.c", ROOT / "cmake/composite/native_work_pool.h",
                     ROOT / "scripts/windows/inline_save_restore_gpr.py",
                     ROOT / "cmake/composite/native_fifo.c", ROOT / "cmake/composite/native_fifo.h",
                     ROOT / "cmake/composite/native_bg.c", ROOT / "cmake/composite/native_bg.h",
                     ROOT / "cmake/composite/native_mtxcalc.c", ROOT / "cmake/composite/native_mtxcalc.h",
                     ROOT / "cmake/composite/native_search.c", ROOT / "cmake/composite/native_search.h",
                     ROOT / "scripts/windows/native_entries.py",
                     ROOT / "scripts/windows/lean_memory.py", Path(__file__)]):
            if f.is_file():
                inputs.update(f.read_bytes())
        if getattr(self.args, "lean_deadlines", False):
            inputs.update((ROOT / "scripts/windows/lean_deadlines.py").read_bytes())
        if getattr(self.args, "behaviour_timing", False):
            inputs.update((ROOT / "scripts/windows/behaviour_timing.py").read_bytes())
        if getattr(self.args, "cache_ops", False):
            inputs.update((ROOT / "scripts/windows/cache_ops.py").read_bytes())
        if getattr(self.args, "fp_checks", False):
            inputs.update(b"fp_checks\n")
            inputs.update((ROOT / "scripts/windows/fp_checks.py").read_bytes())
        if getattr(self.args, "native_entries", False):
            for name in seventh_native_sources():
                inputs.update((ROOT / "cmake/composite" / name).read_bytes())
            inputs.update((ROOT / "scripts/windows/native_leaf_gen.py").read_bytes())
            inputs.update((ROOT / "scripts/windows/native_gx_gen.py").read_bytes())
        if getattr(self.args, "native_gx", False):
            for name in gx_native_sources():
                inputs.update((ROOT / "cmake/composite" / name).read_bytes())
            inputs.update((ROOT / "scripts/windows/native_gx_gen.py").read_bytes())
        if self.args.direct_calls or self.args.native_game_math or getattr(self.args, "native_entries", False):
            # The source-derived watch lists are part of the prepared module.
            inputs.update(watched_inputs())
        inputs = inputs.hexdigest()
        current = o / "composite-src"
        saved = (o / "composite-final.digest").read_text().strip() if (o / "composite-final.digest").exists() else ""
        same_inputs = (o / "composite-inputs.digest").exists() and \
            (o / "composite-inputs.digest").read_text().strip() == inputs
        # generate() also records the plain tree for --source-only. A matching
        # digest alone does not prove the later preparation phase completed.
        try:
            prepared = json.loads((o / "prepared-blocks.json").read_text())
        except (OSError, ValueError):
            prepared = {}
        prepared_done = isinstance(prepared, dict) and prepared.get("final_digest") == saved
        if current.exists() and same_inputs and saved and prepared_done and tree_digest(current) == saved:
            shutil.rmtree(new)
            print("the existing composite source is current")
            self.mods_pending = (o / "mods.done").read_text().strip() != "complete" \
                if (o / "mods.done").exists() else self.mods
            # Its final digest is written after preparation, so with the mods in
            # place it is already prepared: running the steps again would touch
            # chunks a later step rewrote (native_game_math.py refuses them).
            self.prepared_current = not (self.mods and self.mods_pending)
            # A build that stopped before restoring the unchanged files' times
            # left them here: restore them now (build()).
            self.source_times = saved_times(o / "composite-src.times.json")
        else:
            self.source_times = saved_times(o / "composite-src.times.json") or file_times(current)
            save_times(o / "composite-src.times.json", self.source_times)
            sync_tree(new, current)
            # A former plain/conservative receipt can have this same base digest
            # but different options. It no longer describes the reset source.
            (o / "prepared-blocks.json").unlink(missing_ok=True)
            (o / "composite-src.digest").write_text(digest + "\n")
            (o / "composite-inputs.digest").write_text(inputs + "\n")
            (o / "composite-final.digest").write_text(digest + "\n")
            (o / "mods.done").write_text("pending\n")
            self.mods_pending = self.mods
            self.prepared_current = False

    # --- 7 mods --------------------------------------------------------------
    def build_mods(self):
        self.run("mods", ["bash", ROOT / "scripts/mods/build_mods.sh", self.out, self.iso])
        o = self.out
        (o / "composite-final.digest").write_text(tree_digest(o / "composite-src") + "\n")
        (o / "mods.done").write_text("complete\n")

    # --- 8 prepare the accelerators ---------------------------------------
    def prepare_blocks(self):
        """Explicit generic optimization, after variants and before compilation.

        generate() verifies both the input fingerprint and final tree digest.
        Interrupted/edited preparation cannot be mistaken for finished work.
        Each script is portable Python and changes only what it can prove, so
        the unmodified translation remains wherever a native guard declines.
        """
        if getattr(self, "prepared_current", False):
            print("the composite source is already prepared for these options")
            return
        o = self.out
        script = ROOT / "scripts/windows/fast_blocks.py"
        cpu_script = ROOT / "scripts/windows/global_guest_cpu.py"
        # The accelerator scripts re-verify their certified fragments against
        # the source before rewriting it, so they are NOT safe to re-run on an
        # already-prepared tree: fast_blocks.py changes the bodies
        # native_game_math.py certifies, and a second pass fails the hash. The
        # receipt's final_digest is the tree after every enabled accelerator,
        # so if it matches the current tree under the same option set the phase
        # is already done -- skip it.
        receipt_path = o / "prepared-blocks.json"
        if receipt_path.exists():
            try:
                receipt = json.loads(receipt_path.read_text())
            except ValueError:
                receipt = {}
            option_names = ("enabled", "fixed_cpu", "fixed_mem1", "inline_fp", "gather_pipe",
                            "direct_calls", "inline_gpr", "native_j3d", "native_vec", "native_math",
                            "native_skin", "native_game_math", "lean_memory", "native_entries", "lean_blocks")
            arg_names = ("prepared_blocks", "fixed_cpu", "fixed_mem1", "inline_fp", "gather_pipe",
                         "direct_calls", "inline_gpr", "native_j3d", "native_vec", "native_math",
                         "native_skin", "native_game_math", "lean_memory", "native_entries", "lean_blocks")
            options_match = all(receipt.get(name) == bool(getattr(self.args, arg, False))
                                for name, arg in zip(option_names, arg_names))
            # Newer than the receipts above: absent means off.
            options_match = options_match and (receipt.get("lean_deadlines", False)
                                               == bool(getattr(self.args, "lean_deadlines", False)))
            options_match = options_match and (receipt.get("cache_ops", False)
                                               == bool(getattr(self.args, "cache_ops", False)))
            options_match = options_match and (receipt.get("fp_checks", False)
                                               == bool(getattr(self.args, "fp_checks", False)))
            options_match = options_match and (receipt.get("native_gx", False)
                                               == bool(getattr(self.args, "native_gx", False)))
            options_match = options_match and (receipt.get("native_set4", False)
                                               == bool(getattr(self.args, "native_set4", False)))
            if options_match and receipt.get("final_digest") == tree_digest(o / "composite-src"):
                print("the existing composite source is already prepared")
                return
        if self.args.native_game_math:
            self.run("native-game-math", [sys.executable, ROOT / "scripts/windows/native_game_math.py",
                                          o / "composite-src"])
        if self.args.native_j3d:
            self.run("native-j3d", [sys.executable, ROOT / "scripts/mods/prepare_native_j3d.py", o / "composite-src"])
        if self.args.native_vec:
            self.run("native-vec", [sys.executable, ROOT / "scripts/mods/prepare_native_vec.py", o / "composite-src"])
        if self.args.native_math:
            self.run("native-math", [sys.executable, ROOT / "scripts/mods/prepare_native_math.py", o / "composite-src"])
        if self.args.native_skin:
            self.run("native-skin", [sys.executable, ROOT / "scripts/windows/native_skin.py", o / "composite-src"])
        if self.args.fixed_cpu:
            self.run("fixed-cpu", [sys.executable, cpu_script, o / "composite-src"])
        if self.args.inline_fp or self.args.gather_pipe:
            helpers = [sys.executable, ROOT / "scripts/windows/chunk_headers.py", o / "composite-src"]
            if self.args.inline_fp:
                helpers.append("--inline-fp")
            if self.args.gather_pipe:
                helpers.append("--gather-pipe")
            self.run("inline-helpers", helpers)
        if self.args.inline_gpr:
            self.run("inline-gpr", [sys.executable, ROOT / "scripts/windows/inline_save_restore_gpr.py",
                                     o / "composite-src"])
        if self.args.prepared_blocks:
            self.run("prepared-blocks", [sys.executable, script, o / "composite-src"]
                     + (["--lean"] if getattr(self.args, "lean_blocks", False) else []))
        if self.args.direct_calls:
            self.run("direct-calls", [sys.executable, ROOT / "scripts/windows/direct_calls.py", o / "composite-src"])
        # One FP-available test per stretch of a prepaid copy (fp_checks.py; off by
        # default): before lean-memory, which can then make the FP accesses lean.
        if getattr(self.args, "fp_checks", False):
            self.run("fp-checks", [sys.executable, ROOT / "scripts/windows/fp_checks.py", o / "composite-src"])
        # Elliott Tate's Windows steps, off by default. Each changes only what it
        # can prove: lean_memory.py needs the prepaid copies' deadline test, and
        # native_entries.py hooks a native only where the translation hashes to the
        # one its comparison test was run on (it reports the rest as not hooked).
        if self.args.lean_memory:
            self.run("lean-memory", [sys.executable, ROOT / "scripts/windows/lean_memory.py", o / "composite-src"])
        # The deadline test after a lean access only on its way out of line, where the
        # deadline can move (lean_deadlines.py; off by default, needs --lean-memory).
        if getattr(self.args, "lean_deadlines", False):
            self.run("lean-deadlines", [sys.executable, ROOT / "scripts/windows/lean_deadlines.py",
                                         o / "composite-src"])
        # A return into another chunk leaves the return dispatch before its switch
        # (Elliott Tate's 7aca42a): with direct calls, as both shape how a chunk is
        # left. Only the dispatch after the last label, which no native hash covers.
        if self.args.direct_calls:
            self.run("return-ranges", [sys.executable, ROOT / "scripts/windows/return_ranges.py",
                                        o / "composite-src"])
        # dcbf, dcbst, dcbi and icbi as the pc store the host's fallback makes
        # (cache_ops.py; off by default). After return-ranges, before native-entries.
        if getattr(self.args, "cache_ops", False):
            self.run("cache-ops", [sys.executable, ROOT / "scripts/windows/cache_ops.py",
                                    o / "composite-src"])
        if self.args.native_entries:
            self.run("native-entries", [sys.executable, ROOT / "scripts/windows/native_entries.py",
                                         o / "composite-src"])
        # Game-behaviour timing (behaviour_timing.py; on by default, --no-behaviour-timing turns it off):
        # every block runs its prepaid copy, so a device event lands at the next
        # block's start instead of on its exact instruction, and the turn's budget is
        # checked where control can loop (and at calls). Last, on the final source.
        if getattr(self.args, "behaviour_timing", False):
            self.run("behaviour-timing", [sys.executable, ROOT / "scripts/windows/behaviour_timing.py",
                                           o / "composite-src", "--loop-checks"])
        digest = tree_digest(o / "composite-src")
        receipt = {"enabled": self.args.prepared_blocks,
                   "fixed_cpu": self.args.fixed_cpu,
                   "fixed_mem1": self.args.fixed_mem1,
                   "inline_fp": self.args.inline_fp,
                   "gather_pipe": self.args.gather_pipe,
                   "direct_calls": self.args.direct_calls,
                   "inline_gpr": self.args.inline_gpr,
                   "native_j3d": self.args.native_j3d,
                   "native_vec": self.args.native_vec,
                   "native_math": self.args.native_math,
                   "native_skin": self.args.native_skin,
                   "native_game_math": self.args.native_game_math,
                   "lean_memory": self.args.lean_memory,
                   "lean_deadlines": getattr(self.args, "lean_deadlines", False),
                   "behaviour_timing": getattr(self.args, "behaviour_timing", False),
                   "lean_blocks": getattr(self.args, "lean_blocks", False),
                   "native_entries": self.args.native_entries,
                   "cache_ops": getattr(self.args, "cache_ops", False),
                   "fp_checks": getattr(self.args, "fp_checks", False),
                   "native_gx": getattr(self.args, "native_gx", False),
                   "native_set4": getattr(self.args, "native_set4", False),
                   "gather_sha256": {name: sha256_file(ROOT / "cmake/composite" / name)
                                     for name in ("gather_pipe.h", "gather_pipe.c", "gather_pipe_batch.h")},
                   "inline_fp_script_sha256": sha256_file(ROOT / "scripts/windows/chunk_headers.py"),
                   "inline_fp_header_sha256": sha256_file(ROOT / "cmake/composite/inline_fp.h"),
                   "fixed_cpu_script_sha256": sha256_file(cpu_script),
                   "script_sha256": sha256_file(script),
                   "return_ranges_sha256": sha256_file(ROOT / "scripts/windows/return_ranges.py"),
                   "base_digest": (o / "composite-src.digest").read_text().strip(),
                   "final_digest": digest}
        pending = o / "prepared-blocks.json.tmp"
        pending.write_text(json.dumps(receipt, indent=2) + "\n")
        os.replace(pending, o / "prepared-blocks.json")
        pending = o / "composite-final.digest.tmp"
        pending.write_text(digest + "\n")
        os.replace(pending, o / "composite-final.digest")

    # --- 9 compile -----------------------------------------------------------
    def compile_module(self):
        flags = []
        if getattr(self.args, "gather_pipe_profile", False):
            flags.append("-gline-tables-only")
        if self.profile is not None:
            # The profile is a compiler input but not a header dependency: its
            # hash in the file name makes Ninja recompile when the counts change.
            # Code the training never ran is optimized as cold; that saves size
            # and costs nothing in the scenes that matter (docs/BUILDER.md).
            flags = [f"-fprofile-instr-use={self.profile.as_posix()}", "-Wno-profile-instr-unprofiled",
                     "-Wno-profile-instr-out-of-date", "-Wno-backend-plugin"]
            print(f"with the optimization profile {self.profile.name}")
            if getattr(self.args, "no_cold", False):
                # Code the training never ran (cutscenes, combat, bosses) is
                # optimized for speed like the rest, not for size: profile-guided
                # size optimization off, and every chunk at -O2 (docs/PERFORMANCE.md).
                flags += ["-mllvm", "-pgso=false"]
                print("--no-cold: code the training never ran is compiled for speed too")
        tiered = (self.profile is not None and not getattr(self.args, "no_tiered", False)
                  and not getattr(self.args, "no_cold", False))
        cold = self.cold_sources() if tiered else None
        return self.compile_composite(self.out / "composite", self.args.opt_level, flags, [], "composite", cold)

    def cold_sources(self):
        """The chunks whose function the training never ran, listed for
        cmake/composite to compile at -O1 without GVN's memory dependence
        analysis (the module's longest passes on its largest functions). A chunk
        is one function, named func_<its file's address>."""
        stats = subprocess.run([self.llvm_profdata, "show", "--all-functions", self.profile], capture_output=True,
                               text=True).stdout
        counts = {name.upper(): int(count) for name, count in
                  re.findall(r"(?m)^  func_([0-9A-Fa-f]+):\n(?:    .*\n)*?    Function count: (\d+)", stats)}
        src = self.out / "composite-src"
        cold = []
        for path in sorted(src.glob("chunks_*/*.c")):
            address = path.stem.rsplit("_", 1)[-1].upper()
            if counts.get(address) == 0:
                cold.append(path.relative_to(src).as_posix())
        listing = self.out / "composite-cold-sources.txt"
        listing.write_text("\n".join(cold) + "\n", encoding="utf-8")
        print(f"tiered: {len(cold)} chunks the training never ran at -O1")
        return listing

    def native_replay_dir(self):
        """Replay text written from this build's composite.
        Those files are the translation's own blocks, so they stay in the build folder."""
        entries = getattr(self.args, "native_entries", False)
        gx = getattr(self.args, "native_gx", False)
        if not entries and not gx:
            return None
        gen_dir = self.out / "native-gen"
        gen_dir.mkdir(parents=True, exist_ok=True)
        if entries:
            self.run("native-leaf-gen", [sys.executable, str(ROOT / "scripts/windows/native_leaf_gen.py"),
                                          str(self.out / "composite-src"), str(gen_dir)])
        if gx:
            self.run("native-gx-gen", [sys.executable, str(ROOT / "scripts/windows/native_gx_gen.py"),
                                        str(self.out / "composite-src"), str(gen_dir / "native_gx_gen.inc")])
        return gen_dir

    def compile_composite(self, build, opt_level, extra_flags, extra_link_flags, name, cold=None):
        rc = self.recompcore
        # The build directory may hold a stale configure from an earlier
        # builder (the old Linux builder compiled the module with gcc). CMake
        # cannot switch compilers in place: it reconfigures against the stale
        # cache and the Threads probe (and friends) fail with a confusing
        # "Could NOT find Threads". Wipe a build dir whose cached compiler is
        # not clang, or whose cache is gone but its ninja file remains.
        cache = build / "CMakeCache.txt"
        stale = False
        if cache.exists():
            cached = re.search(r"^CMAKE_C_COMPILER:FILEPATH=(.*)$", cache.read_text(), re.M)
            if cached and "clang" not in cached.group(1):
                print(f"  {build} was configured with {cached.group(1)}; removing it for clang")
                stale = True
        elif (build / "build.ninja").exists():
            print(f"  {build} has no CMake cache; removing the stale tree for a clean configure")
            stale = True
        if stale:
            shutil.rmtree(build)
        # Each chunk is one very large function, and two LLVM passes are
        # superlinear on it (clang 22, x86-64, measured with -ftime-report):
        # - the SLP vectorizer took 92 percent of a typical large chunk's time;
        #   -fno-slp-vectorize took the 1.8 MB chunks from over 30 minutes each
        #   to about 2. There is little to vectorize across register moves.
        # - the register coalescer took 95 percent of d_a_movie_player's 44
        #   minutes, joining copies into the context pointer's function-long
        #   live interval over and over. Capping that per large interval took
        #   it to about 2 minutes, at the cost of a few register copies.
        flags = (f"-march={self.args.march} -fno-slp-vectorize "
                 "-mllvm -large-interval-freq-threshold=10")
        flags += " " + subprocess.list2cmdline(extra_flags)
        link_flags = subprocess.list2cmdline(["-fuse-ld=lld", *extra_link_flags])
        gen_dir = self.native_replay_dir()
        self.run(f"{name}-configure", [
            "cmake", "-S", ROOT / "cmake/composite", "-B", build, "-G", "Ninja", "-DCMAKE_C_COMPILER=clang",
            "-DCMAKE_BUILD_TYPE=Release", f"-DCMAKE_C_FLAGS={flags}", f"-DCMAKE_SHARED_LINKER_FLAGS={link_flags}",
            f"-DBLUEWAKE_FIXED_CPU={'ON' if self.args.fixed_cpu else 'OFF'}",
            f"-DBLUEWAKE_NATIVE_J3D={'ON' if self.args.native_j3d else 'OFF'}",
            f"-DBLUEWAKE_NATIVE_VEC={'ON' if self.args.native_vec else 'OFF'}",
            f"-DBLUEWAKE_NATIVE_GAME_MATH={'ON' if self.args.native_game_math else 'OFF'}",
            f"-DBLUEWAKE_NATIVE_SKIN={'ON' if self.args.native_skin else 'OFF'}",
            f"-DBLUEWAKE_NATIVE_MATH={'ON' if self.args.native_math else 'OFF'}",
            f"-DBLUEWAKE_NATIVE_ENTRIES={'ON' if self.args.native_entries else 'OFF'}",
            f"-DBLUEWAKE_NATIVE_GX={'ON' if getattr(self.args, 'native_gx', False) else 'OFF'}",
            f"-DBLUEWAKE_NATIVE_SET4={'ON' if getattr(self.args, 'native_set4', False) else 'OFF'}",
            *([f"-DBLUEWAKE_NATIVE_GEN_DIR={gen_dir}"] if gen_dir else []),
            f"-DBLUEWAKE_DIRECT_CALLS={'ON' if self.args.direct_calls else 'OFF'}",
            f"-DBLUEWAKE_GATHER_PIPE={'ON' if self.args.gather_pipe else 'OFF'}",
            f"-DBLUEWAKE_GATHER_PIPE_PROFILE={'ON' if getattr(self.args, 'gather_pipe_profile', False) else 'OFF'}",
            f"-DBLUEWAKE_GATHER_ALIAS_CACHE={'ON' if self.args.gather_alias_cache else 'OFF'}",
            f"-DBLUEWAKE_INLINE_FP={'ON' if self.args.inline_fp else 'OFF'}",
            f"-DBLUEWAKE_FIXED_MEM1={'ON' if self.args.fixed_mem1 else 'OFF'}",
            f"-DCOMPOSITE_OPTIMIZATION_LEVEL={opt_level}", f"-DCOMPOSITE_DIR={self.out / 'composite-src'}",
            f"-DGXRUNTIME_DIR={rc / 'GXRuntime'}", f"-DABI_DIR={rc / 'Source/Core/Core/PowerPC/StaticRecomp'}",
            f"-DCOMPOSITE_COLD_SOURCES_FILE={cold if cold is not None else ''}"])
        # -k 0: a chunk that fails does not stop the others. The usual cause is
        # memory (clang reports "out of memory" when several of the largest
        # chunks peak together), so what failed is retried with fewer jobs.
        jobs = self.args.jobs
        while True:
            try:
                self.run(f"{name}-build", ["cmake", "--build", build, "-j", jobs, "--", "-k", "0"], ninja=True)
                break
            except BuildError:
                log = (self.logs / f"{name}-build.log").read_text(errors="replace")
                if jobs <= 1 or "out of memory" not in log:
                    raise
                jobs = max(1, jobs // 2)
                print(f"  some chunks ran out of memory; compiling the rest with {jobs} jobs")
        module = build / MODULE
        if not module.exists():
            die("the game module was not produced")
        return module

    # --- local optimization training ---------------------------------------
    # The counterpart of scripts/windows/build.py's training: the game module is
    # compiled with LLVM's instrumentation, the normal app plays the opening to
    # player control headless with it, and the counts it records guide the
    # optimized compile. The profile is made from the game, so it is private and
    # stays in the build directory. Adapted from Elliott Tate's Windows builder.
    TRAINING_VERSION = "bluewake-2"  # the tour of the game (Elliott Tate's TRAINING_VERSION 4)
    TRAINING_RETRACES = 23000
    TRAINING_RUN = ["20400:0:700:0:127", "21100:0:500:90:110", "21600:0:500:-90:110", "22100:0:900:0:127"]
    TRAINING_TOUR = ["sea:11:1",        # Windfall Island
                     "sea:13:0",        # Dragon Roost Island
                     "M_NewD2:0:0",     # Dragon Roost Cavern
                     "sea:41:0",        # Forest Haven
                     "kindan:0:0",      # the Forbidden Woods
                     "Siren:0:0",       # the Tower of the Gods
                     "majroom:0:0",     # the Forsaken Fortress
                     "sea:1:100",       # the sea by the Fortress, on the boat
                     "Hyrule:0:0",      # Hyrule Castle
                     "sea:44:0"]        # back to Outset
    TOUR_START = 23200
    TOUR_STOP = 1500  # retraces at each stop
    # The opening plays once: the plain playback saves a state just before the
    # tour, and the tour's stops then play from it in several playbacks at once,
    # alongside the mods playback. Each playback is one game thread.
    TOUR_STATE_AT = TOUR_START - 100

    def training_tour(self, places):
        """The warps to `places` from TOUR_START, the runs at each stop, and the retraces it ends at."""
        warps, moves = [], []
        for i, place in enumerate(places):
            at = self.TOUR_START + i * self.TOUR_STOP
            warps.append(f"{at}:{place}")
            moves += [f"{at + 450}:0:300:0:127", f"{at + 780}:0:300:110:60", f"{at + 1110}:0:300:-110:60"]
        return warps, moves, self.TOUR_START + len(places) * self.TOUR_STOP + 300

    def tour_groups(self):
        """The tour's stops split over the playbacks this PC can run at once."""
        playbacks = getattr(self.args, "tour_playbacks", None) or (os.cpu_count() or 4) // 3
        playbacks = max(1, min(len(self.TRAINING_TOUR), playbacks))
        return [self.TRAINING_TOUR[i::playbacks] for i in range(playbacks)]

    def kept_profile(self):
        """--host-only: the profile the last build in --out compiled with, whatever has changed since.
        The app's code is part of the training's fingerprint (the playbacks run it), so an app change
        would train again; the game code the profile counts is the same, so it still fits the module."""
        work = self.out / "pgo-local"
        profile = work / "composite.profdata"
        receipt = work / "training.json"
        packaged = self.out / "BlueWake" / MODULE
        if not packaged.exists():
            die(f"--host-only needs an earlier full build in {self.out}; there is no {packaged}")
        if profile.exists() and receipt.exists():
            print(f"keeping the optimization profile of the last build ({profile})")
            return self.hashed_profile(profile)
        try:
            provenance = json.loads((self.out / "BlueWake/BuilderProvenance.json").read_text())
        except (OSError, ValueError):
            provenance = {}
        if provenance.get("local_training") is False:
            print("the last build had no optimization profile (--no-train); none is used now either")
            return None
        die(f"--host-only: no optimization profile in {work}; run a full build first")

    def report_recompiled(self):
        """How much of the game module --host-only recompiled: Ninja's last [done/total] is the
        number of steps it had to run (a full build is one per chunk, about 830)."""
        log = self.logs / "composite-build.log"
        steps = re.findall(rb"\[(\d+)/(\d+)\]", log.read_bytes()) if log.exists() else []
        ran = int(steps[-1][1]) if steps else 0
        if ran == 0:
            print("game module: unchanged; nothing recompiled")
        else:
            print(f"game module: {ran} build steps (the chunks the change reaches, and the link)")

    def training_fingerprint(self):
        """Bind local counts to actual prepared source, compiler and playback code."""
        key = hashlib.sha256()
        key.update(json.dumps({"recipe": self.TRAINING_VERSION,
                               "compiler": self.clang_version, "march": self.args.march,
                               "mods": self.mods,
                               "options": {name: getattr(self.args, name, False) for name in
                                           ("prepared_blocks", "fixed_cpu", "fixed_mem1", "inline_fp",
                                            "gather_pipe", "direct_calls", "inline_gpr", "native_j3d",
                                            "native_vec", "native_math", "native_skin", "native_game_math",
                                            "lean_memory", "native_entries", "lean_blocks")},
                               **({"gather_pipe_profile": True} if getattr(self.args, "gather_pipe_profile", False) else {}),
                               **({"lean_deadlines": True} if getattr(self.args, "lean_deadlines", False) else {}),
                               **({"behaviour_timing": True} if getattr(self.args, "behaviour_timing", False) else {}),
                               **({"cache_ops": True} if getattr(self.args, "cache_ops", False) else {}),
                               **({"fp_checks": True} if getattr(self.args, "fp_checks", False) else {}),
                               **({"native_gx": True} if getattr(self.args, "native_gx", False) else {}),
                               **({"native_set4": True} if getattr(self.args, "native_set4", False) else {}),
                               **({"direct_gate": True} if getattr(self.args, "direct_gate", False) else {}),
                               "runtime": self.git("-C", str(self.recompcore), "rev-parse", "HEAD"),
                               "source": tree_digest(self.out / "composite-src")},
                              sort_keys=True).encode())
        skip = set()
        if not getattr(self.args, "native_entries", False):
            skip.update(f"cmake/composite/{name}" for name in seventh_native_sources())
        if not getattr(self.args, "native_gx", False):
            skip.update(f"cmake/composite/{name}" for name in gx_native_sources())
        if not getattr(self.args, "native_set4", False):
            skip.update(f"cmake/composite/{name}" for name in set4_native_sources())
        for folder in ("cmake/composite", "runtime/host/src", "linux/src"):
            for path in sorted((ROOT / folder).rglob("*")):
                if path.is_file():
                    rel = path.relative_to(ROOT).as_posix()
                    if rel in skip:
                        continue
                    key.update(rel.encode())
                    key.update(path.read_bytes())
        if getattr(self.args, "cache_ops", False):
            script = ROOT / "scripts/windows/cache_ops.py"
            key.update(script.relative_to(ROOT).as_posix().encode())
            key.update(script.read_bytes())
        key.update(Path(__file__).read_bytes())
        return key.hexdigest()

    def train(self):
        work = self.out / "pgo-local"
        work.mkdir(parents=True, exist_ok=True)
        profile = work / "composite.profdata"
        receipt = work / "training.json"
        key = self.training_fingerprint()
        if profile.exists() and receipt.exists() and not self.args.retrain:
            try:
                previous = json.loads(receipt.read_text())
            except ValueError:
                previous = {}
            if previous.get("fingerprint") == key and previous.get("profile") == sha256_file(profile):
                print("reusing the optimization profile trained for these inputs")
                return self.hashed_profile(profile)

        exe = self.build_app()
        start = time.monotonic()
        module = self.compile_composite(work / "composite", "0", ["-fprofile-instr-generate"],
                                        ["-fprofile-instr-generate"], "training-composite")
        print(f"instrumented game module built ({int(time.monotonic() - start) // 60} min)")
        attempt = Path(tempfile.mkdtemp(prefix="attempt-", dir=work))
        state = attempt / "tour-start.bwstate"
        start = time.monotonic()
        # The opening as a new player plays it, then again with widescreen and
        # Better Wind Waker's options, so the chunks those mods replace are
        # optimized for play too rather than as code that never ran. The plain
        # one saves the state the tour starts from; the tour's playbacks start
        # as soon as it has.
        with concurrent.futures.ThreadPoolExecutor() as pool:
            plain = pool.submit(self.training_run, exe, module, attempt / "run-plain", None, save_state=state)
            mods = pool.submit(self.training_run, exe, module, attempt / "run-mods", "widescreen,betterww") \
                if self.mods else None
            raw = plain.result()
            tours = [pool.submit(self.training_run, exe, module, attempt / f"run-tour{i + 1}", None,
                                 places=places, load_state=state)
                     for i, places in enumerate(self.tour_groups())]
            for job in tours + ([mods] if mods else []):
                raw += job.result()
        print(f"training playbacks done ({int(time.monotonic() - start) // 60} min, "
              f"{len(tours)} tour playbacks at once)")
        candidate = attempt / "composite.profdata"
        self.run("training-merge", [self.llvm_profdata, "merge", "-o", candidate, *raw])
        shown = subprocess.run([self.llvm_profdata, "show", "--all-functions", candidate], capture_output=True,
                               text=True, env=self.env)
        if shown.returncode:
            die(f"llvm-profdata could not read the new profile; previous profile retained (see {candidate})")
        stats = shown.stdout
        executed = [int(c) for c in re.findall(r"(?m)^  func_[0-9A-Fa-f]+\S*:\n(?:    .*\n)*?    Function count: (\d+)",
                                               stats)]
        ran = sum(1 for count in executed if count > 0)
        if ran == 0:
            die("the optimization profile counted no translated game functions")
        print(f"optimization profile: {ran} translated functions ran ({len(executed)} in the module)")
        os.replace(candidate, profile)
        pending = receipt.with_suffix(".tmp")
        pending.write_text(json.dumps({"fingerprint": key, "profile": sha256_file(profile),
                                       "trained": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
                                       "executed_functions": ran}, indent=2))
        os.replace(pending, receipt)
        return self.hashed_profile(profile)

    def training_run(self, exe, module, run, mods, tour=False, headless=True, places=None, save_state=None,
                     load_state=None):
        """One headless playback of the opening: boot, A at the title, the
        opening cutscene's text confirmed, player control on Outset, and with
        `tour` the tour of the game after it. A new card in its own folder; the
        player's saves are never touched. `save_state` ends the opening at
        TOUR_STATE_AT in a state, and `load_state` with `places` plays those
        stops of the tour from it."""
        if tour:
            places = self.TRAINING_TOUR
        warps, tour_moves, tour_end = self.training_tour(places) if places else ([], [], self.TRAINING_RETRACES)
        if save_state:
            tour_end = self.TOUR_STATE_AT + 2
        opening = [] if load_state else [f"{n}:0x0100:2" for n in range(17800, 22001, 150)] + self.TRAINING_RUN
        run.mkdir(parents=True)
        env = {k: v for k, v in (self.env or os.environ).items() if not k.startswith(("BLUEWAKE_", "DOL_", "LLVM_PROFILE_"))}
        env.update({
            "LLVM_PROFILE_FILE": str(run / "%m-%p.profraw"),
            "BLUEWAKE_DATA_DIR": str(run), "BLUEWAKE_NO_DIALOG": "1",
            "BLUEWAKE_DOL": str(self.out / "game/main.dol"), "BLUEWAKE_RELS_DIR": str(self.out / "game/rels"),
            "BLUEWAKE_DISC": str(self.iso),
            "BLUEWAKE_DSP_IROM": str(self.recompcore / "Data/Sys/GC/dsp_rom.bin"),
            "BLUEWAKE_DSP_COEF": str(self.recompcore / "Data/Sys/GC/dsp_coef.bin"),
            "BLUEWAKE_MAX_RETRACES": str(tour_end), "BLUEWAKE_WALL_PACE": "0",
            "BLUEWAKE_PLAYER_PROBE": "1", "BLUEWAKE_PAD_BUTTONS": "0x0100",
            # The lazy overlap watch stays on (the app's default): with the player
            # probe, the app keeps the full watch until the player-control milestone
            # below, then trains the lazy path as it runs in play.
            "BLUEWAKE_PAD_PULSE_ON_TITLE_READY": "1", "BLUEWAKE_PAD_PULSE_LENGTH": "2",
            "BLUEWAKE_PAD_CONFIRM_EVENT": "any",
            "BLUEWAKE_PAD_SCRIPT": ",".join(opening + tour_moves),
        })
        env["DOL_AURORA_FRAME_INTERP"] = "0"
        for option, name in (("direct_calls", "BLUEWAKE_DIRECT_CALLS"),
                             ("gather_pipe", "BLUEWAKE_GATHER_PIPE"),
                             ("native_j3d", "BLUEWAKE_NATIVE_J3D"),
                             ("native_vec", "BLUEWAKE_NATIVE_VEC"),
                             ("native_math", "BLUEWAKE_NATIVE_MATH"),
                             ("native_skin", "BLUEWAKE_NATIVE_SKIN"),
                             ("native_game_math", "BLUEWAKE_NATIVE_GAME_MATH")):
            env[name] = "1" if getattr(self.args, option) else "0"
        # Training plays the path it measures: the gate open only with --direct-gate.
        env["BLUEWAKE_DIRECT_GATE"] = "1" if getattr(self.args, "direct_gate", False) else "0"
        if warps:
            env["BLUEWAKE_TEST_WARP"] = ",".join(warps)
        if headless:
            env["BLUEWAKE_RENDERER"] = "headless"
        if mods:
            env["BLUEWAKE_MODS"] = mods
        if save_state:
            env["BLUEWAKE_SAVE_STATE"] = f"{save_state}@{self.TOUR_STATE_AT}"
        if load_state:
            env["BLUEWAKE_LOAD_STATE"] = str(load_state)
        log = self.run(f"training-playback-{run.name[4:]}", [exe, "--module", module], env=env)
        text = log.read_text(errors="replace")
        if load_state:
            if "[state] loaded" not in text:
                die(f"the training tour could not load the state the opening saved; profile rejected (see {log})")
        elif "[player-milestone] control-admitted" not in text:
            die(f"the training playback did not reach player control; profile rejected (see {log})")
        if save_state and not Path(save_state).exists():
            die(f"the training playback saved no state for the tour; profile rejected (see {log})")
        raw = sorted(run.glob("*.profraw"))
        if not raw:
            die(f"the training playback wrote no profile (see {log})")
        return raw

    def hashed_profile(self, profile):
        folder = self.out / "profiles"
        folder.mkdir(exist_ok=True)
        target = folder / f"composite-{sha256_file(profile)[:16]}.profdata"
        if not target.exists() or sha256_file(target) != sha256_file(profile):
            shutil.copy2(profile, target)
        return target

    # --- 10 app ---------------------------------------------------------------
    def build_app(self):
        self.run("app-build", ["cmake", "--build", self.app_build, "--target", "bluewake", "-j", self.args.jobs],
                 ninja=True)
        exe = self.app_build / "bluewake"
        if not exe.exists():
            die("bluewake was not produced")
        return exe

    # --- 11 package ----------------------------------------------------------
    def package(self, module):
        """The app folder: the host and its runtime, the module, the DSP roms, the stage names.

        Nothing the builder made from the disc goes in it. main.dol, the RELs and the disc image
        stay in OUT, and the launcher's setup window prepares main.dol and the RELs from the
        player's own disc into the install folder on the first run. An older build's app folder
        is cleared of them, so a rebuild into the same --out cannot leave them behind."""
        app = self.out / "BlueWake"
        (app / "dsp").mkdir(parents=True, exist_ok=True)
        for f in sorted(self.app_build.iterdir()):
            if f.is_file() and f.name in ("bluewake", "bluewake_disc_extract"):
                shutil.copy2(f, app / f.name)
            elif f.is_file() and f.name == "initial_pipeline_cache.db":
                shutil.copy2(f, app / f.name)
            elif f.is_file() and (f.name.startswith("libSDL3") or f.name.startswith("libwebgpu_dawn")):
                shutil.copy2(f, app / f.name)
        shutil.copy2(module, app / MODULE)
        # Older builds copied main.dol, the RELs and the disc in here (the disc alone is 4.4 GB).
        shutil.rmtree(app / "game", ignore_errors=True)
        for name in ("dsp_rom.bin", "dsp_coef.bin"):
            shutil.copy2(self.recompcore / "Data/Sys/GC" / name, app / "dsp" / name)
        # The stage select's English names; the app finds them beside itself (linux_entry.c).
        shutil.rmtree(app / "stage_select", ignore_errors=True)
        shutil.copytree(ROOT / "config/stage_select", app / "stage_select")
        dirty = bool(self.git("status", "--porcelain"))
        provenance = {
            "profile": "bluewake-linux",
            "containsTranslatedGameCode": True,
            # The app folder carries no part of the disc; the first run prepares them.
            "containsGameFiles": False,
            "source_commit": self.git("rev-parse", "HEAD"),
            "source_modified": dirty,
            "composite_digest": (self.out / "composite-src.digest").read_text().strip(),
            "mods": bool(self.mods),
            "march": self.args.march,
            "no_cold": getattr(self.args, "no_cold", False),
            "lean_blocks": getattr(self.args, "lean_blocks", False),
            "prepared_blocks": self.args.prepared_blocks,
            "fixed_cpu": self.args.fixed_cpu,
            "fixed_mem1": self.args.fixed_mem1,
            "inline_fp": self.args.inline_fp,
            "gather_pipe": self.args.gather_pipe,
            "gather_pipe_profile": getattr(self.args, "gather_pipe_profile", False),
            "gather_alias_cache": self.args.gather_alias_cache,
            "direct_gate_training": getattr(self.args, "direct_gate", False),
            "direct_calls": self.args.direct_calls,
            "inline_gpr": self.args.inline_gpr,
            "fp_checks": getattr(self.args, "fp_checks", False),
            "native_j3d": self.args.native_j3d,
            "native_vec": self.args.native_vec,
            "native_math": self.args.native_math,
            "native_skin": self.args.native_skin,
            "native_game_math": self.args.native_game_math,
            "local_training": self.profile is not None,
            "composite_profile_sha256": sha256_file(self.profile) if self.profile else "",
            "compiler": self.clang_version,
            "module_sha256": sha256_file(app / MODULE),
            "built": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        }
        (app / "BuilderProvenance.json").write_text(json.dumps(provenance, indent=2) + "\n")
        (app / "README.txt").write_text(README)
        # --portable: portable.txt keeps saves, settings and logs in a user folder beside the app
        # (linux_entry.c, #64). A rebuild never touches user/, and never removes a portable.txt.
        if getattr(self.args, "portable", False):
            (app / "portable.txt").touch()
        return app

    def package_appimage(self):
        """Run the existing opt-in AppImage packager after the app folder exists."""
        image = self.out / "BlueWake-x86_64.AppImage"
        zsync = Path(f"{image}.zsync")
        self.run("appimage", [ROOT / "scripts/linux/make_appimage.sh", self.out, image])
        missing = [path for path in (image, zsync) if not path.is_file()]
        if missing:
            die("AppImage packaging did not produce " + ", ".join(str(path) for path in missing))
        self.run("appimage-abi", [sys.executable, ROOT / "scripts/linux/check_appimage_abi.py", image, "2.39"])
        return image, zsync

    # --- the pipeline ------------------------------------------------------------
    def build(self):
        args = self.args
        self.mods = not args.no_mods
        self.mods_pending = self.mods
        print(f"Building The Legend of Zelda: The Wind Waker (GameCube USA GZLE01 rev 0) "
              f"for Linux from {args.disc}")
        step("1/10 tools")
        self.check_tools()
        step("2/10 dependencies")
        self.dependencies()
        step("3/10 disc")
        self.disc()
        if args.check_only:
            print("\ntools, dependencies and disc are ready.")
            return
        step("4/10 extract the game from the disc")
        self.dolrecomp = self.build_dolrecomp()
        self.configure_app(extractor_only=self.extractor_only_mode())
        game = self.out / "game"
        stamp = self.out / "game.json"
        key = {"iso": str(self.iso), "size": self.iso.stat().st_size, "mtime": self.iso.stat().st_mtime_ns,
               "extractor": sha256_file(ROOT / "apple/ios/src/disc_import.c")}
        if (game / "main.dol").exists() and stamp.exists() and json.loads(stamp.read_text()) == key:
            print(f"reusing main.dol and the RELs in {game}")
        else:
            self.extract(self.iso, game)
            stamp.write_text(json.dumps(key))
            print(f"main.dol and 415 RELs in {game}")
        step("5/10 translate")
        self.translate(game / "main.dol", self.out / "translated", game / "rels")
        chunks = len(list((self.out / "translated/dol/generated/chunks").glob("*.c")))
        print(f"translated: {chunks} DOL chunks and 415 RELs")
        step("6/10 generate the composite source")
        self.generate()
        if args.source_only:
            print(f"\nsource check passed: {self.out / 'composite-src'}. Rerun without --source-only to "
                  f"compile and build the app.")
            return
        step("7/10 mods")
        if not self.mods:
            print("skipped")
        elif not self.mods_pending:
            print("mods already in the composite source")
        else:
            self.build_mods()
        self.prepare_blocks()
        if getattr(self, "source_times", None):
            changed, total = keep_unchanged_times(self.out / "composite-src", self.source_times)
            (self.out / "composite-src.times.json").unlink(missing_ok=True)
            print(f"composite source: {changed} of {total} files changed since the last build")
        if getattr(args, "module_sources", False):
            print(f"\nmodule sources ready: {self.out / 'composite-src'} (mods and preparations complete)")
            return
        if args.host_only:
            step("local optimization training: kept from the last build (--host-only)")
            self.profile = self.kept_profile()
        elif not (args.no_train or args.no_pgo):
            step("local optimization training (instrumented module and private opening playbacks)")
            self.profile = self.train()
        else:
            print("local training skipped: compiling without an optimization profile")
        step(f"8/10 compile the game module (-O{args.opt_level}, -march={args.march}; this is the long step)")
        start = time.monotonic()
        module = self.compile_module()
        print(f"game module: {module} ({int(time.monotonic() - start) // 60} min)")
        if args.host_only:
            self.report_recompiled()
        step("9/10 build the app")
        exe = self.build_app()
        print(f"app: {exe}")
        step("10/10 package")
        app = self.package(module)
        print(f"\nBlueWake: {app}")
        print(f"  run {app / 'bluewake'}")
        print("  The first launch asks for your own disc and prepares the game files from it.")
        print("  It contains game code translated from your disc: keep it for yourself.")
        if (app / "portable.txt").exists():
            print(f"  Saves: {app / 'user'} (portable mode: portable.txt is in the app folder).")
        else:
            print("  Saves: ~/.local/share/BlueWake (outside the build).")
        if args.appimage:
            step("AppImage (explicit packaging step)")
            image, zsync = self.package_appimage()
            print(f"AppImage: {image}")
            print(f"zsync: {zsync}")


README = """BlueWake for Linux: The Legend of Zelda: The Wind Waker (GameCube USA),
statically recompiled from your own disc. See docs/LINUX.md in the source.

This folder is a personal build: gGZLE01_recomp.so is code translated from
your disc. Never share or upload it.

The first launch opens BlueWake Setup: choose your own GZLE01 revision-0 disc
image, and it prepares the game files from that disc into the install folder.
Nothing from the disc is in this folder.

Run ./bluewake. Options (./bluewake --help lists them all):
  --widescreen    16:9 (--aspect 16:10 or --aspect 21:9 for those)
  --smooth        Smooth Motion: 60 FPS with in-between frames
  --betterww      Better Wind Waker's settings (--options to change them)
  --fullscreen    start in fullscreen

Keyboard: arrows D-pad, J A, K B, U X, I Y, W/A/S/D control stick,
H/F/T/G C-stick, E/R L/R, Q Z, Return START. Game controllers work too.
Mouse: click the game and move the mouse to turn the camera; Esc releases it.
F1 or Esc settings, F11 or Alt+Enter fullscreen, F10 Smooth Motion, F9 frame rate,
F5 save state, F8 load it, F2 HD look, F7 stage select.

Saves and session logs: ~/.local/share/BlueWake
Settings: ~/.config/BlueWake/settings.ini
Portable mode: with an empty portable.txt in this folder, all of that stays in
a user folder here instead (a rebuild leaves it alone).
"""


# The optimizations Wind Waker Recomp's Windows builder always prepares (fixed
# CPU and RAM storage, inline floating point and gather-pipe writes, inlined
# register saves, prepaid blocks, direct calls and the certified natives). The
# Linux builder matches that by default so a Linux build behaves the same as a
# Windows one; --conservative builds the plain translation. The app enables each
# one only where the module it loads was prepared with it.
LINUX_DEFAULT_OPTIMIZATIONS = ("fixed_cpu", "fixed_mem1", "inline_fp", "gather_pipe", "gather_alias_cache",
                               "inline_gpr",
                               "prepared_blocks", "direct_calls", "native_j3d", "native_vec", "native_math",
                               "native_skin", "native_game_math", "lean_blocks", "lean_memory", "lean_deadlines",
                               "behaviour_timing", "fp_checks")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("disc", type=Path, help="your GZLE01 revision 0 disc image (.iso or .gcm)")
    parser.add_argument("--out", type=Path, default=ROOT / "build/linux",
                        help="build directory (default build/linux; must be git-ignored inside the checkout)")
    parser.add_argument("--jobs", type=int, default=None,
                        help="parallel compile jobs (default: the cores, limited by free memory)")
    parser.add_argument("--march", default="x86-64-v3",
                        help="CPU level for the game module (default x86-64-v3: AVX2, FMA, BMI2 and MOVBE, "
                             "any Intel Haswell or AMD Zen or newer; lowered automatically on older CPUs)")
    parser.add_argument("--opt-level", choices=("1", "2"), default="2", help="game module optimization level")
    parser.add_argument("--no-tiered", action="store_true",
                        help="compile every chunk at -O2, not only those the optimization training ran "
                             "(a build about 25 minutes longer)")
    parser.add_argument("--no-cold", action="store_true",
                        help="compile code the optimization training never ran for speed, like the code it ran: "
                             "implies --no-tiered and turns off profile-guided size optimization (a longer build; "
                             "an experiment for scenes the training skips, docs/PERFORMANCE.md)")
    parser.add_argument("--no-mods", action="store_true", help="skip the widescreen and Better Wind Waker variants")
    parser.add_argument("--no-train", action="store_true",
                        help="skip local optimization training; compile without a profile")
    parser.add_argument("--no-pgo", action="store_true", help="alias for --no-train")
    parser.add_argument("--retrain", action="store_true", help="record a new local profile instead of reusing one")
    parser.add_argument("--host-only", action="store_true",
                        help="after a change to the app's own code (runtime/host/src, linux/src): keep the "
                             "optimization profile of the last build in --out instead of training again, so the "
                             "game module recompiles only what the change touches and the app is rebuilt")
    parser.add_argument("--tour-playbacks", type=int, default=None,
                        help="training: how many playbacks play the tour at once (default: logical CPUs / 3)")
    parser.add_argument("--prepared-blocks", action="store_true",
                        help="opt into experimental prepaid-block optimization (off by default; timing pending)")
    parser.add_argument("--fixed-cpu", action="store_true",
                        help="opt into experimental fixed-address CPU state; requires a supporting app")
    parser.add_argument("--fixed-mem1", action="store_true",
                        help="opt into module-owned RAM; requires --fixed-cpu and a supporting app")
    parser.add_argument("--inline-fp", action="store_true",
                        help="opt into experimental inline floating-point helpers (off by default)")
    parser.add_argument("--gather-pipe", action="store_true",
                        help="opt into experimental gather/inline-memory wrappers (off by default; host writer setup is separate)")
    parser.add_argument("--gather-pipe-profile", action="store_true",
                        help="retain gather-pipe stages and module line tables for profiler attribution (diagnostic only; requires --gather-pipe)")
    parser.add_argument("--gather-alias-cache", action="store_true",
                        help="cache gather-pipe alias-window overlap by registry generation (on by default; requires --gather-pipe)")
    parser.add_argument("--no-gather-alias-cache", action="store_true",
                        help="disable the default gather-pipe alias-window cache")
    parser.add_argument("--inline-gpr", action="store_true",
                        help="inline certified register saves/restores; requires --direct-calls")
    parser.add_argument("--direct-calls", action="store_true",
                        help="opt into direct-call preparation (off by default; compatible host selection required)")
    parser.add_argument("--native-j3d", action="store_true",
                        help="prepare certified native J3D transforms; off by default, compatible host opt-in required")
    parser.add_argument("--native-vec", action="store_true",
                        help="prepare certified native vector functions; off by default, compatible host opt-in required")
    parser.add_argument("--native-game-math", action="store_true",
                        help="certify optional native game-math entry hooks (off by default)")
    parser.add_argument("--native-skin", action="store_true",
                        help="certify and enable optional native skinning preparation (off by default)")
    parser.add_argument("--direct-gate", action="store_true",
                        help="train with the direct-call gate open (BLUEWAKE_DIRECT_GATE=1, #552); the default "
                             "whenever direct calls are on, kept for older scripts")
    parser.add_argument("--no-direct-gate", action="store_true",
                        help="train with the direct-call gate closed, as before 0.11.0; the module is the same "
                             "either way, only its optimization profile differs")
    parser.add_argument("--native-math", action="store_true",
                        help="prepare certified native matrix functions; off by default, compatible host opt-in required")
    parser.add_argument("--lean-blocks", action="store_true",
                        help="Elliott Tate's original prepaid block copies, as Wind Waker Recomp's builds make them: "
                             "every block, fewer pc stores (implies --prepared-blocks; on by default since October 10, "
                             "5 to 12%% faster in docs/PERFORMANCE.md)")
    parser.add_argument("--no-lean-blocks", action="store_true",
                        help="BlueWake's conservative prepaid block copies instead: a smaller module and a shorter "
                             "compile, about 5 to 12%% slower")
    parser.add_argument("--lean-memory", action="store_true",
                        help="Wind Waker Recomp's lean loads and stores in prepaid copies (on by default since "
                             "October 12; needs --prepared-blocks)")
    parser.add_argument("--no-lean-memory", action="store_true",
                        help="loads and stores in the prepaid copies as before lean memory (and so without "
                             "--lean-deadlines): about 5%% slower")
    parser.add_argument("--lean-deadlines", action="store_true",
                        help="the prepaid copies' deadline test after a lean access only on its way out of "
                             "line, where the deadline can move (on by default since October 12; needs --lean-memory)")
    parser.add_argument("--no-lean-deadlines", action="store_true",
                        help="keep the deadline test after every lean load and store: about 4%% slower")
    parser.add_argument("--behaviour-timing", action="store_true",
                        help="game-behaviour timing: every block runs its prepaid copy, so a timer or interrupt lands "
                             "at the next block's start rather than its exact instruction, and the turn's budget is "
                             "checked at loops and calls. 7 to 11%% faster on a Mac, Intel desktops and the Steam Deck, "
                             "a smaller module and a quicker build (on by default; needs --prepared-blocks)")
    parser.add_argument("--no-behaviour-timing", action="store_true",
                        help="check the turn's budget after every block, as before behaviour timing: about 9%% slower")
    parser.add_argument("--native-entries", action="store_true",
                        help="Wind Waker Recomp's certified native entries, the second, third and seventh sets "
                             "(off by default; needs --direct-calls, --gather-pipe and --native-vec)")
    parser.add_argument("--cache-ops", action="store_true",
                        help="dcbf, dcbst, dcbi and icbi as the pc store the host's fallback makes "
                             "(off by default; after return-ranges, before native-entries)")
    parser.add_argument("--fp-checks", action="store_true",
                        help="one FP-available test per stretch of a prepaid copy, so lean memory can "
                             "make FP loads and stores lean (fp_checks.py; on by default, #553)")
    parser.add_argument("--no-fp-checks", action="store_true",
                        help="keep every FP-available test in the prepaid copies, as before #553: "
                             "about 3%% slower on a Steam Deck")
    parser.add_argument("--native-gx", action="store_true",
                        help="Wind Waker Recomp's GX FIFO writer natives, the fifth set "
                             "(off by default; needs --direct-calls, --gather-pipe and --native-vec; "
                             "hooks stay out until hashes are recorded for this tree)")
    parser.add_argument("--native-set4", action="store_true",
                        help="Wind Waker Recomp's fourth set: colour blends, key-frame animation "
                             "and the two collision-setup leaves "
                             "(off by default; needs --direct-calls, --gather-pipe and --native-vec; "
                             "hooks stay out until hashes are recorded for this tree)")
    parser.add_argument("--conservative", action="store_true",
                        help="build the plain translation, without the optimizations prepared by default "
                             "(the individual --... options then add them one at a time)")
    parser.add_argument("--accept-new-composite", action="store_true",
                        help="continue if the generated source differs from the verified one")
    parser.add_argument("--module-sources", action="store_true",
                        help="stop after mods and module preparations, before training or platform compilation")
    parser.add_argument("--source-only", action="store_true",
                        help="stop after generating the source: checks tools, disc and translation in minutes")
    parser.add_argument("--check-only", action="store_true", help="check tools, dependencies and the disc only")
    parser.add_argument("--ci-container", action="store_true",
                        help="run this same build inside the Ubuntu 24.04 Linux CI container")
    parser.add_argument("--clang18", action="store_true",
                        help="use Clang 18 instead of the default Clang 22 (requires --ci-container)")
    parser.add_argument("--clang22", action="store_true",
                        help="the default compiler for container builds; kept so older commands still work")
    parser.add_argument("--portable", action="store_true",
                        help="put portable.txt in the app folder, so saves, settings and logs stay in a user "
                             "folder beside the app (a rebuild leaves user/ alone)")
    parser.add_argument("--appimage", action="store_true",
                        help="after the normal app-folder build, package it as an AppImage")
    args = parser.parse_args()
    if args.module_sources and (args.source_only or args.host_only or args.check_only):
        parser.error("--module-sources cannot be combined with --source-only, --host-only or --check-only")
    if args.clang18 and args.clang22:
        parser.error("--clang18 and --clang22 are mutually exclusive")
    if (args.clang18 or args.clang22) and not args.ci_container:
        parser.error(f"--clang{18 if args.clang18 else 22} requires --ci-container")
    if args.ci_container and os.environ.get(CI_CONTAINER_ENV) != "1":
        try:
            sys.exit(run_in_ci_container(args))
        except BuildError as error:
            print(f"\nbuilder: {error}", file=sys.stderr)
            sys.exit(1)
    try:
        select_container_toolchain(args)
    except BuildError as error:
        print(f"\nbuilder: {error}", file=sys.stderr)
        sys.exit(1)
    # Wind Waker Recomp's Windows builds prepare all of these every time; BlueWake
    # matches that by default. --conservative builds the plain translation.
    if not args.conservative:
        for name in LINUX_DEFAULT_OPTIMIZATIONS:
            setattr(args, name, True)
    if args.no_gather_alias_cache:
        args.gather_alias_cache = False
    if args.no_lean_blocks:
        args.lean_blocks = False
    if args.no_lean_memory:
        args.lean_memory = False
    if args.no_lean_memory or args.no_lean_deadlines:
        args.lean_deadlines = False
    if args.no_behaviour_timing:
        args.behaviour_timing = False
    if args.no_fp_checks:
        args.fp_checks = False
    # The game opens the direct-call gate by default on Windows and Linux (#552),
    # so training opens it too; --no-direct-gate trains with it closed.
    if args.no_direct_gate:
        args.direct_gate = False
    elif args.direct_calls:
        args.direct_gate = True
    if args.host_only and (args.retrain or args.no_train or args.no_pgo):
        parser.error("--host-only keeps the last build's profile; it cannot be combined with --retrain or --no-train")
    if args.inline_gpr and not args.direct_calls:
        parser.error("--inline-gpr requires --direct-calls")
    if args.fixed_mem1 and not args.fixed_cpu:
        parser.error("--fixed-mem1 requires --fixed-cpu")
    if args.lean_blocks:
        args.prepared_blocks = True
    if args.lean_memory and not args.prepared_blocks:
        parser.error("--lean-memory requires --prepared-blocks")
    if args.fp_checks and not args.prepared_blocks:
        parser.error("--fp-checks requires --prepared-blocks")
    if args.lean_memory and not args.gather_pipe:
        parser.error("--lean-memory requires --gather-pipe (its accesses call gather_pipe.h's helpers)")
    if args.gather_alias_cache and not args.gather_pipe:
        parser.error("--gather-alias-cache requires --gather-pipe")
    if args.gather_pipe_profile and not args.gather_pipe:
        parser.error("--gather-pipe-profile requires --gather-pipe")
    if getattr(args, "behaviour_timing", False) and not args.prepared_blocks:
        parser.error("--behaviour-timing requires --prepared-blocks")
    if args.lean_deadlines and not args.lean_memory:
        parser.error("--lean-deadlines requires --lean-memory")
    if args.native_entries and not (args.direct_calls and args.gather_pipe and args.native_vec):
        parser.error("--native-entries requires --direct-calls, --gather-pipe and --native-vec")
    if getattr(args, "native_gx", False) and not (args.direct_calls and args.gather_pipe and args.native_vec):
        parser.error("--native-gx requires --direct-calls, --gather-pipe and --native-vec")
    if getattr(args, "native_set4", False) and not (args.direct_calls and args.gather_pipe and args.native_vec):
        parser.error("--native-set4 requires --direct-calls, --gather-pipe and --native-vec")
    if args.jobs is None:
        args.jobs = default_jobs()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    # The preparation steps rewrite the chunks on as many processes (chunk_pool.py).
    os.environ.setdefault("BLUEWAKE_PREP_JOBS", str(args.jobs))
    args.out = args.out.resolve()
    try:
        rel = args.out.relative_to(ROOT)
    except ValueError:
        rel = None
    if rel is not None:
        if str(rel) == ".":
            parser.error("--out must not be the checkout itself; use build/linux")
        ignored = subprocess.run(["git", "check-ignore", "-q", str(args.out) + os.sep], cwd=ROOT).returncode == 0
        if not ignored:
            parser.error("--out inside this checkout must be git-ignored; use build/linux")
    args.out.mkdir(parents=True, exist_ok=True)
    try:
        Builder(args).build()
    except BuildError as error:
        print(f"\nbuilder: {error}", file=sys.stderr)
        sys.exit(1)
    except KeyboardInterrupt:
        print("\nbuilder: interrupted; rerun the same command to continue", file=sys.stderr)
        sys.exit(130)


if __name__ == "__main__":
    main()
