"""Staged mods/: the player's own folders (folder resources with default_root = "mods") never ship."""
from pathlib import Path
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import mod_user_folders  # noqa: E402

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

    def test_both_packagers_run_it_on_the_staged_mods(self):
        for name in ("package_game_release.sh", "package_setup_host.sh"):
            text = (TOOLS / name).read_text(encoding="utf-8")
            self.assertIn('mod_user_folders.py" "${STAGE}/mods"', text, name)


if __name__ == "__main__":
    unittest.main()
