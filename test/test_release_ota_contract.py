"""Release tags and assets must match the names OTA looks for."""

import os
from pathlib import Path
import subprocess
import tempfile
import textwrap
import unittest


ROOT = Path(__file__).resolve().parents[1]


def workflow_script(step):
    """Return the shell script of a release.yml step."""
    text = (ROOT / ".github/workflows/release.yml").read_text()
    body = text.split(f"      - name: {step}\n", 1)[1].split("\n      - ", 1)[0]
    return textwrap.dedent(body.split("        run: |\n", 1)[1])


def run_step(step, cwd, **env):
    script = workflow_script(step).replace("${{ matrix.device }}", "x3-x4")
    # GitHub runs steps with bash -e.
    return subprocess.run(
        ["bash", "-e", "-c", script], cwd=cwd, env={**os.environ, **env}, capture_output=True, text=True
    )


class ReleaseOtaContractTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name)

    def accepts(self, tag, prerelease="false", version="2.1.1"):
        (self.dir / "platformio.ini").write_text(f"[crosspoint]\nversion = {version}\n")
        result = run_step("Validate release version", self.dir, RELEASE_TAG=tag, PRERELEASE=prerelease)
        if result.returncode != 0:
            # Distinguish a rejected tag from a broken script.
            self.assertIn("::error::", result.stdout, result.stderr)
        return result.returncode == 0

    def test_only_exact_configured_version_is_accepted(self):
        self.assertTrue(self.accepts("2.1.1"))
        for tag in ("v2.1.1", "2.1.0", "2.1", "2.1.1rc", "2.1.1-beta", ""):
            with self.subTest(tag=tag):
                self.assertFalse(self.accepts(tag))

    def test_configured_version_must_be_numeric(self):
        for version in ("v2.1.1", "2.1", "2.1.1.1", "2.1.1-dev", ""):
            with self.subTest(version=version):
                self.assertFalse(self.accepts(version, version=version))

    def test_prerelease_requires_rc_suffix(self):
        self.assertTrue(self.accepts("2.1.1rc", prerelease="true"))
        for tag in ("2.1.1", "v2.1.1rc"):
            with self.subTest(tag=tag):
                self.assertFalse(self.accepts(tag, prerelease="true"))

    def test_asset_is_app_image_named_as_ota_expects(self):
        tag = "2.1.1"
        build = self.dir / ".pio/build/gh_release"
        build.mkdir(parents=True)
        (build / "firmware.bin").write_bytes(b"app image")
        output = self.dir / "output"
        result = run_step(
            "Prepare firmware asset", self.dir, RELEASE_TAG=tag, PIO_ENV="gh_release", GITHUB_OUTPUT=str(output)
        )
        self.assertEqual(result.returncode, 0, result.stderr)

        source = (ROOT / "src/network/OtaUpdater.cpp").read_text()
        self.assertIn('"crosspoint-%s%s.bin", releaseParser.getTagName(), assetSuffix', source)
        self.assertIn('assetSuffix[20] = "-x3-x4"', source)
        expected = "crosspoint-%s%s.bin" % (tag, "-x3-x4")
        self.assertEqual(output.read_text(), f"name={expected}\n")
        self.assertEqual((self.dir / expected).read_bytes(), b"app image")


if __name__ == "__main__":
    unittest.main()
