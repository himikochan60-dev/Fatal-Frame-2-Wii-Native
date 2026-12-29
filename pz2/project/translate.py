#!/usr/bin/env python3
"""Your own disc's main.dol -> generated/ (the game's program as C++). Run once, in the source folder, after building the translator:
  python3 pz2/project/translate.py <translator program> <disc folder>/sys/main.dol
Nothing of the game is in this repository: generated/ is made on your PC and stays there."""
import os
import re
import shutil
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.dirname(os.path.dirname(here))
tool, dol = map(os.path.abspath, sys.argv[1:3])
with tempfile.TemporaryDirectory(dir=root) as t:
    subprocess.run([sys.executable, os.path.join(here, "patch_dol.py"), dol, os.path.join(t, "main.dol")], check=True)
    subprocess.run([tool, "--dol", os.path.join(t, "main.dol"), "--cfg", os.path.join(here, "hle.cfg"), "--cfg", os.path.join(here, "entries.cfg"), "--out", os.path.join(t, "gen")], check=True)
    with open(os.path.join(t, "gen", "game_sources.cmake"), encoding="utf-8") as f:
        made = re.search(r"CURRENT_LIST_DIR}/(generation_[0-9a-f_]*)", f.read())[1]
    out = os.path.join(root, "generated")
    shutil.rmtree(out, ignore_errors=True)
    shutil.copytree(os.path.join(t, "gen", made), out)
print(len(os.listdir(out)), "files in", out)
