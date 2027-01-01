#!/usr/bin/env python3
"""Installs a firmware image over the camera's web API and waits until it is confirmed.

Usage:
  python3 tools/ota.py http://prusacam.local firmware/build/prusacam_byclaude.bin [--user admin]

Login, in this order: PRUSACAM_PASSWORD with --user; on macOS, the keychain entry "prusacam"
(user and password); otherwise it asks. Create the entry once, it prompts for the password:
  security add-generic-password -s prusacam -a <web user> -w

Exits 0 only if the camera comes back with the new version and passes its health check
(ADR-0010). Only standard library: runs anywhere Python 3.9+ is installed.
"""
import argparse
import getpass
import json
import os
import re
import subprocess
import sys
import time
import urllib.error
import urllib.request

from soak import Camera

KEYCHAIN = "prusacam"


def keychain():
    """(user, password) from the macOS keychain, or None."""
    if sys.platform != "darwin":
        return None
    find = ["security", "find-generic-password", "-s", KEYCHAIN]
    info = subprocess.run(find, capture_output=True, text=True)
    secret = subprocess.run(find + ["-w"], capture_output=True, text=True)
    account = re.search(r'"acct"<blob>="(.*)"', info.stdout)
    if info.returncode or secret.returncode or not account:
        return None
    return account.group(1), secret.stdout.rstrip("\n")


def credentials(user):
    if "PRUSACAM_PASSWORD" in os.environ:
        return user or "admin", os.environ["PRUSACAM_PASSWORD"]
    stored = keychain()
    if stored and user in (None, stored[0]):
        return stored
    user = user or "admin"
    return user, getpass.getpass(f"Password for {user}: ")


def paced(image, pause):
    """The image in flash sectors with a pause after each, so the camera is not writing nonstop."""
    for i in range(0, len(image), 4096):
        yield image[i:i + 4096]
        time.sleep(pause)


def install(cam, image, pause):
    req = urllib.request.Request(f"{cam.base}/api/v1/ota", data=paced(image, pause), method="POST",
                                 headers={"Content-Type": "application/octet-stream",
                                          "Content-Length": str(len(image))})
    with cam.opener.open(req, timeout=180) as res:
        return json.loads(res.read())["version"]


def wait_confirmed(cam, version, timeout):
    """Polls until `version` runs and is no longer on probation."""
    deadline = time.monotonic() + timeout
    seen = False
    while time.monotonic() < deadline:
        time.sleep(5)
        try:
            s = cam.status()
        except (urllib.error.URLError, OSError, ValueError):
            continue  # rebooting
        if s["version"] != version:
            continue  # not rebooted yet, or rolled back
        if not seen:
            print(f"running {version}, waiting for its health check")
            seen = True
        if not s["firmware"]["pending_verify"]:
            return True
    return False


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("url")
    p.add_argument("image")
    p.add_argument("--user")
    p.add_argument("--timeout", type=int, default=180, help="seconds to wait for the new version")
    p.add_argument("--pause", type=float, default=0.05,
                   help="seconds to wait after each 4 KB (default 0.05)")
    args = p.parse_args()

    with open(args.image, "rb") as f:
        image = f.read()
    cam = Camera(args.url, *credentials(args.user))
    try:
        cam.login()
        print(f"was running {cam.status()['version']}; sending {len(image)} bytes")
        version = install(cam, image, args.pause)
    except urllib.error.HTTPError as e:
        try:
            reason = json.loads(e.read()).get("error")
        except ValueError:
            reason = None
        sys.exit(f"rejected: {reason or f'HTTP {e.code}'}")
    except (urllib.error.URLError, OSError) as e:
        sys.exit(f"camera unreachable: {e}")
    print(f"installed {version}, rebooting")
    if not wait_confirmed(cam, version, args.timeout):
        sys.exit(f"{version} was not confirmed in {args.timeout} s: check the camera")
    print(f"{version} confirmed")


if __name__ == "__main__":
    main()
