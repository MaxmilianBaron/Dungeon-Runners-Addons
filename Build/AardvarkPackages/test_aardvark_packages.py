import hashlib
import io
import json
from pathlib import Path
import tempfile
import unittest
import zipfile

from aardvark_packages import PackageError, read_manifest, require_same_payload, verify_archive, verify_assets


def manifest(content, path="app/data.bin"):
    description = {"version": "1", "files": [{
        "path": path, "asset": "download.bin",
        "sha256": hashlib.sha256(content).hexdigest(), "size": len(content),
    }]}
    return read_manifest(io.BytesIO(json.dumps(description).encode("utf-8")))


class PackageTests(unittest.TestCase):
    def test_install_and_update_payload(self):
        data = b"test payload"
        package = manifest(data)
        with tempfile.TemporaryDirectory() as directory:
            Path(directory, "download.bin").write_bytes(data)
            self.assertEqual(1, verify_assets(directory, package))
            Path(directory, "download.bin").write_bytes(b"bad content!")
            with self.assertRaisesRegex(PackageError, "SHA-256"):
                verify_assets(directory, package)
        archive = io.BytesIO()
        with zipfile.ZipFile(archive, "w") as output:
            output.writestr("app/data.bin", data)
        with zipfile.ZipFile(archive) as installer:
            self.assertEqual(1, verify_archive(installer, package))
        require_same_payload(package, manifest(data))
        with self.assertRaises(PackageError):
            require_same_payload(package, manifest(data + b" changed"))

    def test_nested_zip_directories(self):
        path = "app/images/icons/data.bin"
        for folder in ("app/images/", "../", "app//", "app/NUL/", "other/"):
            with self.subTest(folder=folder):
                archive = io.BytesIO()
                with zipfile.ZipFile(archive, "w") as output:
                    output.writestr("app/", b"")
                    output.writestr(folder, b"")
                    output.writestr(path, b"data")
                with zipfile.ZipFile(archive) as installer:
                    package = manifest(b"data", path)
                    if folder == "app/images/":
                        self.assertEqual(1, verify_archive(installer, package))
                    else:
                        with self.assertRaises(PackageError):
                            verify_archive(installer, package)

    def test_duplicate_paths_and_unsafe_names(self):
        with self.assertRaises(PackageError):
            manifest(b"", "../data.bin")
        payload = manifest(b"")
        archive = io.BytesIO()
        with zipfile.ZipFile(archive, "w") as output:
            output.writestr("app/data.bin", b"")
            output.writestr("App/DATA.bin", b"")
        with zipfile.ZipFile(archive) as installer, self.assertRaisesRegex(PackageError, "Duplicate ZIP"):
            verify_archive(installer, payload)


if __name__ == "__main__":
    unittest.main()
