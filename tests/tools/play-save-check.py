"""Run play.sh save against disposable files and a local stand-in for ssh."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


def tree(root):
    return {str(p.relative_to(root)): p.read_bytes() for p in root.rglob("*") if p.is_file()}


class SaveTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.device = self.root / "okarina"
        self.live = self.device / "game/save/savedata"
        self.live.mkdir(parents=True)
        (self.device / "game/code.elf").touch()
        (self.live / "save00.bin").write_bytes(b"old\0slot")
        (self.live / "system.dat").write_bytes(b"settings")
        (self.live / "extra").write_bytes(b"other")
        self.before = tree(self.live)
        self.new = self.root / "new"
        self.new.mkdir()
        (self.new / "save01.bin").write_bytes(b"new")
        (self.new / "notes").write_bytes(b"ignored")
        self.out = self.root / "out"
        self.calls = 0

        def stub(name, script):
            path = self.root / name
            path.write_text("#!/bin/sh\nset -eu\n" + script)
            path.chmod(0o755)

        stub("date", 'echo "$STAMP"')
        stub("pgrep", """
if [ "$FAULT" = start ] && [ -f "$FAKE/identified" ]; then echo 123; exit; fi
exit 1
""")
        stub("ssh", """
while [ "$1" = -o ]; do shift 2; done
[ "$1" = fake ]; shift
move() { sed "s:/data/:$FAKE/:g"; }
cmd=$(echo "$*" | move)
case "$cmd" in
  "sh -s"*)
    move >"$FAKE/script"
    case "$FAULT:$cmd" in
      lock-backup:*" backup"|lock-install:*" install "*)
        exec flock "$FAKE/okarina/game/save" sh -c "$cmd" <"$FAKE/script" ;;
    esac
    exec sh -c "$cmd" <"$FAKE/script" ;;
  "mkdir "*|"test "*) ;;
  "cat >"*) if [ "$FAULT" = upload ]; then head -c 100 | sh -c "$cmd"; exit; fi ;;
  "cat "*) case "$FAULT" in
    download) sh -c "$cmd" | head -c 100; exit ;;
    ssh) sh -c "$cmd"; exit 1 ;;
  esac ;;
  *) exit 2 ;;
esac
exec sh -c "$cmd"
""")
        stub("cp", """
case "$FAULT:$1" in
  backup:-r) exit 1 ;;
  corrupt:-r) /bin/cp "$@"; echo bad >"$3/savedata/save00.bin"; exit ;;
  missing:-r) /bin/cp "$@"; rm "$3/savedata/system.dat"; exit ;;
  stage:*/save0?.bin) exit 1 ;;
  short:*/save0?.bin) echo bad >"$2"; exit ;;
esac
exec /bin/cp "$@"
""")
        stub("sync", """
if [ -d "$FAKE/okarina/game/save/savedata.undo" ]; then
  case "$FAULT" in
    kill) kill -KILL "$PPID"; exit 1 ;;
    switch) exit 1 ;;
    published) [ ! -d "$FAKE/okarina/game/save/savedata" ] || exit 1 ;;
  esac
fi
if [ "$FAULT" = final ]; then
  for old in "$FAKE"/okarina/.play-*/old; do [ ! -d "$old" ] || exit 1; done
fi
[ "$FAULT" != sync ]
""")

    def play(self, *args, fault="", dump="", reason=""):
        self.calls += 1
        stamp = f"20261228-{self.calls:06}"
        env = dict(os.environ, PATH=f"{self.root}:{os.environ['PATH']}", FAKE=str(self.root),
                   PLUS="fake", PLAY_OUT=str(self.out), STAMP=stamp, FAULT=fault, DUMP=dump)
        result = subprocess.run(["sh", "tools/linux/play.sh", "save", *args],
                                env=env, capture_output=True, text=True)
        self.assertEqual(result.returncode == 0, not fault, result.stdout + result.stderr)
        self.assertIn(reason, result.stderr)
        self.assertFalse(list(self.device.glob(".play-*")))
        return stamp

    def test_build_selection(self):
        other = self.device / "EUR/save/savedata"
        other.mkdir(parents=True)
        (self.device / "EUR/code.elf").touch()
        (other / "save00.bin").write_bytes(b"EUR")
        before = tree(other)
        self.play("--empty", fault="ambiguous", reason="multiple game folders")
        shelf = self.root / "roms/3ds"
        shelf.mkdir(parents=True)
        (shelf / "USA player's game.cci").touch()
        importer = self.device / "okarina-import"
        importer.write_text("""#!/bin/sh
