"""Offline release channel checks. Never contact GitHub."""
import sys
import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import release


class Channels(unittest.TestCase):
    def test_numeric_version_order_and_carry(self):
        self.assertEqual(release.next_version([]), "0.1.3")
        self.assertEqual(release.next_version(["v0.1.9", "v0.1.10", "bad", "aa/v2.0.0"]), "0.1.11")
        self.assertEqual(release.next_version(["v0.9.999"]), "0.10.0")

    def test_promotion_requires_exact_tested_files(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(release,"ROOT",Path(tmp)):
            folder=Path(tmp)/"dist/v0.1.3"
            folder.mkdir(parents=True)
            for name in release.ASSETS:
                (folder/name).write_bytes(name.encode())
            def download(tag, dest):
                for name in release.ASSETS:
                    (Path(dest)/name).write_bytes(name.encode())
            with patch.object(release,"download_release",download), patch.object(release,"cli") as cli:
                cli.return_value='{"isDraft":false,"isPrerelease":true,"tagName":"v0.1.3"}'
                release.promote("0.1.3", True)
                self.assertEqual(cli.call_count,1)
                release.promote("0.1.3",False)
                cli.assert_called_with("release","edit","v0.1.3","--repo",release.REPO,"--prerelease=false","--latest")
                (folder/"components.zip").write_bytes(b"other")
                with self.assertRaises(SystemExit):
                    release.promote("0.1.3",False)
                self.assertEqual(cli.call_args.args[1],"view")
                cli.return_value='{"isDraft":true,"isPrerelease":false,"tagName":"v0.1.3"}'
                with self.assertRaises(SystemExit):
                    release.promote("0.1.3",False)


if __name__=="__main__":
    unittest.main()
