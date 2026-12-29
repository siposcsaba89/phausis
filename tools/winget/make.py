"""Writes the manifest for winget, for installers that are already in the public repository, downloaded into the folder INSTALLERS:

    python tools/winget/make.py VERSION INSTALLERS FOLDER

Check it with "winget validate FOLDER" and try it with "winget install --manifest FOLDER", also with "--location". See docs/release.md."""

import hashlib
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REPOSITORY = "https://github.com/siposcsaba89/phausis-releases"
PAGE = "https://siposcsaba89.github.io/phausis-releases"
IDENTIFIER = "CsabaSipos.PhausisRAW"
SCHEMA = "1.10.0"

version, installers, folder = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
if not re.fullmatch(r"\d+\.\d+\.\d+(-beta\.\d+)?", version):
    sys.exit(f"{version} is neither a beta nor a final version")
script = (ROOT / "release/phausis.iss").read_text("utf-8")
product = re.search(r"^AppId=\{(\{[0-9A-F-]+\})$", script, re.M)[1]


def entry(architecture, ending):
    name = f"Phausis-{version}-{ending}"
    checksum = hashlib.sha256((installers / name).read_bytes()).hexdigest().upper()
    return f"""- Architecture: {architecture}
  InstallerUrl: {REPOSITORY}/releases/download/v{version}/{name}
  InstallerSha256: {checksum}
"""


INSTALLER = f"""
Platform:
- Windows.Desktop
MinimumOSVersion: 10.0.0.0
InstallerType: inno
Scope: user
InstallModes:
- interactive
- silent
- silentWithProgress
InstallerSwitches:
  InstallLocation: /DIR="<INSTALLPATH>"
UpgradeBehavior: install
ProductCode: '{product}_is1'
Installers:
{entry("x64", "setup.exe")}{entry("arm64", "arm64-setup.exe")}"""

ENGLISH = f"""
Publisher: Csaba Sipos
PublisherSupportUrl: {PAGE}/feedback.html
PackageName: Phausis RAW
PackageUrl: {PAGE}/
License: Apache-2.0
LicenseUrl: {REPOSITORY}/blob/main/LICENCE.txt
ShortDescription: RAW photo editor that sorts, develops and exports your photos on the graphics card
Moniker: phausis
Tags:
- photo
- photo-editor
- photography
- raw
ReleaseNotesUrl: {REPOSITORY}/releases/tag/v{version}
"""

HUNGARIAN = f"""
PackageName: Phausis RAW
PackageUrl: {PAGE}/hu.html
License: Apache-2.0
LicenseUrl: {REPOSITORY}/blob/main/LICENCE.hu.txt
ShortDescription: RAW-fotószerkesztő, amely a videokártyán válogatja, dolgozza ki és exportálja a fotóidat
"""


def write(ending, kind, text, language=None):
    head = f"PackageIdentifier: {IDENTIFIER}\nPackageVersion: {version}\n"
    if language:
        head += f"PackageLocale: {language}\n"
    body = head + text.lstrip("\n") + f"ManifestType: {kind}\nManifestVersion: {SCHEMA}\n"
    schema = f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.{kind}.{SCHEMA}.schema.json\n\n"
    (folder / f"{IDENTIFIER}{ending}.yaml").write_bytes((schema + body).encode())


folder.mkdir(parents=True, exist_ok=True)
write("", "version", "DefaultLocale: en-US\n")
write(".installer", "installer", INSTALLER)
write(".locale.en-US", "defaultLocale", ENGLISH, "en-US")
write(".locale.hu-HU", "locale", HUNGARIAN, "hu-HU")
