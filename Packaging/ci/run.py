"""Run the native build and publish short, scrubbed diagnostics as check annotations."""
import os
from pathlib import Path
import platform
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
import traceback
import zipfile

SYSTEM = platform.system()
CI = Path("Packaging/ci")
DIST = Path("dist").resolve()


def annotate(level, title, lines):
    message = ""
    for line in lines:
        line = re.sub(r"\x1b\[[0-9;]*m", "", line).replace(str(Path.cwd()), ".")
        if re.search(r"(?i)authorization|cookie|token|password\s*[:=]|secret|private key|https?://|"
                     r"gh[pousr]_|github_pat_|[\w.+-]+@[\w.-]+|\b(?:\d{1,3}\.){3}\d{1,3}\b", line):
            continue
        line = re.sub(r"(?i)(?:[a-z]:[\\/]|/)(?:users|home|private|var|runner|actions-runner)[\\/]\S+",
                      "<path>", line)
        if level == "error":
            line = re.sub(r"[A-Za-z0-9_+/=-]{40,}", "<redacted>", line)
        # Check annotations truncate long messages. Split between lines.
        line = line[:300].replace("%", "%25").replace("\r", "%0D")
        if len((message + line).encode()) > 3800:
            print(f"::{level} title={title}::{message}", flush=True)
            message = ""
        message += ("%0A" if message else "") + line
    print(f"::{level} title={title}::{message}", flush=True)


def run(title, *args, timeout=300):
    print(title, flush=True)
    proc = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          encoding="utf-8", errors="replace", timeout=timeout)
    lines = proc.stdout.splitlines()
    if proc.returncode:
        annotate("error", title, [f"Exit status {proc.returncode}", *lines[-40:]])
        raise SystemExit(proc.returncode)
    return lines


def tests(build, binaries):
    output = run("CTest", "ctest", "--test-dir", build, "-C", "Release", "-V",
                 "--no-tests=error", "--timeout", "240", timeout=1500)
    skips = [line for line in output if "SKIP " in line]
    passed = {line.split("PASS ", 1)[1] for line in output if "PASS " in line}
    for source in Path("tests").glob("*Tests.*"):
        for name in re.findall(r"^TEST\((\w+)\)", source.read_text(encoding="utf-8"), re.M):
            reason = None
            if SYSTEM != "Windows" and (source.stem == "WindowsTests" or name == "Lock_released_after_process_termination"):
                reason = "requires Win32"
            elif SYSTEM == "Windows" and source.stem == "BridgeTests":
                reason = "requires POSIX sockets and process APIs"
            elif SYSTEM != "Darwin" and (source.stem == "SummonTests" or name == "Safari_pairing"):
                reason = "requires macOS"
            if reason:
                skips.append(f"{source.stem}.{name}: {reason}")
            elif name == "System_clipboard_cleanup" and any(f"SKIP {name}:" in line for line in skips):
                continue
            elif name not in passed:
                raise RuntimeError(f"missing test result: {source.stem}.{name}")
    annotate("notice", "CTest results", output[-5:] + skips)
    tool = "SyncTool.exe" if SYSTEM == "Windows" else "SyncTool"
    run("Two instances", sys.executable, "tests/two_instances.py", binaries / tool)
    run("Release tests", sys.executable, "-m", "unittest", "discover", "-s", "tests", "-p", "test_release.py", "-v")


def mac_package(build, temp, version, prefix):
    if platform.machine() != "arm64":
        raise RuntimeError("Apple Silicon runner required")
    package = DIST / (prefix + "macos-arm64.zip")
    stage = temp / "package"
    stage.mkdir()
    run("Stage app", "ditto", build / "GacPass.app", stage / "GacPass.app")
    shutil.copytree("Chrome", stage / "Chrome")
    run("Archive", "ditto", "-c", "-k", "--sequesterRsrc", stage, package)
    extracted = temp / "unpacked"
    run("Extract", "ditto", "-x", "-k", package, extracted)
    app = extracted / "GacPass.app"
    run("Verify signature", "codesign", "--verify", "--deep", "--strict", app)
    contents = app / "Contents"
    for directory in (contents, contents / "PlugIns/GacPassSafari.appex/Contents"):
        info = plistlib.loads((directory / "Info.plist").read_bytes())
        for key in ("CFBundleShortVersionString", "CFBundleVersion"):
            if info[key] != version:
                raise ValueError(f"{directory.parent.name} {key} mismatch")
        if not os.access(directory / "MacOS" / info["CFBundleExecutable"], os.X_OK):
            raise ValueError("missing app executable")
    for path in ("MacOS/gacpass-bridge", "Resources/install-native-host.sh"):
        if not os.access(contents / path, os.X_OK):
            raise ValueError(f"not executable: {path}")
    with tempfile.TemporaryFile() as log, subprocess.Popen(
            [contents / "MacOS/GacPass"], cwd=extracted, stdout=log, stderr=log) as proc:
        try:
            run("Visible window and quit", "swift", CI / "window.swift", str(proc.pid), timeout=120)
            if proc.wait(20) != 0:
                raise RuntimeError("abnormal exit")
        finally:
            if proc.poll() is None:
                proc.kill()
            if proc.wait() != 0:
                log.seek(0)
                annotate("error", "Application output", log.read().decode(errors="replace").splitlines()[-40:])
    annotate("notice", "macOS", [f"App and Safari {version}, signature verified, visible window, clean exit"])


