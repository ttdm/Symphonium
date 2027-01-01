// Guitar Pro 6, 7 and 8: bars, voices, beats, notes and rhythms are lists of elements that refer to each other by number
#include "guitarproscore.h"

#include <QHash>
#include <QStringList>
#include <QXmlStreamReader>

#include <algorithm>

using namespace GuitarPro;

namespace {
struct Element
{
    QString name, text;
    QHash<QString, QString> attributes;
    std::vector<Element> children;

    const Element &operator[](const char *child) const // an empty one if it does not exist
    {
        static const Element none;
        for (const Element &each : children) if (each.name == QLatin1String(child)) return each;
        return none;
    }
    bool has(const char *child) const { return !(*this)[child].name.isEmpty(); }
    const Element &property(const char *name) const // <Property name="..."> in <Properties>
    {
        static const Element none;
        for (const Element &each : (*this)["Properties"].children) if (each.attributes.value("name") == QLatin1String(name)) return each;
        return none;
    }
    QStringList words() const { return text.simplified().split(' ', Qt::SkipEmptyParts); }
};
}

static Element readElement(QXmlStreamReader &xml, int depth = 0)
{
    if (depth > 100) throw Error("too deep");
    Element element;
    element.name = xml.name().toString();
    for (const QXmlStreamAttribute &attribute : xml.attributes()) element.attributes[attribute.name().toString()] = attribute.value().toString();
    while (!xml.atEnd())
    {
        const QXmlStreamReader::TokenType token = xml.readNext();
        if (token == QXmlStreamReader::EndElement) return element;
        if (token == QXmlStreamReader::StartElement) element.children.push_back(readElement(xml, depth + 1));
        if (token == QXmlStreamReader::Characters) element.text += xml.text();
    }
    throw Error("unexpected end");
}

static QHash<QString, const Element *> byId(const Element &list)
{
    QHash<QString, const Element *> elements;
    for (const Element &element : list.children) elements[element.attributes.value("id")] = &element;
    return elements;
}

static double durationOf(const Element &rhythm)
{
    static const QHash<QString, double> values = {{"Long", 16}, {"DoubleWhole", 8}, {"Whole", 4}, {"Half", 2}, {"Quarter", 1}, {"Eighth", 0.5},
                                                  {"16th", 0.25}, {"32nd", 0.125}, {"64th", 0.0625}, {"128th", 0.03125}, {"256th", 0.015625}};
    double duration = values.value(rhythm["NoteValue"].text.trimmed(), 1);
    const int dots = rhythm["AugmentationDot"].attributes.value("count").toInt();
    if (dots == 1) duration *= 1.5;
    if (dots == 2) duration *= 1.75;
    for (const char *tuplet : {"PrimaryTuplet", "SecondaryTuplet"})
    {
        const QHash<QString, QString> &attributes = rhythm[tuplet].attributes;
        const int number = attributes.value("num").toInt(), space = attributes.value("den").toInt();
        if (number > 0 && space > 0) duration *= double(space) / number;
    }
    return duration;
}

static std::vector<int> tuningOf(const Element &owner) // a track or a staff
{
    std::vector<int> tuning;
    const int capo = owner.property("CapoFret")["Fret"].text.toInt();
    for (const QString &pitch : owner.property("Tuning")["Pitches"].words()) tuning.push_back(pitch.toInt() + capo);
    return tuning;
}

static std::vector<Track> tracksOf(const Element &element) // one for each staff
{
    Track track;
    track.name = element["Name"].text.simplified();
    const Element &midi = element["GeneralMidi"]; // version 6
    track.isPercussion = midi.attributes.value("table") == "Percussion" || element["InstrumentSet"]["Type"].text.trimmed() == "drumKit";
    if (midi.has("Program")) track.program = midi["Program"].text.toInt();
    else if (!element["Sounds"].children.empty()) track.program = element["Sounds"].children.front()["MIDI"]["Program"].text.toInt();
    track.tuning = tuningOf(element);

    std::vector<Track> tracks;
    for (const Element &staff : element["Staves"].children)
    {
        tracks.push_back(track);
        const std::vector<int> tuning = tuningOf(staff);
        if (!tuning.empty()) tracks.back().tuning = tuning;
    }
    if (tracks.empty()) tracks.push_back(track);
    return tracks;
}

