#!/usr/bin/env python3
"""Check Arris thin Apple ad-hoc previews offline, before personal signing.

This checks the SHA-256 CodeDirectory and nested file seals. It does not
evaluate a certificate chain, Gatekeeper, a provisioning profile or device
policy. Run codesign and launch on Apple hardware separately.
"""
import argparse
import hashlib
import json
from pathlib import Path
import plistlib
import struct


def check(condition, message):
    if not condition:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).digest()


def cstring(data, offset):
    return data[offset:data.index(b"\0", offset)].decode("utf-8")


def signature(data, start, size, info, resources):
    magic, length, count = struct.unpack_from(">3I", data, start)
    check(magic == 0xFADE0CC0 and length <= size and start + size == len(data), "signature range")
    slots = {}
    for i in range(count):
        kind, off = struct.unpack_from(">2I", data, start + 12 + i * 8)
        pos = start + off
        _, n = struct.unpack_from(">2I", data, pos)
        check(kind not in slots and n >= 8 and off + n <= length, "signature sub-blob")
        slots[kind] = data[pos:pos+n]
    check(0 in slots and set(slots) <= {0, 2, 0x10000}, "unexpected signature slots or entitlements")
    if 0x10000 in slots:
        check(slots[0x10000] == struct.pack(">II", 0xFADE0B01, 8), "unexpected CMS identity")
    cd = slots[0]
    magic, n, ver, flags, offset, ident, special, pages, limit, width, algo, _, shift = (
        struct.unpack_from(">9I4B", cd))
    check(magic == 0xFADE0C02 and flags & 2 and algo == 2 and width == 32, "expected SHA-256 ad hoc")
    if ver >= 0x20200:
        check(struct.unpack_from(">I", cd, 48)[0] == 0, "unexpected team identifier")
    check(limit == start and 12 <= shift <= 16, "invalid signature extent")
    page = 1 << shift
    check(pages == (limit + page - 1) // page and offset + pages * width <= n, "page count")
    for i in range(pages):
        chunk = data[i * page:min((i + 1) * page, limit)]
        check(digest(chunk) == cd[offset+i*width:offset+(i+1)*width], f"code page {i}")
    known = {1: info, 2: slots.get(2), 3: resources}
    for k, payload in known.items():
        if payload is None:
            continue
        check(k <= special and digest(payload) == cd[offset-k*width:offset-(k-1)*width],
              f"missing or incorrect signature slot {k}")
    if info:
        check(cstring(cd, ident) == plistlib.loads(info)["CFBundleIdentifier"], "bundle identifier mismatch")
    return digest(cd)[:20], pages


CPUS = {"arm64": (0x0100000C, 0), "x86_64": (0x01000007, 3)}


def binary(path, base, platform, minimum, arch, report, info=None, resources=None, main=False):
    data = path.read_bytes()
    magic, cpu, subtype, kind, ncmds, sizeofcmds, flags, _ = struct.unpack_from("<8I", data)
    # Mach machine.h stores capability flags above the 24-bit subtype.
    # lld sets CPU_SUBTYPE_LIB64 on Intel executables, Qt's dylibs omit it.
    caps = subtype & 0xff000000
    check(caps == 0 or (arch == "x86_64" and caps == 0x80000000), f"CPU flags in {path}")
    check(magic == 0xFEEDFACF and (cpu, subtype & 0xffffff) == CPUS[arch], f"expected {arch} in {path}")
    check((kind == 2 and flags & 0x200000) if main else kind in (6, 8), f"Mach-O type in {path}")
    check(flags & 1 and flags & 0x80, f"unresolved or flat namespace in {path}")
    pos = 32
    build = entry = signed = None
    deps, rpaths = [], []
    for _ in range(ncmds):
        cmd, n = struct.unpack_from("<II", data, pos)
        check(n >= 8 and pos + n <= 32 + sizeofcmds, "invalid load command")
        if cmd == 0x32:
            build = struct.unpack_from("<III", data, pos + 8)
        elif cmd == 0x80000028:
            entry, = struct.unpack_from("<Q", data, pos + 8)
        elif cmd == 0x1D:
            signed = struct.unpack_from("<2I", data, pos + 8)
        elif cmd in (0x21, 0x2C):
            check(struct.unpack_from("<I", data, pos + 16)[0] == 0, "encrypted executable")
        elif cmd in (0xC, 0x80000018, 0x8000001F, 0x80000023, 0x8000001C):
            ref = cstring(data[pos:pos+n], struct.unpack_from("<I", data, pos + 8)[0])
            if cmd == 0x8000001C:
                check(ref.startswith(("@loader_path/", "@executable_path/")), f"unbundled rpath {ref}")
                rpaths.append(ref)
            else:
                deps.append(ref)
                if ref.startswith(("/System/Library/Frameworks/", "/usr/lib/")):
                    pass
                else:
                    check(platform == 1 and ref.startswith("@rpath/"), f"external dependency {ref}")
                    library = (base / "Frameworks" / ref[7:]).resolve(strict=True)
                    check(library.is_relative_to(base) and library.is_file(), f"missing {ref}")
        pos += n
    check(build and build[0] == platform and build[1] <= minimum, f"incorrect target {build} for {path}")
    check(signed and pos == 32 + sizeofcmds, "missing code signature")
    if main:
        check(entry and entry < signed[0] and build[1] == minimum, "entry point or deployment target")
        for framework in ("AVFoundation", "MediaPlayer", "CoreMedia"):
            check(any(f"/{framework}.framework/" in dep for dep in deps), f"missing {framework}")
        if platform == 1:
            check("@executable_path/../Frameworks" in rpaths, "missing Qt search path")
        else:
            for framework in ("UIKit", "Security", "Network", "AVFAudio"):
                check(any(f"/{framework}.framework/" in dep for dep in deps), f"missing {framework}")
            for symbol in (b"AVAudioSessionCategoryPlayback", b"setActive:error:", b"UIApplicationMain"):
                check(symbol in data, "missing iOS playback or entry point")
    cdhash, pages = signature(data, *signed, info, resources)
    report[str(path.relative_to(base))] = {
        "arch": arch, "minos": f"{build[1] >> 16}.{(build[1] >> 8) & 255}.{build[1] & 255}",
        "pages": pages, "cdhash": cdhash.hex(), "dependencies": sorted(deps), "rpaths": rpaths,
    }
    return cdhash, pages


def verify(app, arch="arm64", report=None):
    app = app.resolve(strict=True)
    mac = (app / "Contents").is_dir()
    base = app / "Contents" if mac else app
    raw_info = (base / "Info.plist").read_bytes()
    info = plistlib.loads(raw_info)
    check(info["CFBundlePackageType"] == "APPL" and info["CFBundleExecutable"] == "Arris", "bundle type")
    check(info["CFBundleShortVersionString"] == "1.0.1", "release version")
    check(not list(app.rglob("*.mobileprovision")) and not list(app.rglob("*.p12")), "identity in preview")
    check("NSAppTransportSecurity" not in info, "unexpected ATS custom policy")
    platform = 1 if mac else 2
    check(arch in CPUS and (mac or arch == "arm64"), "iOS device must be arm64")
    version = info["LSMinimumSystemVersion" if mac else "MinimumOSVersion"]
    major, minor, patch = (list(map(int, version.split("."))) + [0, 0])[:3]
    minimum = (major << 16) | (minor << 8) | patch
    check(version == ("14.4" if mac else "18.0"), "unexpected preview deployment target")
    check(info["CFBundleIdentifier"] == ("net.de5.arris.desktop" if mac else "net.de5.arris.mobile"),
          "unexpected application identifier")
    if not mac:
        check(info.get("UIBackgroundModes") == ["audio"], "audio background mode")
        check(info.get("CFBundleSupportedPlatforms") == ["iPhoneOS"], "iOS device build required")
        check(info.get("UIRequiredDeviceCapabilities") == ["arm64"], "iOS arm64 capability")
    for p in base.rglob("*"):
        if p.is_symlink():
            check(mac and p.resolve(strict=True).is_relative_to(base), f"invalid symlink {p}")
    checked = set()
    report = {} if report is None else report
    pages = 0
    binaries = 0

    def inspect(path, **options):
        nonlocal pages, binaries
        check(path.is_file() and path.stat().st_mode & 0o111, f"not executable: {path}")
        cdhash, n = binary(path, base, platform, minimum, arch, report, **options)
        checked.add(path)
        pages += n
        binaries += 1
        return cdhash

    def bundle(root, executable, info_path, main):
        info_data = info_path.read_bytes()
        seal = root / "_CodeSignature/CodeResources"
        resources = seal.read_bytes()
        checked.update([seal, info_path])
        for name, record in plistlib.loads(resources)["files2"].items():
            target = root / name
            check(target.resolve(strict=True).is_relative_to(root), f"seal path {name}")
            if "hash2" in record:
                check(digest(target.read_bytes()) == record["hash2"], f"file hash for {name}")
                checked.add(target)
            elif "cdhash" in record:
                if target.suffix == ".framework":
                    fw = target / "Versions/A"
                    result = bundle(fw, fw / target.stem, fw / "Resources/Info.plist", False)
                else:
                    result = inspect(target)
                check(result == record["cdhash"], f"nested signature {name}")
            else:
                raise ValueError(f"unsupported seal {name}")
        return inspect(executable, info=info_data, resources=resources, main=main)

    main = base / ("MacOS/Arris" if mac else "Arris")
    cdhash = bundle(base, main, base / "Info.plist", True)
    if mac:
        checked.add(base / "PkgInfo")
        for item in ("platforms/libqcocoa.dylib", "tls/libqsecuretransportbackend.dylib"):
            check(base / "PlugIns" / item in checked, f"missing Qt plugin {item}")
    extra = [str(p.relative_to(base)) for p in base.rglob("*") if p.is_file()
             and not p.is_symlink() and p not in checked]
    check(not extra, f"unsealed files {extra}")
    check(binaries == (18 if mac else 1), "unexpected number of embedded binaries")
    return {"platform": "macOS" if mac else "iOS", "minimum": version, "arch": arch,
            "code_directories": binaries, "pages": pages, "cdhash": cdhash.hex(),
            "signature": "ad hoc", "entitlements": [], "verified_files": len(checked)}


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("app", type=Path)
    cli.add_argument("--arch", choices=CPUS, default="arm64")
    cli.add_argument("--report", type=Path)
    args = cli.parse_args()
    binaries = {}
    result = verify(args.app, args.arch, binaries)
    if args.report:
        args.report.write_text(json.dumps({"result": result, "binaries": binaries},
                                          indent=2, sort_keys=True) + "\n")
    print(result)
