"""Save a device flash snapshot with a single in-flight packet and resumable chunks.

Some USB serial/JTAG links stall with esptool's 64-packet read window. This
uses esptool's documented stub protocol with window=1 and verifies the stub's
MD5 for every chunk. Completed chunks survive a disconnect.
"""
import hashlib
import json
from pathlib import Path
import struct
import time
from esptool.targets.esp32s3 import ESP32S3ROM

SIZE=0x1000000
CHUNK=0x10000

def read_chunk(esp,offset,length):
    esp.check_command('read flash',esp.ESP_CMDS['READ_FLASH'],struct.pack('<IIII',offset,length,4096,1))
    data=bytearray()
    while len(data)<length:
        esp._port.timeout=5
        packet=esp.read()
        if len(packet)!=min(4096,length-len(data)): raise RuntimeError('Invalid flash read packet')
        data.extend(packet)
        esp.write(struct.pack('<I',len(data)))
    digest=esp.read()
    if digest!=hashlib.md5(data).digest(): raise RuntimeError('Flash chunk MD5 mismatch')
    return data

def backup_flash(port,destination):
    destination=Path(destination)
    parts=destination.parent/(destination.stem+'-chunks'); parts.mkdir(parents=True,exist_ok=True); parts.chmod(0o700)
    esp=None
    baud=230400
    identity=parts/"device.json"
    for offset in range(0,SIZE,CHUNK):
        path=parts/f'{offset:08x}.bin'; checksum=path.with_suffix('.sha256')
        for attempt in range(5):
            try:
                if esp is None:
                    rom=ESP32S3ROM(port,115200)
                    rom.connect('default-reset',3)
                    esp=rom.run_stub()
                    mac=esp.read_mac().hex()
                    if identity.exists() and json.loads(identity.read_text())['mac']!=mac:
                        raise RuntimeError('Backup chunks belong to another device; preserve this backup folder first')
                    identity.write_text(json.dumps({'mac':mac,'size':SIZE})+'\n'); identity.chmod(0o600)
                    if baud != 115200: esp.change_baud(baud)
                    esp.flash_set_parameters(SIZE)
                # Skip transferring erased sectors only after the device verifies
                # their complete contents against the known all-FF digest.
                expected=esp.flash_md5sum(offset,CHUNK).lower()
                if path.exists() and path.stat().st_size==CHUNK:
                    cached=path.read_bytes()
                    if hashlib.md5(cached).hexdigest()==expected:
                        checksum.write_text(hashlib.sha256(cached).hexdigest()+'\n')
                        break
                erased = b'\xff' * CHUNK
                if expected == hashlib.md5(erased).hexdigest():
                    data = erased
                else:
                    data=read_chunk(esp,offset,CHUNK)
                path.write_bytes(data); path.chmod(0o600)
                checksum.write_text(hashlib.sha256(data).hexdigest()+'\n')
                print(f'BACKUP {offset+CHUNK}/{SIZE} ({(offset+CHUNK)*100//SIZE}%)',flush=True)
                break
            except Exception as error:
                print(f'Backup retry {attempt+1}: {type(error).__name__}: {error}',flush=True)
                baud=115200
                if esp is not None:
                    try: esp.hard_reset()
                    except Exception: pass
                    esp._port.close(); esp=None
                if attempt==4: raise
                time.sleep(.3)
    with destination.open('wb') as target:
        for offset in range(0,SIZE,CHUNK): target.write((parts/f'{offset:08x}.bin').read_bytes())
    destination.chmod(0o600)
    destination.with_suffix('.sha256').write_text(hashlib.sha256(destination.read_bytes()).hexdigest()+'\n')
    if esp is not None:
        esp.hard_reset(); esp._port.close()
    print('Verified full 16 MiB flash backup.',flush=True)

if __name__=='__main__':
    import argparse
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('port');p.add_argument('output',type=Path)
    a=p.parse_args();backup_flash(a.port,a.output)