[ "$1" = id ] || exit 2
if [ "$FAULT" = bad ]; then echo "EUR Europe"; exit 1; fi
if [ "$FAULT" = change ] && [ -f "$FAKE/identified" ]; then echo "EUR Europe"; exit; fi
touch "$FAKE/identified"
case "$2" in *USA*) echo "game USA" ;; *) echo "EUR Europe" ;; esac
""")
        importer.chmod(0o755)
        self.play("--empty", fault="bad", reason="cannot identify")
        self.play(self.new, fault="change", reason="save path differs")
        (self.root / "identified").unlink()
        self.play("--empty", fault="start", reason="a game is running")
        (shelf / "EUR.3ds").touch()
        self.play("--empty", fault="ambiguous", reason="multiple dumps")
        self.assertEqual(tree(self.live), self.before)
        self.assertEqual(tree(other), before)
        self.play("--empty", dump="/data/roms/3ds/USA player's game.cci")
        self.assertEqual(tree(self.live), {"extra": b"other"})
        self.assertEqual(tree(other), before)

    def test_backup(self):
        for fault in ("backup", "corrupt", "missing", "sync", "download", "ssh"):
            with self.subTest(fault=fault):
                stamp = self.play("--empty", fault=fault)
                self.assertEqual(tree(self.live), self.before)
                self.assertFalse((self.device / "save-backups" / stamp).exists())
                self.assertFalse((self.out / "saves" / stamp).exists())

    def test_locked_save(self):
        for fault in ("lock-backup", "lock-install"):
            with self.subTest(fault=fault):
                stamp = self.play("--empty", fault=fault)
                self.assertEqual(tree(self.live), self.before)
                self.assertEqual((self.out / "saves" / stamp).exists(), fault == "lock-install")
                self.assertFalse((self.device / "save-backups" / stamp).exists())

    def test_round_trip(self):
        stamp = self.play("--empty")
        self.assertEqual(tree(self.live), {"extra": b"other"})
        for base in (self.device / "save-backups", self.out / "saves"):
            self.assertEqual(tree(base / stamp / "savedata"), self.before)
        empty = self.play(self.new)
        self.assertEqual(tree(self.live), {"save01.bin": b"new", "extra": b"other"})
        self.play("--restore", stamp)
        self.assertEqual(tree(self.live), self.before)
        self.play("--restore", empty)
        self.assertEqual(tree(self.live), {"extra": b"other"})

    def test_install_failure(self):
        stamp = self.play(self.new)
        for args in [(self.new,), ("--restore", stamp)]:
            for fault in ("stage", "short", "switch", "published", "final", "kill"):
                with self.subTest(args=args, fault=fault):
                    before = tree(self.live)
                    self.play(*args, fault=fault)
                    undo = self.live.with_name("savedata.undo")
                    if fault == "kill":
                        # ipc_fs.cpp recovers this name before opening savedata.
                        stage = self.live.with_name("savedata.undo.tmp")
                        for path in stage.iterdir():
                            path.unlink()
                        stage.rmdir()
                        undo.rename(self.live)
                    self.assertEqual(tree(self.live), before)
                    self.assertFalse(undo.exists())
        before = tree(self.live)
        self.play(self.new, fault="upload")
        self.assertEqual(tree(self.live), before)


if __name__ == "__main__":
    unittest.main()
