"""Builds the Browser Bridge sale package from the Release build artefacts.

Usage:  python package/build_release.py [--no-sign]
        (signs the binaries with the USB token first, via ~/CODESIGN/sign.py)
Output: Desktop/DUBHANSOUND RELEASES/Browser Bridge v<VERSION>/
            Browser Bridge/              the folder inside the zip
            Browser Bridge v<VERSION>.zip
            Browser Bridge v<VERSION>.zip.sha256
            Store listing.txt, Panel.png

Refuses to package if a plugin needs the VC++ runtime, then re-opens the finished
zip and checks CRCs, every inner hash and that the shipped binaries equal the build.
A previous package of the same version is moved to "_superseded <name> <date>" first.
"""

import datetime
import hashlib
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path.home() / "CODESIGN"))
import sign  # noqa: E402  (Authenticode signing with the USB token)

VERSION = "1.0"
PRODUCT = "Browser Bridge"
ROOT = Path(__file__).resolve().parent.parent
PKG = ROOT / "package"
BUILD = ROOT / "build"
OUT = Path.home() / "Desktop" / "DUBHANSOUND RELEASES" / f"{PRODUCT} v{VERSION}"

PLUGINS = {  # bundle name -> build artefact folder
    "Browser Bridge.vst3": BUILD / "BrowserBridge_artefacts" / "Release" / "VST3" / "Browser Bridge.vst3",
    "Browser Bridge Instrument.vst3": BUILD / "BrowserBridgeInstrument_artefacts" / "Release" / "VST3" / "Browser Bridge Instrument.vst3",
}
TEXTS = ["README.txt", "LICENSE.txt", "AGPL-3.0.txt", "THIRD-PARTY-NOTICES.txt"]
OUTER = {"Store listing.txt": PKG / "Store listing.txt", "Panel.png": BUILD / "snap" / "ui-live.png"}
FORBIDDEN_DLLS = ("msvcp", "vcruntime", "ucrtbase", "concrt")


def sha256(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def fail(msg: str):
    print("FAIL:", msg)
    sys.exit(1)


def find_dumpbin() -> Path:
    base = Path(r"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC")
    found = sorted(base.glob("*/bin/Hostx64/x64/dumpbin.exe"))
    if not found:
        fail("dumpbin.exe not found; cannot prove the plugins are free of the VC++ runtime")
    return found[-1]


def check_runtime(dumpbin: Path, binary: Path):
    res = subprocess.run([str(dumpbin), "/DEPENDENTS", str(binary)], capture_output=True, text=True)
    out = res.stdout
    if res.returncode != 0 or "has the following dependencies" not in out:
        fail(f"dumpbin could not read {binary}:\n{out}")
    section = out.split("has the following dependencies", 1)[1].split("Summary", 1)[0]
    dlls = [l.strip().lower() for l in section.splitlines() if l.strip().lower().endswith(".dll")]
    if not dlls:
        fail(f"dumpbin listed no DLLs for {binary.name}; output was:\n{out}")
    bad = [d for d in dlls if d.startswith(FORBIDDEN_DLLS)]
    if bad:
        fail(f"{binary.name} needs the VC++ runtime: {bad}")
    print(f"  runtime ok: {binary.name} ({len(dlls)} system DLLs)")


def inner_binary(bundle: Path) -> Path:
    return bundle / "Contents" / "x86_64-win" / bundle.name


def main():
    print(f"Packaging {PRODUCT} v{VERSION}")
    for name, src in PLUGINS.items():
        if not inner_binary(src).is_file():
            fail(f"missing build artefact {inner_binary(src)}; run rebuild.bat first")
    for src in [PKG / t for t in TEXTS] + list(OUTER.values()):
        if not src.is_file():
            fail(f"missing {src}")

    dumpbin = find_dumpbin()
    for src in PLUGINS.values():
        check_runtime(dumpbin, inner_binary(src))

    if "--no-sign" in sys.argv:
        print("  NOT SIGNING (--no-sign)")
    else:
        sign.sign_files([inner_binary(src) for src in PLUGINS.values()])

    if OUT.exists():
        stamp = datetime.datetime.now().strftime("%Y-%m-%d %H%M")
        dest = OUT.parent / f"_superseded {OUT.name} {stamp}"
        shutil.move(str(OUT), str(dest))
        print(f"  previous package moved to {dest.name}")

    inner = OUT / PRODUCT
    inner.mkdir(parents=True)
    for name, src in PLUGINS.items():
        shutil.copytree(src, inner / name)
    for t in TEXTS:
        shutil.copy2(PKG / t, inner / t)

    files = sorted(p for p in inner.rglob("*") if p.is_file())
    lines = [f"{sha256(p)}  {p.relative_to(inner).as_posix()}" for p in files]
    (inner / "CHECKSUMS.sha256").write_bytes(("\n".join(lines) + "\n").encode("ascii"))

    zip_path = OUT / f"{PRODUCT} v{VERSION}.zip"
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for p in sorted(p for p in inner.rglob("*") if p.is_file()):
            z.write(p, (Path(PRODUCT) / p.relative_to(inner)).as_posix())
    (OUT / f"{zip_path.name}.sha256").write_bytes(f"{sha256(zip_path)}  {zip_path.name}\n".encode("ascii"))
    for name, src in OUTER.items():
        shutil.copy2(src, OUT / name)

    # Verify from the finished zip, not from the staging folder.
    with zipfile.ZipFile(zip_path) as z:
        bad = z.testzip()
        if bad:
            fail(f"CRC error in zip member {bad}")
        names = set(z.namelist())
        sums = z.read(f"{PRODUCT}/CHECKSUMS.sha256").decode("ascii").splitlines()
        if len(sums) != len(names) - 1:
            fail(f"CHECKSUMS lists {len(sums)} files, zip holds {len(names) - 1} besides it")
        for line in sums:
            digest, rel = line.split("  ", 1)
            data = z.read(f"{PRODUCT}/{rel}")
            if hashlib.sha256(data).hexdigest() != digest:
                fail(f"hash mismatch inside zip: {rel}")
        for name, src in PLUGINS.items():
            shipped = z.read(f"{PRODUCT}/{name}/Contents/x86_64-win/{name}")
            if shipped != inner_binary(src).read_bytes():
                fail(f"{name} in the zip differs from the build")
            print(f"  shipped {name} = build, sha256 {hashlib.sha256(shipped).hexdigest()[:12]}")
    if (OUT / f"{zip_path.name}.sha256").read_text().split()[0] != sha256(zip_path):
        fail("zip hash file does not match the zip")

    size = zip_path.stat().st_size / 1e6
    print(f"OK: {zip_path} ({size:.1f} MB, {len(sums)} files verified)")


if __name__ == "__main__":
    main()
