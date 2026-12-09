"""Locate the Subnautica 2 install (exe + optional PDB) without hardcoding paths.

Resolution order, first hit wins:

  1. $SN2_DIR       - the Binaries/Win64 directory itself
  2. $SN2_GAME_DIR  - the install root (the directory holding version.json)
  3. Steam library discovery - libraryfolders.vdf + appmanifest_1962700.acf

Both variables may point at any level of the tree; this module walks up and
down from whatever it is given until it finds the game executable.
"""

import os
import re
import sys

APP_ID = "1962700"
EXE_NAME = "Subnautica2-Win64-Test.exe"
PDB_NAME = "Subnautica2-Win64-Test.pdb"
BIN_REL = os.path.join("Subnautica2", "Binaries", "Win64")


def _steam_roots():
    roots = []
    try:
        import winreg

        for hive, key in (
            (winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam"),
            (winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\WOW6432Node\Valve\Steam"),
            (winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\Valve\Steam"),
        ):
            for value in ("SteamPath", "InstallPath"):
                try:
                    with winreg.OpenKey(hive, key) as k:
                        path = winreg.QueryValueEx(k, value)[0]
                        if path:
                            roots.append(os.path.normpath(path))
                except OSError:
                    pass
    except ImportError:
        pass

    for drive in "CDEFGH":
        roots.append(rf"{drive}:\Steam")
        roots.append(rf"{drive}:\Program Files (x86)\Steam")

    seen, out = set(), []
    for root in roots:
        low = root.lower()
        if low not in seen and os.path.isdir(root):
            seen.add(low)
            out.append(root)
    return out


def _library_folders(steam_root):
    libs = [steam_root]
    vdf = os.path.join(steam_root, "steamapps", "libraryfolders.vdf")
    try:
        with open(vdf, "r", encoding="utf-8", errors="replace") as f:
            text = f.read()
    except OSError:
        return libs
    for match in re.finditer(r'"path"\s+"([^"]+)"', text):
        path = match.group(1).replace("\\\\", "\\")
        if os.path.isdir(path) and path.lower() not in {x.lower() for x in libs}:
            libs.append(path)
    return libs


def _expand(path):
    path = os.path.abspath(path)
    yield path
    if os.path.isfile(path):
        yield os.path.dirname(path)
    for _ in range(6):
        yield os.path.join(path, BIN_REL)
        yield path
        parent = os.path.dirname(path)
        if parent == path:
            break
        path = parent


def _candidates():
    for var in ("SN2_DIR", "SN2_GAME_DIR"):
        raw = os.environ.get(var)
        if not raw:
            continue
        yield from _expand(os.path.expandvars(os.path.expanduser(raw)))

    for steam in _steam_roots():
        for lib in _library_folders(steam):
            yield os.path.join(lib, "steamapps", "common", "Subnautica2", BIN_REL)
            yield os.path.join(lib, "steamapps", "common", "Subnautica2")


def game_dir():
    """Absolute path to the directory holding the game exe.

    Raises RuntimeError listing what was tried when the install is missing.
    """
    tried = []
    for candidate in _candidates():
        if not candidate:
            continue
        candidate = os.path.normpath(candidate)
        if candidate in tried:
            continue
        tried.append(candidate)
        if os.path.isfile(os.path.join(candidate, EXE_NAME)):
            return candidate

    shown = "\n  ".join(tried[:12])
    raise RuntimeError(
        "Subnautica 2 install not found.\n"
        "Set SN2_GAME_DIR to the install root, e.g.\n"
        r'  set SN2_GAME_DIR=C:\Program Files (x86)\Steam\steamapps\common\Subnautica2'
        "\n(or SN2_DIR to the Binaries\\Win64 folder).\n"
        f"Looked in:\n  {shown}"
    )


def exe_path():
    return os.path.join(game_dir(), EXE_NAME)


def pdb_path():
    return os.path.join(game_dir(), PDB_NAME)


if __name__ == "__main__":
    try:
        directory = game_dir()
    except RuntimeError as exc:
        print(exc, file=sys.stderr)
        raise SystemExit(1)
    print(f"game dir : {directory}")
    print(f"exe      : {exe_path()}  ({'found' if os.path.isfile(exe_path()) else 'MISSING'})")
    print(f"pdb      : {pdb_path()}  ({'found' if os.path.isfile(pdb_path()) else 'MISSING'})")
