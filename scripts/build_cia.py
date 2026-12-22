#!/usr/bin/env python3
import json
import os
import stat
import subprocess
import sys
import tempfile
import urllib.request
import zipfile

TOOLS_DIR = os.path.abspath("cia_tools")
os.makedirs(TOOLS_DIR, exist_ok=True)


def http_get_json(url):
    req = urllib.request.Request(
        url,
        headers={
            "User-Agent": "Flash3DS-CI-Builder",
            "Accept": "application/vnd.github+json",
        },
    )
    with urllib.request.urlopen(req, timeout=30) as resp:
        return json.loads(resp.read().decode("utf-8"))


def download_file(url, dest_path):
    req = urllib.request.Request(url, headers={"User-Agent": "Flash3DS-CI-Builder"})
    with urllib.request.urlopen(req, timeout=60) as resp, open(dest_path, "wb") as out:
        out.write(resp.read())


def make_executable(path):
    st = os.stat(path)
    os.chmod(path, st.st_mode | stat.S_IEXEC | stat.S_IXGRP | stat.S_IXOTH)


def find_binary_in_zip(zip_path, bin_name, dest_path):
    with zipfile.ZipFile(zip_path, "r") as zf:
        candidates = []
        for name in zf.namelist():
            if name.endswith("/"):
                continue
            base = os.path.basename(name)
            low = name.lower()
            if base == bin_name and not low.endswith(".exe"):
                score = 0
                if "linux-x86_64" in low or "linux_x86_64" in low or "ubuntu" in low:
                    score += 10
                elif "linux" in low:
                    score += 5
                elif "macos" in low or "darwin" in low or "win" in low or "arm" in low:
                    score -= 10
                candidates.append((score, name))
        if not candidates:
            return False
        candidates.sort(key=lambda x: x[0], reverse=True)
        chosen = candidates[0][1]
        with zf.open(chosen) as src, open(dest_path, "wb") as dst:
            dst.write(src.read())
        make_executable(dest_path)
        return True


def fetch_makerom():
    dest = os.path.join(TOOLS_DIR, "makerom")
    try:
        releases = http_get_json("https://api.github.com/repos/3DSGuy/Project_CTR/releases?per_page=20")
        for rel in releases:
            for asset in rel.get("assets", []):
                name = asset.get("name", "").lower()
                if "makerom" in name and ("ubuntu" in name or "linux" in name) and "x86_64" in name and name.endswith(".zip"):
                    print(f"Downloading makerom: {asset['name']}")
                    with tempfile.NamedTemporaryFile(suffix=".zip", delete=False) as tf:
                        zpath = tf.name
                    download_file(asset["browser_download_url"], zpath)
                    ok = find_binary_in_zip(zpath, "makerom", dest)
                    os.unlink(zpath)
                    if ok:
                        return dest
    except Exception as e:
        print(f"makerom release download failed ({e}), falling back to source build...")

    src_dir = os.path.join(TOOLS_DIR, "Project_CTR")
    subprocess.run(["git", "clone", "--depth", "1", "https://github.com/3DSGuy/Project_CTR.git", src_dir], check=True)
    makerom_dir = os.path.join(src_dir, "makerom")
    subprocess.run(["make", "-C", makerom_dir, "deps"], check=True)
    subprocess.run(["make", "-C", makerom_dir], check=True)
    for candidate in [
        os.path.join(makerom_dir, "bin", "makerom"),
        os.path.join(makerom_dir, "makerom"),
    ]:
        if os.path.isfile(candidate):
            make_executable(candidate)
            return candidate
    raise RuntimeError("Failed to build makerom from source")


def fetch_bannertool():
    dest = os.path.join(TOOLS_DIR, "bannertool")
    repos = [
        "https://api.github.com/repos/Epicpkmn11/bannertool/releases?per_page=10",
        "https://api.github.com/repos/Steveice10/bannertool/releases?per_page=10",
    ]
    for api_url in repos:
        try:
            releases = http_get_json(api_url)
            for rel in releases:
                for asset in rel.get("assets", []):
                    name = asset.get("name", "").lower()
                    if name.endswith(".zip") and ("bannertool" in name or "linux" in name):
                        print(f"Downloading bannertool: {asset['name']} from {api_url}")
                        with tempfile.NamedTemporaryFile(suffix=".zip", delete=False) as tf:
                            zpath = tf.name
                        download_file(asset["browser_download_url"], zpath)
                        ok = find_binary_in_zip(zpath, "bannertool", dest)
                        os.unlink(zpath)
                        if ok:
                            return dest
        except Exception as e:
            print(f"bannertool fetch from {api_url} failed: {e}")

    src_dir = os.path.join(TOOLS_DIR, "3ds-bannertool")
    subprocess.run(["git", "clone", "--depth", "1", "--recursive", "https://github.com/carstene1ns/3ds-bannertool.git", src_dir], check=True)
    subprocess.run(["make", "-C", src_dir], check=True)
    for root, _, files in os.walk(src_dir):
        if "bannertool" in files:
            candidate = os.path.join(root, "bannertool")
            make_executable(candidate)
            return candidate
    raise RuntimeError("Failed to obtain bannertool")


def main():
    for req_file in ["Flash3DS.elf", "Flash3DS.smdh", "banner.png", "banner.wav", "cia.rsf"]:
        if not os.path.isfile(req_file):
            sys.exit(f"Missing required input file: {req_file}")

    bannertool = fetch_bannertool()
    makerom = fetch_makerom()

    print("Generating banner.bin...")
    subprocess.run([
        bannertool, "makebanner",
        "-i", "banner.png",
        "-a", "banner.wav",
        "-o", "banner.bin",
    ], check=True)

    print("Packaging Flash3DS.cia...")
    subprocess.run([
        makerom,
        "-f", "cia",
        "-o", "Flash3DS.cia",
        "-rsf", "cia.rsf",
        "-target", "t",
        "-exefslogo",
        "-elf", "Flash3DS.elf",
        "-icon", "Flash3DS.smdh",
        "-banner", "banner.bin",
    ], check=True)

    if not os.path.isfile("Flash3DS.cia") or os.path.getsize("Flash3DS.cia") == 0:
        sys.exit("Flash3DS.cia was not created properly.")

    print(f"Success! Built Flash3DS.cia ({os.path.getsize('Flash3DS.cia')} bytes)")


if __name__ == "__main__":
    main()
