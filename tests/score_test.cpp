// Tests the score model's editing commands, on the PC: each edit's result is
// checked in the MEI, and the MEI must stay engraveable by Verovio.
#include "score.h"
#include "toolkit.h"

#include <cstdio>
#include <regex>
#include <string>
#include <utility>

static int failures = 0;

static void check(bool condition, const char *what, const std::string &context = "")
{
    if (!condition) {
        std::printf("FAIL: %s\n%s\n", what, context.c_str());
        failures++;
    }
}

static int count(const std::string &text, const std::string &pattern)
{
    const std::regex re(pattern);
    return std::distance(std::sregex_iterator(text.begin(), text.end(), re), std::sregex_iterator());
}

// Occurrences of a plain text, not a pattern
static int countText(const std::string &text, const std::string &part)
{
    int n = 0;
    for (size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) {
        n++;
    }
    return n;
}

static bool engraves(const std::string &mei)
{
    vrv::Toolkit toolkit(false);
    toolkit.SetResourcePath(VEROVIO_DATA);
    return toolkit.LoadData(mei) && toolkit.GetPageCount() > 0;
}

int main()
{
    Score score;
    NewScoreOptions options;
    options.title = "Test";
    options.instrument = "piano";
    options.fifths = 2;
    options.measures = 2;
    score.create(options);
    check(count(score.mei(), "<mRest") == 4, "a new 2-measure piano score has 4 measure rests", score.mei());
    check(engraves(score.mei()), "a new score engraves");

    // A quarter on the top line of the treble staff: F5, sharp in D major
    std::string id = score.firstEvent();
    id = score.setNote(id, 0, 4, 0);
    std::string mei = score.mei();
    check(count(mei, R"(pname="f" oct="5" accid.ges="s")") == 1, "the top line of a treble staff is F5, sharp in D", mei);
    check(count(mei, R"(<rest [^>]*dur="4")") == 1 && count(mei, R"(<rest [^>]*dur="2")") == 1,
        "the rest of the measure is a quarter and a half rest", mei);

    // The next event: a quarter rest, made an eighth on the middle line (B4)
    std::string next = score.nextEvent(id, 1);
    std::string eighth = score.setNote(next, 4, 8, 0);
    std::string second = score.setNote(score.nextEvent(eighth, 1), 3, 8, 0);
    mei = score.mei();
    check(count(mei, "<beam") == 1, "two eighths in a beat are beamed", mei);

    // A dotted half replacing the first note takes the time of what follows
    std::string longNote = score.setDuration(id, 2, 1);
    mei = score.mei();
    check(count(mei, R"(dur="2" dots="1")") == 1, "the dotted half is there", mei);
    check(count(mei, "pname=\"b\"") == 0, "the eighths it overlapped are gone", mei);
    check(engraves(mei), "the edited score engraves");

    // Chords, accidentals, ties
    std::string added = score.addToChord(longNote, 2);
    check(count(score.mei(), "<chord") == 1, "a note added to a note makes a chord", score.mei());
    {
        // A selected chord takes notes too
        Score copy;
        copy.load(score.mei());
        pugi::xml_document document;
        const std::string text = copy.mei();
        document.load_buffer(text.data(), text.size());
        const std::string chord = document.select_node("//*[local-name()='chord']").node().attribute("xml:id").value();
        copy.addToChord(chord, 6);
        check(count(copy.mei(), "<note ") == count(score.mei(), "<note ") + 1, "a note added to a chord joins it", copy.mei());
    }
    score.setAccidental(added, "n");
    check(count(score.mei(), R"(accid="n")") == 1, "the natural is written", score.mei());

    // The selection tells which markings are on, for the palette
    score.toggleArticulation(added, "stacc");
    check(score.describe(added).find(R"("artic":" stacc ")") != std::string::npos, "staccato shows as on", score.describe(added));
    score.toggleArticulation(added, "stacc");
    check(score.describe(added).find(R"("artic":"  ")") != std::string::npos, "and off again", score.describe(added));
    score.toggleFermata(added);
    check(score.describe(added).find(R"("fermata":true)") != std::string::npos, "the fermata shows as on", score.describe(added));
    score.toggleFermata(added);

    // Undo and redo
    const std::string before = score.mei();
    score.makeRest(added);
    check(score.mei() != before, "removing a chord note changes the score");
    score.undo();
    check(score.mei() == before, "undo restores the score", score.mei());
    score.redo();
    check(score.mei() != before, "redo applies it again");

    // Ties across the barline: last quarter of measure 1 and first of measure 2
    std::string last = score.nextEvent(score.nextEvent(longNote, 1), 0);
    std::string q = score.setNote(score.nextEvent(longNote, 1), 1, 4, 0);
    std::string firstOfTwo = score.nextEvent(q, 1);
    std::string q2 = score.setNote(firstOfTwo, 1, 4, 0);
    check(!score.toggleTie(q).empty(), "a note ties to the same pitch in the next measure");
    mei = score.mei();
    check(count(mei, R"(tie="i")") == 1 && count(mei, R"(tie="t")") == 1, "the tie starts and ends", mei);

    // Measures
    const std::string measureRest = score.appendMeasure();
    check(!measureRest.empty() && count(score.mei(), "<measure ") == 3, "a measure is appended", score.mei());
    check(count(score.mei(), R"(right="end")") == 1, "the final barline moves to the new last measure", score.mei());
    check(engraves(score.mei()), "the final score engraves");

    // Markings
    {
        Score marks;
        marks.create({});
        const std::string a = marks.setNote(marks.firstEvent(), 4, 4, 0);
        const std::string b = marks.setNote(marks.nextEvent(a, 1), 3, 4, 0);
        marks.toggleArticulation(a, "stacc");
        marks.toggleArticulation(a, "acc");
        check(count(marks.mei(), R"(artic="stacc acc")") == 1, "two articulations", marks.mei());
        marks.toggleArticulation(a, "stacc");
        check(count(marks.mei(), R"(artic="acc")") == 1, "an articulation toggles off", marks.mei());
        marks.setDynamic(a, "mf");
        check(count(marks.mei(), R"(<dynam [^>]*>mf</dynam>)") == 1, "a dynamic", marks.mei());
        marks.setDynamic(a, "f");
        check(count(marks.mei(), "<dynam") == 1 && count(marks.mei(), ">f</dynam>") == 1, "a dynamic replaces another", marks.mei());
        check(!marks.toggleSlur(a).empty() && count(marks.mei(), "<slur") == 1, "a slur to the next note", marks.mei());
        check(!marks.toggleFermata(b).empty() && count(marks.mei(), R"(fermata="above")") == 1, "a fermata", marks.mei());
        // Making the slur's end a rest keeps the slur pointing at something
        const std::string rest = marks.makeRest(b);
        check(count(marks.mei(), "endid=\"#" + rest + "\"") == 1, "the slur follows the replacement", marks.mei());
        marks.setKey(a, -3);
        check(count(marks.mei(), R"(keysig="3f")") == 1, "the key changes", marks.mei());
        marks.setClef(a, "bass");
        check(count(marks.mei(), R"(clef.shape="F")") == 1, "the clef changes", marks.mei());
        const std::string inserted = marks.insertMeasureBefore(a);
        check(!inserted.empty() && count(marks.mei(), "<measure ") == 9, "a measure is inserted", marks.mei());
        marks.deleteMeasure(a);
        check(count(marks.mei(), "<measure ") == 8 && count(marks.mei(), "<dynam") == 0 && count(marks.mei(), "<slur") == 0,
            "deleting a measure removes its notes' markings", marks.mei());
        check(engraves(marks.mei()), "the marked score engraves");
    }

    // Triplets
    {
        Score t;
        t.create({});
        const std::string q = t.setNote(t.firstEvent(), 4, 4, 0);
        std::string r = t.toggleTriplet(q);
        check(count(t.mei(), "<tuplet") == 1 && count(t.mei(), R"(<rest [^>]*dur="8")") == 3, "a quarter becomes a triplet of eighth rests", t.mei());
        std::string n1 = t.setNote(r, 4, 8, 0);
        std::string n2 = t.setNote(t.nextEvent(n1, 1), 3, 8, 0);
        std::string n3 = t.setNote(t.nextEvent(n2, 1), 2, 8, 0);
        check(!n3.empty() && count(t.mei(), R"(<note [^>]*dur="8")") == 3, "the triplet's rests become notes", t.mei());
        check(count(t.mei(), "<beam") == 1, "the triplet is beamed", t.mei());
        check(engraves(t.mei()), "the triplet engraves");
        t.setChordSymbol(n1, "Cmaj7");
        check(count(t.mei(), R"(<harm [^>]*>Cmaj7</harm>)") == 1, "a chord symbol", t.mei());
        t.toggleTriplet(n2);
        check(count(t.mei(), "<tuplet") == 0 && count(t.mei(), "<harm") == 0, "the triplet goes back to a rest, with its chord symbol", t.mei());
    }

    // A second voice
    {
        Score v;
        v.create({});
        const std::string first = v.setNote(v.firstEvent(), 2, 2, 0);
        const std::string space = v.voiceEvent(first, 2);
        check(count(v.mei(), R"(<layer [^>]*n="2")") == 1 && count(v.mei(), "<mSpace") == 1, "voice 2 starts as a measure-long space", v.mei());
        const std::string low = v.setNote(space, 6, 2, 0);
        check(!low.empty() && count(v.mei(), R"(<rest [^>]*dur="2")") == 2, "a half in voice 2 leaves a half rest, as voice 1 does", v.mei());
        check(v.voiceEvent(first, 2) == low, "voice 2 is reused once it exists");
        check(engraves(v.mei()), "two voices engrave");
    }

    // Lyrics
    {
        Score l;
        l.create({});
        const std::string a = l.setNote(l.firstEvent(), 4, 4, 0);
        const std::string b = l.setNote(l.nextEvent(a, 1), 3, 4, 0);
        const std::string c = l.setNote(l.nextEvent(b, 1), 2, 4, 0);
        l.setLyric(a, "Hap-");
        l.setLyric(b, "py");
        l.setLyric(c, "day");
        const std::string m = l.mei();
        check(count(m, R"(<syl [^>]*>Hap</syl>)") == 1 && count(m, R"(con="d")") == 1, "a syllable joined to the next", m);
        check(count(m, R"(wordpos="i")") == 1 && count(m, R"(wordpos="t")") == 1, "word positions", m);
        check(l.lyricOf(a) == "Hap-" && l.lyricOf(c) == "day", "lyrics read back");
        check(engraves(m), "lyrics engrave");
    }

    // Transposing
    {
        Score t;
        NewScoreOptions o;
        o.fifths = 0;
        t.create(o);
        // C5 (third space) and F5 (top line) in C major
        const std::string c = t.setNote(t.firstEvent(), 3, 4, 0);
        const std::string f = t.setNote(t.nextEvent(c, 1), 0, 4, 0);
        t.setChordSymbol(c, "C/E");
        t.transposeScore(c, 3);
        const std::string m = t.mei();
        check(count(m, R"(keysig="3f")") == 1, "C up a minor third is E flat major", m);
        check(count(m, R"(pname="e" oct="5" accid.ges="f")") == 1, "C5 becomes E flat 5, from the key", m);
        check(count(m, R"(pname="a" oct="5" accid.ges="f")") == 1, "F5 becomes A flat 5", m);
        check(count(m, ">Eb/G</harm>") == 1, "the chord symbol moves", m);
        t.transposeScore(c, -3);
        check(count(t.mei(), R"(keysig="0")") == 1 && count(t.mei(), R"(pname="c" oct="5")") == 1, "and back", t.mei());
        t.transposeScore(c, 12);
        check(count(t.mei(), R"(pname="c" oct="6")") == 1, "an octave up", t.mei());
    }

    // Copying measures and barlines
    {
        Score c;
        c.create({});
        const std::string a = c.setNote(c.firstEvent(), 4, 2, 0);
        c.setDynamic(a, "p");
        check(c.copyMeasure(a), "a measure is copied");
        // The second measure's measure rest
        std::string second;
        for (std::string e = a; !e.empty(); e = c.nextEvent(e, 1)) {
            if (c.describe(e).find("\"measureN\":2") != std::string::npos) {
                second = e;
                break;
            }
        }
        const std::string pasted = c.pasteMeasure(second);
        const std::string m = c.mei();
        check(!pasted.empty() && count(m, R"(<note [^>]*dur="2")") == 2 && count(m, "<dynam") == 2, "pasted with its dynamic", m);
        check(c.load(m) && count(c.mei(), "xml:id=\"" + pasted + "\"") == 1, "pasted ids are unique");
        c.setBarline(a, "rptstart");
        c.setBarline(a, "rptend");
        check(count(c.mei(), R"(left="rptstart")") == 1 && count(c.mei(), R"(right="rptend")") == 1, "repeat barlines", c.mei());
        check(engraves(c.mei()), "repeats engrave");
    }
    // Copying several measures, pasted over the end: measures are added
    {
        Score c;
        c.create({});
        std::vector<std::string> measures = c.measureIds();
        const size_t count0 = measures.size();
        const std::string a = c.setNote(c.firstEvent(), 4, 2, 0);
        check(count(c.mei(), R"(right="end")") == 1, "a new score ends with a final barline");
        check(c.copyMeasure(a) && c.copyMeasure(measures[2], true) && c.clipboardMeasures() == 3, "three measures copied");
        check(!c.pasteMeasure(measures.back()).empty(), "pasted on the last measure");
        measures = c.measureIds();
        check(measures.size() == count0 + 2, "two measures added for them");
        check(count(c.mei(), R"(<note [^>]*dur="2")") == 2 && count(c.mei(), R"(right="end")") == 1 && engraves(c.mei()), "with the final barline at the new end", c.mei());
        c.undo();
        check(c.measureIds().size() == count0, "in one undo step");
        check(c.copyMeasure(measures[2]) && c.copyMeasure(a, true) && c.clipboardMeasures() == 3, "copied backwards too");
    }

    // Tempo and staff text
    {
        Score t;
        t.create({});
        const std::string a = t.setNote(t.firstEvent(), 4, 4, 0);
        t.setText(a, "tempo", "Allegro");
        t.setText(a, "dir", "dolce");
        check(t.textOf(a, "tempo") == "Allegro" && t.textOf(a, "dir") == "dolce", "texts read back", t.mei());
        t.setText(a, "tempo", "Andante");
        check(count(t.mei(), "<tempo") == 1 && t.textOf(a, "tempo") == "Andante", "a tempo replaces another", t.mei());
        check(engraves(t.mei()), "texts engrave");
    }

    // A pickup measure
    {
        Score p;
        NewScoreOptions o;
        o.pickup = 4;
        o.measures = 2;
        p.create(o);
        const std::string first = p.firstEvent();
        const std::string half = p.setNote(first, 4, 2, 0);
        check(count(p.mei(), R"(metcon="false")") == 1 && count(p.mei(), R"(<note [^>]*dur="4")") == 1,
            "a note in a quarter pickup stays a quarter", p.mei());
        p.appendMeasure();
        check(count(p.mei(), R"(<measure [^>]*n="3")") == 1 && count(p.mei(), R"(<measure [^>]*n="0")") == 1,
            "measures are numbered from 0 after a pickup", p.mei());
        check(engraves(p.mei()), "the pickup engraves");
        (void)half;
    }

    // Rests follow the beats: a 16th on beat 1 leaves a 16th rest, an eighth
    // rest, then a half and a quarter... in 4/4: 16th, 8th, quarter, half
    {
        Score beats;
        beats.create({});
        beats.setNote(beats.firstEvent(), 4, 16, 0);
        const std::string m = beats.mei();
        const std::regex order(R"(<note[^>]*dur="16"[^>]*/>\s*<rest[^>]*dur="16"[^>]*/>\s*<rest[^>]*dur="8"[^>]*/>\s*<rest[^>]*dur="4"[^>]*/>\s*<rest[^>]*dur="2")");
        check(std::regex_search(m, order), "rests after a 16th follow the beats", m);
    }

    // Other clefs and meters
    // The pen's pitch follows the clef, and its octave shift: the bottom line
    for (const auto &[clef, pitch] : { std::pair { "treble", R"(pname="e" oct="4")" }, std::pair { "bass", R"(pname="g" oct="2")" },
             std::pair { "treble8vb", R"(pname="e" oct="3")" }, std::pair { "bass8vb", R"(pname="g" oct="1")" },
             std::pair { "alto", R"(pname="f" oct="3")" }, std::pair { "tenor", R"(pname="d" oct="3")" } }) {
        Score other;
        NewScoreOptions o;
        o.instrument = clef;
        other.create(o);
        other.setNote(other.firstEvent(), 8, 4, 0);
        check(count(other.mei(), pitch) == 1, (std::string("the bottom line in ") + clef).c_str(), other.mei());
    }
    for (const char *clef : { "bass", "treble8vb", "bass8vb", "alto", "tenor" }) {
        Score other;
        NewScoreOptions o;
        o.instrument = clef;
        o.beats = 6;
        o.beatUnit = 8;
        other.create(o);
        std::string n = other.setNote(other.firstEvent(), 4, 8, 0);
        other.setNote(other.nextEvent(n, 1), 4, 8, 0);
        other.setNote(other.nextEvent(other.nextEvent(n, 1), 1), 4, 8, 0);
        check(count(other.mei(), "<beam") == 1, "three eighths in 6/8 are one beam", other.mei());
        check(engraves(other.mei()), clef);
    }
    // Hiding staves and chord symbols: from the engraving only
    {
        Score piano;
        NewScoreOptions o;
        o.instrument = "piano";
        piano.create(o);
        const std::string top = piano.firstEvent();
        std::string note = piano.setNote(top, 4, 2, 0); // a half note, then a chord on beat 3
        piano.setChordSymbol(note, "C");
        piano.setChordSymbol(piano.nextEvent(note, 1), "G7");
        check(piano.staffList().size() == 2 && piano.staffList()[1].second == "Bass", "the staves are named by their clefs");
        piano.setHidden({ 1 }, false);
        const std::string engraved = piano.engravingMei();
        check(count(engraved, "<staffDef ") == 1 && count(engraved, R"(<staff n="1")") == 0, "the hidden staff isn't engraved", engraved);
        check(count(engraved, R"(staff="2" tstamp="1")") == 1 && count(engraved, R"(staff="2" tstamp="3")") == 1,
            "its chord symbols go to the staff shown, on their beats", engraved);
        check(engraves(engraved), "a score with a hidden staff engraves");
        check(count(piano.mei(), "<staffDef ") == 2, "the score keeps the hidden staff");
        check(!piano.onHiddenStaff(piano.firstEvent()), "the first event is on a staff shown");
        check(piano.onHiddenStaff(note), "the treble's notes are hidden");
        // Chord symbols on both staves (as in parts, transposed): only one set
        piano.setHidden({ 1 }, false);
        const std::string bass = piano.firstEvent();
        check(piano.chordShownAt(bass) == "C", "the bass shows the treble's chord symbol at its beat");
        piano.setChordSymbol(bass, "Am"); // the bass's own, on beat 1
        const std::string both = piano.engravingMei();
        check(count(both, "<harm") == 2 && count(both, ">Am<") == 1 && count(both, ">G7<") == 1 && count(both, ">C<") == 0,
            "a staff's own chord symbol replaces the one lent at its beat only", both);
        check(piano.chordShownAt(bass) == "Am", "and is the one shown");
        piano.setHidden({ 1 }, true);
        check(count(piano.engravingMei(), "<harm") == 0, "chord symbols can be hidden too");
        piano.setHidden({ 1, 2 }, false);
        check(piano.hiddenStaves().empty(), "one staff stays shown");
    }
    // The chord grid: chords by measure and beat, edited from the grid
    {
        Score grid;
        grid.create({});
        const std::vector<std::string> measures = grid.measureIds();
        grid.setChordAt(measures[0], 1, "C");
        grid.setChordAt(measures[0], 3, "G7");
        grid.setNote(grid.nextEvent(grid.firstEvent(), 1), 4, 1, 0); // a whole note in measure 2
        const std::vector<std::string> after = grid.measureIds();
        grid.setChordAt(after[1], 3, "Am"); // no note starts there
        const std::string json = grid.chordGrid();
        check(countText(json, R"("text":"C")") == 1 && countText(json, R"({"beat":3,"text":"G7"})") == 1, "the grid has the chords by beat", json);
        check(countText(json, R"({"beat":3,"text":"Am"})") == 1, "a chord between notes is kept by its beat", json);
        check(countText(grid.mei(), "tstamp=\"3\"") == 2, "and placed by their beat, like one over a bar rest", grid.mei());
        check(countText(json, R"("chords":[])") == int(after.size()) - 2, "measures without chords are empty", json);
        grid.setChordAt(measures[0], 3, "G9");
        grid.setChordAt(measures[0], 1, "");
        const std::string edited = grid.chordGrid();
        check(countText(edited, R"("text":"G9")") == 1 && countText(edited, R"("text":"G7")") == 0 && countText(edited, R"("text":"C")") == 0,
            "chords are replaced and removed", edited);
        check(engraves(grid.mei()), "a score edited from its grid engraves");
        grid.undo();
        check(countText(grid.chordGrid(), R"("text":"C")") == 1, "grid edits undo");
        // A box written at once: its chords spread over the beats, in one step
        grid.setChordsIn(measures[0], { "Dm7", "G7" });
        const std::string written = grid.chordGrid();
        check(countText(written, R"({"beat":1,"text":"Dm7"},{"beat":3,"text":"G7"})") == 1, "two chords written in a box go on beats 1 and 3", written);
        grid.undo();
        check(countText(grid.chordGrid(), R"("text":"C")") == 1 && countText(grid.chordGrid(), "Dm7") == 0, "and undo at once");
        grid.setChordsIn(measures[0], {});
        check(countText(grid.chordGrid(), R"("chords":[])") == int(after.size()) - 1, "the eraser empties a box");
    }
    // Tablature: a 4-string bass tab under a bass 8vb staff
    {
        Score bass;
        NewScoreOptions o;
        o.instrument = "bass8vb";
        bass.create(o);
        // E1, G1, A1 and D2: from the top line (A2), 10, 8, 7 and 4 steps down
        std::string id = bass.firstEvent();
        for (int steps : { 10, 8, 7, 4 }) {
            id = bass.nextEvent(bass.setNote(id, steps, 4, 0), 1);
        }
        const std::string first = bass.firstEvent();
        check(!bass.addTablatureTo(first, "bass4").empty(), "a tablature staff is added");
        const std::string engraved = bass.engravingMei();
        check(countText(engraved, "<tabGrp ") >= 4 && countText(engraved, R"(tab.strings="g2 d2 a1 e1")") == 1, "the tablature has the notes, on the bass's strings", engraved);
        check(countText(engraved, R"(tab.course="4" tab.fret="0")") >= 1, "E1 is the open E string", engraved);
        check(countText(engraved, R"(tab.course="2" tab.fret="0")") + countText(engraved, R"(tab.course="3" tab.fret="5")") >= 1, "D2 is on a string near", engraved);
        check(engraves(engraved), "a score with tablature engraves");
        // A fret set on the tablature changes the note
        const std::string fretted = bass.setFret(first + "-tab", 3, 2);
        check(fretted == first, "a fret set on the tablature note sets the staff's note");
        const std::string after = bass.engravingMei();
        check(countText(after, R"(tab.course="3" tab.fret="2")") >= 1, "and the tablature shows it", after);
        check(bass.describe(first).find(R"("pname":"b","oct":1)") != std::string::npos, "string 3 (A) fret 2 is a B1", bass.describe(first));
        // Saved with its tablature, read back without doubling it
        const std::string saved = bass.mei();
        Score reloaded;
        reloaded.load(saved);
        check(countText(reloaded.mei(), "<tabGrp ") == countText(saved, "<tabGrp "), "the tablature reads back the same", reloaded.mei());
        check(countText(reloaded.mei(false), "<tabGrp ") == 0, "and can be left out (for MIDI)");
        bass.undo();
        check(bass.describe(first).find(R"("pname":"e","oct":1)") != std::string::npos, "setting a fret undoes", bass.describe(first));
        // Frets written on the tablature: a rest becomes a note, a note a chord
        const std::string fifth = bass.nextEvent(bass.nextEvent(bass.nextEvent(bass.nextEvent(first, 1), 1), 1), 1);
        const std::string made = bass.writeFret(fifth + "-tab", 1, 5, 2, 0, false);
        check(bass.describe(made).find(R"("pname":"c","oct":3)") != std::string::npos, "fret 5 on the G string over a rest is a C3 half note", bass.describe(made));
        check(bass.describe(made).find(R"("dur":2)") != std::string::npos, "of the rhythm chosen", bass.describe(made));
        const size_t undoBefore = countText(bass.mei(), "<note ");
        const std::string added = bass.writeFret(made, 2, 7, 4, 0, true);
        check(!added.empty() && added != made && countText(bass.engravingMei(), "<chord ") == 1, "adding a fret makes a chord", bass.engravingMei());
        check(countText(bass.engravingMei(), R"(tab.course="2" tab.fret="7")") >= 1, "with the fret where written", bass.engravingMei());
        bass.undo();
        check(countText(bass.mei(), "<note ") == undoBefore, "in one undo step");
        check(!bass.removeTablature(first).empty() && countText(bass.engravingMei(), "<tabGrp ") == 0, "the tablature can be removed");
    }
    // Multi-measure rests: shown joined, the score unchanged
    {
        Score rests;
        rests.create({});
        const std::vector<std::string> measures = rests.measureIds();
        std::string id = rests.firstEvent();
        rests.setNote(id, 4, 1, 0); // a whole note in the first measure
        rests.setBarline(measures[5], "dbl");
        rests.setMultiRests(true);
        const std::string engraved = rests.engravingMei();
        // 2 to 6 (up to the double barline), then 7 to the end
        check(countText(engraved, "<multiRest ") == 2 && countText(engraved, R"(num="5")") == 1, "rests joined up to a barline", engraved);
        check(engraves(engraved), "and engraved");
        check(countText(rests.mei(), "<multiRest") == 0, "only on the page");
        const std::string excerpt = rests.excerpt(measures[1], measures[6]);
        check(countText(excerpt, R"(num="5")") == 1, "in excerpts too", excerpt);
    }
    // Slashes: a beat each, on the middle line, no stems
    {
        Score slashes;
        NewScoreOptions o;
        o.instrument = "bass-tab";
        slashes.create(o);
        const std::string first = slashes.toggleSlashes(slashes.firstEvent());
        check(slashes.describe(first).find(R"("slash":true)") != std::string::npos && slashes.describe(first).find(R"("dur":4)") != std::string::npos, "a slash a beat", slashes.describe(first));
        const std::string engraved = slashes.engravingMei();
        check(countText(engraved, R"(head.shape="slash")") == 4 && countText(engraved, "<tabGrp") == 0 && engraves(engraved), "four, and none in the tablature", engraved);
        check(countText(slashes.playedMei(), R"(head.shape="slash")") == 0, "not played");
        check(slashes.describe(slashes.toggleSlashes(first)).find(R"("kind":"mRest")") != std::string::npos, "toggled off: a measure rest");
    }
    // Transposing instruments: shown written for them, kept at concert pitch
    {
        Score horn;
        horn.create({}); // treble, C major
        const std::string first = horn.setNote(horn.firstEvent(), 6, 4, 0); // G4 (top line F5, 6 steps down)
        horn.setChordSymbol(first, "Bb7");
        horn.setTransposed(1, "Bb");
        const std::string engraved = horn.engravingMei();
        check(countText(engraved, R"(keysig="2s")") >= 1, "B♭ instruments read in D", engraved);
        check(countText(engraved, R"(pname="a" oct="4")") == 1 && countText(engraved, ">C7<") == 1, "G4 written A4, B♭7 written C7", engraved);
        check(countText(horn.mei(), R"(pname="g" oct="4")") == 1 && countText(horn.mei(), ">Bb7<") == 1, "the score stays at concert pitch");
        check(engraves(engraved), "and engraves");
        // Written on the staff as shown: A4 written is G4 concert
        const std::string next = horn.setNote(horn.nextEvent(first, 1), 5, 4, 0);
        check(horn.describe(next).find(R"("pname":"g","oct":4)") != std::string::npos, "notes written for it", horn.describe(next));
        horn.setTransposed(1, "Eb");
        check(countText(horn.engravingMei(), R"(pname="e" oct="5")") == 2, "E♭: a major sixth up", horn.engravingMei());
        horn.setTransposed(1, "");
        check(countText(horn.engravingMei(), R"(keysig="2s")") == 0, "and back to concert pitch");
    }
    // Stage directions
    {
        Score stage;
        stage.create({});
        const std::string first = stage.firstEvent();
        stage.toggleStageMark(first, "segno");
        stage.toggleStageMark(first, "dsCoda");
        check(stage.describe(first).find(R"("marks":" segno dsCoda ")") != std::string::npos, "a segno and a D.S. al Coda", stage.describe(first));
        stage.toggleStageMark(first, "fine");
        check(countText(stage.mei(), "D.S. al Coda") == 0 && countText(stage.mei(), ">Fine<") == 1, "one at the end", stage.mei());
        check(engraves(stage.engravingMei()), "engraved");
        stage.toggleStageMark(first, "segno");
        check(countText(stage.mei(), "segno") == 0, "and toggled off");
    }
    // Measure repeats (%): the staff's measure is the previous one again
    {
        Score repeats;
        NewScoreOptions o;
        o.instrument = "bass-tab";
        repeats.create(o);
        check(repeats.toggleMeasureRepeat(repeats.firstEvent()).empty(), "the first measure has none to repeat");
        std::string second = repeats.firstEvent();
        while (repeats.describe(second).find(R"("measureN":2)") == std::string::npos) {
            second = repeats.nextEvent(second, 1);
        }
        check(!repeats.setChordSymbol(second, "G7").empty(), "a chord on the second measure");
        const std::string repeat = repeats.toggleMeasureRepeat(second);
        check(repeats.describe(repeat).find(R"("kind":"mRpt")") != std::string::npos, "a measure repeat", repeats.describe(repeat));
        const std::string engraved = repeats.engravingMei();
        check(countText(engraved, "<mRpt ") == 2, "on the staff and its tablature", engraved);
        check(countText(engraved, "G7") == 1 && engraves(engraved), "keeping the chord, and engraving", engraved);
        check(countText(repeats.playedMei(), "<mRpt") == 0, "played as the measure before");
        const std::string note = repeats.setNote(repeat, 4, 4, 0);
        check(repeats.describe(note).find(R"("kind":"note")") != std::string::npos, "a note written over it replaces it");
        repeats.undo();
        check(repeats.describe(repeats.toggleMeasureRepeat(repeat)).find(R"("kind":"mRest")") != std::string::npos, "toggled off: a measure rest");
    }
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    (void)last;
    (void)second;
    (void)q2;
    return failures ? 1 : 0;
}
