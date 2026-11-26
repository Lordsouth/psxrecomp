#!/usr/bin/env python3
"""Drop the player's own folders from a staged mods/ tree.

A format-14 folder resource with default_root = "mods" defaults to <exe>/mods/<default>
(a title's content packs folder, for one): the player's files, never build output. A build
directory can hold one (a developer's test run left it behind), and the packagers copy
<exe>/mods whole, so every such folder the staged catalog (mods/bundled) declares is
removed from the stage, like state.toml and installed/, and so is a parent of a nested
default (generated/<name>) that is left empty. release_stage.py stage_mods (the
release packagers' mod catalog) calls drop_user_folders; package_setup_host.sh runs this
script on its own copy.

usage: mod_user_folders.py <staged mods dir>
"""
from __future__ import annotations

import os
import shutil
import sys

try:
    import tomllib
except ModuleNotFoundError:  # Python < 3.11
    import tomli as tomllib  # type: ignore[no-redef]


def user_folders(mods: str) -> list[str]:
    """The default paths of every folder resource with default_root = "mods" in mods/bundled."""
    out = set()
    for d, _dirs, files in os.walk(os.path.join(mods, "bundled")):
        if "manifest.toml" not in files:
            continue
        with open(os.path.join(d, "manifest.toml"), "rb") as f:
            doc = tomllib.load(f)
        for r in doc.get("resource", []):
            if (r.get("default_root") == "mods" and r.get("format") in ("directory", "folder")
                    and r.get("default")):
                out.add(r["default"])
    return sorted(out)


def drop_user_folders(mods: str) -> list[str]:
    """Remove those folders from the staged mods dir; returns what was removed. ValueError for a default that
    leaves mods/ or names the catalog (nothing is removed then)."""
    mods = os.path.abspath(mods)
    paths = []
    for rel in user_folders(mods):
        path = os.path.abspath(os.path.join(mods, rel))
        if not path.startswith(mods + os.sep) or os.path.basename(path) in ("", "bundled"):
            raise ValueError("folder resource default %r is outside mods/ or is the catalog" % rel)
        paths.append((rel, path))
    gone = []
    for rel, path in paths:
        if os.path.isdir(path) and not os.path.islink(path):
            shutil.rmtree(path)
        elif os.path.lexists(path):
            os.remove(path)
        else:
            continue
        gone.append(rel)
        parent = os.path.dirname(path)    # a nested default's parents, once empty, held only the player's folder
        while parent != mods and not os.listdir(parent):
            os.rmdir(parent)
            parent = os.path.dirname(parent)
    return gone


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(__doc__.strip().splitlines()[-1], file=sys.stderr)
        return 2
    try:
        gone = drop_user_folders(argv[1])
    except ValueError as e:
        print("error: %s" % e, file=sys.stderr)
        return 1
    for rel in gone:
        print("excluded the player's folder mods/%s" % rel)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
