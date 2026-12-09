"""Assemble installable packages.

    python tools/package.py                        # loader only
    python tools/package.py --plugin ../sn2-lan-plugin   # loader + plugin
    python tools/package.py --plugin ../sn2-lan-plugin --plugin-only

Outputs (under dist/):

    SN2Loader-<loader version>.zip          loader, drop-in install
    SN2LAN-<plugin version>.zip             plugin only (mods/sn2-lan/...)
    SN2-<loader version>-with-SN2LAN.zip    loader + plugin, ready to copy

Every zip has the same layout the game expects under
`Subnautica2/Binaries/Win64/`, so it can be extracted straight into place.
"""

import argparse
import json
import os
import shutil
import sys
import zipfile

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
SN2Loader {version}
===================

Install
-------
Extract this archive into:

    <Steam>/steamapps/common/Subnautica2/Subnautica2/Binaries/Win64/

so that dwmapi.dll sits next to Subnautica2-Win64-Test.exe.

Uninstall: delete dwmapi.dll. The game itself is untouched.

Plugins
-------
Each plugin lives in mods/<id>/ with its own mod.json and DLL.

Console
-------
Press ~ in game, type "help".

Logs
----
logs/loader.log (rotated to loader.log.old at 8 MB).

Troubleshooting
---------------
If the game crashes while plugins load, start it once more: the loader notices
the previous crash and skips plugins for that run. You can also set
safe_mode = true in config/loader.ini.

Requires the Steam "experimental" build the loader was built against.
"""


def loader_version():
    import re
    with open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8") as f:
        match = re.search(r"project\([^)]*VERSION\s+([0-9][0-9.]*)", f.read())
    return match.group(1) if match else "0.0.0"


def loader_dll(build_dir):
    probe = os.path.join(ROOT, build_dir, "loader", "dwmapi.dll")
    if not os.path.isfile(probe):
        raise SystemExit("loader DLL not found: %s (build first)" % probe)
    return probe


def read_manifest(plugin_dir):
    with open(os.path.join(plugin_dir, "mod.json"), encoding="utf-8") as f:
        return json.load(f)


def build_loader_tree(target, version, dll):
    os.makedirs(os.path.join(target, "mods"), exist_ok=True)
    os.makedirs(os.path.join(target, "logs"), exist_ok=True)
    os.makedirs(os.path.join(target, "config"), exist_ok=True)
    shutil.copy2(dll, os.path.join(target, "dwmapi.dll"))
    with open(os.path.join(target, "config", "loader.ini"), "w",
              encoding="utf-8", newline="\n") as f:
        f.write(DEFAULT_INI)
    with open(os.path.join(target, "README.txt"), "w",
              encoding="utf-8", newline="\n") as f:
        f.write(README.format(version=version))
    with open(os.path.join(target, "mods", "README.txt"), "w",
              encoding="utf-8", newline="\n") as f:
        f.write("Each plugin goes in its own folder: mods/<id>/mod.json + <id>.dll\n")


def build_plugin_tree(target, plugin_dir, manifest):
    plugin_root = os.path.join(target, "mods", manifest["id"])
    os.makedirs(plugin_root, exist_ok=True)
    dll_name = manifest.get("dll", manifest["id"] + ".dll")
    candidates = [
        os.path.join(plugin_dir, "build-win", dll_name),
        os.path.join(plugin_dir, "build", dll_name),
    ]
    dll = next((path for path in candidates if os.path.isfile(path)), None)
    if dll is None:
        raise SystemExit("plugin DLL not found in %s (build first)" % plugin_dir)
    shutil.copy2(dll, os.path.join(plugin_root, dll_name))
    shutil.copy2(os.path.join(plugin_dir, "mod.json"),
                 os.path.join(plugin_root, "mod.json"))
    example = os.path.join(plugin_dir, "sn2lan.ini.example")
    if os.path.isfile(example):
        shutil.copy2(example, os.path.join(plugin_root, "sn2lan.ini.example"))
    readme = os.path.join(plugin_dir, "README.md")
    if os.path.isfile(readme):
        shutil.copy2(readme, os.path.join(plugin_root, "README.md"))


def make_zip(source_dir, zip_path):
    """Archive the directory contents at the zip root.

    The game expects these files directly under Binaries/Win64, so extracting
    the archive into that directory must not create an extra folder.
    """
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as archive:
        for root, _, files in os.walk(source_dir):
            for name in files:
                full = os.path.join(root, name)
                arc = os.path.relpath(full, source_dir)
                archive.write(full, arc.replace(os.sep, "/"))
    return zip_path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build-dir", default="build-win")
    parser.add_argument("--plugin", default=None, help="plugin repository root")
    parser.add_argument("--plugin-only", action="store_true")
    parser.add_argument("--out", default="dist")
    args = parser.parse_args()

    version = loader_version()
    out = os.path.join(ROOT, args.out)
    os.makedirs(out, exist_ok=True)
    staging = os.path.join(out, "_staging")
    if os.path.isdir(staging):
        shutil.rmtree(staging)

    manifest = None
    if args.plugin:
        manifest = read_manifest(args.plugin)

    if not args.plugin_only:
        loader_tree = os.path.join(staging, "SN2Loader")
        build_loader_tree(loader_tree, version, loader_dll(args.build_dir))
        zip_path = make_zip(loader_tree, os.path.join(out, "SN2Loader-%s.zip" % version))
        print("wrote %s" % zip_path)

    if manifest is not None:
        plugin_tree = os.path.join(staging, "SN2LAN")
        build_plugin_tree(plugin_tree, args.plugin, manifest)
        zip_path = make_zip(plugin_tree, os.path.join(out, "SN2LAN-%s.zip" % manifest["version"]))
        print("wrote %s" % zip_path)

        combined = os.path.join(staging, "SN2-combined")
        build_loader_tree(combined, version, loader_dll(args.build_dir))
        build_plugin_tree(combined, args.plugin, manifest)
        zip_path = make_zip(
            combined, os.path.join(out, "SN2-%s-with-SN2LAN.zip" % version))
        print("wrote %s" % zip_path)

    shutil.rmtree(staging, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
