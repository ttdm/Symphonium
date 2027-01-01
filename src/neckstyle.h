// How the neck of a bass or a guitar is drawn. No way suits everybody, so the user chooses in the display studio.

#ifndef NECKSTYLE_H
#define NECKSTYLE_H

struct NeckStyle
{
    bool closingFrame = true;   // a white frame closes on the note, and touches it when it has to be played
    int perspective = 100;      // in %. 0: the lane keeps its width, 100: it starts from 10 pixels
    bool squeezedHeight = true; // the strings also get closer to each other far away
    int neckPart = 4;           // the neck takes 1/neckPart of the height
    int shadows = 32;           // in %
    bool lowestOnTop = true;    // the lowest string, like when looking down at one's bass
    int acceleration = 50;      // in %. 0: the notes come at a constant speed

    bool operator==(const NeckStyle &) const = default;
};

#endif // NECKSTYLE_H
