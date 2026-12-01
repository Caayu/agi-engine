# The Northern Valley: sounds prepared offline from CC0 recordings (OpenGameArt; see assets/LICENSES.md).
#   blender -b --factory-startup --python valley_sounds.py -- <downloads> <assets/valley/sound>
# Uses only Blender's own audio library (audaspace) to read OGG/MP3/FLAC/WAV and write 16-bit PCM WAV,
# mono at 22 050 Hz (what the engine's mixer reads). Loops get their last second cross-faded
# into their first, so they repeat without a seam.
import aud, os, sys

argv = sys.argv[sys.argv.index('--') + 1:]
SRC, OUT = argv[0], argv[1]
os.makedirs(OUT, exist_ok=True)
RATE = 22050


def load(rel):
    s = aud.Sound(os.path.join(SRC, rel))
    return s.resample(RATE, False).rechannel(1)


def seconds(s):
    return s.length / float(s.specs[0])


def write(s, name, volume=1.0):
    path = os.path.join(OUT, name + '.wav')
    s.volume(volume).write(path, rate=RATE, channels=aud.CHANNELS_MONO, format=aud.FORMAT_S16,
                           container=aud.CONTAINER_WAV, codec=aud.CODEC_PCM)
    print('WROTE', name, round(seconds(aud.Sound(path)), 2), 's')


def loop(rel, name, start, length, fade=1.5, volume=1.0):
    s = load(rel)
    total = seconds(s)
    if start + length + fade > total:
        length = max(4.0, total - start - fade - 0.05)
    seg = s.limit(start, start + length + fade)
    head = seg.limit(0, fade).fadein(0, fade)
    tail = seg.limit(length, length + fade).fadeout(0, fade)
    body = seg.limit(fade, length)
    write(head.mix(tail).join(body), name, volume)


# ambience beds
loop('tinyworlds_forest_ambience.mp3', 'forest', 0.0, 40.0)
loop('spring_birds_wind_ambient.ogg', 'meadow', 2.0, 44.0)
loop('someweirdo_windy_ambiance.ogg', 'wind', 10.0, 40.0, fade=3.0)
loop('pagdev_fireplace.wav', 'hearth', 3.0, 24.0)
forge = load('pagdev_fireplace.wav').pitch(1.12)  # a smaller, brighter fire: the same recording, faster
fl = seconds(forge)
write(forge.limit(0, 1.5).fadein(0, 1.5).mix(forge.limit(fl - 1.5, fl).fadeout(0, 1.5)).join(forge.limit(1.5, fl - 1.5)), 'forge', 0.8)
# the lake: the short wave takes one after another, softened
waves = load('waves_01.flac').join(load('waves_03.flac')).join(load('waves_03.flac')).join(load('waves_01.flac'))
w = seconds(waves)
head = waves.limit(0, 1.0).fadein(0, 1.0)
write(head.mix(waves.limit(w - 1.0, w).fadeout(0, 1.0)).join(waves.limit(1.0, w - 1.0)), 'lake', 0.8)
# footsteps: earth (the sand takes of the pack) and stone; wood is stone played lower by the game
for side in 'LR':
    for i in (1, 2, 3):
        write(load(f'Fantozzi-footsteps/ogg/Fantozzi-Sand{side}{i}.ogg'), f'step_earth_{side.lower()}{i}')
        write(load(f'Fantozzi-footsteps/ogg/Fantozzi-Stone{side}{i}.ogg'), f'step_stone_{side.lower()}{i}')
