// The comparison between what was played and the song. The players are simulated, so what they really did is known.
#include "testsupport.h"

#include "review.h"

#include <numeric>
#include <random>

// Same numbers on every system, unlike the distributions of the standard library
class Dice
{
public:
    explicit Dice(unsigned seed) : generator(seed) {}
    double between(double a, double b) { return a + (b - a) * (generator() / 4294967296.); }
    bool happens(double probability) { return between(0, 1) < probability; }
    double around(double deviation)
    {
        const double radius = std::sqrt(-2 * std::log(1 - between(0, 1)));
        return deviation * radius * std::cos(6.283185307 * between(0, 1));
    }
private:
    std::mt19937 generator;
};

// How a simulated player plays. Times are in real seconds
struct Player
{
    QString name;
    double maxErrors = 0;    // in % of the played notes, for all the songs
    double jitter = 0.02, late = 0, missed = 0, extra = 0, wrong = 0, twice = 0, roll = 0;
    double wave = 0, wavePeriod = 20, slowing = 0;
    double speed = 1;
    int transpose = 0, octaves = 0;
    double lost = 1.5;       // with the two next ones
    bool stops = false, goesBack = false, pauses = false, seeksBack = false, loops = false, interrupts = false;
    bool freeTrills = false, oneTrack = false, isSound = false, isBass = false;
};

// What a played note really is, if it is not a note of the song (then it is its index)
enum Truth { Added = -1, InTrill = -2, NotForTheTake = -3 };

struct Simulated
{
    PlayedNote note;
    int truth;
    bool isWrong = false, isRepeat = false; // another pitch than the one of the song ; played again after going back
};

struct Simulation
{
    Take take;
    std::vector<Simulated> played; // same order as in the take, by time
};

class TestReview : public QObject
{
    Q_OBJECT

    QMap<QString, SharedNotes> songs;
    bool isFull = false; // all the songs, three times

    static SongNote note(double start, int pitch, int track = 0, int velocity = 64, int channel = 0) { return {track, pitch, start, start + 0.2, channel, velocity}; }
    static PlayedNote press(double time, int pitch, float confidence = 1, double speed = 1)
    {
        PlayedNote played;
        played.time = time;
        played.pitch = pitch;
        played.confidence = confidence;
        played.speed = speed;
        return played;
    }
    static Take take(SongNotes notes, std::vector<PlayedNote> played = {})
    {
        Take take;
        take.notes = std::make_shared<const SongNotes>(std::move(notes));
        take.played = std::move(played);
        return take;
    }
    static const NoteResult *resultOf(const Review &review, int expected)
    {
        for (const NoteResult &result : review.results) if (result.expected == expected) return &result;
        return nullptr;
    }
    static int count(const Review &review, NoteKind kind)
    {
        return int(std::count_if(review.results.begin(), review.results.end(), [kind](const NoteResult &result) { return result.kind == kind; }));
    }
    //a scale going up and down, 4 notes per second
    static SongNotes scale(int count, int velocityStep = 0)
    {
        static const int degrees[] = {0, 2, 4, 5, 7, 9, 11, 12, 11, 9, 7, 5, 4, 2};
        SongNotes notes;
        for (int i = 0; i < count; i++) notes.push_back(note(i * 0.25, 60 + degrees[i % 14], 0, 64 + velocityStep * (i % 5 - 2)));
        return notes;
    }
    static std::vector<PlayedNote> playAll(const SongNotes &notes, double late = 0)
    {
        std::vector<PlayedNote> played;
        for (const SongNote &each : notes) played.push_back(press(each.start + late, each.pitch));
        return played;
    }

    //neighbouring notes that alternate quickly: a simple search, on purpose not the one of the application
    static std::vector<std::vector<int>> trills(const std::vector<int> &presses, const SongNotes &notes)
    {
        std::vector<std::vector<int>> all;
        std::vector<bool> isUsed(notes.size(), false);
        for (size_t first = 0; first < presses.size(); first++) for (int interval : {-2, -1, 1, 2})
        {
            if (isUsed[presses[first]]) break;
            const SongNote &start = notes[presses[first]];
            std::vector<int> run = {presses[first]};
            for (size_t i = first + 1; i < presses.size() && notes[presses[i]].start - notes[run.back()].start <= 0.15; i++)
            {
                const SongNote &next = notes[presses[i]];
                if (next.track != start.track || (next.pitch != start.pitch && next.pitch != start.pitch + interval)) continue;
                if (next.pitch == notes[run.back()].pitch || isUsed[presses[i]]) break;
                run.push_back(presses[i]);
            }
            if (run.size() < 6) continue;
            for (int i : run) isUsed[i] = true;
            all.push_back(run);
        }
        return all;
    }

