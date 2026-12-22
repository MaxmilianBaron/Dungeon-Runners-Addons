"""Read-only verification of ZIP and update-manifest payloads."""

import argparse
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import re
import stat
import sys
from typing import Optional, Tuple
import zipfile


MAX_MANIFEST = 4 * 1024 * 1024
MAX_FILES = 16384
MAX_BYTES = 16 * 1024**3
WINDOWS_DEVICE = re.compile(r"^(?:CON|PRN|AUX|NUL|COM[1-9¹²³]|LPT[1-9¹²³])(?:\.|$)", re.I)


class PackageError(ValueError):
    pass


@dataclass(frozen=True)
class Entry:
    path: str
    digest: str
    asset: str
    size: Optional[int]


@dataclass(frozen=True)
class Manifest:
    version: str
    entries: Tuple[Entry, ...]
    installer_digest: Optional[str] = None


def path_key(name):
    if not isinstance(name, str) or not name or len(name) > 512:
        raise PackageError("Invalid package path length.")
    for part in name.split("/"):
        if (
            not part or part in {".", ".."} or part.endswith((".", " "))
            or WINDOWS_DEVICE.match(part)
            or any(ord(char) < 32 or char in '\\:*?"<>|' for char in part)
        ):
            raise PackageError(f"Unsafe package path: {name!r}")
    return name.casefold()


def unique_fields(pairs):
    fields = {}
    for key, value in pairs:
        if key in fields:
            raise PackageError(f"Duplicate manifest field: {key!r}")
        fields[key] = value
    return fields


def invalid_constant(value):
    raise PackageError(f"Invalid JSON constant: {value}")


def sha256_text(text):
    if not isinstance(text, str) or not re.fullmatch(r"[0-9a-fA-F]{64}", text):
        raise PackageError("Expected a SHA-256 digest.")
    return text.lower()


def read_manifest(stream):
    raw = stream.read(MAX_MANIFEST + 1)
    if len(raw) > MAX_MANIFEST:
        raise PackageError("Manifest exceeds the size limit.")
    try:
        document = json.loads(raw.decode("utf-8-sig"), object_pairs_hook=unique_fields,
                              parse_constant=invalid_constant)
    except (UnicodeError, json.JSONDecodeError, RecursionError) as error:
        raise PackageError("Invalid JSON manifest.") from error
    if not isinstance(document, dict):
        raise PackageError("Expected a manifest object.")
    version, files = document.get("version"), document.get("files")
    if not isinstance(version, str) or not version or len(version) > 128:
        raise PackageError("Missing or invalid version.")
    if not isinstance(files, list) or not files or len(files) > MAX_FILES:
        raise PackageError("Missing or oversized file list.")
    paths, entries = set(), []
    for file in files:
        if not isinstance(file, dict):
            raise PackageError("Invalid manifest entry.")
        name = file.get("path")
        key = path_key(name)
        if key in paths:
            raise PackageError(f"Duplicate manifest path: {name}")
        paths.add(key)
        asset = file.get("asset", name)
        path_key(asset)
        size = file.get("size")
        if size is not None and (type(size) is not int or not 0 <= size <= MAX_BYTES):
            raise PackageError(f"Invalid size for {name}")
        entries.append(Entry(name, sha256_text(file.get("sha256")), asset, size))
    installer = document.get("installerSha256")
    return Manifest(version, tuple(entries), sha256_text(installer) if installer is not None else None)


def archive_index(archive, *, max_files=MAX_FILES, max_bytes=MAX_BYTES):
    index, keys = {}, set()
    total = 0
    directories, parents = set(), set()
    members = archive.infolist()
    if len(members) > max_files:
        raise PackageError("ZIP contains too many entries.")
    for info in members:
        mode = (info.external_attr >> 16) & 0o170000
        directory = info.is_dir()
        expected_mode = stat.S_IFDIR if directory else stat.S_IFREG
        if (mode not in (0, expected_mode) or info.flag_bits & 1
                or info.external_attr & 0x400 or info.orig_filename != info.filename
                or (not directory and info.external_attr & 0x10)
                or (directory and info.file_size)):
            raise PackageError(f"Invalid ZIP entry: {info.orig_filename!r}")
        key = path_key(info.filename[:-1] if directory else info.filename)
        if key in keys:
            raise PackageError(f"Duplicate ZIP path: {info.filename}")
        keys.add(key)
        if directory:
            directories.add(key)
            continue
        parents.update(key[:i] for i, char in enumerate(key) if char == "/")
        total += info.file_size
        if total > max_bytes:
            raise PackageError("ZIP contents exceed the uncompressed size limit.")
        index[info.filename] = info
    if directories - parents or (keys - directories) & parents:
        raise PackageError("Unexpected ZIP directory or file/directory conflict.")
    return index


