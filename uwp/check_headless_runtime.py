#!/usr/bin/env python3
"""Check the linked software runtime without a game dump or graphics driver."""
import pathlib
import re
import subprocess
import sys
import tempfile


def main():
    binary = pathlib.Path(sys.argv[1]).resolve(strict=True)
    dynamic = subprocess.check_output(["readelf", "-d", str(binary)], text=True)
    if re.search(r"NEEDED.*(?:libvulkan|libGL(?:X|dispatch)?\.|libEGL\.)", dynamic):
        raise SystemExit("software runtime links a graphics driver")
    symbols = subprocess.check_output(["nm", "-u", str(binary)], text=True)
    if re.search(r"\bvk[A-Z]\w*|ImGui_ImplVulkan", symbols):
        raise SystemExit("software runtime still imports a Vulkan entry point")
    with tempfile.TemporaryDirectory(prefix="msr-headless-") as working:
        for args, code, message in [
            ([], 2, "UWP runtime:"),
            (["--launcher"], 1, "desktop launcher is unavailable"),
        ]:
            result = subprocess.run([str(binary), *args], cwd=working,
                                    capture_output=True, text=True, timeout=15)
            if result.returncode != code or message not in result.stderr:
                raise SystemExit(f"entry point {args!r}: code={result.returncode}, "
                                 f"stderr={result.stderr!r}")
    print("Complete software runtime linked; no graphics-driver imports; argument checks passed.")
    print("No game was loaded. This does not validate Windows/UWP ABI or game boot.")


if __name__ == "__main__":
    main()
