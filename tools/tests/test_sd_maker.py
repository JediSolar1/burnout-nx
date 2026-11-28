#!/usr/bin/env python3
"""Tests of tools/sd_maker/sd_maker.py on a small XDVDFS image made here (no game data):
    python tools/tests/test_sd_maker.py
"""
import hashlib
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "sd_maker"))
import sd_maker  # noqa: E402

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"


def fake_xex(title=sd_maker.TITLE_ID, filler=b"code"):
    """A file with a XEX2 header that has only the execution info (title id, version 0.0.0.4)."""
    head = bytearray(0x40)
    head[0:4] = b"XEX2"
    struct.pack_into(">I", head, 0x14, 1)
    struct.pack_into(">II", head, 0x18, 0x00040006, 0x20)
    struct.pack_into(">IIII", head, 0x20, 0x223759FA, 4, 0, title)
    return bytes(head) + filler * 100


def make_image(path, tree):
    """tree: {name: bytes | dict}. Writes an XDVDFS image whose partition starts at offset 0."""
    sectors = {}
    next_sector = [34]

    def alloc(data):
        sector = next_sector[0]
        sectors[sector] = data
        next_sector[0] += max(1, -(-len(data) // SECTOR))
        return sector

    def table(folder):
        rows = []
        for name, value in folder.items():
            if isinstance(value, dict):
                data, attrs = table(value), 0x10
            else:
                data, attrs = value, 0x20
            rows.append((name.encode("latin-1"), alloc(data) if data else 0, len(data), attrs))
        out = bytearray()
        for index, (name, sector, size, attrs) in enumerate(rows):
            entry = struct.pack("<HHIIBB", 0, 0, sector, size, attrs, len(name)) + name
            entry += b"\xff" * (-len(entry) % 4)
            if index + 1 < len(rows):
                struct.pack_into("<H", entry := bytearray(entry), 2, (len(out) + len(entry)) // 4)
            out += entry
        return bytes(out) + b"\xff" * (-len(out) % SECTOR)

    root = table(tree)
    root_sector = alloc(root)
    vd = bytearray(SECTOR)
    vd[0:20] = MAGIC
    struct.pack_into("<II", vd, 0x14, root_sector, len(root))
    vd[0x7EC:0x7EC + 20] = MAGIC
    sectors[32] = bytes(vd)
    with open(path, "wb") as fh:
        for sector, data in sorted(sectors.items()):
            fh.seek(sector * SECTOR)
            fh.write(data)
        fh.truncate(next_sector[0] * SECTOR)


class Quiet(sd_maker.Job):
    def __init__(self):
        self.lines = []
        super().__init__(log=self.lines.append)


class SdMakerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = self.tmp.name
        self.xex = fake_xex()
        self.tree = {"default.xex": self.xex, "data": {"a.bin": b"A" * 5000, "sub": {"b.bin": b"B" * 10}},
                     "$SystemUpdate": {"su.bin": b"S" * 100}, "empty": {}}
        self.image = os.path.join(self.dir, "game.iso")
        make_image(self.image, self.tree)
        self.saved = sd_maker.EXPECTED_XEX_SHA256
        sd_maker.EXPECTED_XEX_SHA256 = hashlib.sha256(self.xex).hexdigest()
        self.nro = os.path.join(self.dir, "build", "renut.nro")
        os.makedirs(os.path.dirname(self.nro))
        with open(self.nro, "wb") as fh:
            fh.write(b"\0" * 16 + b"NRO0" + b"first build")

    def tearDown(self):
        sd_maker.EXPECTED_XEX_SHA256 = self.saved
        self.tmp.cleanup()

    def test_check(self):
        disc = sd_maker.DiscImage(self.image)
        disc.check_xex()
        self.assertEqual(disc.title_id, sd_maker.TITLE_ID)
        self.assertEqual(disc.version, "0.0.0.4")
        self.assertEqual(disc.file_count(), 3)          # the system update is left out

    def test_wrong_executable_is_refused(self):
        sd_maker.EXPECTED_XEX_SHA256 = "0" * 64
        with self.assertRaises(sd_maker.MakerError):
            sd_maker.DiscImage(self.image).check_xex()
        dest = os.path.join(self.dir, "sd")
        with self.assertRaises(sd_maker.MakerError):
            sd_maker.make_sd(self.image, dest, Quiet(), nro_source=self.nro)
        self.assertFalse(os.path.exists(dest))          # nothing written for a wrong disc

    def test_other_title_is_refused(self):
        other = os.path.join(self.dir, "other.iso")
        make_image(other, {"default.xex": fake_xex(title=0x4D5307E8)})
        with self.assertRaisesRegex(sd_maker.MakerError, "4D5307E8"):
            sd_maker.DiscImage(other).check_xex()

    def test_not_a_disc(self):
        bad = os.path.join(self.dir, "bad.iso")
        with open(bad, "wb") as fh:
            fh.write(b"\0" * 300000)
        with self.assertRaises(sd_maker.MakerError):
            sd_maker.DiscImage(bad)

    def test_make_and_make_again(self):
        dest = os.path.join(self.dir, "sd")
        package = sd_maker.make_sd(self.image, dest, Quiet(), nro_source=os.path.dirname(self.nro))
        self.assertEqual(package, os.path.join(dest, "switch", "burnout-nx"))
        root = os.path.join(package, "game_root")
        with open(os.path.join(root, "default.xex"), "rb") as fh:
            self.assertEqual(fh.read(), self.xex)
        with open(os.path.join(root, "data", "sub", "b.bin"), "rb") as fh:
            self.assertEqual(fh.read(), b"B" * 10)
        self.assertTrue(os.path.isdir(os.path.join(root, "empty")))
        self.assertFalse(os.path.exists(os.path.join(root, "$SystemUpdate")))
        self.assertTrue(sd_maker.is_nro(os.path.join(package, "burnout-nx.nro")))
        with open(os.path.join(package, "renut.toml"), encoding="utf-8") as fh:
            self.assertIn("log_file_writer = false", fh.read())
        self.assertTrue(os.path.isfile(os.path.join(package, "sd_maker_info.txt")))

        # Again with another NRO and the player's edited settings: the old NRO becomes a .bak, the settings stay,
        # a damaged game file is copied again and nothing is deleted.
        with open(os.path.join(package, "renut.toml"), "w", encoding="utf-8") as fh:
            fh.write("mine = true\n")
        with open(os.path.join(root, "data", "a.bin"), "wb") as fh:
            fh.write(b"short")
        with open(self.nro, "wb") as fh:
            fh.write(b"\0" * 16 + b"NRO0" + b"second build")
        job = Quiet()
        sd_maker.make_sd(self.image, dest, job, nro_source=self.nro, settings="tester")
        self.assertTrue(os.path.isfile(os.path.join(package, "burnout-nx.old.bak")))
        with open(os.path.join(package, "burnout-nx.nro"), "rb") as fh:
            self.assertTrue(fh.read().endswith(b"second build"))
        with open(os.path.join(package, "renut.toml"), encoding="utf-8") as fh:
            self.assertEqual(fh.read(), "mine = true\n")
        self.assertEqual(os.path.getsize(os.path.join(root, "data", "a.bin")), 5000)
        self.assertTrue(any("1 copied, 2 already there" in line for line in job.lines), job.lines)

        # Replacing the settings keeps the old file as a .bak and writes the tester flag.
        sd_maker.make_sd(self.image, dest, Quiet(), nro_source=self.nro, settings="tester", keep_settings=False)
        self.assertTrue(os.path.isfile(os.path.join(package, "renut.toml.bak")))
        self.assertTrue(os.path.isfile(os.path.join(package, "logs", "rex", "stacks_profile.flag")))

    def test_build_path_leaves_no_pc_index(self):
        # The build itself is replaced: it only does what the PC tools do beside game_root, and hands back an NRO.
        seen = {}

        def fake_build(repo, game_root, job, deko3d_tools=None):
            seen["game_root"] = game_root
            cache = os.path.join(os.path.dirname(game_root), "cache")
            os.makedirs(cache)
            with open(os.path.join(cache, "vfs_index_game_root.bin"), "wb") as fh:
                fh.write(b"pc index")
            return self.nro

        saved, sd_maker.build_nro = sd_maker.build_nro, fake_build
        try:
            package = sd_maker.make_sd(self.image, os.path.join(self.dir, "sd"), Quiet(), build=True)
        finally:
            sd_maker.build_nro = saved
        self.assertTrue(os.path.isfile(os.path.join(seen["game_root"], "default.xex")))   # extracted before the build
        self.assertFalse(os.path.exists(os.path.join(package, "cache")))
        self.assertTrue(sd_maker.is_nro(os.path.join(package, "burnout-nx.nro")))

    def test_not_an_nro(self):
        with open(self.nro, "wb") as fh:
            fh.write(b"not an nro at all, just some text")
        with self.assertRaises(sd_maker.MakerError):
            sd_maker.make_sd(self.image, os.path.join(self.dir, "sd"), Quiet(), nro_source=self.nro)

    def test_cancel(self):
        job = Quiet()
        job.cancel_event.set()
        with self.assertRaises(sd_maker.Cancelled):
            sd_maker.make_sd(self.image, os.path.join(self.dir, "sd"), job, nro_source=self.nro)


if __name__ == "__main__":
    unittest.main()
