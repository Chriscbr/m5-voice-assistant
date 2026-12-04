#!/usr/bin/env python3
"""Run the platform-independent audio, startup, and font checks with sanitizers."""
from pathlib import Path
import subprocess
ROOT = Path(__file__).resolve().parents[1]
(ROOT/'work').mkdir(exist_ok=True)
subprocess.run(['c++','-std=c++17','-Wall','-Wextra','-Werror','-g','-fsanitize=address,undefined',
    '-I'+str(ROOT/'firmware/voice_assistant'),str(ROOT/'tests/core_test.cpp'),'-o',str(ROOT/'work/core_test')],check=True)
subprocess.run([str(ROOT/'work/core_test')],check=True)
subprocess.run(['c++','-std=c++17','-Wall','-Wextra','-Werror','-g','-fsanitize=address,undefined',
    '-I'+str(ROOT/'firmware/voice_assistant'),'-I'+str(ROOT/'.arduino/user/libraries/ArduinoJson/src'),
    str(ROOT/'tests/network_test.cpp'),'-o',str(ROOT/'work/network_test')],check=True)
subprocess.run([str(ROOT/'work/network_test')],check=True)
