"""Build a Windows x64 ZIP and optional per-user installer from the selected SDK."""

import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

import pefile


# Qt loads these at runtime. Use Windows network information and certificate
# providers, including the OpenSSL backend for builds which select it.
PLUGINS = (
    "platforms/qwindows.dll", "platforms/qoffscreen.dll",
    "iconengines/qsvgicon.dll", "styles/qmodernwindowsstyle.dll",
    "imageformats/qgif.dll", "imageformats/qico.dll", "imageformats/qjpeg.dll",
    "imageformats/qsvg.dll", "imageformats/qwebp.dll",
    "networkinformation/qnetworklistmanager.dll",
    "tls/qschannelbackend.dll", "tls/qopensslbackend.dll",
)
# An explicit list also lets a Linux cross build detect broken DLL sets, with
# no dependency on the build machine's PATH, System32 or Wine installation.
SYSTEM_DLLS = set("""
advapi32 authz avicap32 avrt bcrypt bcryptprimitives cfgmgr32 comctl32 comdlg32
crypt32 cryptbase d3d11 d3d12 d3d9 d3dcompiler_47 dbghelp dcomp dnsapi dwmapi
dwrite dxgi gdi32 gdiplus imm32 iphlpapi kernel32 kernelbase mpr mscms msimg32
msvcrt ncrypt netapi32 normaliz ntdll ole32 oleaut32 opengl32 powrprof propsys
psapi rpcrt4 secur32 setupapi shcore shell32 shlwapi user32 userenv usp10
ucrtbase uxtheme version winhttp wininet winmm winspool wintrust wldap32 ws2_32
wsock32 wtsapi32 xmllite
""".split())


def imports(path):
    with pefile.PE(str(path), fast_load=True) as binary:
        if binary.FILE_HEADER.Machine != pefile.MACHINE_TYPE["IMAGE_FILE_MACHINE_AMD64"]:
            raise ValueError(f"Expected an x64 binary in {path}")
        binary.parse_data_directories(
            directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"],
                         pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT"]],
            import_dllnames_only=True,
        )
        for table in ("DIRECTORY_ENTRY_IMPORT", "DIRECTORY_ENTRY_DELAY_IMPORT"):
            for entry in getattr(binary, table, []):
                yield entry.dll.decode("ascii").lower()


def runtime_files(prefix, exe, *, legacy=False):
    binaries = prefix / "bin"
    qt = prefix if legacy else prefix / "share/qt6"
    available = {p.name.lower(): p for p in binaries.glob("*.dll")}
    files = {Path("ffmpeg.exe"): binaries / "ffmpeg.exe"}
    for plugin in PLUGINS:
        files[Path("plugins") / plugin] = qt / "plugins" / plugin
    ssl = list(binaries.glob("libssl-*-x64.dll"))
    if len(ssl) != 1:
        raise ValueError(f"Expected one matching OpenSSL DLL in {binaries}, found {ssl}")
    files[Path(ssl[0].name)] = ssl[0]
    pending = [exe, *files.values()]
    while pending:
        binary = pending.pop()
        for name in imports(binary):
            if name.startswith(("api-ms-", "ext-ms-")) or Path(name).stem in SYSTEM_DLLS:
                continue
            dependency = available.get(name)
            if dependency is None:
                raise FileNotFoundError(f"{binary.name} needs {name} in {binaries}")
            dest = Path(dependency.name)
            if dest not in files:
                files[dest] = dependency
                pending.append(dependency)
    files[Path("translations/qtbase_zh_CN.qm")] = qt / "translations/qtbase_zh_CN.qm"
    return files


def copy_notices(prefix, sources, licenses):
    # Only copy notices associated with the installed runtime packages. Some
    # MSYS2 packages reference a common license instead of shipping another copy.
    metadata = prefix.parent / "var/lib/pacman/local"
    if not metadata.is_dir():
        raise FileNotFoundError(f"Missing MSYS2 package database {metadata}")
    remaining = {p.relative_to(prefix.parent).as_posix() for p in sources}
    inventory = []
    for listing in sorted(metadata.glob("*/files")):
        entries = listing.read_text(encoding="utf-8").splitlines()
        owned = remaining.intersection(entries)
        includes_winrt = f"{prefix.name}/include/winrt/Windows.Media.h" in entries
        if not owned and not includes_winrt:
            continue
        remaining.difference_update(owned)
        desc = listing.with_name("desc").read_text(encoding="utf-8")
        fields = {}
        for part in desc.strip().split("\n\n"):
            if lines := part.strip().splitlines():
                fields[lines[0]] = ", ".join(lines[1:])
        inventory.append("  ".join(fields.get(key, "") for key in
                                   ("%NAME%", "%VERSION%", "%LICENSE%", "%URL%")))
        license_root = f"{prefix.name}/share/licenses/"
        for entry in entries:
            if entry.startswith(license_root) and not entry.endswith("/"):
                target = licenses / entry.removeprefix(license_root)
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(prefix.parent / entry, target)
    if remaining:
        raise ValueError(f"Untracked MSYS2 runtime files: {sorted(remaining)}")
    (licenses / "MSYS2.txt").write_text("\n".join(inventory) + "\n", encoding="utf-8")


