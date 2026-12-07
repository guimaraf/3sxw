"""Check an unpacked desktop release using the exact SDK profile built by CMake."""

import argparse
import json
import os
import plistlib
import subprocess
from pathlib import Path


def require(condition, message):
    if not condition:
        raise ValueError(message)


def validate(platform, root, source_profile, version, architecture):
    if platform == "windows":
        require({path.name for path in root.iterdir()} == {"bin"}, "Windows ZIP must unwrap to bin/")
        root = root / "bin"

    programs = {"windows": "SF3.exe", "linux": "bin/SF3", "macos": "3SX.app"}
    program = programs[platform]
    portable = root / "bin" if platform == "linux" else root
    profile_file = root / "recomplauncher.json"
    require(profile_file.read_bytes() == source_profile.read_bytes(), "Archive SDK profile differs from the build")
    profile = json.loads(profile_file.read_bytes())
    for action in ("start", "prepare"):
        require(profile[action]["program"] == [program], f"Incorrect SDK {action} program")

    bezel = portable / "data/img/bezel.png"
    require(bezel.is_file(), f"Missing {bezel.relative_to(root)}")
    for name in ("config", "keymap", "saves"):
        path = portable / "data" / name
        require(not path.exists() and not path.is_symlink(), f"Packaged player data: {path.relative_to(root)}")
    for path in root.rglob("*"):
        require(path.suffix.lower() not in {".iso", ".afs", ".cue", ".gdi", ".chd", ".bios", ".pfx"},
                f"Unexpected media or credentials: {path.relative_to(root)}")

    if platform == "windows":
        for filename in (program, "sf3config.exe"):
            with (root / filename).open("rb") as binary:
                require(binary.read(2) == b"MZ", f"Invalid PE executable: {filename}")
                binary.seek(0x3C)
                binary.seek(int.from_bytes(binary.read(4), "little"))
                require(binary.read(6) == b"PE\0\0\x64\x86", f"Expected an x64 executable: {filename}")
        require((root / "SDL3.dll").is_file(), "Missing SDL3.dll")
        for pattern in ("avcodec-*.dll", "avutil-*.dll", "swresample-*.dll"):
            require(any(root.glob(pattern)), f"Missing {pattern}")

    if platform == "linux":
        library = root / "lib/libSDL3.so.0"
        require(library.is_file() and library.resolve().is_relative_to(root / "lib"),
                "Missing bundled libSDL3.so.0 or its target")
        for filename in (program, "bin/sf3config"):
            binary = root / filename
            with binary.open("rb") as executable:
                header = executable.read(20)
            require(header[:6] == b"\x7fELF\x02\x01" and header[18:20] == b"\x3e\0",
                    f"Expected an x64 executable: {filename}")
            require(os.access(binary, os.X_OK), f"Missing executable permission: {filename}")
            libraries = subprocess.check_output(["ldd", str(binary)], text=True)
            require("not found" not in libraries, f"Unresolved libraries for {filename}\n{libraries}")
            resolved = [
                Path(line.split("=>", 1)[1].rsplit(" (", 1)[0].strip()).resolve()
                for line in libraries.splitlines() if line.strip().startswith("libSDL3.so.0 =>")
            ]
            require(resolved == [library.resolve()], f"{filename} did not resolve SDL3 from the package")

    if platform == "macos":
        for bundle_name, executable in ((program, "3SX"), ("sf3config.app", "sf3config")):
            contents = root / bundle_name / "Contents"
            with (contents / "Info.plist").open("rb") as plist:
                info = plistlib.load(plist)
            require(info["CFBundleExecutable"] == executable, f"Incorrect executable name in {bundle_name}")
            require(info["CFBundleVersion"] == info["CFBundleShortVersionString"] == version,
                    f"Incorrect version in {bundle_name}")
            require((contents / "Frameworks/libSDL3.0.dylib").is_file(), f"Missing SDL3 in {bundle_name}")
            binary = contents / "MacOS" / executable
            require(os.access(binary, os.X_OK), f"Missing executable permission: {binary.relative_to(root)}")
            actual = subprocess.check_output(["lipo", "-archs", str(binary)], text=True).strip()
            expected = {"x64": "x86_64", "arm64": "arm64"}[architecture]
            require(actual == expected, f"Expected {expected} in {bundle_name}, found {actual}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=("windows", "linux", "macos"))
    parser.add_argument("root", type=Path)
    parser.add_argument("profile", type=Path)
    parser.add_argument("version")
    parser.add_argument("architecture", choices=("x64", "arm64"))
    args = parser.parse_args()
    try:
        validate(args.platform, args.root.resolve(), args.profile, args.version, args.architecture)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{args.platform} package invalid: {error}\n")
    print(f"Validated {args.platform} {args.architecture} package for 3SXW {args.version}")


if __name__ == "__main__":
    main()
