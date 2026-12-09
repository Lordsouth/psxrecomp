#!/usr/bin/env python3
"""Regression: the setup host must not hand off to a build from an older release.

psxrecomp_codegen_host_forward_if_built() used to exec build-<dir>/<exe> whenever
it existed. A player who unzipped a new release over an older install kept
launching the older game (and its build-staged mods), so the update never took
effect. runtime.cmake now records the project's VERSION beside the build
(psxrecomp_source_version-<target>.txt, written after a successful link), and
psxrecomp_codegen_host_build_stale() reports a build whose record is missing or
differs; the host then stays on the wizard (Generate & rebuild) instead.
"""

from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]
HOST_C = ROOT / "host" / "psxrecomp_codegen_host.c"

PROBE = """
#include <string.h>
#include <stdio.h>
#include "psxrecomp_codegen_host.h"
int recomp_launcher_relaunch_exe(char* o, size_t c) { (void)o; (void)c; return 0; }
int main(void) {
    PsxrecompCodegenHostConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.cmake_target   = "psx-runtime";
    cfg.exe_basename   = "Probe";
    cfg.build_dir_name = "build-release";
    printf("%d", psxrecomp_codegen_host_build_stale(&cfg));
    return 0;
}
"""


def find_recomp_ui() -> Path | None:
    env = os.environ.get("RECOMP_UI_ROOT")
    candidates = ([Path(env)] if env else []) + [ROOT.parent / "recomp-ui", ROOT / "recomp-ui"]
    for c in candidates:
        if (c / "src" / "recomp_launcher.h").is_file():
            return c
    return None


def make_project(root: Path, version: str | None, exe: bool, stamp: str | None) -> None:
    (root / "psxrecomp").mkdir(parents=True, exist_ok=True)
    (root / "psxrecomp" / "psxrecomp_cli.py").write_text("", encoding="utf-8")
    (root / "game.toml").write_text("[game]\n", encoding="utf-8")
    if version is not None:
        (root / "VERSION").write_text(version, encoding="utf-8")
    build = root / "build-release"
    build.mkdir()
    if exe:
        (build / ("Probe.exe" if os.name == "nt" else "Probe")).write_bytes(b"")
    if stamp is not None:
        (build / "psxrecomp_source_version-psx-runtime.txt").write_text(stamp, encoding="utf-8")


def main() -> int:
    ui = find_recomp_ui()
    if ui is None:
        print("SKIP: recomp-ui not found (set RECOMP_UI_ROOT)")
        return 0
    cc = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if cc is None:
        print("SKIP: no C compiler on PATH")
        return 0

    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        probe_c = tmp / "probe.c"
        probe_c.write_text(PROBE, encoding="utf-8")
        exe = tmp / ("probe.exe" if os.name == "nt" else "probe")
        build = subprocess.run(
            [cc, "-std=c11", "-o", str(exe), str(probe_c), str(HOST_C),
             "-I", str(ROOT / "host"), "-I", str(ROOT / "runtime" / "include"),
             "-I", str(ui / "src"), "-I", str(ui / "src" / "common")],
            capture_output=True, text=True)
        if build.returncode != 0:
            print("FAIL: could not build probe\n" + build.stderr[-2000:])
            return 1

        cases = [
            # (project VERSION, built exe present, recorded version, expected, why)
            ("0.8.1\n", True, "0.8.1\n", 0, "a build recorded from this VERSION is current"),
            ("0.8.1\r\n", True, "0.8.1", 0, "line endings and a missing newline do not matter"),
            ("0.8.1\n", True, "0.8.0\n", 1, "a build from an older release is stale"),
            ("0.8.1\n", True, None, 1, "a build from before the record existed is stale"),
            ("0.8.1\n", False, None, 0, "no build at all is first-run setup, not a stale build"),
            (None, True, None, 0, "a project without VERSION keeps the old hand-off"),
        ]
        failures = 0
        for index, (version, has_exe, stamp, expected, why) in enumerate(cases):
            project = tmp / f"case{index}"
            make_project(project, version, has_exe, stamp)
            env = dict(os.environ, PSXRECOMP_PROJECT_ROOT=str(project))
            env.pop("PSXRECOMP_BUILD_DIR", None)
            got = subprocess.run([str(exe)], capture_output=True, text=True, env=env).stdout.strip()
            if got != str(expected):
                print("FAIL: %s\n  expected=%s got=%r" % (why, expected, got))
                failures += 1
            else:
                print("ok: %s" % why)
        if failures:
            return 1

    print("PASS: the setup host refuses to hand off to a build from another release")
    return 0


if __name__ == "__main__":
    sys.exit(main())
