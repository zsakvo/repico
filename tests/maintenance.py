"""Offline test only. A fake interface handles every IO operation."""
import argparse
import contextlib
import importlib.util
import io
import json
from pathlib import Path
import tempfile
import unittest

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("lumi_maintenance",root/"tools/maintenance.py")
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)
table = (root/"build-lumi/partition_table/partition-table.bin").read_bytes()
bin_path = root/"build-lumi/pico_next_lumi.bin"
image = bin_path.read_bytes()
mac = "12:34:56:78:9a:bc"
port = "/dev/cu.usbmodemMOCK"


class Device:
    CHIP_NAME = "ESP32-S3"
    secure_download_mode = False
    encrypted = False
    protected = False
    size = "16MB"
    short = False
    mismatch = False
    table = table

    def __init__(self):
        self.data = image.ljust(tool.APP_BYTES,b"\x73")
        self.events = []

    def __enter__(self):
        return self

    def __exit__(self,*exc):
        self.events.append("close")

    def get_secure_boot_enabled(self):
        return self.protected

    def get_flash_encryption_enabled(self):
        return self.encrypted

    def detect_chip(self,**kwargs):
        assert kwargs == {"port":port}
        self.events.append("connect")
        return self

    def run_stub(self,esp):
        assert esp is self
        return self

    def attach_flash(self,esp):
        assert esp is self

    def read_mac(self):
        return bytes.fromhex(mac.replace(":",""))

    def detect_flash_size(self,esp):
        return self.size

    def read_flash(self,esp,address,size):
        assert esp is self
        if address == 0x8000:
            assert size==0xC00
            self.events.append("partition")
            return self.table
        assert address==0x1A0000 and address+size<=0x900000
        self.events.append("read")
        if self.short:
            return b""
        if self.mismatch and "write" in self.events:
            return bytes(size)
        return self.data[:size]

    def write_flash(self,esp,targets):
        assert esp is self and self.events==["connect","partition","read"]
        assert len(targets)==1
        address,data=targets[0]
        assert address==0x1A0000 and address+len(data)<=0x900000
        assert (self.backup/"ota_0.bin").read_bytes()==self.data
        meta=json.loads((self.backup/"backup.json").read_bytes())
        assert meta["sha256"]==tool.digest(self.data) and meta["mac"]==mac
        self.events.append("write")
        self.data=data.ljust(tool.APP_BYTES,b"\xff")

    def reset_chip(self,esp,mode):
        assert esp is self and mode=="hard-reset"
        self.events.append("reset")


class Maintenance(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.device = Device()
        self.folder = Path(self.tmp.name)
        self.device.backup = self.folder/"before"
        self.argv = ["update",str(bin_path),"--port",port,"--backup",str(self.device.backup),
                     "--mac",mac,"--sha256",tool.digest(image),"--write"]

    def invoke(self,args):
        with contextlib.redirect_stdout(io.StringIO()):
            tool.run(tool.parse(args),api=self.device)

    def test_round_trip(self):
        initial=self.device.data
        self.invoke(self.argv)
        self.assertEqual(self.device.events,["connect","partition","read","write","read","reset","close"])
        self.assertNotEqual(self.device.data,initial)
        self.device.events=[]
        before=self.device.backup
        self.device.backup=self.folder/"newer"
        self.invoke(["rollback",str(before),"--backup",str(self.device.backup),"--port",port,
                     "--mac",mac,"--sha256",tool.digest(initial),"--write"])
        self.assertEqual(self.device.data,initial)

    def test_read_only(self):
        self.invoke(["inspect",str(bin_path)])
        self.assertFalse(self.device.events)
        self.invoke(["probe","--port",port])
        self.invoke(["backup","--port",port,"--backup",str(self.device.backup)])
        self.assertNotIn("write",self.device.events)
        self.assertEqual((self.device.backup/"ota_0.bin").read_bytes(),self.device.data)
        with self.assertRaises(ValueError):
            self.invoke(self.argv)
        self.assertNotIn("write",self.device.events)

    def test_unsafe(self):
        for field,bad in (("CHIP_NAME","ESP32"),("size","8MB"),("table",bytes(3072)),
                          ("secure_download_mode",True),("encrypted",True),("short",True),("protected",True)):
            with self.subTest(field=field):
                self.device.events=[]
                setattr(self.device,field,bad)
                with self.assertRaises(ValueError):
                    self.invoke(self.argv)
                self.assertNotIn("write",self.device.events)
                delattr(self.device,field)

    def test_explicit(self):
        with contextlib.redirect_stderr(io.StringIO()):
            for end in ([],["--wr"]):
                with self.assertRaises(SystemExit):
                    self.invoke(self.argv[:-1]+end)
        with self.assertRaises(ValueError):
            self.invoke(self.argv[:3]+["socket://example.org"]+self.argv[4:])
        self.assertFalse(self.device.events)
        with self.assertRaises(ValueError):
            self.invoke(self.argv[:7]+["aa:bb:cc:dd:ee:ff"]+self.argv[8:])
        self.assertNotIn("write",self.device.events)

    def test_invalid_image(self):
        for data in (image[:-1], image+b"\0", bytes(tool.APP_BYTES+1), image[:12]+b"\0"+image[13:]):
            path=self.folder/"broken.bin"
            path.write_bytes(data)
            with self.assertRaises(Exception):
                self.invoke(["update",str(path),*self.argv[2:-2],tool.digest(data),"--write"])
            self.assertFalse(self.device.events)
        with self.assertRaises(ValueError):
            self.invoke([*self.argv[:-2],"0"*64,"--write"])

    def test_bad_restore(self):
        self.invoke(["backup","--port",port,"--backup",str(self.device.backup)])
        blob=self.device.backup/"ota_0.bin"
        wrong=blob.read_bytes()[:-1]+b"\x01"
        blob.write_bytes(wrong)
        with self.assertRaises(ValueError):
            self.invoke(["rollback",str(self.device.backup),"--backup",str(self.folder/"newer"),
                         "--port",port,"--mac",mac,"--sha256",tool.digest(wrong),"--write"])
        self.assertNotIn("write",self.device.events)

    def test_bad_verify(self):
        self.device.mismatch=True
        with self.assertRaisesRegex(ValueError,"写后校验失败"):
            self.invoke(self.argv)
        self.assertEqual(self.device.events[-3:],["write","read","close"])


if __name__=="__main__":
    unittest.main()
