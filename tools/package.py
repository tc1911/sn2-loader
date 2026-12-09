"""Assemble the installable loader directory.

    python tools/package.py [--build-dir build-win] [--out dist]

Produces:

    dist/SN2Loader/
        dwmapi.dll
        mods/               (empty, plus a README)
        logs/
        config/loader.ini
        README.txt
"""

import argparse
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

DEFAULT_INI = """\
# SN2Loader configuration. Keys are case-insensitive; # and ; start comments.
console_enabled = true
console_key = ~
log_level = info
safe_mode = false
plugin_load_delay_ms = 0
"""

README = """\
SN2Loader
=========

Install
-------
Copy this folder's contents into:

    <Steam>/steamapps/common/Subnautica2/Subnautica2/Binaries/Win64/

so that dwmapi.dll sits next to Subnautica2-Win64-Test.exe.

Remove the file dwmapi.dll to uninstall; the game is otherwise untouched.

Plugins
-------
Each plugin lives in mods/<id>/ with its own mod.json and DLL.

Console
-------
Press ~ in game to open the console. Type "help" for commands.

Logs
----
logs/loader.log (rotated to loader.log.old at 8 MB).

Troubleshooting
---------------
If the game crashes while plugins load, start it once more: the loader detects
the previous crash and skips plugins for that run. You can also set
safe_mode = true in config/loader.ini.
"""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build-dir", default="build-win")
    parser.add_argument("--out", default="dist")
    args = parser.parse_args()

    build = os.path.join(ROOT, args.build_dir)
    loader_dll = os.path.join(build, "loader", "dwmapi.dll")
    if not os.path.isfile(loader_dll):
        print("loader DLL not found: %s (build first)" % loader_dll, file=sys.stderr)
        return 1

    target = os.path.join(ROOT, args.out, "SN2Loader")
    if os.path.isdir(target):
        shutil.rmtree(target)
    os.makedirs(os.path.join(target, "mods"))
    os.makedirs(os.path.join(target, "logs"))
    os.makedirs(os.path.join(target, "config"))

    shutil.copy2(loader_dll, os.path.join(target, "dwmapi.dll"))
    with open(os.path.join(target, "config", "loader.ini"), "w",
              encoding="utf-8", newline="\n") as f:
        f.write(DEFAULT_INI)
    with open(os.path.join(target, "README.txt"), "w",
              encoding="utf-8", newline="\n") as f:
        f.write(README)
    with open(os.path.join(target, "mods", "README.txt"), "w",
              encoding="utf-8", newline="\n") as f:
        f.write("Put each plugin in its own folder: mods/<id>/mod.json + <id>.dll\n")

    archive = os.path.join(ROOT, args.out, "SN2Loader")
    total = 0
    for root, _, files in os.walk(target):
        total += len(files)
    print("packaged %s (%d files)" % (archive, total))
    return 0


if __name__ == "__main__":
    sys.exit(main())
