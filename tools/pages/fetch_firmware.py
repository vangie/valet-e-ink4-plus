#!/usr/bin/env python3
"""把 GitHub Releases 里的固件拷进站点目录，生成同源的版本清单。

浏览器不能直接下载 GitHub Release 的附件（没有 CORS 头），GitHub API 不登录
每小时也只有 60 次。所以部署 Pages 时把固件放进站点：

  <site>/firmware/releases.json
  <site>/firmware/<tag>/Metalio-E-Ink4-Plus.bin

用法: fetch_firmware.py <site_dir>   （需要 gh 已登录，CI 里用 GH_TOKEN）
"""
import json
import os
import subprocess
import sys
from pathlib import Path

REPO = os.environ.get("GITHUB_REPOSITORY", "vangie/valet-e-ink4-plus")
BIN = "Metalio-E-Ink4-Plus.bin"
ROLLING = "latest-build"


def gh(*args):
    return subprocess.run(["gh", *args], check=True, capture_output=True, text=True).stdout


def main():
    site = Path(sys.argv[1])
    out = site / "firmware"
    out.mkdir(parents=True, exist_ok=True)
    releases = json.loads(gh("api", f"repos/{REPO}/releases?per_page=50"))

    entries = []
    for r in releases:
        if r.get("draft"):
            continue
        names = {a["name"]: a for a in r.get("assets", [])}
        if BIN not in names:
            continue
        tag = r["tag_name"]
        dest = out / tag
        dest.mkdir(parents=True, exist_ok=True)
        gh("release", "download", tag, "--repo", REPO, "--pattern", BIN, "--pattern", BIN + ".sha256",
           "--dir", str(dest), "--clobber")
        sha = ""
        sha_file = dest / (BIN + ".sha256")
        if sha_file.exists():
            sha = sha_file.read_text().split()[0].lower()
        entries.append({
            "tag": tag,
            "name": r.get("name") or tag,
            "prerelease": bool(r.get("prerelease")),
            "rolling": tag == ROLLING,
            "published_at": r.get("published_at"),
            "size": (dest / BIN).stat().st_size,
            "sha256": sha,
            "path": f"firmware/{tag}/{BIN}",
        })
        print(f"{tag}: {entries[-1]['size']} bytes")

    # 正式发布的版本在前（新的在上），滚动构建放最后，默认选第一个
    tagged = sorted([e for e in entries if not e["rolling"]], key=lambda e: e["published_at"] or "", reverse=True)
    rolling = [e for e in entries if e["rolling"]]
    (out / "releases.json").write_text(json.dumps(tagged + rolling, ensure_ascii=False, indent=1))


if __name__ == "__main__":
    main()
