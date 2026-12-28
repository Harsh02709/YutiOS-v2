"""Build a local QEMU test kit twice from Git HEAD. No upload or signing."""
import hashlib
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[1]
NAME = "YUTI-OS-v0.1.1"


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def rebuild(archive, folder):
    folder.mkdir()
    with tarfile.open(archive) as source:
        source.extractall(folder, filter="data")
    repo = folder / "YutiOS"
    # Only the already provisioned toolchain and pinned Limine are shared.
    (repo / ".deps").symlink_to(ROOT / ".deps", target_is_directory=True)
    subprocess.run(["make", "-s", "-j4", "MODE=release", "iso"], cwd=repo, check=True)
    return repo / "build/release/yuti.iso"


def package():
    commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    subprocess.run(["make", "-s", "setup"], cwd=ROOT, check=True)
    output = ROOT / "build/packages"
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as tmp:
        work = Path(tmp).resolve()
        kit = work / "kit"
        kit.mkdir()
        source = kit / f"{NAME}-source.tar.gz"
        # Building from the archive catches dependencies on untracked files
        # that would be available only in the original working checkout.
        subprocess.run(["git", "archive", "--prefix=YutiOS/", "--format=tar.gz",
                        "-o", source, commit], cwd=ROOT, check=True)
        image = rebuild(source, work / "first")
        second = rebuild(source, work / "independent")
        if digest(image) != digest(second):
            raise SystemExit("ISO builds differ. No kit published.")
        # Run boot and privilege checks on the same bytes being delivered.
        repo = image.parents[2]
        subprocess.run(["make", "-s", "-j1", "MODE=release", "test-boot", "test-uefi",
                        "test-splash", "test-privilege"], cwd=repo, check=True)
        media = kit / f"{NAME}.iso"
        shutil.copyfile(image, media)
        if digest(media) != digest(second):
            raise SystemExit("ISO changed during verification.")
        revision = kit / "REVISION"
        revision.write_text(commit + "\n")
        guide = kit / "QUICKSTART.txt"
        shutil.copyfile(repo / "docs" / guide.name, guide)
        hashes = kit / "SHA256SUMS"
        files = (media, source, revision, guide)
        hashes.write_text("".join(f"{digest(p)}  {p.name}\n" for p in files))
        subprocess.run(["sha256sum", "--check", hashes.name], cwd=kit, check=True)
        target = output / (commit[:12] + "-" + work.name)
        kit.rename(target)
    print(hashes.name, (target / hashes.name).read_text(), sep="\n", end="")
    print(f"Verified local QEMU kit for {commit}\n{target}")


if __name__ == "__main__":
    package()
