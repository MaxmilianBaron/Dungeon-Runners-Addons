# AardvarkPackages

Python 3 package verifier for ZIP installers and update assets. Checks payload
paths, sizes, and SHA-256 against a JSON manifest. It can compare a manifest
embedded in a ZIP with the manifest used by the updater. It reads archives
without extracting files and uses only the Python standard library.

```text
python aardvark_packages.py package-v2.json --assets assets --zip installer.zip --embedded package.json
```

The manifest contains a `version` and a `files` list. Each file has a `path` and
`sha256`, with optional `asset` and `size` fields. The caller supplies the
manifest through its trusted release process. Use `--allow PATH` for ancillary
ZIP files or import the verifier directly in a build script. MIT licensed.
