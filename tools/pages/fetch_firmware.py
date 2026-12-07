#!/usr/bin/env python3
"""把 GitHub Releases 里的固件拷进站点目录，生成同源的版本清单。

浏览器不能直接下载 GitHub Release 的附件（没有 CORS 头），GitHub API 不登录
每小时也只有 60 次。所以部署 Pages 时把固件放进站点：

  <site>/firmware/releases.json
  <site>/firmware/<tag>/Metalio-E-Ink4-Plus.bin

用法: fetch_firmware.py <site_dir>   （需要 gh 已登录，CI 里用 GH_TOKEN）
"""
import hashlib
import json
import os
import re
import subprocess
import sys
from pathlib import Path

REPO = os.environ.get("GITHUB_REPOSITORY", "vangie/valet-e-ink4-plus")
BIN = "Metalio-E-Ink4-Plus.bin"
RESOURCES = "resources.bin"
ROLLING = "latest-build"


def gh(*args):
    return subprocess.run(["gh", *args], check=True, capture_output=True, text=True).stdout


def download_asset(tag, dest, name):
    gh("release", "download", tag, "--repo", REPO, "--pattern", name, "--pattern", name + ".sha256",
       "--dir", str(dest), "--clobber")
    payload = (dest / name).read_bytes()
    sha = hashlib.sha256(payload).hexdigest()
    if (dest / (name + ".sha256")).read_text().split()[0].lower() != sha:
        raise ValueError(f"{tag}: SHA-256 mismatch for {name}")
    return {"size": len(payload), "sha256": sha, "path": f"firmware/{tag}/{name}"}


def download_full_install(tag, dest, name):
    asset = download_asset(tag, dest, name)
    payload = (dest / name).read_bytes()
    if (not 0xae4000 < len(payload) <= 0x1000000
            or payload[0x2000] != 0xe9 or payload[0x200c:0x200e] != b"\x20\x00"
            or payload[0x8000:0x8002] != b"\xaa\x50"
            or payload[0x9000:0xd000] != b"\xff" * 0x4000):
        raise ValueError(f"{tag}: invalid ESP32-S31 full installation image")
    for offset, part in [(0x80000, BIN), (0xa80000, RESOURCES)]:
        expected = (dest / part).read_bytes()
        if payload[offset:offset + len(expected)] != expected:
            raise ValueError(f"{tag}: full installation image does not match {part}")
    return asset


def main():
    site = Path(sys.argv[1])
    out = site / "firmware"
    out.mkdir(parents=True, exist_ok=True)
    releases = json.loads(gh("api", "--paginate", "--slurp", f"repos/{REPO}/releases?per_page=100"))

    entries = []
    for r in (release for page in releases for release in page):
        if r.get("draft"):
            continue
        names = {a["name"]: a for a in r.get("assets", [])}
        tag = r["tag_name"]
        if tag != ROLLING and not re.fullmatch(r"v\d+\.\d+\.\d+(?:-[\w.-]+)?", tag, flags=re.ASCII):
            continue
        if BIN not in names:
            continue
        stable = tag != ROLLING and not r.get("prerelease")
        if stable and RESOURCES not in names:
            raise ValueError(f"{tag}: a stable firmware release must include {RESOURCES}")
        dest = out / tag
        dest.mkdir(parents=True, exist_ok=True)
        entry = {
            "tag": tag,
            "name": r.get("name") or tag,
            "prerelease": bool(r.get("prerelease")),
            "rolling": tag == ROLLING,
            "published_at": r.get("published_at"),
            **download_asset(tag, dest, BIN),
            **({"resources": download_asset(tag, dest, RESOURCES)} if RESOURCES in names else {}),
        }
        full_name = f"Valet-{tag}-full-install.bin"
        if stable and full_name in names:
            entry["full_install"] = download_full_install(tag, dest, full_name)
        entries.append(entry)
        print(f"{tag}: {entry['size']} bytes" + (", includes full install" if "full_install" in entry else ""))

    # 正式发布的版本在前（新的在上），滚动构建放最后，默认选第一个
    tagged = sorted([e for e in entries if not e["rolling"]],
                    key=lambda e: (not e["prerelease"], e["published_at"] or ""), reverse=True)
    rolling = [e for e in entries if e["rolling"]]
    (out / "releases.json").write_text(json.dumps(tagged + rolling, ensure_ascii=False, indent=1))


if __name__ == "__main__":
    main()