static Note readNote(const Element &element, int velocity)
{
    Note note;
    note.velocity = velocity;
    note.isTied = element["Tie"].attributes.value("destination") == "true";
    const Element &string = element.property("String")["String"], &midi = element.property("Midi")["Number"];
    if (!string.name.isEmpty()) note.string = string.text.toInt();
    note.fret = std::clamp(element.property("Fret")["Fret"].text.toInt(), 0, 99);
    if (!midi.name.isEmpty()) note.pitch = midi.text.toInt();
    return note;
}

static Bar readBar(const Element &element)
{
    Bar bar;
    const QStringList time = element["Time"].text.trimmed().split('/');
    if (time.size() == 2) { bar.beats = time[0].toInt(); bar.beatValue = time[1].toInt(); }
    if (bar.beats < 1 || bar.beatValue < 1) throw Error("wrong time signature");
    const QHash<QString, QString> &repeat = element["Repeat"].attributes;
    bar.isRepeatStart = repeat.value("start") == "true";
    if (repeat.value("end") == "true") bar.plays = std::max(2, repeat.value("count").toInt());
    for (const QString &ending : element["AlternateEndings"].words())
        if (ending.toInt() >= 1 && ending.toInt() <= 32) bar.endings |= 1u << (ending.toInt() - 1);
    return bar;
}

Score GuitarPro::readXml(const QByteArray &data)
{
    QXmlStreamReader xml(data);
    if (!xml.readNextStartElement()) throw Error("no score");
    const Element root = readElement(xml);

    Score score;
    for (const Element &element : root["Tracks"].children)
        for (const Track &track : tracksOf(element)) score.tracks.push_back(track);

    const auto bars = byId(root["Bars"]), voices = byId(root["Voices"]), beats = byId(root["Beats"]), notes = byId(root["Notes"]), rhythms = byId(root["Rhythms"]);
    static const QStringList dynamics = {"PPP", "PP", "P", "MP", "MF", "F", "FF", "FFF"};

    for (const Element &masterBar : root["MasterBars"].children)
    {
        score.bars.push_back(readBar(masterBar));
        const QStringList barIds = masterBar["Bars"].words(); // one for each track
        for (size_t t = 0; t < score.tracks.size(); t++)
        {
            std::vector<Beat> &content = score.tracks[t].bars.emplace_back();
            const Element *bar = int(t) < barIds.size() ? bars.value(barIds[int(t)]) : nullptr;
            if (!bar) continue;
            for (const QString &voiceId : (*bar)["Voices"].words())
            {
                const Element *voice = voices.value(voiceId); // -1: none
                if (!voice) continue;
                double start = 0;
                for (const QString &beatId : (*voice)["Beats"].words())
                {
                    const Element *beat = beats.value(beatId);
                    if (!beat || beat->has("GraceNotes")) continue; // they take no time
                    const Element *rhythm = rhythms.value((*beat)["Rhythm"].attributes.value("ref"));
                    Beat read;
                    read.start = start;
                    read.duration = rhythm ? durationOf(*rhythm) : 1;
                    const int dynamic = int(dynamics.indexOf((*beat)["Dynamic"].text.trimmed()));
                    for (const QString &noteId : (*beat)["Notes"].words())
                        if (const Element *note = notes.value(noteId)) read.notes.push_back(readNote(*note, velocityOf(dynamic < 0 ? 6 : dynamic + 1)));
                    start += read.duration;
                    content.push_back(read);
                }
            }
        }
    }

    for (const Element &automation : root["MasterTrack"]["Automations"].children)
    {
        if (automation["Type"].text.trimmed() != "Tempo") continue;
        const int bar = automation["Bar"].text.toInt();
        const QStringList value = automation["Value"].words(); // number, unit
        if (bar < 0 || bar >= int(score.bars.size()) || value.isEmpty()) continue;
        static const double units[] = {1, 0.5, 1, 1.5, 2, 3}; // in quarter notes
        const int unit = value.size() > 1 ? std::clamp(value[1].toInt(), 0, 5) : 2;
        score.bars[bar].tempos[automation["Position"].text.toDouble() * score.bars[bar].length()] = value[0].toDouble() * units[unit];
    }
    return score;
}
