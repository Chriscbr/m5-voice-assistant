#!/usr/bin/env python3
"""Prepare isolated Python dependencies with uv when available."""
from pathlib import Path
import shutil
import subprocess
import sys
root=Path(__file__).resolve().parents[1]
python=root/'.venv/bin/python'
uv=shutil.which('uv')
if not python.exists():
    subprocess.run([uv,'venv','--python','3.13',str(root/'.venv')] if uv else
        [sys.executable,'-m','venv',str(root/'.venv')],check=True)
subprocess.run([uv,'pip','install','--python',str(python),'-r',str(root/'requirements-dev.txt')] if uv else
    [str(python),'-m','pip','install','-r',str(root/'requirements-dev.txt')],check=True)
