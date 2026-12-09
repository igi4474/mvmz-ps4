#!/usr/bin/env python3
"""Uploads a local folder to the PS4 over GoldHEN's FTP server (one connection, passive mode).
Skips files that already exist remotely with the same size. Only writes below /data/mvmz-ps4/.

usage: ps4-ftp-upload.py YOUR_PS4_IP <local dir> <remote dir under /data/mvmz-ps4> [--port 2121]
example: ps4-ftp-upload.py YOUR_PS4_IP ~/games/mv-yep /data/mvmz-ps4/games/mv-yep
"""
import argparse
import ftplib
import os
import posixpath
import sys
import time


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("host")
    ap.add_argument("local")
    ap.add_argument("remote")
    ap.add_argument("--port", type=int, default=2121)
    a = ap.parse_args()
    remote = posixpath.normpath(a.remote)
    if not (remote == "/data/mvmz-ps4" or remote.startswith("/data/mvmz-ps4/")):
        sys.exit("refusing: remote dir must be under /data/mvmz-ps4")
    ftp = ftplib.FTP()
    ftp.connect(a.host, a.port, timeout=30)
    ftp.login()
    ftp.set_pasv(True)

    known_dirs = set()

    def mkdirs(path):
        parts = path.strip("/").split("/")
        cur = ""
        for p in parts:
            cur += "/" + p
            if cur in known_dirs:
                continue
            try:
                ftp.mkd(cur)
            except ftplib.error_perm:
                pass  # exists
            known_dirs.add(cur)

    def remote_sizes(path):
        sizes = {}
        try:
            for name, facts in ftp.mlsd(path, facts=["size", "type"]):
                if facts.get("type") == "file":
                    sizes[name] = int(facts.get("size", -1))
            return sizes
        except ftplib.all_errors:
            pass
        try:  # no MLSD: parse LIST
            lines = []
            ftp.retrlines("LIST " + path, lines.append)
            for ln in lines:
                f = ln.split(None, 8)
                if len(f) == 9 and not ln.startswith("d"):
                    sizes[f[8]] = int(f[4])
        except ftplib.all_errors:
            pass
        return sizes

    t0 = time.time()
    sent = skipped = nbytes = 0
    for root, dirs, files in os.walk(a.local):
        dirs.sort()
        rel = os.path.relpath(root, a.local)
        rdir = remote if rel == "." else posixpath.join(remote, rel.replace(os.sep, "/"))
        mkdirs(rdir)
        have = remote_sizes(rdir)
        for name in sorted(files):
            lp = os.path.join(root, name)
            size = os.path.getsize(lp)
            if have.get(name) == size:
                skipped += 1
                continue
            with open(lp, "rb") as f:
                ftp.storbinary("STOR " + posixpath.join(rdir, name), f, blocksize=256 * 1024)
            sent += 1
            nbytes += size
            if sent % 100 == 0:
                print(f"  {sent} files, {nbytes / 1e6:.0f} MB ...", flush=True)
    ftp.quit()
    dt = time.time() - t0
    print(f"done: {sent} sent ({nbytes / 1e6:.1f} MB), {skipped} already there, {dt:.0f} s")


if __name__ == "__main__":
    main()
