"""Check AMD64 payloads and normal/delay imports without running any target code."""

import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

import pefile


# The Windows 7 SP1 WinPE image lacks these desktop libraries. Only allow the
# individual documented entry points (see README), never the entire library.
DESKTOP_EXPORTS = {
    "avrt.dll": {b"AvRevertMmThreadCharacteristics", b"AvSetMmThreadCharacteristicsW"},
    "d3d9.dll": {b"Direct3DCreate9"},
    "d3d11.dll": {b"D3D11CreateDevice"},
    "dwrite.dll": {b"DWriteCreateFactory"},
}
SYSTEM = set("""
advapi32 authz avrt bcrypt comctl32 comdlg32 crypt32 d3d11 d3d9 dnsapi dwmapi
dwrite gdi32 imm32 iphlpapi kernel32 mpr msvcrt ncrypt netapi32 ntdll ole32
oleaut32 secur32 setupapi shell32 shlwapi user32 userenv uxtheme version
winhttp winmm winspool ws2_32 wtsapi32
""".split())
AMD64 = pefile.MACHINE_TYPE["IMAGE_FILE_MACHINE_AMD64"]


def read_directory(pe, *names):
    pe.parse_data_directories(directories=[
        pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_" + key] for key in names
    ])


def exports(path):
    # Qt 6.8 Widgets exports more than pefile's default 8192 named symbols.
    with pefile.PE(str(path), fast_load=True, max_symbol_exports=65536) as pe:
        if pe.FILE_HEADER.Machine != AMD64:
            raise ValueError(f"Expected AMD64 in {path}")
        read_directory(pe, "EXPORT")
        symbols = pe.DIRECTORY_ENTRY_EXPORT.symbols
        return {s.ordinal for s in symbols} | {s.name for s in symbols if s.name}


def system_files(roots):
    system = {f.name.lower(): f for root in roots for f in root.iterdir()
              if f.suffix.lower() in {".dll", ".drv"} and f.is_file()}
    if roots:
        with pefile.PE(str(system["kernel32.dll"]), fast_load=True) as pe:
            read_directory(pe, "RESOURCE")
            info = pe.VS_FIXEDFILEINFO[0]
            if (info.FileVersionMS, info.FileVersionLS >> 16) != (0x60001, 7601):
                raise ValueError("Expected kernel32.dll from Windows 7 SP1 (6.1.7601)")
    return system


def verify(payload, roots):
    system = system_files(roots)
    files = ([f for f in payload.rglob("*") if f.suffix.lower() in {".exe", ".dll"}]
             if payload.is_dir() else [payload])
    if not files:
        raise ValueError(f"No Windows binaries in {payload}")
    runtime = {f.name.lower(): f for f in files if f.parent == payload}
    checked = {}
    count = 0
    for path in files:
        with pefile.PE(str(path), fast_load=True) as pe:
            header = pe.OPTIONAL_HEADER
            if (pe.FILE_HEADER.Machine != AMD64 or
                    (header.MajorSubsystemVersion, header.MinorSubsystemVersion) > (6, 1) or
                    (header.MajorOperatingSystemVersion, header.MinorOperatingSystemVersion) > (6, 1)):
                raise ValueError(f"{path.name} does not target Windows 7 x64")
            read_directory(pe, "IMPORT", "DELAY_IMPORT")
            for table in ("DIRECTORY_ENTRY_IMPORT", "DIRECTORY_ENTRY_DELAY_IMPORT"):
                for entry in getattr(pe, table, []):
                    name = entry.dll.decode("ascii").lower()
                    if name not in checked:
                        if name in runtime:
                            checked[name] = exports(runtime[name])
                        elif Path(name).stem not in SYSTEM:
                            raise ValueError(f"{path.name} needs unsupported library {name}")
                        elif name in system:
                            checked[name] = exports(system[name])
                        elif name in DESKTOP_EXPORTS:
                            checked[name] = DESKTOP_EXPORTS[name]
                        elif roots:
                            raise ValueError(f"Missing Win7 reference for {name}")
                        else:
                            continue
                    for symbol in entry.imports:
                        key = symbol.name or symbol.ordinal
                        if key not in checked[name]:
                            raise ValueError(f"{path.name} needs unavailable {name}!{key!r}")
                        count += 1
    scope = "Win7 SP1 and bundled" if roots else "bundled and selected desktop"
    print(f"Legacy check passed for {len(files)} binaries, {count} {scope} imports")


def verify_installer(installer, roots):
    verify(installer, roots)
    # The NSIS stub loads these only at runtime. A Win7-compatible stub can
    # still contain a System.dll built against the Universal CRT.
    sevenzip = shutil.which("7z") or shutil.which("7zz")
    if not sevenzip:
        raise FileNotFoundError("Install 7z or 7zz to check the Legacy installer plug-ins")
    with tempfile.TemporaryDirectory() as work:
        subprocess.run([sevenzip, "x", "-bso0", "-bsp0", "-y", f"-o{work}",
                        str(installer.resolve()), "$PLUGINSDIR/*.dll"], check=True)
        plugins = Path(work) / "$PLUGINSDIR"
        for name in ("System.dll", "nsDialogs.dll"):
            if not (plugins / name).is_file():
                raise ValueError(f"Missing NSIS plug-in {name} in {installer}")
        verify(plugins, roots)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("payload", type=Path)
    parser.add_argument("--installer", action="store_true", help="Also check embedded NSIS plug-ins")
    parser.add_argument("--win7-system", type=Path, action="append", default=[])
    args = parser.parse_args()
    check = verify_installer if args.installer else verify
    check(args.payload, args.win7_system)