    static Simulation simulate(const SharedNotes &shared, const Player &player, unsigned seed)
    {
        Dice dice(seed);
        Simulation result;
        const SongNotes &notes = *shared;
        Take &take = result.take;
        take.notes = shared;
        take.transpose = player.transpose;
        if (player.oneTrack) take.track = notes.front().track;

        std::vector<int> presses, others, order(notes.size()); //without the unisons: a single press
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return notes[a].start < notes[b].start; });
        std::map<int, double> last;
        for (int i : order)
        {
            const SongNote &each = notes[i];
            if (each.isPercussion()) continue;
            if (take.track != -1 && each.track != take.track) { others.push_back(i); continue; }
            if (last.count(each.pitch) && each.start - last[each.pitch] < 0.03) continue;
            last[each.pitch] = each.start;
            presses.push_back(i);
        }
        const double length = notes[presses.back()].start, duration = length / player.speed;
        if (player.loops) { take.begin = length * 0.3; take.end = take.begin + std::min(20., length * 0.4); }
        if (player.seeksBack) take.begin = length * 0.3;
        if (player.interrupts) { take.end = length * 0.6; take.isInterrupted = true; }

        const auto add = [&](double real, int pitch, int truth, double confidence = 1, bool isWrong = false, bool isRepeat = false) {
            if (pitch < 0 || pitch > 127 || (player.interrupts && real * player.speed > take.end)) return;
            result.played.push_back({press(real * player.speed, pitch, float(confidence), player.speed), truth, isWrong, isRepeat});
        };

        std::set<int> inTrills;
        if (player.freeTrills)
            for (const std::vector<int> &trill : trills(presses, notes)) //same limits, with more or fewer notes
            {
                inTrills.insert(trill.begin(), trill.end());
                const double begin = notes[trill.front()].start, end = notes[trill.back()].start;
                const int beats = std::max(3, int(trill.size() * (dice.happens(0.5) ? 0.55 : 1.4)));
                for (int k = 0; k < beats; k++) add(begin + (end - begin) * k / (beats - 1) + dice.around(0.01), notes[trill[k % 2]].pitch, InTrill);
            }

        const double stop = duration * 0.4, restart = duration * 0.7, lost = player.lost; //continues late, then skips notes to catch up
        const double pause = duration * 0.5;
        double roll = 0, chord = -1;
        for (int i : presses)
        {
            const SongNote &each = notes[i];
            const bool isAfter = each.start > take.end;
            if (each.start < take.begin || (isAfter && !(player.loops && each.start < take.end + 2)) || inTrills.count(i)) continue;
            const double real = each.start / player.speed;
            double time = real + player.late + player.wave * std::sin(6.283185307 * real / player.wavePeriod) + player.slowing * real / duration;
            if (isAfter) { add(time + dice.around(player.jitter), each.pitch, NotForTheTake); continue; }
            if (player.stops || player.goesBack)
            {
                if (player.goesBack && real >= stop - lost && real < stop) add(time + lost + dice.around(player.jitter), each.pitch, i, 1, false, true);
                if (real >= stop && real < restart) time += lost;
                if (real >= restart && real < restart + lost) continue;
            }
            if (dice.happens(player.missed)) continue;
            if (each.start - chord > 0.01) { roll = 0; chord = each.start; }
            else if (player.roll > 0) roll += dice.between(0, player.roll / 3);
            time += std::min(roll, player.roll) + dice.around(player.jitter);
            if (player.pauses)
            {
                if (real < pause && time >= pause) continue; //pressed during the pause: not in the take
                if (real >= pause && real < pause + 2) time += 0.25 * (1 - (real - pause) / 2); //starts again late
            }

            int pitch = each.pitch + player.transpose + 12 * player.octaves;
            bool isWrong = dice.happens(player.wrong);
            if (isWrong) pitch += (dice.happens(0.5) ? 1 : -1) * (dice.happens(0.6) ? 1 : 2);
            if (player.isSound && dice.happens(0.05)) { pitch += dice.happens(0.5) ? 12 : -12; isWrong = true; }
            add(time, pitch, i, player.isSound ? dice.between(0.5, 1) : 1, isWrong);
            if (dice.happens(player.extra)) { const double when = dice.between(0, duration); add(when, pitch + int(dice.between(0, 13)) - 6, Added); }
            if (dice.happens(player.twice)) add(time + dice.between(0.08, 0.2), pitch, Added);
            if (player.isSound && dice.happens(0.1))
            {
                const double when = time + dice.between(-0.1, 0.1);
                const int phantom = pitch + int(dice.between(0, 25)) - 12;
                add(when, phantom, Added, dice.between(0.1, 0.6));
            }
        }
        for (int i : others) add(notes[i].start + dice.around(player.jitter), notes[i].pitch, NotForTheTake);

        std::stable_sort(result.played.begin(), result.played.end(), [](const Simulated &a, const Simulated &b) { return a.note.time < b.note.time; });
        for (const Simulated &each : result.played) take.played.push_back(each.note);
        return result;
    }

    //number of played notes that the review misunderstood, and of right notes that it says missed
    static std::pair<int, int> errors(const Simulation &simulation, const Review &review)
    {
        const size_t count = simulation.played.size();
        std::vector<const NoteResult *> ofPlayed(count, nullptr);
        std::vector<std::set<int>> expectedOf(count);
        std::map<int, int> playedOf;
        std::set<int> missed;
        for (const NoteResult &result : review.results)
        {
            if (result.kind == NoteKind::Missed) missed.insert(result.expected);
            if (result.played == -1) continue;
            ofPlayed[result.played] = &result;
            if (result.expected == -1) continue;
            expectedOf[result.played].insert(result.expected);
            playedOf[result.expected] = result.played;
        }
        int misunderstood = 0, falselyMissed = 0;
        for (size_t i = 0; i < count; i++)
        {
            const Simulated &each = simulation.played[i];
            const NoteResult *result = ofPlayed[i];
            const bool isCorrect = result && result->kind == NoteKind::Correct;
            const bool isMistake = result && (result->kind == NoteKind::Extra || result->kind == NoteKind::WrongPitch);
            if (each.truth == InTrill) misunderstood += isMistake;
            else if (each.truth == NotForTheTake) misunderstood += result != nullptr;
            else if (each.truth == Added || each.isWrong) misunderstood += isCorrect;
            else
            {
                //a note played twice after going back: either of them is right
                const auto other = playedOf.find(each.truth);
                const bool isOtherOne = other != playedOf.end() && other->second != int(i) && simulation.played[other->second].truth == each.truth;
                if (!isOtherOne) misunderstood += !isCorrect || !expectedOf[i].count(each.truth);
                else misunderstood += isCorrect;
                if (!each.isRepeat) falselyMissed += int(missed.count(each.truth));
            }
        }
        return {misunderstood, falselyMissed};
    }

    //the lowest notes of the last track, one at a time
    static SharedNotes bassLine(const SongNotes &notes)
    {
        SongNotes track, line;
        for (const SongNote &each : notes) if (each.track == notes.back().track) track.push_back(each);
        std::stable_sort(track.begin(), track.end(), [](const SongNote &a, const SongNote &b) { return a.start < b.start; });
        for (const SongNote &each : track)
        {
            if (line.empty() || each.start - line.back().start >= 0.06) line.push_back(each);
            else if (each.pitch < line.back().pitch) line.back().pitch = each.pitch;
        }
        return std::make_shared<const SongNotes>(line);
    }

