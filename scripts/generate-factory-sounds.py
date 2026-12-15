"""Generate MiniDAW's original mono factory sounds and starter presets."""
from pathlib import Path
import math
import random
import struct
import sys

ROOT = Path(sys.argv[1])
RATE = 24000

def wav(category, name, seconds, sample, beats=0):
    count = round(seconds * RATE)
    pcm = bytearray()
    for i in range(count):
        v = max(-1, min(1, sample(i / RATE)))
        pcm.extend(struct.pack("<h", round(v * 32767)))
    def chunk(tag, data):
        return tag + struct.pack("<I", len(data)) + data
    body = b"WAVE" + chunk(b"fmt ", struct.pack("<HHIIHH", 1, 1, RATE, RATE*2, 2, 16))
    if beats:
        acid = struct.pack("<IHHfIHHf", 0, 60, 0, 0.0, beats, 4, 4, beats*60/seconds)
        body += chunk(b"acid", acid)
    body += chunk(b"data", pcm)
    path = ROOT / category / (name + ".wav")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"RIFF" + struct.pack("<I", len(body)) + body)

noise = random.Random(7)
def tone(hz, t):
    return math.sin(math.tau * hz * t)

def kick(t):
    return .82 * math.sin(math.tau * (45*t+2.5*(1-math.exp(-45*t)))) * math.exp(-17*t)

def snare(t):
    return (.44*noise.uniform(-1,1)+.14*tone(170,t))*math.exp(-23*t)

def hats(t):
    return (noise.uniform(-1,1)*.34 + tone(8023,t)*.11) * math.exp(-43*t)

def loop(t, beat_seconds):
    beat = int(t/beat_seconds)
    phase = t % beat_seconds
    return .58*kick(phase) + (.65*snare(phase) if beat in (1,3) else 0) + .42*hats(phase%(beat_seconds/2))

wav("Drums","Deep Kick",.35,kick)
wav("Drums","Dry Snare",.28,snare)
wav("Drums","Closed Hat",.18,hats)
wav("Bass","Sub C2",.7,lambda t: .64*tone(65.406,t)*min(1,t*120)*math.exp(-4*t))
wav("Synths","Triangle C4",.7,lambda t: .56*(2/math.pi)*math.asin(tone(261.626,t))*min(1,t*100)*math.exp(-3*t))
wav("Keys","Soft Bell C4",.9,lambda t: (.37*tone(261.626,t)+.17*tone(523.252,t)+.08*tone(1569.756,t))*min(1,t*190)*math.exp(-4*t))
wav("FX","Falling Sweep",.7,lambda t: .34*math.sin(math.tau*(365*t-237*t*t))*min(1,t*100)*math.exp(-4*t))
for bpm in (90,120,150):
    wav("Loops",f"Four Beat Drums {bpm} BPM",240/bpm,lambda t,bpm=bpm: loop(t,60/bpm),4)
presets = ROOT / "Presets"
presets.mkdir(parents=True, exist_ok=True)
for name, plugin in (("Starter EQ","4bandEq"),("Starter Delay","delay"),("Starter Reverb","reverb")):
    (presets / (name+".minidawpreset")).write_text(
        f'<MINIDAW_PRESET version="1"><PLUGIN type="{plugin}"/></MINIDAW_PRESET>\n', encoding="utf-8")