def build_and_test(temp):
    os.environ["GACPASS_HOME"] = str(temp / "vault")
    os.environ["PYTHONUTF8"] = "1"
    DIST.mkdir()
    build = Path("build")
    if SYSTEM == "Windows":
        build = Path("out/windows")
        run("Configure", "cmake", "--preset", "windows")
        run("Compile", "cmake", "--build", "--preset", "windows", timeout=2100)
        binaries = build / "Release"
    else:
        if SYSTEM == "Linux":
            run("Linux dependencies", "bash", CI / "linux-deps.sh", timeout=600)
            os.environ.update(CC="clang-23", CXX="clang++-23")
            extra = "-DGACPASS_PORTABLE=ON"
        else:
            extra = "-DCMAKE_OSX_DEPLOYMENT_TARGET=13.3"
        languages = ["C", "CXX"] + (["OBJCXX"] if SYSTEM == "Darwin" else [])
        flags = [f"-DCMAKE_{language}_FLAGS=-ffile-prefix-map={Path.cwd()}=." for language in languages]
        run("Configure", "cmake", "-S", ".", "-B", build, extra, *flags)
        run("Compile", "cmake", "--build", build, "-j4", timeout=2100)
        binaries = build
    tests(build, binaries)
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    version = re.search(r"^CMAKE_PROJECT_VERSION:STATIC=(.+)$", cache, re.M)[1]
    prefix = f"GacPass-{version.rsplit('.', 1)[0]}-"
    if SYSTEM == "Windows":
        exe = DIST / (prefix + "windows-x64.exe")
        shutil.copyfile(binaries / "GacPass.exe", exe)
        report = run("Standalone executable", "pwsh", "-File", CI / "windows.ps1", exe, version)
        annotate("notice", "Windows", report)
    elif SYSTEM == "Darwin":
        mac_package(build, temp, version, prefix)
    else:
        package = DIST / (prefix + "linux-x86_64.tar.gz")
        run("Package", "bash", CI / "linux-package.sh", build.resolve(), package)
        report = run("Wayland startup", "bash", CI / "linux-smoke.sh", temp, package)
        annotate("notice", "Linux dependencies and startup", report)
        with zipfile.ZipFile(DIST / (prefix + "licenses.zip"), "w", zipfile.ZIP_DEFLATED) as archive:
            for file in sorted((build / "package/share/doc/gacpass").iterdir()):
                archive.write(file, file.name)

    for package in DIST.iterdir():
        if package.suffix == ".zip":
            with zipfile.ZipFile(package) as archive:
                files = [p.filename for p in archive.infolist() if not p.is_dir()]
        elif package.suffix == ".gz":
            files = [p for p in run("List archive", "tar", "-tzf", package) if not p.endswith("/")]
        else:
            files = [package.name]
        if package.name.endswith(("macos-arm64.zip", "linux-x86_64.tar.gz")):
            for path in Path("Chrome").rglob("*"):
                if path.is_file() and path.as_posix() not in files:
                    raise ValueError(f"missing extension file: {path}")
        if package.name.endswith("macos-arm64.zip") and "GacPass.app/Contents/Resources/licenses/LICENSE.md" not in files:
            raise ValueError("missing GacPass license")
        if package.suffix == ".exe":
            if Path("ThirdParty/licenses/quirc.txt").read_bytes() not in package.read_bytes():
                raise ValueError("missing embedded quirc license")
        elif not any(Path(name).name == "quirc.txt" for name in files):
            raise ValueError("missing quirc license")
        annotate("notice", package.name, files)


if __name__ == "__main__":
    publishing = sys.argv[1:] == ["publish"]
    try:
        if publishing:
            run("Publish", sys.executable, "Packaging/release.py", timeout=840)
        else:
            with tempfile.TemporaryDirectory() as directory:
                build_and_test(Path(directory))
    except subprocess.TimeoutExpired as error:
        if publishing:
            annotate("error", "Publish", ["Publish timed out. Check the draft and release state before retrying."])
        else:
            annotate("error", "Timeout", (error.stdout or b"").decode(errors="replace").splitlines()[-40:])
        sys.exit(1)
    except Exception:
        annotate("error", "Packaging", traceback.format_exc().splitlines()[-40:])
        sys.exit(1)