private slots:
    //REVIEW_FULL=1 tries all the songs, three times: to change the algorithm
    void initTestCase()
    {
        isFull = qEnvironmentVariableIntValue("REVIEW_FULL") == 1;
        const QStringList some = {"Bach - Minuet in G Major.mid", "Bach - Musette in D Major.mid", "Bach - Invention 15.mid", "Chopin - Prelude in A Major.mid",
                                  "Schumann - The Wild Horseman.mid", "Schumann - Soldiers' March.mid", "Mozart - Sonata Facile 1st Movement.mid"};
        QDirIterator files(LIBRARY, {"*.mid"}, QDir::Files, QDirIterator::Subdirectories);
        while (files.hasNext())
        {
            const QString path = files.next();
            if (path.contains("Bass exercises") || (!isFull && !some.contains(files.fileName()))) continue;
            smf::MidiFile file;
            QVERIFY(GameManager::readMIDIFile(file, path));
            file.doTimeAnalysis();
            file.linkNotePairs();
            songs[files.fileName()] = readNotes(file);
        }
        QVERIFY(songs.size() >= some.size());
    }

    void simulatedPlayers_data()
    {
        QTest::addColumn<Player>("player");
        const auto add = [](const Player &player) { QTest::newRow(qPrintable(player.name)) << player; };
        add({.name = "exact", .maxErrors = 0, .jitter = 0});
        add({.name = "irregular, 20 ms", .maxErrors = 0.1});
        add({.name = "irregular, 50 ms", .maxErrors = 1, .jitter = 0.05});
        add({.name = "always 80 ms late", .maxErrors = 0.1, .late = 0.08});
        add({.name = "always 250 ms late", .maxErrors = 0.1, .late = 0.25});
        add({.name = "always 400 ms early", .maxErrors = 0.1, .late = -0.4});
        add({.name = "10 % missed", .maxErrors = 0.1, .missed = 0.1});
        add({.name = "10 % added", .maxErrors = 0.8, .extra = 0.1});
        add({.name = "10 % wrong", .maxErrors = 1, .wrong = 0.1});
        add({.name = "5 % played twice", .maxErrors = 0.6, .twice = 0.05});
        add({.name = "tempo waving by 300 ms", .maxErrors = 0.8, .wave = 0.3});
        add({.name = "slowing down to 1.5 s late", .maxErrors = 0.1, .slowing = 1.5});
        add({.name = "stops for 1.5 s, then catches up", .maxErrors = 2, .stops = true});
        add({.name = "rolled chords", .maxErrors = 0.2, .roll = 0.1});
        add({.name = "beginner", .maxErrors = 2.5, .jitter = 0.05, .late = 0.06, .missed = 0.08, .extra = 0.04, .wrong = 0.06, .roll = 0.06, .wave = 0.2, .wavePeriod = 15});
        add({.name = "speed 60 %, transposed", .maxErrors = 0.8, .jitter = 0.04, .missed = 0.05, .wrong = 0.05, .speed = 0.6, .transpose = 3});
        add({.name = "speed 150 %", .maxErrors = 1.5, .jitter = 0.04, .missed = 0.05, .wrong = 0.05, .speed = 1.5});
        add({.name = "loop, plays after its end", .maxErrors = 2, .jitter = 0.04, .loops = true});
        add({.name = "trills at another speed", .maxErrors = 0.3, .freeTrills = true});
        add({.name = "one octave lower", .maxErrors = 0.1, .missed = 0.05, .octaves = -1});
        add({.name = "one track chosen, plays all of them", .maxErrors = 1, .jitter = 0.04, .missed = 0.05, .oneTrack = true});
        add({.name = "sound: wrong octaves and phantom notes", .maxErrors = 2, .jitter = 0.03, .late = 0.04, .missed = 0.05, .isSound = true});
        add({.name = "bass line, same sound", .maxErrors = 1, .jitter = 0.03, .late = 0.04, .missed = 0.05, .isSound = true, .isBass = true});
        add({.name = "pause in the middle", .maxErrors = 0.5, .pauses = true});
        add({.name = "interrupted", .maxErrors = 0.5, .late = 0.06, .interrupts = true});
        add({.name = "jumps back, new take", .maxErrors = 0.5, .seeksBack = true});
        add({.name = "goes back 1.5 s, the song goes on", .maxErrors = 3, .goesBack = true});
        add({.name = "goes back 4 s, the song goes on", .maxErrors = 3, .lost = 4, .goesBack = true});
    }
    void simulatedPlayers()
    {
        QFETCH(Player, player);
        int notes = 0, misunderstood = 0, missed = 0;
        double worst = 0;
        QString worstSong;
        unsigned seed = 0;
        for (auto song = songs.cbegin(); song != songs.cend(); ++song) for (int i = 0; i < (isFull ? 3 : 1); i++)
        {
            const SharedNotes expected = player.isBass ? bassLine(*song.value()) : song.value();
            const Simulation simulation = simulate(expected, player, ++seed);
            const SharedReview review = reviewTake(simulation.take);
            const auto [wrong, falselyMissed] = errors(simulation, *review);
            const int count = int(simulation.played.size());
            notes += count;
            misunderstood += wrong;
            missed += falselyMissed;
            if (100. * wrong / count > worst) { worst = 100. * wrong / count; worstSong = song.key(); }
        }
        const double rate = 100. * misunderstood / notes;
        const QString text = QString("%1 notes, %2 % misunderstood, %3 % falsely missed, worst %4 % %5")
                                 .arg(notes).arg(rate, 0, 'f', 2).arg(100. * missed / notes, 0, 'f', 2).arg(worst, 0, 'f', 1).arg(worstSong);
        if (isFull) qInfo().noquote() << player.name << ":" << text;
        QVERIFY2(rate <= player.maxErrors, qPrintable(text));
    }

    void nothingPlayed()
    {
        QVERIFY(reviewTake(Take())->results.empty());
        const Take nothing = take(scale(20));
        const SharedReview review = reviewTake(nothing);
        QCOMPARE(count(*review, NoteKind::Missed), 20);
        const ReviewSummary summary = summarize(nothing, *review);
        QCOMPARE(summary.missed, 20);
        QVERIFY(std::isnan(summary.offset));
        QVERIFY(!summary.hasLevels);
        QCOMPARE(count(*reviewTake(take({}, {press(1, 60)})), NoteKind::Extra), 1);
    }

    void unusablePlayedNotesAreIgnored()
    {
        const SharedReview review = reviewTake(take(scale(4), {press(NAN, 60), press(1, 200), press(1, -4), press(1e9, 60), press(0, 60, 1, 0)}));
        QCOMPARE(review->played.size(), size_t(2));
        QCOMPARE(resultOf(*review, 0)->kind, NoteKind::Correct);
    }

    void timingIsInRealSeconds()
    {
        const SongNotes notes = scale(30);
        std::vector<PlayedNote> played;
        for (const SongNote &each : notes) played.push_back(press(each.start + 0.04, each.pitch, 1, 0.5));
        std::reverse(played.begin(), played.end()); //in any order
        const Take slow = take(notes, played);
        const SharedReview review = reviewTake(slow);
        QCOMPARE(review->played.front().time, 0.04); //sorted
        for (const NoteResult &result : review->results)
        {
            QCOMPARE(result.kind, NoteKind::Correct);
            QVERIFY(std::abs(result.timing - 0.08) < 1e-6);
            QVERIFY(std::abs(result.trend - 0.08) < 1e-6);
        }
        const ReviewSummary summary = summarize(slow, *review);
        QVERIFY(std::abs(summary.offset - 0.08) < 1e-6);
        QVERIFY(summary.regularity < 1e-6);
        QCOMPARE(summary.onTime, 0);
    }

    void unisonNeedsOnePress()
    {
        const SongNotes notes = {note(1, 60, 0), note(2, 64, 0), note(1.02, 60, 1), note(3, 65, 1)};
        const Take both = take(notes, {press(1.05, 60), press(3, 65)});
        const SharedReview review = reviewTake(both);
        QCOMPARE(review->results.size(), size_t(4));
        QCOMPARE(resultOf(*review, 0)->kind, NoteKind::Correct);
        QCOMPARE(resultOf(*review, 2)->kind, NoteKind::Correct);
        QCOMPARE(resultOf(*review, 2)->played, resultOf(*review, 0)->played);
        QCOMPARE(resultOf(*review, 1)->kind, NoteKind::Missed);
        const ReviewSummary summary = summarize(both, *review);
        QCOMPARE(summary.expected, 3);
        QCOMPARE(summary.correct, 2);
        QCOMPARE(summary.missed, 1);

        const SharedReview missed = reviewTake(take(notes, {press(2, 64), press(3, 65)}));
        QCOMPARE(resultOf(*missed, 0)->kind, NoteKind::Missed);
        QCOMPARE(resultOf(*missed, 2)->kind, NoteKind::Missed);
    }

    void percussionIsOnlyExpectedIfItsTrackIsChosen()
    {
        Take all = take({note(1, 60, 0), note(1, 38, 1, 64, 9)}, {press(1, 62)});
        all.transpose = 2;
        QVERIFY(!resultOf(*reviewTake(all), 1));
        QCOMPARE(resultOf(*reviewTake(all), 0)->kind, NoteKind::Correct);
        all.track = 1;
        all.played = {press(1, 38)}; //not transposed
        QCOMPARE(resultOf(*reviewTake(all), 1)->kind, NoteKind::Correct);
    }

    void onlyTheChosenTrack()
    {
        Take one = take({note(1, 60, 0), note(1, 40, 1), note(2, 62, 0), note(2, 43, 1)}, {press(1, 60), press(1, 40), press(2, 43), press(3, 80)});
        one.track = 0;
        const SharedReview review = reviewTake(one);
        QCOMPARE(resultOf(*review, 0)->kind, NoteKind::Correct);
        QCOMPARE(resultOf(*review, 2)->kind, NoteKind::Missed);
        QVERIFY(!resultOf(*review, 1));
        QVERIFY(!resultOf(*review, 3));
        QCOMPARE(count(*review, NoteKind::Extra), 1); //the notes of the other track are not mistakes
        QCOMPARE(review->played.size(), size_t(4));
    }

    void loop()
    {
        const SongNotes notes = scale(40);
        Take loop = take(notes, playAll(notes, 0.03));
        loop.begin = 2;
        loop.end = 4;
        const SharedReview review = reviewTake(loop);
        for (int i = 0; i < 40; i++) QCOMPARE(resultOf(*review, i) != nullptr, notes[i].start >= 2 && notes[i].start <= 4);
        QCOMPARE(count(*review, NoteKind::Correct), 9);
        QCOMPARE(review->results.size(), size_t(9));
    }

    void interruptedTake()
    {
        const SongNotes notes = scale(9); //the last one is at 2 s
        std::vector<PlayedNote> played = playAll(notes);
        played.resize(7);
        Take stopped = take(notes, played);
        stopped.end = 2.1;
        QCOMPARE(count(*reviewTake(stopped), NoteKind::Missed), 2);
        stopped.isInterrupted = true;
        QCOMPARE(count(*reviewTake(stopped), NoteKind::Missed), 1); //there was time to play the one at 1.75 s
        QVERIFY(!resultOf(*reviewTake(stopped), 8));
    }

    void offsetCanBeRemoved()
    {
        const Take late = take(scale(5), playAll(scale(5), 0.2));
        const SharedReview review = reviewTake(late), moved = removeOffset(*review, 0.2);
        QCOMPARE(moved->results.size(), review->results.size());
        for (const NoteResult &result : moved->results) QVERIFY(std::abs(result.timing) < 1e-6 && std::abs(result.trend) < 1e-6);
        QVERIFY(std::abs(moved->played[0].time - review->played[0].time + 0.2) < 1e-6);
        QVERIFY(std::abs(review->results[0].timing - 0.2) < 1e-6);
    }

    void closestTrackOfAnExtraNote()
    {
        const SongNotes notes = {note(1, 72, 0), note(1, 40, 1), note(3, 41, 0)};
        const auto all = [](size_t) { return true; };
        QCOMPARE(closestTrack(press(1.1, 71), notes, 0, all), 0);
        QCOMPARE(closestTrack(press(1.1, 41), notes, 0, all), 1);
        QCOMPARE(closestTrack(press(1.1, 41), notes, 30, all), 1);
        QCOMPARE(closestTrack(press(1.1, 41), notes, 0, [](size_t i) { return i != 1; }), 0);
        QCOMPARE(closestTrack(press(1.1, 41), notes, 0, [](size_t) { return false; }), -1);
    }

    void slowSong() // the more time between two notes, the more the player can hesitate
    {
        SongNotes notes;
        for (int i = 0; i < 12; i++) notes.push_back(note(1 + i, 60 + i % 5));
        std::vector<PlayedNote> played;
        for (int i = 0; i < 12; i++) played.push_back(press(1 + i + (i == 5 ? 0.6 : 0), 60 + i % 5));
        const SharedReview review = reviewTake(take(notes, played));
        QCOMPARE(count(*review, NoteKind::Correct), 12);
        QVERIFY(std::abs(resultOf(*review, 5)->timing - 0.6) < 0.001);
    }

    void transposition()
    {
        Take transposed = take({note(1, 60), note(2, 126)}, {press(1, 63)});
        transposed.transpose = 3;
        const SharedReview review = reviewTake(transposed);
        QCOMPARE(resultOf(*review, 0)->kind, NoteKind::Correct);
        QVERIFY(!resultOf(*review, 1)); //does not exist once transposed
    }

    void unclearSounds_data()
    {
        QTest::addColumn<int>("pitch");
        QTest::addColumn<float>("confidence");
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("extra");
        QTest::newRow("clear") << 60 << 0.9f << int(NoteKind::Correct) << 0;
        QTest::newRow("right but unclear") << 60 << 0.3f << int(NoteKind::Uncertain) << 0;
        QTest::newRow("wrong") << 61 << 0.9f << int(NoteKind::WrongPitch) << 0;
        QTest::newRow("wrong but unclear") << 61 << 0.3f << int(NoteKind::Uncertain) << 0;
        QTest::newRow("octave of a sound") << 48 << 0.9f << int(NoteKind::Uncertain) << 0;
        QTest::newRow("octave on a keyboard") << 48 << 1.f << int(NoteKind::WrongPitch) << 0;
        QTest::newRow("far") << 67 << 0.9f << int(NoteKind::Missed) << 1;
        QTest::newRow("far and unclear") << 67 << 0.3f << int(NoteKind::Missed) << 0;
    }
    void unclearSounds()
    {
        QFETCH(int, pitch);
        QFETCH(float, confidence);
        QFETCH(int, kind);
        QFETCH(int, extra);
        const Take sound = take({note(1, 60)}, {press(1.01, pitch, confidence)});
        const SharedReview review = reviewTake(sound);
        QCOMPARE(int(resultOf(*review, 0)->kind), kind);
        QCOMPARE(count(*review, NoteKind::Extra), extra);
        QCOMPARE(std::isnan(resultOf(*review, 0)->timing), kind == int(NoteKind::Uncertain) || kind == int(NoteKind::Missed));
        QCOMPARE(summarize(sound, *review).uncertain, int(kind == int(NoteKind::Uncertain)));
    }

    void trillIsJudgedAsAWhole()
    {
        SongNotes notes = {note(0, 50)};
        for (int i = 0; i < 12; i++) notes.push_back(note(1 + i * 0.1, i % 2 ? 62 : 60));
        std::vector<PlayedNote> played = {press(0, 50)};
        for (int i = 0; i < 7; i++) played.push_back(press(1 + i * 0.18, i % 2 ? 62 : 60));
        const SharedReview review = reviewTake(take(notes, played));
        QCOMPARE(count(*review, NoteKind::Correct), 13);
        QCOMPARE(review->results.size(), size_t(13));
        QVERIFY(std::isnan(resultOf(*review, 3)->timing));
        QCOMPARE(count(*reviewTake(take(notes, {press(0, 50)})), NoteKind::Missed), 12);
    }

    void octaves()
    {
        const SongNotes notes = scale(30);
        std::vector<PlayedNote> played = playAll(notes);
        const Take right = take(notes, played);
        QCOMPARE(summarize(right, *reviewTake(right)).octaves, 0);
        for (PlayedNote &each : played) each.pitch -= 12;
        const Take low = take(notes, played);
        const SharedReview review = reviewTake(low);
        QCOMPARE(count(*review, NoteKind::Correct), 30);
        QCOMPARE(review->played.front().pitch, 48); //what was really played
        QCOMPARE(summarize(low, *review).octaves, -1);
    }

    void levels()
    {
        const SongNotes notes = scale(60, 10); //from 44 to 84
        std::vector<PlayedNote> played = playAll(notes);
        for (size_t i = 0; i < played.size(); i++) played[i].level = float(notes[i].velocity + 20); //a light keyboard
        played[30].level += 25;
        const Take light = take(notes, played);
        const SharedReview review = reviewTake(light);
        const ReviewSummary summary = summarize(light, *review);
        QVERIFY(summary.hasLevels);
        QVERIFY(std::abs(summary.dynamics - 1) < 0.1);
        for (int i = 0; i < 60; i++)
        {
            const double level = resultOf(*review, i)->level;
            QVERIFY2(i == 30 ? level > 15 : std::abs(level) < 5, qPrintable(QString("%1: %2").arg(i).arg(level)));
        }

        for (PlayedNote &each : played) each.level = 64; //no contrast: it has to be visible
        const Take flat = take(notes, played);
        const SharedReview flatReview = reviewTake(flat);
        QVERIFY(summarize(flat, *flatReview).dynamics < 0.1);
        QVERIFY(resultOf(*flatReview, 0)->level > 5); //the quietest of the song: too loud
    }

    void noLevels()
    {
        const SongNotes same = scale(60), contrasts = scale(60, 10);
        std::vector<PlayedNote> played = playAll(same);
        const Take unknown = take(contrasts, played); //the source does not give them
        QVERIFY(!summarize(unknown, *reviewTake(unknown)).hasLevels);
        for (size_t i = 0; i < played.size(); i++) played[i].level = 40 + float(i);
        const Take flatSong = take(same, played);
        const SharedReview review = reviewTake(flatSong);
        QVERIFY(!summarize(flatSong, *review).hasLevels);
        for (const NoteResult &result : review->results) QVERIFY(std::isnan(result.level));
    }

    void balanceOfTheTracks()
    {
        SongNotes notes = scale(60, 10);
        for (size_t i = 0; i < 60; i++) { const SongNote high = notes[i]; notes.push_back(note(high.start, high.pitch - 24, 1, high.velocity)); }
        std::vector<PlayedNote> played = playAll(notes, 0.02);
        for (size_t i = 0; i < played.size(); i++)
        {
            played[i].level = float(notes[i].velocity + (notes[i].track == 1 ? 10 : 0));
            if (notes[i].track == 1) played[i].time += 0.03;
        }
        const Take both = take(notes, played);
        const ReviewSummary summary = summarize(both, *reviewTake(both));
        QCOMPARE(summary.parts.size(), size_t(2));
        QCOMPARE(summary.parts[1].track, 1);
        QVERIFY(std::abs(summary.parts[1].level - summary.parts[0].level - 10) < 2);
        QVERIFY(std::abs(summary.parts[1].offset - summary.parts[0].offset - 0.03) < 0.001);
    }

    void passages()
    {
        const SongNotes notes = scale(160); //40 s, measures of 2 s
        std::vector<ReviewSummary::Bar> bars;
        for (int i = 0; i < 20; i++) bars.push_back({i * 2., i + 1});
        std::vector<PlayedNote> played;
        for (size_t i = 0; i < notes.size(); i++)
        {
            const bool isHard = notes[i].start >= 20 && notes[i].start < 24; //measures 11 and 12
            if (!isHard || i % 2) played.push_back(press(notes[i].start, notes[i].pitch));
        }
        const Take hard = take(notes, played);
        const ReviewSummary summary = summarize(hard, *reviewTake(hard), bars);
        QCOMPARE(summary.passages.size(), size_t(1));
        QCOMPARE(summary.passages[0].firstBar, 11);
        QCOMPARE(summary.passages[0].lastBar, 12);
        QCOMPARE(summary.passages[0].begin, 20.);
        QCOMPARE(summary.passages[0].end, 24.);
        QCOMPARE(summary.passages[0].missed, 8);

        const ReviewSummary withoutBars = summarize(hard, *reviewTake(hard));
        QCOMPARE(withoutBars.passages.size(), size_t(1));
        QCOMPARE(withoutBars.passages[0].firstBar, -1);
        QCOMPARE(withoutBars.passages[0].begin, 20.);

        const Take perfect = take(notes, playAll(notes));
        QVERIFY(summarize(perfect, *reviewTake(perfect), bars).passages.empty());
    }

    void bassExercises()
    {
        QDirIterator files(QString(LIBRARY) + "/Bass exercises", {"*.mid"}, QDir::Files, QDirIterator::Subdirectories);
        int count = 0;
        while (files.hasNext())
        {
            smf::MidiFile file;
            QVERIFY(GameManager::readMIDIFile(file, files.next()));
            file.doTimeAnalysis();
            file.linkNotePairs();
            Take bass;
            bass.track = findTrack(file, 32, 39);
            bass.notes = readNotes(file);
            QVERIFY2(bass.track != -1, qPrintable(files.fileName()));
            int expected = 0;
            for (const SongNote &each : *bass.notes)
            {
                if (each.track != bass.track) continue;
                expected++;
                bass.played.push_back(press(each.start + 0.06, each.pitch, 0.8f));
            }
            const SharedReview review = reviewTake(bass);
            QCOMPARE(int(review->results.size()), expected);
            for (const NoteResult &result : review->results) QCOMPARE(result.kind, NoteKind::Correct);
            count++;
        }
        QVERIFY(count > 0);
    }
};

QTEST_GUILESS_MAIN(TestReview)
#include "tst_review.moc"
