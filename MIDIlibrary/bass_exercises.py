#!/usr/bin/env python3
"""Writes the exercises of the folder "Bass exercises", for a 4-string bass. Run it again after a change.

The string and the fret of each note are written too, like addPlace() in src/songnotes.cpp does.
"""
from pathlib import Path

TICKS = 480  # per quarter note
E, A, D, G = range(4)
OPEN = [28, 33, 38, 43]


def line(places, duration=1):
    """Notes of the same duration, one after the other: (string, fret, duration in quarter notes)"""
    return [(string, fret, duration) for string, fret in places]


def up_and_down(places):
    return places + places[-2::-1]


def major(string, fret):
    return [(string, fret), (string + 1, fret - 1), (string + 1, fret + 2), (string + 2, fret + 2)]


def minor(string, fret):
    return [(string, fret), (string, fret + 3), (string + 1, fret + 2), (string + 2, fret + 2)]


def octave(string, fret):
    return [(string, fret), (string + 1, fret + 2), (string + 2, fret + 2), (string + 1, fret + 2)]


def walk(string, fret):  # root, third, fifth, sixth
    return [(string, fret), (string + 1, fret - 1), (string + 1, fret + 2), (string + 2, fret - 1)]


def spider():
    notes = []
    for low in (E, A, D):
        notes += [(low, 1), (low + 1, 2), (low, 3), (low + 1, 4), (low + 1, 1), (low, 2), (low + 1, 3), (low, 4)]
    return notes + notes[::-1]


def rhythms():
    notes = []
    for string, fret in ((A, 3), (E, 5)):
        for bar in ([1] * 4, [.5] * 8, [1, .5, .5] * 2, [.5, .25, .25] * 4, [.75, .25] * 4, [.25] * 16, [2, 2]):
            notes += [(string, fret, duration) for duration in bar]
    return notes


CHORDS = [(A, 3), (E, 5), (E, 1), (E, 3)]  # C, Am, F, G
C_MAJOR = [(A, 3), (A, 5), (D, 2), (D, 3), (D, 5), (G, 2), (G, 4), (G, 5)]
A_MINOR = [(E, 5), (E, 7), (E, 8), (A, 5), (A, 7), (A, 8), (D, 5), (D, 7)]
PENTATONIC = [(E, 5), (E, 8), (A, 5), (A, 7), (D, 5), (D, 7), (G, 5), (G, 7)]
BLUES = [(E, 5)] * 4 + [(A, 5)] * 2 + [(E, 5)] * 2 + [(A, 7), (A, 5), (E, 5), (A, 7)]

# name: tempo, notes
EXERCISES = {
    "Open strings": (70, line([(s, 0) for s in (E, A, D, G, G, D, A, E) for _ in range(4)])),
    "One finger per fret": (70, line([(s, f) for s in (E, A, D, G) for f in (1, 2, 3, 4)] + [(s, f) for s in (G, D, A, E) for f in (4, 3, 2, 1)])),
    "C major scale": (70, line(up_and_down(C_MAJOR) + [(A, 3)]) * 2),
    "A minor scale": (70, line(up_and_down(A_MINOR) + [(E, 5)]) * 2),
    "A minor pentatonic scale": (80, line(up_and_down(PENTATONIC) + [(E, 5)], .5) * 4),
    "String skipping": (70, line([(E, 3), (D, 5), (E, 3), (D, 5), (A, 3), (G, 5), (A, 3), (G, 5), (E, 5), (D, 7), (E, 5), (D, 7), (A, 5), (G, 7), (A, 5), (G, 7)], .5) * 4),
    "Rhythms on one note": (70, rhythms()),
    "Root, fifth and octave": (80, line([p for c in CHORDS for p in octave(*c) * 2], .5) * 4),
    "Arpeggios": (70, line([p for c, shape in zip(CHORDS, (major, minor, major, major)) for p in shape(*c) + shape(*c)[::-1]], .5) * 4),
    "Spider": (80, line(spider(), .5) * 2),
    "Walking bass, blues in A": (90, line([p for c in BLUES for p in walk(*c)]) * 2 + [(E, 5, 4)]),
    "Endurance": (100, line([p for c in CHORDS for p in [c] * 6 + [(c[0] + 1, c[1] + 2)] * 2], .5) * 8),
}


def number(value):  # variable length
    data = [value & 0x7F]
    while value := value >> 7:
        data.insert(0, value & 0x7F | 0x80)
    return bytes(data)


def meta(kind, content):
    return bytes([0xFF, kind]) + number(len(content)) + content


def chunk(name, content):
    return name + len(content).to_bytes(4, "big") + content


def midi(tempo, notes):
    track = bytearray()
    for event in (meta(0x03, b"Bass"), meta(0x51, round(60e6 / tempo).to_bytes(3, "big")), meta(0x58, bytes([4, 2, 24, 8])), bytes([0xC0, 33])):
        track += number(0) + event
    for string, fret, duration in notes:
        pitch, ticks = OPEN[string] + fret, round(duration * TICKS)
        silence = ticks // 10
        track += number(0) + meta(0x7F, b"\x7dSymphoniumPlace" + bytes([pitch, string, len(OPEN), fret]))
        track += number(0) + bytes([0x90, pitch, 90]) + number(ticks - silence) + bytes([0x80, pitch, 0])
        track += number(silence) + meta(0x01, b"")  # the next note starts from here
    track += number(0) + meta(0x2F, b"")
    return chunk(b"MThd", b"".join(n.to_bytes(2, "big") for n in (0, 1, TICKS))) + chunk(b"MTrk", bytes(track))


if __name__ == "__main__":
    folder = Path(__file__).parent / "Bass exercises"
    folder.mkdir(exist_ok=True)
    for index, (name, (tempo, notes)) in enumerate(EXERCISES.items(), 1):
        (folder / f"{index:02} {name}.mid").write_bytes(midi(tempo, notes))
