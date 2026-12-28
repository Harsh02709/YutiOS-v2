"""Prepare user-local, headless tools on the Debian 13 amd64 cloud image."""

import concurrent.futures
import hashlib
import lzma
import os
from pathlib import Path
import platform
import subprocess
import tempfile

MIRROR = "https://deb.debian.org/debian/"
DIST = "dists/trixie/"
INDEX = "main/binary-amd64/Packages.xz"
CACHE = Path(".deps/debian")
PREFIX = Path(".deps/tools")
KEYRING = "/usr/share/keyrings/debian-archive-keyring.gpg"

# Runtime additions to the cloud image, deliberately limited to headless QEMU,
# both firmware paths, GDB, the assembler and the ISO builder.
PACKAGES = """
qemu-system-x86 qemu-system-common qemu-system-data seabios ovmf
libaio1t64 libcapstone5 libfdt1 libpmem1 libndctl6 libdaxctl1 liburing2 libvdeplug2t64
gdb libbabeltrace1 libdebuginfod1t64 libdw1t64 libipt2 libsource-highlight4t64
nasm xorriso libisoburn1t64 libburn4t64 libisofs6t64 libjte2
""".split()


def download(path, dest):
    print(f"Downloading {path}", flush=True)
    subprocess.run(["curl", "-q", "-fsSL", "--proto", "=https", "--retry", "2",
                    "--connect-timeout", "30", "--max-time", "900",
                    MIRROR + path, "-o", dest], check=True)


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def verified_file(path, filename, digest):
    dest = CACHE / filename
    if dest.is_file() and sha256(dest) == digest:
        return dest
    with tempfile.TemporaryDirectory(dir=CACHE) as tmp:
        candidate = Path(tmp) / filename
        download(path, candidate)
        if sha256(candidate) != digest:
            raise ValueError(f"SHA256 mismatch for {filename}")
        candidate.replace(dest)
    return dest


# The signed release names the digest of the package index. That verified
# index in turn supplies the digest for each downloaded or cached .deb.
def package_index():
    with tempfile.TemporaryDirectory(dir=CACHE) as tmp:
        message = Path(tmp) / "InRelease"
        release = Path(tmp) / "Release"
        download(DIST + "InRelease", message)
        subprocess.run(["sqv", "--keyring", KEYRING, "--cleartext",
                        "--output", release, message], check=True)
        metadata = release.read_text()
    if "\nCodename: trixie\n" not in metadata or not metadata.startswith("Origin: Debian\n"):
        raise ValueError("Expected Debian trixie release metadata")
    for line in metadata.split("\nSHA256:\n", 1)[1].splitlines():
        if not line.startswith(" "):
            break
        digest, _, path = line.split()
        if path == INDEX:
            return verified_file(DIST + INDEX, "Packages.xz", digest)
    raise ValueError(f"{INDEX} missing from signed SHA256 manifest")


def packages(index):
    wanted = set(PACKAGES)
    fonts = Path("/usr/share/fonts/truetype/dejavu")
    if not all((fonts / name).exists() for name in ("DejaVuSans.ttf", "DejaVuSans-Bold.ttf")):
        wanted.add("fonts-dejavu-core")
    if not (fonts / "DejaVuSansMono.ttf").exists():
        wanted.add("fonts-dejavu-mono")
    records = {}
    with lzma.open(index, "rt") as source:
        for stanza in source.read().split("\n\n"):
            name = stanza.partition("\n")[0].removeprefix("Package: ")
            if name in wanted:
                records[name] = dict(line.split(": ", 1) for line in stanza.splitlines()
                                     if not line.startswith(" ") and ": " in line)
    missing = wanted - records.keys()
    if missing:
        raise ValueError(f"Missing packages: {sorted(missing)}")
    return sorted(records.values(), key=lambda pkg: -int(pkg["Size"]))


def fetch(pkg):
    return verified_file(pkg["Filename"], pkg["Package"] + ".deb", pkg["SHA256"])


def main():
    if platform.freedesktop_os_release().get("VERSION_CODENAME") != "trixie" or \
            platform.machine() != "x86_64":
        raise SystemExit("This helper requires Debian 13 amd64")
    CACHE.mkdir(parents=True, exist_ok=True)
    selection = packages(package_index())
    with concurrent.futures.ThreadPoolExecutor(4) as workers:
        archives = list(workers.map(fetch, selection))
    # Verify every input first. Extract sequentially into the same private tree.
    for archive in archives:
        subprocess.run(["dpkg-deb", "-x", archive, PREFIX], check=True)
    usr = PREFIX.resolve() / "usr"
    env = dict(os.environ, LD_LIBRARY_PATH=str(usr / "lib/x86_64-linux-gnu"))
    for tool in ("nasm", "xorriso", "qemu-system-x86_64", "gdb"):
        subprocess.run([usr / "bin" / tool, "--version"], env=env, check=True)
    print(f"Ready under {PREFIX}. Run make setup from the repository root.")


if __name__ == "__main__":
    main()
