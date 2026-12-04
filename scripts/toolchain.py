#!/usr/bin/env python3
"""Reproducible local Arduino toolchain; does not change global IDE settings."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess
import tarfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'work'
CLI = WORK/'arduino-cli'
CONFIG = WORK/'arduino-cli.yaml'
BOARD = 'm5stack:esp32:m5stack_chain_captain:PSRAM=opi,PartitionScheme=custom,DebugLevel=error'
LIBRARIES = {
    'M5Unified': ('https://github.com/m5stack/M5Unified.git','fb20bf98cf73416bf15e004cd4b2237972900f7d'),
    'M5GFX': ('https://github.com/m5stack/M5GFX.git','504242a08f9f0518455596316cd83e92c66aeb10'),
    'WebSockets': ('https://github.com/Links2004/arduinoWebSockets.git','1c77130ce7aa299a20a4d72b75cd371c6f711fad'),
}

def run(*args, **kwargs):
    return subprocess.run([str(a) for a in args],check=True,cwd=ROOT,**kwargs)

def cli(*args, **kwargs):
    return run(CLI,*args,'--config-file',CONFIG,**kwargs)

def configure():
    WORK.mkdir(exist_ok=True)
    CONFIG.write_text('board_manager:\n  additional_urls:\n    - https://static-cdn.m5stack.com/resource/arduino/package_m5stack_index.json\n'
        'directories:\n'+''.join(f'  {key}: {json.dumps(str(ROOT/".arduino"/value))}\n'
        for key,value in [('data','data'),('downloads','downloads'),('user','user')]))

def setup():
    configure()
    if not CLI.exists():
        system={'Darwin':'macOS','Linux':'Linux'}.get(platform.system())
        arch={'arm64':'ARM64','aarch64':'ARM64','x86_64':'64bit'}.get(platform.machine())
        if not system or not arch: raise SystemExit('Install arduino-cli 1.6.0 into work/arduino-cli for this OS.')
        archive=WORK/'arduino-cli.tar.gz'
        urllib.request.urlretrieve(f'https://downloads.arduino.cc/arduino-cli/arduino-cli_1.6.0_{system}_{arch}.tar.gz',archive)
        with tarfile.open(archive) as tar:
            member=tar.getmember('arduino-cli')
            with tar.extractfile(member) as source: CLI.write_bytes(source.read())
        CLI.chmod(0o755)
    version=json.loads(cli('version','--format','json',capture_output=True,text=True).stdout)
    if version['VersionString'] != '1.6.0': raise SystemExit('Expected arduino-cli 1.6.0; remove work/arduino-cli and run setup again.')
    if not (ROOT/'.arduino/data/packages/m5stack/hardware/esp32/3.3.10').exists():
        cli('core','update-index'); cli('core','install','m5stack:esp32@3.3.10')
    for name,(url,revision) in LIBRARIES.items():
        folder=WORK/name
        if not folder.exists():
            run('git','init',folder); run('git','-C',folder,'remote','add','origin',url)
            run('git','-C',folder,'fetch','--depth','1','origin',revision)
            run('git','-C',folder,'checkout','--detach',revision)
        actual=run('git','-C',folder,'rev-parse','HEAD',capture_output=True,text=True).stdout.strip()
        if actual != revision: raise SystemExit(f'{name} is not at the pinned revision; preserve your edits before replacing it.')
    props=ROOT/'.arduino/user/libraries/ArduinoJson/library.properties'
    if not props.exists() or 'version=7.4.2' not in props.read_text(): cli('lib','install','ArduinoJson@7.4.2')
    print('Pinned C++ toolchain ready.')

def build():
    configure()
    # This board package inherits a 4 MB default; the physical Captain has 16 MB.
    cli('compile','--fqbn',BOARD,'--libraries',WORK,'--build-path',ROOT/'build',
        '--build-property','compiler.cpp.extra_flags=-DWEBSOCKETS_MAX_DATA_SIZE=131072 -DBOARD_ID=32',
        '--build-property','build.flash_size=16MB',ROOT/'firmware/voice_assistant')
    for name in ['voice_assistant.ino.bin','voice_assistant.ino.bootloader.bin']:
        data=(ROOT/'build'/name).read_bytes()
        if data[0]!=0xE9 or data[3]>>4!=4:
            raise SystemExit(f'{name} must declare 16 MiB flash in its image header')
    if (ROOT/'build/voice_assistant.ino.bin').stat().st_size>0x600000:
        raise SystemExit('Firmware exceeds its 6 MiB application partition')
    print('Verified 16 MiB image headers and application partition size.')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command',choices=['setup','build','flash'])
    parser.add_argument('--port')
    args=parser.parse_args()
    if args.command=='setup': setup()
    elif args.command=='build': build()
    else:
        configure()
        if not args.port: parser.error('flash requires --port')
        cli('upload','--fqbn',BOARD,'--port',args.port,'--upload-property','upload.speed=230400',
            '--input-dir',ROOT/'build',ROOT/'firmware/voice_assistant')
