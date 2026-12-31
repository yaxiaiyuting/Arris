"""Check the Arris iOS source and decoded QR targets against a pre-signing IPA."""
import argparse
import hashlib
import json
from pathlib import Path
import plistlib
import re
import subprocess
from urllib.parse import parse_qs, urlsplit
import zipfile


SOURCE = "https://raw.githubusercontent.com/yaxiaiyuting/Arris/master/docs/ios/source.json"
REPO = "https://github.com/yaxiaiyuting/Arris"


def check(condition, field):
    if not condition:
        raise SystemExit("Mismatch: " + field)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ipa", type=Path, help="Original IPA, before personal signing")
    parser.add_argument("--directory", type=Path,
                        default=Path(__file__).resolve().parents[1] / "docs/ios")
    args = parser.parse_args()
    folder = args.directory
    data = json.loads((folder / "source.json").read_text(encoding="utf-8"))
    check(data["sourceURL"] == SOURCE, "sourceURL")
    app, = data["apps"]
    current = app["versions"][0]
    url = current["downloadURL"]
    pattern = re.escape(REPO) + r"/releases/download/(apple-v\d+\.\d+\.\d+(?:-preview\.\d+)?)/([\w.-]+\.ipa)"
    match = re.fullmatch(pattern, url)
    check(match and match[2] == args.ipa.name, "Apple tag and IPA name")
    check(data["website"] == REPO + "/releases/tag/" + match[1], "release page")
    check(current["size"] == args.ipa.stat().st_size, "IPA size")
    check(hashlib.sha256(args.ipa.read_bytes()).hexdigest() == current["sha256"], "IPA SHA-256")
    check(app["bundleIdentifier"] == "net.de5.arris.mobile", "Arris identifier")
    for field in ("downloadURL", "version", "size"):
        check(app[field] == current[field], "legacy " + field)
    check(app["versionDate"] == current["date"], "legacy versionDate")
    check(len({(v["version"], v["buildVersion"]) for v in app["versions"]}) == len(app["versions"]),
          "duplicate versions")
    with zipfile.ZipFile(args.ipa) as archive:
        check(archive.testzip() is None, "IPA CRC")
        info = plistlib.loads(archive.read("Payload/Arris.app/Info.plist"))
        check(info["CFBundleIdentifier"] == app["bundleIdentifier"], "bundleIdentifier")
        check(info["CFBundleSupportedPlatforms"] == ["iPhoneOS"], "platform")
        for field, key in (("version", "CFBundleShortVersionString"), ("minOSVersion", "MinimumOSVersion"),
                           ("buildVersion", "CFBundleVersion"), ("buildNumber", "CFBundleVersion")):
            check(current[field] == info[key], field)
        # Prompt text and extensions require an updated permissions declaration.
        check(not any(key.endswith("UsageDescription") for key in info), "review privacy permissions")
        check(not any(name.endswith(".mobileprovision") or ".appex/" in name for name in archive.namelist()),
              "review profiles and extensions")
    for client in ("livecontainer", "sidestore"):
        for suffix, action, target in (("", "install", url), ("-source", "source", SOURCE)):
            png = folder / (client + suffix + ".png")
            raw = subprocess.check_output(["zbarimg", "--quiet", "--raw", png], text=True).strip()
            check("\n" not in raw, png.name)
            parts = urlsplit(raw)
            check((parts.scheme, parts.netloc, parts.path, parts.fragment) == (client, action, "", "")
                  and parse_qs(parts.query, strict_parsing=True, keep_blank_values=True) == {"url": [target]},
                  png.name)
    print("IPA, source metadata and four QR codes match:", match[1])


if __name__ == "__main__":
    main()
