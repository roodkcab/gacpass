"""After changing the CMake project version, run python Packaging/release.py --sync-version."""
import hashlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zipfile

REPO = "roodkcab/gacpass"
ROOT = Path(__file__).resolve().parents[1]
FINAL = re.search(r"^project\(GacPass VERSION ([0-9]+\.[0-9]+)\.[0-9]+ LANGUAGES ",
                  (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"), re.M)[1]
TAG = re.compile(r"([0-9]+\.[0-9]+)(?:-rc([1-9][0-9]*))?")
ARTIFACTS = {
    "GacPass-Windows": (f"GacPass-{FINAL}-windows-x64.exe",),
    "GacPass-macOS": (f"GacPass-{FINAL}-macos-arm64.zip",),
    "GacPass-Linux": (f"GacPass-{FINAL}-linux-x86_64.tar.gz", f"GacPass-{FINAL}-licenses.zip"),
}
FILES = tuple(name for group in ARTIFACTS.values() for name in group)
SUMS = "SHA256SUMS.txt"


class ReleaseError(ValueError):
    """Safe to display in a public check annotation."""


def sync_version():
    manifest = ROOT / "Chrome/manifest.json"
    text = manifest.read_text(encoding="utf-8")
    manifest.write_text(re.sub(r'(?<="version": ")[0-9]+\.[0-9]+(?=")', FINAL, text), encoding="utf-8")


def api(path, method="GET", *, data=None, upload=None, download=False):
    endpoint = f"repos/{REPO}/{path}"
    args = ["gh", "api", "--method", method]
    if upload:
        endpoint = "https://uploads.github.com/" + endpoint
        args += ["-H", "Content-Type: application/octet-stream", "--input", str(upload)]
    if data is not None:
        args += ["--input", "-"]
    if download and path.startswith("releases/"):
        args += ["-H", "Accept: application/octet-stream"]
    result = subprocess.run(args + [endpoint], capture_output=True, timeout=180,
                            input=json.dumps(data).encode() if data is not None else None)
    if result.returncode:
        # Raw remote errors can include signed URLs.
        if method == "DELETE":
            raise ReleaseError("candidate cleanup failed. Check the published release and remove remaining candidates.")
        raise ReleaseError(f"{method} {path} failed (gh exit {result.returncode}). "
                           "Check permissions, tags and release state before retrying.")
    if download:
        return result.stdout
    return json.loads(result.stdout) if result.stdout else None


def pages(path, key=None):
    page = 1
    separator = "&" if "?" in path else "?"
    while True:
        result = api(f"{path}{separator}per_page=100&page={page}")
        items = result[key] if key else result
        yield from items
        if len(items) < 100:
            return
        page += 1


def find_build(commit):
    workflow = api("actions/workflows/release.yml")
    runs = pages(f'actions/workflows/{workflow["id"]}/runs?head_sha={commit}&event=push', "workflow_runs")
    builds = [r for r in runs if r["workflow_id"] == workflow["id"]
              and r["path"] == ".github/workflows/release.yml" and r["event"] == "push"
              and r["repository"]["full_name"] == r["head_repository"]["full_name"] == REPO
              and r["head_sha"] == commit and re.fullmatch(r"release/[^/]+", r["head_branch"] or "")]
    if not builds:
        raise ReleaseError("no matching release build. Push this commit to release/* in this repository first.")
    successes = [r for r in builds if r["status"] == "completed" and r["conclusion"] == "success"]
    if successes:
        return max(successes, key=lambda r: r["run_number"])
    if any(r["status"] != "completed" for r in builds):
        raise ReleaseError("build still running. Wait for all platforms to succeed and retry.")
    raise ReleaseError("build failed or cancelled. Fix the release branch build before retrying.")


def verified_download(path, item):
    content = api(path, download=True)
    if not content or item.get("digest") != "sha256:" + hashlib.sha256(content).hexdigest():
        raise ReleaseError(f'asset digest mismatch: {item["name"]}. Check the source files and upload again.')
    return content


def download_build(commit, folder):
    run = find_build(commit)
    result = api(f'actions/runs/{run["id"]}/artifacts')
    artifacts = result["artifacts"]
    if result["total_count"] != len(ARTIFACTS) or sorted(a["name"] for a in artifacts) != sorted(ARTIFACTS):
        raise ReleaseError("missing or extra build artifacts. Check the three platform uploads.")
    for artifact in artifacts:
        source = artifact["workflow_run"]
        if (source["id"] != run["id"] or source["head_sha"] != commit
                or source["head_branch"] != run["head_branch"]
                or source["repository_id"] != run["repository"]["id"]
                or source["head_repository_id"] != run["repository"]["id"]):
            raise ReleaseError("artifact source mismatch. Check the release run and commit.")
        if artifact["expired"]:
            raise ReleaseError("artifact expired. Provide a fresh successful release branch build.")
        content = verified_download(f'actions/artifacts/{artifact["id"]}/zip', artifact)
        expected = ARTIFACTS[artifact["name"]]
        with zipfile.ZipFile(io.BytesIO(content)) as archive:
            if sorted(archive.namelist()) != sorted(expected):
                raise ReleaseError("unexpected archive files. Check package names, version and count per platform.")
            for name in expected:
                data = archive.read(name)
                if not data:
                    raise ReleaseError("empty package. Check the platform packaging step.")
                (folder / name).write_bytes(data)


def manifest(folder):
    return "".join(f"{hashlib.sha256((folder / name).read_bytes()).hexdigest()}  {name}\n"
                   for name in FILES).encode()


def check_tag(tag, commit):
    if api(f"commits/tags/{tag}")["sha"] != commit:
        raise ReleaseError(f"tag {tag} does not point at this commit. Check the tag before retrying.")


def read_assets(release, folder):
    assets = release["assets"]
    if sorted(a["name"] for a in assets) != sorted((*FILES, SUMS)):
        raise ReleaseError("unexpected release asset list. Check the four packages and SHA256SUMS.txt.")
    for asset in assets:
        content = verified_download(f'releases/assets/{asset["id"]}', asset)
        (folder / asset["name"]).write_bytes(content)
    if (folder / SUMS).read_bytes() != manifest(folder):
        raise ReleaseError("SHA256SUMS mismatch. Verify the original packages and replace the damaged release.")


def publish(repo, ref, commit, folder):
    tag = ref.removeprefix("refs/tags/")
    match = TAG.fullmatch(tag)
    if repo != REPO or not ref.startswith("refs/tags/") or not match:
        raise ReleaseError("unexpected repository or tag. Use a numeric X.Y or X.Y-rcN tag with N starting at 1.")
    if match[1] != FINAL:
        raise ReleaseError(f"tag version mismatch. Use version {FINAL} from CMakeLists.txt.")
    check_tag(tag, commit)
    folder.mkdir()
    prerelease = tag != FINAL
    if prerelease:
        download_build(commit, folder)
        (folder / SUMS).write_bytes(manifest(folder))
    else:
        candidates = [r for r in pages("releases") if r["prerelease"] and not r["draft"]
                      and r["tag_name"].startswith(FINAL + "-rc") and TAG.fullmatch(r["tag_name"])]
        matching = [r for r in candidates if r["target_commitish"] == commit]
        if not matching:
            raise ReleaseError("no published candidate for this commit. Publish a matching candidate first.")
        candidate = max(matching, key=lambda r: int(r["tag_name"].split("-rc")[1]))
        check_tag(candidate["tag_name"], commit)
        read_assets(candidate, folder)

    draft = api("releases", "POST", data={
        "tag_name": tag, "target_commitish": commit, "name": "GacPass " + tag,
        "body": Path("RELEASE.md").read_text(encoding="utf-8"),
        "draft": True, "prerelease": prerelease,
    })
    path = f'releases/{draft["id"]}'
    # Keep a failed draft private. Never delete a release on an ambiguous publish response.
    for name in (*FILES, SUMS):
        api(f"{path}/assets?name={name}", "POST", upload=folder / name)
    with tempfile.TemporaryDirectory() as temp:
        copy = Path(temp)
        uploaded = api(path)
        if not uploaded["draft"] or uploaded["tag_name"] != tag or uploaded["target_commitish"] != commit:
            raise ReleaseError("draft changed. Check its tag, commit and visibility before retrying.")
        read_assets(uploaded, copy)
        if (copy / SUMS).read_bytes() != (folder / SUMS).read_bytes():
            raise ReleaseError("uploaded files differ from input. Inspect the draft and retry the upload.")
    check_tag(tag, commit)
    if not prerelease:
        check_tag(candidate["tag_name"], commit)
    published = api(path, "PATCH", data={"draft": False, "prerelease": prerelease,
                                         "make_latest": "false" if prerelease else "true"})
    if published["draft"] or published["tag_name"] != tag or published["prerelease"] != prerelease:
        raise ReleaseError("publication not confirmed. Check release visibility before retrying.")
    if not prerelease:
        for item in candidates:
            api(f'releases/{item["id"]}', "DELETE")
            api("git/refs/tags/" + item["tag_name"], "DELETE")


if __name__ == "__main__":
    if sys.argv[1:] == ["--sync-version"]:
        sync_version()
    elif len(sys.argv) == 1:
        try:
            publish(os.environ["GITHUB_REPOSITORY"], os.environ["GITHUB_REF"],
                    os.environ["GITHUB_SHA"], Path("dist"))
        except ReleaseError as error:
            sys.exit(str(error))
        except zipfile.BadZipFile:
            sys.exit("invalid artifact archive. Check the build uploads.")
        except subprocess.TimeoutExpired:
            sys.exit("GitHub request timed out. Check release state before retrying.")
        except Exception:
            sys.exit("unreadable release data. Check GitHub responses, packages and draft state before retrying.")
    else:
        sys.exit("Usage: release.py [--sync-version]")
