#!/usr/bin/env python3
"""Zips the companion package into dist/<id>-<version>.ddcompanion.

Only the runtime package is included: companion.json, page/ and game/.
Development files (preview/, native/, docs/, tools/, README, license and
dotfiles) stay in the repository and are not put into the archive.

    python3 tools/pack.py [package-dir] [--out dist]
"""
import argparse
import json
import pathlib
import zipfile

PACKAGE_FILES = ("companion.json",)
PACKAGE_DIRS = ("page", "game")


def iter_files(root):
    for name in PACKAGE_FILES:
        path = root / name
        if path.is_file():
            yield path
    for name in PACKAGE_DIRS:
        folder = root / name
        if not folder.is_dir():
            continue
        for path in sorted(folder.rglob("*")):
            rel = path.relative_to(root)
            if path.is_file() and not any(p.startswith(".") for p in rel.parts):
                yield path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("package", nargs="?", default=".")
    parser.add_argument("--out", default="dist")
    args = parser.parse_args()
    root = pathlib.Path(args.package).resolve()
    manifest = json.loads((root / "companion.json").read_text(encoding="utf-8"))
    out = pathlib.Path(args.out) / f"{manifest['id']}-{manifest['version']}.ddcompanion"
    out.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as archive:
        for file in iter_files(root):
            archive.write(file, file.relative_to(root).as_posix())
    print(out)


if __name__ == "__main__":
    main()
