"""Linux host checks without a physical PCI device."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from supervisor import radio


class SupervisorTest(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)

    def test_radio(self):
        p = self.root/"0000:05:00.0"
        p.mkdir()
        for name,value in {"class":"0x028000","device":"0x1234","vendor":"0xabcd"}.items():
            (p/name).write_text(value)
        self.assertIn("blocked",radio(p))
        group = self.root/"groups"/"7"
        members = group/"devices"
        members.mkdir(parents=True)
        (p/"iommu_group").symlink_to(group)
        (members/p.name).symlink_to(p)
        (p/"reset_method").write_text("bus flr")
        self.assertIn("blocked",radio(p))
        (p/"reset_method").write_text("flr bus")
        self.assertIn("blocked",radio(p))
        driver = self.root/"vfio-pci"
        driver.mkdir()
        (p/"driver").symlink_to(driver)
        (self.root/"7").symlink_to("/dev/null")
        self.assertEqual(radio(p,self.root)["group"],"7")
        (members/"0000:05:00.1").touch()
        self.assertIn("blocked",radio(p,self.root))
        (p/"class").write_text("0x010802")
        with self.assertRaises(ValueError):
            radio(p,self.root)

    def test_digest_and_fresh_output(self):
        image = self.root/"sample.iso"
        image.write_bytes(b"fixture")
        out = self.root/"run"
        command = [sys.executable,str(Path(__file__).with_name("supervisor.py"))]
        args = command+["test",str(image),"--sha256","0"*64,"--out",str(out)]
        result = subprocess.run(args,capture_output=True)
        self.assertEqual(result.returncode,1)
        status = json.loads(subprocess.check_output(command+["status",str(out)]))
        self.assertEqual(status["error"],"ISO digest mismatch")
        self.assertEqual(list(out.iterdir()),[out/"status.json"])
        self.assertNotEqual(subprocess.run(args,capture_output=True).returncode,0)
        self.assertEqual(image.read_bytes(),b"fixture")


if __name__=="__main__":
    unittest.main()