def make_installer(stage, build):
    work = stage.parent
    # Use this exact file list for removal. Never recursively remove the install
    # directory, where a user might also keep audio or other personal files.
    commands = []
    for entry in sorted(stage.rglob("*"), reverse=True):
        action = "RMDir" if entry.is_dir() else "Delete"
        relative = entry.relative_to(stage).as_posix().replace("/", "\\").replace("$", "$$")
        commands.append(f'{action} "$INSTDIR\\{relative}"')
    (work / "uninstall-files.nsh").write_text("\n".join(commands) + "\n", encoding="utf-8-sig")
    shutil.copyfile(Path(__file__).resolve().parents[2] / "resources/windows/arris.ico",
                    work / "arris.ico")
    script = (build / "installer.nsi").read_text(encoding="utf-8")
    (work / "installer.nsi").write_text(script, encoding="utf-8-sig")
    subprocess.run(["makensis", "installer.nsi"], cwd=work, check=True)
    return work / "Arris-Setup-x64.exe"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prefix", type=Path, default=Path(sys.executable).parent.parent)
    parser.add_argument("--build", type=Path, default=Path("build/windows"))
    parser.add_argument("--installer", action="store_true", help="Also build an NSIS installer")
    parser.add_argument("--win7-system", type=Path, action="append", default=[],
                        help="Check Legacy imports against an extracted Win7 SP1 x64 System32")
    args = parser.parse_args()
    build = args.build.resolve(strict=True)
    prefix = args.prefix.resolve(strict=True)
    name = (build / "windows-package.txt").read_text(encoding="ascii").strip()
    if name not in {"Arris-Windows-x64", "Arris-Legacy-Win7-x64"}:
        parser.error(f"Unexpected Windows package name: {name!r}")
    legacy = name == "Arris-Legacy-Win7-x64"
    if args.win7_system and not legacy:
        parser.error("--win7-system requires a build with ARRIS_LEGACY_WIN7=ON")
    with tempfile.TemporaryDirectory(dir=build) as tmp:
        stage = Path(tmp) / name
        subprocess.run(["cmake", "--install", str(build), "--config", "Release",
                        "--prefix", str(stage)], check=True)
        exe = stage / "arris-desktop.exe"
        files = runtime_files(prefix, exe, legacy=legacy)
        for relative, source in files.items():
            (stage / relative).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, stage / relative)
        (stage / "qt.conf").write_text(
            "[Paths]\nPrefix=.\nPlugins=plugins\nTranslations=translations\n", encoding="ascii")
        packaging = Path(__file__).resolve().parent
        if legacy:
            from legacy.verify import verify, verify_installer
            notices = prefix / "share/licenses/arris-legacy"
            if not (notices / "Components.txt").is_file():
                raise FileNotFoundError(f"Missing Legacy component notices in {notices}")
            shutil.copytree(notices, stage / "licenses", dirs_exist_ok=True)
            verify(stage, args.win7_system)
            packaging /= "legacy"
        else:
            notice_sources = list(files.values())
            if args.installer:
                notice_sources.append(prefix / "bin/makensis.exe")
            copy_notices(prefix, notice_sources, stage / "licenses")
        shutil.copyfile(packaging / "Readme.txt", stage / "Readme.txt")
        archive = Path(tmp) / f"{name}.zip"
        with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED) as package:
            for path in sorted(stage.rglob("*")):
                if path.is_file():
                    package.write(path, path.relative_to(stage.parent))
        with zipfile.ZipFile(archive) as package:
            bad = package.testzip()
            if bad:
                raise ValueError(f"CRC failed for {bad}")
        if args.installer:
            installer = make_installer(stage, build)
            if legacy:
                verify_installer(installer, args.win7_system)
                installer = installer.rename(installer.with_name("Arris-Legacy-Win7-Setup-x64.exe"))
            installer.replace(build / installer.name)
            print(f"Created {build / installer.name}")
        archive.replace(build / archive.name)
        print(f"Packaged {len(files)} runtime files in {build / archive.name}")


if __name__ == "__main__":
    main()