def verify_stream(stream, entry, limit=MAX_BYTES):
    size, digest = 0, hashlib.sha256()
    for chunk in iter(lambda: stream.read(256 * 1024), b""):
        size += len(chunk)
        if size > limit or (entry.size is not None and size > entry.size):
            raise PackageError(f"File size mismatch: {entry.path}")
        digest.update(chunk)
    if entry.size is not None and size != entry.size:
        raise PackageError(f"File size mismatch: {entry.path}")
    if digest.hexdigest() != entry.digest:
        raise PackageError(f"SHA-256 mismatch: {entry.path}")
    return size


def expected_entries(manifest):
    if not manifest.installer_digest:
        return manifest.entries
    if any(path_key(entry.path) == "install.ps1" for entry in manifest.entries):
        raise PackageError("Install.ps1 is declared more than once.")
    return (*manifest.entries, Entry("Install.ps1", manifest.installer_digest, "Install.ps1", None))


def verify_archive(archive, manifest, *, allow=(), max_files=MAX_FILES, max_bytes=MAX_BYTES):
    index = archive_index(archive, max_files=max_files, max_bytes=max_bytes)
    entries = expected_entries(manifest)
    expected = {entry.path for entry in entries}
    for path in allow:
        path_key(path)
    missing = expected - index.keys()
    unexpected = index.keys() - expected - set(allow)
    if missing or unexpected:
        raise PackageError(f"ZIP inventory differs. Missing: {sorted(missing)}. Unexpected: {sorted(unexpected)}.")
    for entry in entries:
        with archive.open(index[entry.path]) as content:
            verify_stream(content, entry, max_bytes)
    return len(entries)


def asset_file(directory, name):
    path_key(name)
    path = directory
    for part in name.split("/"):
        path = path / part
        details = path.lstat()
        if stat.S_ISLNK(details.st_mode) or getattr(details, "st_file_attributes", 0) & 0x400:
            raise PackageError(f"Resource path contains a link: {name}")
    if not path.is_file():
        raise PackageError(f"Resource is not a file: {name}")
    return path


def verify_assets(directory, manifest, *, allowed_assets=None, max_bytes=MAX_BYTES):
    root = Path(directory).resolve(strict=True)
    total = 0
    entries = expected_entries(manifest)
    for entry in entries:
        if allowed_assets is not None and entry.asset not in allowed_assets:
            raise PackageError(f"Unknown update asset: {entry.asset}")
        with asset_file(root, entry.asset).open("rb") as content:
            total += verify_stream(content, entry, max_bytes - total)
    return len(entries)


def require_same_payload(install, update):
    if install.version != update.version:
        raise PackageError("Installer and update versions differ.")
    first = {entry.path: entry.digest for entry in install.entries}
    second = {entry.path: entry.digest for entry in update.entries}
    if first != second:
        raise PackageError("Installer and update file paths or checksums differ.")


def main(arguments=None):
    parser = argparse.ArgumentParser(prog="aardvark_packages")
    parser.add_argument("manifest", type=Path, help="Update JSON manifest")
    parser.add_argument("--assets", type=Path, help="Verify files in an update asset directory")
    parser.add_argument("--zip", type=Path, dest="archive", help="Verify an installer ZIP")
    parser.add_argument("--embedded", help="Installer manifest path inside the ZIP")
    parser.add_argument("--allow", action="append", default=[], metavar="PATH",
                        help="Allow a specific ancillary ZIP entry")
    args = parser.parse_args(arguments)
    if not (args.assets or args.archive) or (args.embedded and not args.archive):
        parser.error("select --assets or --zip, and use --embedded only with --zip")
    try:
        with args.manifest.open("rb") as stream:
            manifest = read_manifest(stream)
        if args.assets:
            verify_assets(args.assets, manifest)
        if args.archive:
            with zipfile.ZipFile(args.archive) as archive:
                install = manifest
                allow = list(args.allow)
                if args.embedded:
                    index = archive_index(archive)
                    if args.embedded not in index:
                        raise PackageError("Missing installer manifest.")
                    with archive.open(index[args.embedded]) as stream:
                        install = read_manifest(stream)
                    require_same_payload(install, manifest)
                    allow.append(args.embedded)
                verify_archive(archive, install, allow=allow)
    except (OSError, ValueError, zipfile.BadZipFile, NotImplementedError) as error:
        print(f"Package verification failed: {error}", file=sys.stderr)
        return 1
    print(f"Verified {manifest.version} ({len(manifest.entries)} payload files).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
