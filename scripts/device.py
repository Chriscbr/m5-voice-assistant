#!/usr/bin/env python3
"""USB provisioning, diagnostics, screenshots, and full-flash backup/restore."""
import argparse
import hashlib
import json
import os
import re
from pathlib import Path
import subprocess
import sys
import time
import serial
from serial.tools.list_ports import comports

ROOT=Path(__file__).resolve().parents[1]
DEFAULT_SNAPSHOT=ROOT/'work/device-backup/flash-snapshot.bin'

def port_name(value=None):
    if value and value!='auto': return value
    ports=[p.device for p in comports() if p.vid==0x303a]
    if len(ports)!=1: raise RuntimeError('Connect one Chain Captain by USB, or pass --port /dev/cu.usbmodem...')
    return ports[0]

def connect(port):
    stream=serial.Serial(baudrate=115200,timeout=.25,write_timeout=5)
    # Keep DTR/RTS asserted: toggling them low on this native USB device resets it.
    stream.port=port; stream.open()
    time.sleep(1.2)  # Let USB enumeration / a board reset finish before sending setup.
    return stream

def env_values():
    values={}
    path=ROOT/'.env'
    if path.exists():
        path.chmod(0o600)
        for line in path.read_text().splitlines():
            line=line.strip()
            if not line or line.startswith('#'): continue
            if line.startswith('export '): line=line[7:]
            if '=' not in line: raise RuntimeError('Each .env entry must be NAME=value')
            key,value=line.split('=',1)
            values[key.strip()]=value.strip().strip('\"').strip("'")
    for key in ['OPENAI_API_KEY','WIFI_SSID','WIFI_PASSWORD','OPENAI_MODEL','OPENAI_VOICE']:
        if key in os.environ: values[key]=os.environ[key]
    return values

def command(port,body,prefix,timeout=10):
    with connect(port) as stream:
        stream.write(b'\n'); time.sleep(.12); stream.reset_input_buffer()
        wire=json.dumps(body).encode()+b'\n'
        for offset in range(0,len(wire),64):
            stream.write(wire[offset:offset+64]); time.sleep(.03)
        deadline=time.monotonic()+timeout
        while time.monotonic()<deadline:
            line=stream.readline().decode(errors='replace').strip()
            if line.startswith('VOICE_ERROR'): raise RuntimeError(line)
            if line.startswith(prefix): return line[len(prefix):].strip()
    raise RuntimeError(f'Device did not reply with {prefix}; check firmware and USB connection.')

def configuration(values):
    required=['OPENAI_API_KEY','WIFI_SSID','WIFI_PASSWORD']
    missing=[name for name in required if name not in values or (name!='WIFI_PASSWORD' and not values[name])]
    if missing: raise RuntimeError('Set '+', '.join(missing)+' in .env (WIFI_PASSWORD may be blank for an open network).')
    key,ssid,password=values['OPENAI_API_KEY'],values['WIFI_SSID'],values['WIFI_PASSWORD']
    if not key.startswith('sk-') or len(key)>512: raise RuntimeError('OPENAI_API_KEY must be a valid project API key beginning sk-.')
    if not 1<=len(ssid.encode())<=32: raise RuntimeError('WIFI_SSID must be 1-32 bytes.')
    length=len(password.encode())
    if length and not (8<=length<=63 or length==64 and re.fullmatch(r'[0-9a-fA-F]{64}',password)):
        raise RuntimeError('WIFI_PASSWORD must be 8-63 bytes, a 64-digit hex key, or empty for an open network.')
    model=values.get('OPENAI_MODEL') or 'gpt-realtime'
    voice=values.get('OPENAI_VOICE') or 'marin'
    for name,value in [('OPENAI_MODEL',model),('OPENAI_VOICE',voice)]:
        if not re.fullmatch(r'[A-Za-z0-9_.-]{1,80}',value): raise RuntimeError('Invalid '+name)
    return {'op':'configure','ssid':ssid,'password':password,'api_key':key,'model':model,'voice':voice}

def backup(port,path):
    path=Path(path)
    path.parent.mkdir(parents=True,exist_ok=True)
    checksum=path.with_suffix('.sha256')
    if path.exists():
        if checksum.exists() and path.stat().st_size==0x1000000 and \
           hashlib.sha256(path.read_bytes()).hexdigest()==checksum.read_text().strip():
            print('Verified snapshot already exists; choose a new output path for a new snapshot.'); return
        raise RuntimeError('Output already exists without a valid checksum; choose another output path.')
    from backup_flash import backup_flash
    backup_flash(port,path)
    print('Verified 16 MiB snapshot:',path)

