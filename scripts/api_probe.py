#!/usr/bin/env python3
"""Validate the API key and exact firmware session settings from this computer."""
import argparse
import asyncio
import base64
import json
from pathlib import Path
import wave
from websockets.asyncio.client import connect
from device import env_values, ROOT

async def probe(audio=False):
    values=env_values(); key=values.get('OPENAI_API_KEY')
    if not key: raise RuntimeError('Set OPENAI_API_KEY in .env first')
    model=values.get('OPENAI_MODEL') or 'gpt-realtime'
    async with connect('wss://api.openai.com/v1/realtime?model='+model,
        additional_headers={'Authorization':'Bearer '+key},open_timeout=15) as socket:
        await socket.send(json.dumps({'type':'session.update','session':{
            'type':'realtime','output_modalities':['audio'],'max_output_tokens':1024,
            'audio':{'input':{'format':{'type':'audio/pcm','rate':24000},'turn_detection':None,
                             'noise_reduction':{'type':'near_field'}},
                     'output':{'format':{'type':'audio/pcm','rate':24000},'voice':values.get('OPENAI_VOICE') or 'marin'}}}}))
        pcm=bytearray(); ready=False
        async with asyncio.timeout(40):
            async for raw in socket:
                event=json.loads(raw); kind=event['type']
                if kind=='error': raise RuntimeError(event['error'].get('message','API error'))
                if kind=='session.updated':
                    print('PASS: Realtime session, voice and 24 kHz push-to-talk configuration')
                    if not audio: return
                    await socket.send(json.dumps({'type':'response.create','response':{
                        'instructions':'Say exactly: Captain is ready. Then stop.','metadata':{'turn':'probe'}}}))
                    ready=True
                elif kind=='response.output_audio.delta': pcm.extend(base64.b64decode(event['delta']))
                elif ready and kind=='response.done':
                    response=event['response']
                    if response['status']!='completed': raise RuntimeError(str(response.get('status_details')))
                    if not pcm: raise RuntimeError('No audio generated')
                    path=ROOT/'work/api-probe.wav'; path.parent.mkdir(exist_ok=True)
                    with wave.open(str(path),'wb') as wav:
                        wav.setparams((1,2,24000,0,'NONE','not compressed')); wav.writeframes(pcm)
                    print(f'PASS: Billed audio response received ({len(pcm)//2} samples); saved {path}')
                    return
        raise RuntimeError('Timed out waiting for API response')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--audio',action='store_true',help='Generate a short billed audio response')
    args=parser.parse_args()
    asyncio.run(probe(args.audio))
