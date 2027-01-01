// What is read in a Guitar Pro file, whatever its version. Only for guitarpro*.cpp.

#ifndef GUITARPROSCORE_H
#define GUITARPROSCORE_H

#include <QByteArray>
#include <QString>

#include <map>
#include <stdexcept>
#include <vector>

namespace smf { class MidiFile; }

namespace GuitarPro
{
    struct Error : std::runtime_error { using std::runtime_error::runtime_error; }; // the file is not valid

    struct Note
    {
        int string = -1;      // from the lowest, -1 if it is not on a string
        int fret = 0;
        int pitch = -1;       // only if it is not on a string
        int velocity = 95;
        bool isTied = false;  // goes on with the previous note of the string
    };
    struct Beat
    {
        double start = 0, duration = 0; // in quarter notes, from the beginning of the bar
        std::vector<Note> notes;
    };
    struct Bar // common to all the tracks
    {
        int beats = 4, beatValue = 4; // time signature
        bool isRepeatStart = false;
        int plays = 0;      // at the end of a repeat, total number of times it is played
        unsigned endings = 0; // bit 0: played the first time, bit 1: the second time... 0: always
        std::map<double, double> tempos; // quarter notes per minute, by position in quarter notes
        double length() const { return 4. * beats / beatValue; }
    };
    struct Track
    {
        QString name;
        int program = 0;
        bool isPercussion = false;
        std::vector<int> tuning; // pitch of the open strings, from the lowest
        std::vector<std::vector<Beat>> bars; // all the voices together
    };
    struct Score
    {
        double tempo = 120;
        std::vector<Bar> bars;
        std::vector<Track> tracks;
    };

    int velocityOf(int dynamic); // 1: ppp ... 8: fff

    std::vector<int> playedBars(const std::vector<Bar> &bars); // in the order they are played, with the repeats
    void write(const Score &score, smf::MidiFile &midifile);

    Score readBinary(const QByteArray &data); // versions 3 to 5
    Score readXml(const QByteArray &data);    // versions 6 to 8
    QByteArray xmlOfContainer(const QByteArray &data); // version 6
    QByteArray xmlOfArchive(const QByteArray &data);   // versions 7 and 8
}

#endif // GUITARPROSCORE_H
