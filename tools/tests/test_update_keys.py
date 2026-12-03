import pathlib
import subprocess
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
GENERATOR = ROOT / "Telegram/cmake/update_keys_header.cmake"
TELEGRAM_KEYS = ROOT / "Telegram/Resources/update"


class UpdateKeyTests(unittest.TestCase):
    def generate(self, root="", manifest="", signature=""):
        with tempfile.TemporaryDirectory() as work:
            output = pathlib.Path(work) / "update_keys_data.h"
            result = subprocess.run(
                ["cmake", f"-Droot_pem={root}", f"-Dmanifest={manifest}",
                 f"-Dmanifest_sig={signature}", f"-Doutput={output}",
                 "-P", str(GENERATOR)], capture_output=True, text=True)
            return result.returncode, output.read_text() if output.exists() else ""

    def test_unconfigured_build_has_empty_trust_data(self):
        code, header = self.generate()
        self.assertEqual(code, 0)
        self.assertIn("kRootPublicKeyPem", header)
        self.assertNotIn("0x", header)

    def test_upstream_publisher_is_rejected(self):
        for newline in (b"\n", b"\r\n"):
            with self.subTest(newline=newline), tempfile.TemporaryDirectory() as work:
                pem = pathlib.Path(work) / "root.pem"
                pem.write_bytes(newline.join((TELEGRAM_KEYS / "root-public.pem").read_bytes().splitlines()))
                code, header = self.generate(
                    pem, TELEGRAM_KEYS / "manifest.min.json", TELEGRAM_KEYS / "manifest.sig")
                self.assertNotEqual(code, 0)
                self.assertEqual(header, "")

    def test_selected_bundle_embeds_the_signed_bytes_verbatim(self):
        with tempfile.TemporaryDirectory() as work:
            folder = pathlib.Path(work)
            pem = folder / "root.pem"
            manifest = folder / "manifest"
            signature = folder / "signature"
            pem.write_bytes(b"-----BEGIN PUBLIC KEY-----\n"
                            b"MCowBQYDK2VwAyEA11qYAYKxCrfVS/7TyWQHOg7hcvPapiMlrwIaaPcHURo=\n"
                            b"-----END PUBLIC KEY-----\n")
            manifest.write_bytes(b'{}\n')
            signature.write_bytes(bytes((0, 127, 255)))
            code, header = self.generate(pem, manifest, signature)
            self.assertEqual(code, 0)
            for path in (pem, manifest, signature):
                encoded = "".join(f"0x{byte:02x}," for byte in path.read_bytes())
                self.assertIn(encoded, header.replace("\n", ""))

    def test_incomplete_configuration_fails(self):
        code, _ = self.generate(manifest=TELEGRAM_KEYS / "manifest.min.json")
        self.assertNotEqual(code, 0)
