#!/usr/bin/env python3
"""Writes the songs of the folder "0 Beginner": well-known tunes of the public domain, arranged for Symphonium.
The left hand plays one long note at a time, and the hands hardly move. Run it again after a change.

A song is a list of bars, with the right hand / the left hand. A note is its name, its octave (C4 is the middle C)
and, after a colon, its duration in beats if it is not 1.
"""
from pathlib import Path

from bass_exercises import TICKS, chunk, meta, number

NAMES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}

LAMB = ["E4 D4 C4 D4 / C3:4", "E4 E4 E4:2 / C3:4", "D4 D4 D4:2 / G3:4", "E4 G4 G4:2 / C3:4",
        "E4 D4 C4 D4 / C3:4", "E4 E4 E4 E4 / C3:4", "D4 D4 E4 D4 / G3:4", "C4:4 / C3:4"]

MOON = ["C4 C4 C4 D4 / C3:4", "E4:2 D4:2 / C3:2 G3:2", "C4 E4 D4 D4 / C3:2 G3:2", "C4:4 / C3:4"]
MOON_MIDDLE = ["D4 D4 D4 D4 / G3:4", "A3:2 A3:2 / F3:4", "D4 C4 B3 A3 / D3:4", "G3:4 / D3:4"]

STAR = ["C4 C4 G4 G4 / C3:2 E3:2", "A4 A4 G4:2 / F3:2 E3:2", "F4 F4 E4 E4 / D3:2 C3:2", "D4 D4 C4:2 / G3:2 C3:2"]
STAR_MIDDLE = ["G4 G4 F4 F4 / C3:2 G3:2", "E4 E4 D4:2 / C3:2 G3:2"]

JACQUES = ["C4 D4 E4 C4 / C3:4", "E4 F4 G4:2 / C3:4", "G4:.5 A4:.5 G4:.5 F4:.5 E4 C4 / C3:4", "C4 G3 C4:2 / C3:4"]

JOY = ["E4 E4 F4 G4 / C3:4", "G4 F4 E4 D4 / G3:4", "C4 C4 D4 E4 / C3:4"]
JOY_OPEN, JOY_CLOSED = ["E4:1.5 D4:.5 D4:2 / G3:4"], ["D4:1.5 C4:.5 C4:2 / G3:2 C3:2"]
JOY_MIDDLE = ["D4 D4 E4 C4 / G3:2 C3:2", "D4 E4:.5 F4:.5 E4 C4 / G3:2 C3:2", "D4 E4:.5 F4:.5 E4 D4 / G3:2 C3:2", "C4 D4 G3:2 / C3:2 D3:2"]

BELLS = ["E4 E4 E4:2 / C3:4", "E4 E4 E4:2 / C3:4", "E4 G4 C4:1.5 D4:.5 / C3:4", "E4:4 / C3:4",
         "F4 F4 F4:1.5 F4:.5 / F3:4", "F4 E4 E4 E4:.5 E4:.5 / C3:4"]

# name: tempo, bars
SONGS = {
    "Traditional - Mary Had a Little Lamb": (80, LAMB * 2),
    "Traditional - Au clair de la lune": (80, MOON * 2 + MOON_MIDDLE + MOON),
    "Traditional - Twinkle, Twinkle, Little Star": (80, STAR + STAR_MIDDLE * 2 + STAR),
    "Traditional - Frere Jacques": (80, [bar for bar in JACQUES for _ in range(2)] * 2),
    "Beethoven - Ode to Joy": (90, JOY + JOY_OPEN + JOY + JOY_CLOSED + JOY_MIDDLE + JOY + JOY_CLOSED),
    "Pierpont - Jingle Bells": (100, BELLS + ["E4 D4 D4 E4 / D3:4", "D4:2 G4:2 / G3:4"] + BELLS + ["G4 G4 F4 D4 / G3:4", "C4:4 / C3:4"]),
}


def hand(name, channel, bars):
    track = bytearray(number(0) + meta(0x03, name))
    for bar in bars:
        notes = [(note.split(":") + ["1"])[:2] for note in bar.split()]
        assert sum(float(duration) for _, duration in notes) == 4, bar
        for note, duration in notes:
            pitch, ticks = NAMES[note[0]] + 12 * (int(note[1]) + 1), round(float(duration) * TICKS)
            silence = TICKS // 10  # to hear the repeated notes
            track += number(0) + bytes([0x90 + channel, pitch, 80 - 15 * channel]) + number(ticks - silence) + bytes([0x80 + channel, pitch, 0])
            track += number(silence) + meta(0x01, b"")  # the next note starts from here
    return chunk(b"MTrk", bytes(track + number(0) + meta(0x2F, b"")))


def midi(tempo, bars):
    right, left = zip(*(bar.split(" / ") for bar in bars))
    events = (meta(0x51, round(60e6 / tempo).to_bytes(3, "big")), meta(0x58, bytes([4, 2, 24, 8])), meta(0x2F, b""))
    tracks = [chunk(b"MTrk", b"".join(number(0) + event for event in events)), hand(b"Right hand", 0, right), hand(b"Left hand", 1, left)]
    return chunk(b"MThd", b"".join(n.to_bytes(2, "big") for n in (1, len(tracks), TICKS))) + b"".join(tracks)


if __name__ == "__main__":
    folder = Path(__file__).parent / "0 Beginner"
    folder.mkdir(exist_ok=True)
    for name, (tempo, bars) in SONGS.items():
        (folder / f"{name}.mid").write_bytes(midi(tempo, bars))
