"""Publish a verified WARP package using the existing updater release contract."""

import argparse
import copy
import hashlib
import json
import re
import shutil
import subprocess
import zipfile
from pathlib import Path


ASSET = "CSE-WARP-Windows-x64.zip"
MODULE_ASSET = "CSE-WARP-Modules-x64.zip"


def portable_asset(version: str) -> str:
    if not re.fullmatch(r"V[0-9]+\.[0-9]+", version):
        raise ValueError("Invalid WARP version")
    return f"CSE-WARP-{version}-Windows-x64-portable.zip"


def versioned_portable_archive(source: Path, destination: Path, version: str):
    """Keep the updater archive flat and wrap the manual download in a version folder."""
    portable_asset(version)
    if source.resolve() == destination.resolve():
        raise ValueError("Portable archive must have a separate destination")
    with zipfile.ZipFile(source) as incoming, zipfile.ZipFile(
        destination, "w", zipfile.ZIP_DEFLATED, compresslevel=1
    ) as outgoing:
        for original in incoming.infolist():
            entry = copy.copy(original)
            entry.filename = entry.orig_filename = f"CSE-WARP-{version}/{original.filename}"
            entry._compresslevel = 1
            with incoming.open(original) as src, outgoing.open(entry, "w", force_zip64=True) as dst:
                shutil.copyfileobj(src, dst, length=1024 * 1024)


def release_tag(branch: str, commit: str) -> str:
    if not re.fullmatch(r"[A-Za-z0-9._/-]+", branch):
        raise ValueError("Branch name is incompatible with the updater")
    if not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise ValueError("Expected a full lowercase commit SHA")
    prefix = hashlib.sha256(branch.encode("utf-8")).hexdigest()[:12]
    return f"warp-v18-{prefix}-{commit}"


