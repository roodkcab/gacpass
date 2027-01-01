"""After changing the CMake project version, run python Packaging/release.py --sync-version.
Only the two exact release tags can publish via the Actions token.
"""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

REPO = "roodkcab/gacpass"
ROOT = Path(__file__).resolve().parents[1]
FINAL = re.search(r"^project\(GacPass VERSION (\d+\.\d+)\.\d+ LANGUAGES ",
                  (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"), re.M)[1]
RC = FINAL + "-rc1"
FILES = tuple(f"GacPass-{FINAL}-{suffix}" for suffix in (
    "windows-x64.exe", "macos-arm64.zip", "linux-x86_64.tar.gz", "licenses.zip"))
SUMS = "SHA256SUMS.txt"


def sync_version():
    # Both the Actions trigger and the unpacked extension need literal versions.
    workflow = ROOT / ".github/workflows/release.yml"
    manifest = ROOT / "Chrome/manifest.json"
    text = workflow.read_text(encoding="utf-8")
    old = re.search(r"release/(\d+\.\d+)", text)[1]
    for prefix in ("release/", "refs/tags/", "'"):
        text = text.replace(prefix + old, prefix + FINAL)
    workflow.write_text(text, encoding="utf-8")
    text = manifest.read_text(encoding="utf-8")
    manifest.write_text(re.sub(r'(?<="version": ")\d+\.\d+(?=")', FINAL, text), encoding="utf-8")


def api(path, method="GET", *, data=None, upload=None, download=False):
    endpoint = f"repos/{REPO}/{path}"
    args = ["gh", "api", "--method", method]
    if upload:
        endpoint = "https://uploads.github.com/" + endpoint
        args += ["-H", "Content-Type: application/octet-stream", "--input", str(upload)]
    if data is not None:
        args += ["--input", "-"]
    if download:
        args += ["-H", "Accept: application/octet-stream"]
    result = subprocess.run(args + [endpoint], capture_output=True, timeout=180,
                            input=json.dumps(data).encode() if data is not None else None)
    if result.returncode:
        # Raw remote errors can include signed URLs.
        raise RuntimeError(f"{method} {path} failed (gh exit {result.returncode})")
    if download:
        return result.stdout
    return json.loads(result.stdout) if result.stdout else None


def manifest(folder):
    return "".join(f"{hashlib.sha256((folder / name).read_bytes()).hexdigest()}  {name}\n"
                   for name in FILES).encode()


def check_tags(tag, commit):
    for name in ([RC, FINAL] if tag == FINAL else [RC]):
        if api(f"commits/tags/{name}")["sha"] != commit:
            raise ValueError(f"tag {name} does not point at this commit")


def read_assets(release, folder):
    assets = release["assets"]
    if sorted(a["name"] for a in assets) != sorted((*FILES, SUMS)):
        raise ValueError("unexpected release asset list")
    for asset in assets:
        content = api(f'releases/assets/{asset["id"]}', download=True)
        if not content or asset["digest"] != "sha256:" + hashlib.sha256(content).hexdigest():
            raise ValueError(f'asset digest mismatch: {asset["name"]}')
        (folder / asset["name"]).write_bytes(content)
    if (folder / SUMS).read_bytes() != manifest(folder):
        raise ValueError("SHA256SUMS mismatch")


def publish(repo, ref, commit, folder):
    if repo != REPO or ref not in ("refs/tags/" + RC, "refs/tags/" + FINAL):
        raise ValueError("unexpected repository or tag")
    tag = ref.removeprefix("refs/tags/")
    check_tags(tag, commit)
    if tag == RC:
        if sorted(p.name for p in folder.iterdir()) != sorted(FILES):
            raise ValueError("incomplete build artifacts")
        (folder / SUMS).write_bytes(manifest(folder))
    else:
        candidate = api("releases/tags/" + RC)
        if not candidate["prerelease"] or candidate["draft"] or candidate["tag_name"] != RC:
            raise ValueError("expected a published candidate")
        folder.mkdir()
        read_assets(candidate, folder)

    draft = api("releases", "POST", data={
        "tag_name": tag, "target_commitish": commit, "name": "GacPass " + tag,
        "body": Path("RELEASE.md").read_text(encoding="utf-8"),
        "draft": True, "prerelease": tag == RC,
    })
    path = f'releases/{draft["id"]}'
    # Keep a failed draft private. Never delete a release on an ambiguous publish response.
    for name in (*FILES, SUMS):
        api(f"{path}/assets?name={name}", "POST", upload=folder / name)
    with tempfile.TemporaryDirectory() as temp:
        copy = Path(temp)
        read_assets(api(path), copy)
        if (copy / SUMS).read_bytes() != (folder / SUMS).read_bytes():
            raise ValueError("uploaded files differ from input")
    check_tags(tag, commit)
    published = api(path, "PATCH", data={"draft": False, "prerelease": tag == RC,
                                         "make_latest": "true" if tag == FINAL else "false"})
    if published["draft"] or published["tag_name"] != tag or published["prerelease"] != (tag == RC):
        raise RuntimeError("publication not confirmed")
    if tag == FINAL:
        api(f'releases/{candidate["id"]}', "DELETE")
        api("git/refs/tags/" + RC, "DELETE")


if __name__ == "__main__":
    if sys.argv[1:] == ["--sync-version"]:
        sync_version()
    elif len(sys.argv) == 1:
        publish(os.environ["GITHUB_REPOSITORY"], os.environ["GITHUB_REF"],
                os.environ["GITHUB_SHA"], Path("dist"))
    else:
        sys.exit("Usage: release.py [--sync-version]")