def restore(port,path):
    path=Path(path); checksum=path.with_suffix('.sha256')
    if not path.is_file() or not checksum.exists() or path.stat().st_size!=0x1000000 or \
       hashlib.sha256(path.read_bytes()).hexdigest()!=checksum.read_text().strip():
        raise RuntimeError('Snapshot or checksum is missing or invalid')
    subprocess.run([sys.executable,'-m','esptool','--chip','esp32s3','--port',port,'--baud','230400',
        '--before','no-reset','write-flash','0',str(path)],check=True)

def provision(port):
    command(port,configuration(env_values()),'VOICE_CONFIGURED')
    print('API and Wi-Fi settings saved. The device is restarting.')

def capture(port,path):
    from PIL import Image
    with connect(port) as stream:
        stream.reset_input_buffer(); stream.write(b'{"op":"capture"}\n')
        deadline=time.monotonic()+10
        while time.monotonic()<deadline:
            line=stream.readline()
            if line.startswith(b'VOICE_SCREEN '): break
        else: raise RuntimeError('No screenshot header received')
        size=int(line.split()[1]); data=bytearray(); deadline=time.monotonic()+20
        while len(data)<size and time.monotonic()<deadline: data.extend(stream.read(size-len(data)))
    if len(data)!=240*240*2: raise RuntimeError(f'Incomplete screenshot ({len(data)} bytes)')
    # LGFX stores its native RGB565 framebuffer in display byte order.
    rgb=bytearray()
    for i in range(0,len(data),2):
        value=(data[i]<<8)|data[i+1]
        r,g,b=(value>>11)&31,(value>>5)&63,value&31
        rgb.extend(((r<<3)|(r>>2),(g<<2)|(g>>4),(b<<3)|(b>>2)))
    image=Image.frombytes('RGB',(240,240),bytes(rgb)); path.parent.mkdir(parents=True,exist_ok=True); image.save(path)
    print('Saved',path)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port',default='auto')
    sub=parser.add_subparsers(dest='action',required=True)
    for name in ['check-config','provision','status','reset','tone','mic-test','press','release','speak-test','wifi-setup','wifi-done','networks','reboot']:
        sub.add_parser(name)
    snap=sub.add_parser('backup'); snap.add_argument('path',type=Path,nargs='?',default=DEFAULT_SNAPSHOT)
    restore_parser=sub.add_parser('restore'); restore_parser.add_argument('path',type=Path)
    cap=sub.add_parser('capture'); cap.add_argument('output',type=Path,nargs='?',default=ROOT/'docs/device-screen.png')
    preview=sub.add_parser('preview'); preview.add_argument('state',choices=['idle','listening','thinking','speaking','offline'])
    args=parser.parse_args()
    if args.action=='check-config':
        configuration(env_values()); print('Local API/Wi-Fi configuration is ready.'); return
    port=port_name(args.port)
    if args.action=='backup': backup(port,args.path)
    elif args.action=='provision': provision(port)
    elif args.action=='status': print(json.dumps(json.loads(command(port,{'op':'status'},'VOICE_STATUS')),indent=2))
    elif args.action=='networks': print(json.dumps(json.loads(command(port,{'op':'networks'},'VOICE_NETWORKS')),indent=2))
    elif args.action=='reboot': command(port,{'op':'reboot'},'VOICE_REBOOTING'); print('Device is restarting.')
    elif args.action=='restore': restore(port,args.path)
    elif args.action=='capture': capture(port,args.output)
    elif args.action=='tone': print(command(port,{'op':'tone'},'VOICE_TONE'))
    elif args.action=='mic-test': print(command(port,{'op':'mic_test'},'VOICE_MIC_TEST',8))
    elif args.action=='speak-test': print(command(port,{'op':'speak_test'},'VOICE_PLAYBACK_DONE',30))
    else:
        with connect(port) as stream:
            body={'op':args.action.replace('-','_')}
            if args.action=='preview': body['state']=args.state
            stream.write(json.dumps(body).encode()+b'\n'); stream.flush(); time.sleep(.15)
        print('Sent',args.action)

if __name__=='__main__':
    try: main()
    except (RuntimeError,serial.SerialException,subprocess.CalledProcessError) as e:
        raise SystemExit(str(e)) from None
