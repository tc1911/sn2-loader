"""Copy the built loader into the game directory.

    python tools/deploy.py
    python tools/deploy.py --build-dir build-win
    python tools/deploy.py --game-dir <Binaries/Win64>

No backups: the game directory is expected to already contain the loader.
"""

import argparse
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from gamepaths import game_dir  # noqa: E402

DLL_NAME = "dwmapi.dll"


def find_build(explicit):
    if explicit:
        probes = [os.path.join(ROOT, explicit)]
    else:
        probes = sorted(
            (os.path.join(ROOT, name) for name in os.listdir(ROOT)
             if name.startswith("build-") and os.path.isdir(os.path.join(ROOT, name))),
            key=os.path.getmtime, reverse=True)
    for directory in probes:
        candidate = os.path.join(directory, "loader", DLL_NAME)
        if os.path.isfile(candidate):
            return candidate
    return None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--game-dir", default=None)
    args = parser.parse_args()

    try:
        target = args.game_dir or game_dir()
    except RuntimeError as exc:
        print(exc, file=sys.stderr)
        return 1

    built = find_build(args.build_dir)
    if built is None:
        print("loader DLL not found; build it first", file=sys.stderr)
        return 1

    shutil.copy2(built, os.path.join(target, DLL_NAME))
    for name in ("mods", "logs", "config"):
        os.makedirs(os.path.join(target, name), exist_ok=True)
    print("deployed %s" % os.path.join(target, DLL_NAME))
    return 0


if __name__ == "__main__":
    sys.exit(main())
