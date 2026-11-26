"""Staged mods/: the player's own folders (folder resources with default_root = "mods") never ship."""
from pathlib import Path
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import mod_user_folders  # noqa: E402
import release_stage  # noqa: E402

MANIFEST = '''format_version = 14
id = "example.core"
version = "1.0.0"
name = "Core"

[[feature]]
id = "core"
name = "Core"

[[resource]]
feature = "core"
id = "packs"
label = "Content packs"
format = "directory"
default = "packs"
default_root = "mods"
identity = "contents"

[[resource]]
feature = "core"
id = "art"
label = "Art"
format = "directory"
default = "art"
'''


class UserFolders(unittest.TestCase):
    def stage(self, tmp):
        mods = Path(tmp) / "mods"
        (mods / "bundled" / "example.core" / "1.0.0").mkdir(parents=True)
        (mods / "bundled" / "example.core" / "1.0.0" / "manifest.toml").write_text(MANIFEST, encoding="utf-8")
        for rel in ("packs/dw.test/pack.toml", "art/a.png", "texture-packs/t.png"):
            (mods / rel).parent.mkdir(parents=True, exist_ok=True)
            (mods / rel).write_text("x", encoding="utf-8")
        return mods

    def test_drops_a_leftover_mods_root_folder_and_keeps_the_rest(self):
        with tempfile.TemporaryDirectory() as tmp:
            mods = self.stage(tmp)
            self.assertEqual(mod_user_folders.user_folders(str(mods)), ["packs"])
            self.assertEqual(mod_user_folders.main(["x", str(mods)]), 0)
            self.assertFalse((mods / "packs").exists())
            for rel in ("bundled/example.core/1.0.0/manifest.toml", "art/a.png", "texture-packs/t.png"):
                self.assertTrue((mods / rel).exists(), rel)

    def test_a_nested_default_leaves_no_empty_parent(self):
        """A default below a subfolder (generated/gen): the folder goes, and so does its parent once nothing else is in
        it; a parent holding something else stays."""
        with tempfile.TemporaryDirectory() as tmp:
            mods = self.stage(tmp)
            p = mods / "bundled" / "example.core" / "1.0.0" / "manifest.toml"
            p.write_text(MANIFEST.replace('default = "packs"', 'default = "generated/gen"'), encoding="utf-8")
            (mods / "generated" / "gen").mkdir(parents=True)
            (mods / "generated" / "gen" / "a.bin").write_text("x", encoding="utf-8")
            self.assertEqual(mod_user_folders.main(["x", str(mods)]), 0)
            self.assertFalse((mods / "generated").exists())
            self.assertTrue((mods / "bundled").is_dir() and (mods / "art" / "a.png").exists())
            (mods / "generated" / "gen").mkdir(parents=True)
            (mods / "generated" / "keep.txt").write_text("x", encoding="utf-8")
            self.assertEqual(mod_user_folders.main(["x", str(mods)]), 0)
            self.assertFalse((mods / "generated" / "gen").exists())
            self.assertTrue((mods / "generated" / "keep.txt").exists())

    def test_nothing_to_drop_is_fine(self):
        with tempfile.TemporaryDirectory() as tmp:
            mods = self.stage(tmp)
            (mods / "packs" / "dw.test" / "pack.toml").unlink()
            (mods / "packs" / "dw.test").rmdir()
            (mods / "packs").rmdir()
            self.assertEqual(mod_user_folders.main(["x", str(mods)]), 0)

    def test_refuses_the_catalog_itself(self):
        with tempfile.TemporaryDirectory() as tmp:
            mods = self.stage(tmp)
            p = mods / "bundled" / "example.core" / "1.0.0" / "manifest.toml"
            p.write_text(MANIFEST.replace('default = "packs"', 'default = "bundled"'), encoding="utf-8")
            self.assertEqual(mod_user_folders.main(["x", str(mods)]), 1)
            self.assertTrue(p.exists())

    def test_release_stage_mods_drops_a_leftover(self):
        """The real staging path every release packager takes (psx_add_mod_catalog -> stage_mods): an exe dir
        holding a leftover mods/packs/dw.test stages without it, and with its catalog, art and texture packs."""
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "exe"
            self.stage(str(exe))
            (exe / "mods" / "state.toml").write_text("x", encoding="utf-8")
            catalog = Path(tmp) / "psx_mod_catalog_test.txt"
            catalog.write_text("example.core\n", encoding="utf-8")
            stage = Path(tmp) / "stage"
            logged = []
            n = release_stage.stage_mods(str(exe), str(stage), catalog_manifest=str(catalog), log=logged.append)
            self.assertEqual(n, 1)
            self.assertFalse((stage / "mods" / "packs").exists())
            self.assertFalse((stage / "mods" / "state.toml").exists())
            for rel in ("bundled/example.core/1.0.0/manifest.toml", "art/a.png", "texture-packs/t.png"):
                self.assertTrue((stage / "mods" / rel).exists(), rel)
            self.assertIn("excluded the player's folder mods/packs", logged)
            self.assertTrue((exe / "mods" / "packs" / "dw.test" / "pack.toml").exists(), "the build dir is untouched")

    def test_release_stage_mods_refuses_an_unsafe_default(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "exe"
            mods = self.stage(str(exe))
            p = mods / "bundled" / "example.core" / "1.0.0" / "manifest.toml"
            p.write_text(MANIFEST.replace('default = "packs"', 'default = "bundled"'), encoding="utf-8")
            catalog = Path(tmp) / "psx_mod_catalog_test.txt"
            catalog.write_text("example.core\n", encoding="utf-8")
            with self.assertRaises(release_stage.StageError):
                release_stage.stage_mods(str(exe), str(Path(tmp) / "stage"), catalog_manifest=str(catalog),
                                         log=lambda *_: None)

    def test_setup_host_runs_it_on_its_own_copy(self):
        """package_setup_host.sh copies <exe>/mods itself (rsync or cp), not through stage_mods."""
        text = (TOOLS / "package_setup_host.sh").read_text(encoding="utf-8")
        self.assertLess(text.index('copy_runtime_dir "${d}" 1'), text.index('mod_user_folders.py" "${STAGE}/mods"'))

    def test_macos_and_windows_packagers_run_it_after_their_copy(self):
        """package_release_macos.sh and package_release.ps1 copy <build>/mods whole themselves: each runs the helper
        on its staged mods/ after every branch of that copy, and fails closed."""
        mac = (TOOLS / "package_release_macos.sh").read_text(encoding="utf-8")
        call = mac.index('mod_user_folders.py" "$APPDIR/Contents/Resources/mods"')
        for copy in ('stage_data mods "$MODS_SRC"', 'stage_data mods "$BUILD/mods"'):
            self.assertLess(mac.rindex(copy, 0, call), call, copy)
        self.assertLess(mac.index('die "no mod catalog found'), call)   # after the whole if/elif/else
        self.assertIn("|| die \"could not exclude the player's folders", mac[call:call + 200])
        win = (TOOLS / "package_release.ps1").read_text(encoding="utf-8")
        call = win.index('"mod_user_folders.py") $ModsDst')
        self.assertLess(win.index("Copy-Item -Recurse -Force $ModsSrc $ModsDst"), call)
        self.assertIn('if ($LASTEXITCODE -ne 0) { throw "could not exclude', win[call:call + 200])


if __name__ == "__main__":
    unittest.main()