def file_hash(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def prepare_package(input_dir: Path, output_dir: Path, branch: str, commit: str):
    tag = release_tag(branch, commit)
    infos = list(input_dir.rglob("BUILD_INFO.json"))
    if len(infos) != 1:
        raise ValueError("Expected exactly one BUILD_INFO.json in the artifact")
    root = infos[0].parent
    info = json.loads(infos[0].read_text(encoding="utf-8-sig"))
    if info.get("branch") != branch or info.get("commit") != commit:
        raise ValueError("Artifact identity does not match the workflow")
    product = re.fullmatch(r"(V[0-9]+\.[0-9]+)", info.get("product", ""))
    if not product:
        product = re.fullmatch(r"CSE-WARP-(V[0-9]+\.[0-9]+)-Windows-x64-[0-9]+", info.get("product", ""))
    if not product:
        raise ValueError("Invalid WARP product identity")
    if not (root / "CSE_WARP.exe").is_file():
        raise ValueError("CSE_WARP.exe is missing")
    if root.resolve() in output_dir.resolve().parents or root.resolve() == output_dir.resolve():
        raise ValueError("Output must be outside the package")
    output_dir.mkdir(parents=True, exist_ok=True)
    archive_path = output_dir / ASSET
    # Stable order and timestamps make retries of the same artifact reproducible.
    seen = set()
    total = 0
    with zipfile.ZipFile(archive_path, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as archive:
        for path in sorted(root.rglob("*"), key=lambda item: item.relative_to(root).as_posix()):
            if path.is_symlink() or path.is_junction():
                raise ValueError(f"Links are not allowed in an update: {path}")
            if not path.is_file():
                continue
            name = path.relative_to(root).as_posix()
            if ":" in name or "\\" in name or name.casefold() in seen:
                raise ValueError(f"Unsafe or duplicate update entry: {name}")
            seen.add(name.casefold())
            total += path.stat().st_size
            if len(seen) > 100000 or total > 4 * 1024**3:
                raise ValueError("Package exceeds the updater's extraction limits")
            entry = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            entry.create_system = 0
            entry.external_attr = 0x20
            entry.compress_type = zipfile.ZIP_DEFLATED
            entry._compresslevel = 1
            with path.open("rb") as source, archive.open(entry, "w", force_zip64=True) as dest:
                shutil.copyfileobj(source, dest, length=1024 * 1024)
    manifest = {
        "schema": 1,
        "branch": branch,
        "commit": commit,
        "sha256": file_hash(archive_path),
        "asset": ASSET,
        "version": product.group(1),
    }
    manifest_path = output_dir / "manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return tag, archive_path, manifest_path, manifest


def add_module_manifest(archive: Path, modules: Path, base_commit: str, manifest: dict):
    """Only publish a delta whose files exactly match the full package."""
    if not re.fullmatch(r"[0-9a-f]{40}", base_commit) or base_commit == manifest["commit"]:
        raise ValueError("Invalid module base commit")
    if modules.name != MODULE_ASSET:
        raise ValueError("Invalid module archive name")
    with zipfile.ZipFile(archive) as full, zipfile.ZipFile(modules) as delta:
        names = set()
        total = 0
        for entry in delta.infolist():
            name = entry.filename
            parts = name.split("/")
            if (entry.is_dir() or not name or "\\" in name or ":" in name or
                any(part in ("", ".", "..") for part in parts) or
                parts[0].casefold() == "scene" or name.casefold() in names or
                (entry.external_attr >> 16) & 0xF000 == 0xA000):
                raise ValueError(f"Unsafe module entry: {name}")
            names.add(name.casefold())
            total += entry.file_size
            if len(names) > 100000 or total > 4 * 1024**3:
                raise ValueError("Module archive exceeds updater limits")
            try:
                original = full.getinfo(name)
            except KeyError as error:
                raise ValueError(f"Module missing from full package: {name}") from error
            if entry.file_size != original.file_size:
                raise ValueError(f"Module differs from full package: {name}")
            with delta.open(entry) as left, full.open(original) as right:
                while True:
                    a, b = left.read(1024 * 1024), right.read(1024 * 1024)
                    if a != b:
                        raise ValueError(f"Module differs from full package: {name}")
                    if not a:
                        break
        if not {"build_info.json", "cse_warp.exe"}.issubset(names):
            raise ValueError("Module archive lacks the executable or build identity")
    manifest["modules"] = {"schema": 1, "base_commit": base_commit,
                           "asset": MODULE_ASSET, "sha256": file_hash(modules)}

def gh(*arguments, check=True):
    result = subprocess.run(
        ["gh", *arguments], capture_output=True, text=True, encoding="utf-8", check=False
    )
    if check and result.returncode:
        raise RuntimeError(f"GitHub CLI failed: {result.stderr.strip()}")
    return result


def verify_release(release: dict, manifest: dict, size: int, portable: Path = None, modules: Path = None):
    try:
        body = json.loads(release["body"])
        assets = release["assets"]
        matches = [asset for asset in assets if asset.get("name") == ASSET]
        valid = not release["isDraft"] and body == manifest and len(matches) == 1
        valid = valid and matches[0].get("size") == size
        if portable is not None:
            manual = [asset for asset in assets if asset.get("name") == portable.name]
            valid = valid and len(manual) == 1 and manual[0].get("size") == portable.stat().st_size
        if modules is not None:
            delta = [asset for asset in assets if asset.get("name") == MODULE_ASSET]
            valid = valid and len(delta) == 1 and delta[0].get("size") == modules.stat().st_size
    except (KeyError, TypeError, json.JSONDecodeError):
        valid = False
    if not valid:
        raise ValueError("Existing release differs from the verified package; refusing to overwrite")


def publish(tag: str, archive: Path, notes: Path, manifest: dict, repository: str, portable: Path = None, modules: Path = None):
    commit = manifest["commit"]
    # A tag with this name must never point to a different commit.
    tag_result = gh("api", f"repos/{repository}/commits/{tag}", "--jq", ".sha", check=False)
    if tag_result.returncode == 0 and tag_result.stdout.strip().lower() != commit:
        raise ValueError("Existing tag points to another commit")
    view_args = ("release", "view", tag, "--repo", repository, "--json", "body,assets,isDraft")
    existing = gh(*view_args, check=False)
    if existing.returncode == 0:
        verify_release(json.loads(existing.stdout), manifest, archive.stat().st_size, portable, modules)
    else:
        args = [
            "release", "create", tag, str(archive), "--repo", repository,
            "--target", commit, "--title", f"WARP {manifest['version']} · {manifest['branch']}",
            "--notes-file", str(notes),
        ]
        if manifest["branch"] != "main":
            args.append("--prerelease")
        if portable is not None:
            args.append(str(portable))
        if modules is not None:
            args.append(str(modules))
        gh(*args)
        verify_release(json.loads(gh(*view_args).stdout), manifest, archive.stat().st_size, portable, modules)
    resolved = gh("api", f"repos/{repository}/commits/{tag}", "--jq", ".sha").stdout.strip()
    if resolved.lower() != commit:
        raise ValueError("Published tag does not resolve to the expected commit")
    print(f"Verified update release {tag} for {manifest['branch']}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--branch", required=True)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--repository", required=True)
    parser.add_argument("--module-archive", type=Path)
    parser.add_argument("--base-commit")
    args = parser.parse_args()
    if bool(args.module_archive) != bool(args.base_commit):
        parser.error("--module-archive and --base-commit must be supplied together")
    tag, archive, notes, manifest = prepare_package(args.input, args.output, args.branch, args.commit)
    if args.module_archive:
        add_module_manifest(archive, args.module_archive, args.base_commit, manifest)
        notes.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    portable = args.output / portable_asset(manifest["version"])
    versioned_portable_archive(archive, portable, manifest["version"])
    publish(tag, archive, notes, manifest, args.repository, portable, args.module_archive)


if __name__ == "__main__":
    main()
