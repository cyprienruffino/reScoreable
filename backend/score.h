// The score being edited: an MEI document, changed by editing commands that
// address its elements by xml:id, with undo and redo.
//
// Each measure's layers always add up to the measure's length: new measures
// are filled with rests, and a note that replaces an event takes the time it
// needs from the events after it (up to the barline), or leaves rests behind.
#pragma once

#include "pugixml.hpp"

#include <map>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

struct NewScoreOptions {
    std::string title = "Untitled";
    std::string composer;
    // Staves, top to bottom: "treble", "bass", "treble8vb", "alto", "tenor";
    // "piano" is a treble and a bass staff joined by a brace
    std::string instrument = "treble";
    int fifths = 0;     // key signature: sharps if positive, flats if negative
    int beats = 4;      // time signature
    int beatUnit = 4;
    int measures = 8;
    int pickup = 0;     // a pickup measure of this duration (4: a quarter), or none
};

class Score {
public:
    Score();

    bool load(const std::string &mei, std::string *error = nullptr);
    void create(const NewScoreOptions &options);
    // The score as MEI; with its tablature staves filled in for other apps,
    // or without (for MIDI, where they would sound twice)
    std::string mei(bool withTablature = true) const;
    // For playing (MIDI): without tablature or slashes
    std::string playedMei() const;
    std::string title() const;
    std::string composer() const;
    int keyFifths() const;
    void setMetadata(const std::string &title, const std::string &composer);

    // Editing. Each returns the id to select afterwards, or "" when nothing
    // changed. Durations are MEI's: 1 whole, 2 half, 4 quarter, 8 eighth…
    // A note's position is a diatonic step from the top line of its staff,
    // counted downwards (0 the top line, 1 the space below it…).
    std::string setNote(const std::string &eventId, int stepsFromTopLine, int duration, int dots);
    // The first event of a voice (layer) in the measure and staff holding
    // eventId; voice 2 is created on demand, as an invisible measure-long space
    std::string voiceEvent(const std::string &eventId, int voice);
    std::string addToChord(const std::string &noteId, int stepsFromTopLine);
    std::string setDuration(const std::string &eventId, int duration, int dots);
    std::string makeRest(const std::string &eventId);
    // "s", "f", "n", "ss", "ff", or "" for the key's own accidental
    std::string setAccidental(const std::string &noteId, const std::string &accidental);
    std::string transpose(const std::string &noteId, int steps);
    std::string toggleTie(const std::string &noteId);
    std::string appendMeasure();
    std::string insertMeasureBefore(const std::string &measureId);
    std::string deleteMeasure(const std::string &measureId);
    // Copies the measure holding an element, or (extending) the measures
    // from the one copied through it; pastes them over the measures from
    // another on (with their markings, adding measures at the end if
    // needed), which must have the same staves
    bool copyMeasure(const std::string &id, bool extending = false);
    std::string pasteMeasure(const std::string &id);
    bool hasClipboard() const { return !m_clipboard.empty(); }
    int clipboardMeasures() const { return m_clipboardCount; }
    // Barlines: "rptstart" (left), "rptend", "dbl", "end" or "" (right)
    std::string setBarline(const std::string &id, const std::string &barline);

    // Staff and key: a staff's clef ("treble", "bass"…), the key signature
    // (in fifths); existing notes keep their letters and take the new key's
    // accidentals
    std::string setClef(const std::string &eventId, const std::string &clef);
    std::string setKey(const std::string &eventId, int fifths);
    // Moves the whole score by semitones, with its key signature
    std::string transposeScore(const std::string &eventId, int semitones);

    // Markings on the note, chord or rest holding eventId; each toggles.
    // Articulations: "stacc", "acc", "ten", "marc"; dynamics: "pp"… "ff",
    // "sfz", or "" to remove
    std::string toggleArticulation(const std::string &eventId, const std::string &artic);
    std::string toggleFermata(const std::string &eventId);
    std::string setDynamic(const std::string &eventId, const std::string &dynamic);
    // A slur from the event to the next one, or removes the slur starting there
    std::string toggleSlur(const std::string &eventId);
    // Turns an event into a triplet of rests, each half its length, or a
    // triplet holding the event back into a rest of its length
    std::string toggleTriplet(const std::string &eventId);
    // The event's staff, in its measure: the previous measure again (a
    // measure repeat, %), or back to a measure rest. Chord symbols and other
    // text stay at their beats.
    std::string toggleMeasureRepeat(const std::string &eventId);
    // Stage directions on the event's measure, each toggling: "segno",
    // "coda" (at its start), "toCoda", "fine", "dc", "dcFine", "ds",
    // "dsCoda" (at its end; one each)
    std::string toggleStageMark(const std::string &eventId, const std::string &mark);
    std::string stageMarksOf(pugi::xml_node measure) const;
    // The event's staff, in its measure: slashes, one a beat, under the
    // chord symbols (rhythm left to the player), or back to a measure rest
    std::string toggleSlashes(const std::string &eventId);
    static bool isSlash(pugi::xml_node note);
    // A chord symbol ("Cmaj7", "F#m7b5/E") on the event, or "" to remove it
    std::string setChordSymbol(const std::string &eventId, const std::string &symbol);
    // The lyric syllable under a note (verse 1), "" to remove it; a trailing
    // "-" joins it to the next syllable
    std::string setLyric(const std::string &noteId, const std::string &text);
    // Text attached to an event: "tempo" (a tempo marking) or "dir" (staff
    // text, like "rit." or "swing"); "" removes it
    std::string setText(const std::string &eventId, const std::string &kind, const std::string &text);
    std::string textOf(const std::string &eventId, const std::string &kind) const;
    std::string lyricOf(const std::string &noteId) const;

    // The next or previous note, chord or rest in the same staff, across
    // measures
    std::string nextEvent(const std::string &eventId, int direction) const;
    // The first event of the score's first staff shown
    std::string firstEvent() const;
    // Describes an element for the frontend: kind, duration, pitch…
    std::string describe(const std::string &id) const;

    // The measures from firstMeasure up to (not including) endMeasure, ""
    // for the end, as a score of their own: with the key, meter and clefs in
    // force where it starts, and without what refers outside it
    std::string excerpt(const std::string &firstMeasure, const std::string &endMeasure) const;
    // The ids of the measures, in order
    std::vector<std::string> measureIds() const;
    // Tablature: a tablature staff under a staff, showing its first voice on
    // the strings of a tuning ("bass4": E A D G, "guitar6": E A D G B E),
    // made from the staff (frets are chosen, or set with setFret). Its
    // elements' ids are the staff's with "-tab" after them.
    std::string addTablatureTo(const std::string &eventId, const std::string &tuning);
    std::string removeTablature(const std::string &eventId);
    // Puts a note (or its tablature note) on a string (from the top, 1) and fret
    std::string setFret(const std::string &noteId, int course, int fret);
    // A fret written on an event: a rest becomes a note of that rhythm, a
    // note moves there (or, adding, makes a chord), a chord gets one more
    std::string writeFret(const std::string &eventId, int course, int fret, int duration, int dots, bool adding);
    static std::string sourceId(const std::string &id); // a tablature element -> its staff's
    bool hasTablature() const;

    // The score as engraved: with a page header holding the title and
    // composer, on the first page only, without the hidden staves
    std::string engravingMei() const;

    // What's shown, on pages and in PDFs: staves (by number) and chord
    // symbols can be hidden; the score keeps them. At least one staff stays.
    void setHidden(const std::set<int> &staves, bool chordSymbols);
    const std::set<int> &hiddenStaves() const { return m_hiddenStaves; }
    bool chordSymbolsHidden() const { return m_chordSymbolsHidden; }
    // A staff shown written for a transposing instrument: "Bb", "Eb", "F",
    // "A" (sounding a major second, major sixth, fifth, minor third below
    // what's written), or "" at concert pitch. The score stays at concert
    // pitch; notes written on that staff are read as written for it.
    void setTransposed(int staff, const std::string &instrument);
    std::string transposedOf(int staff) const;
    const std::map<int, std::string> &transposedStaves() const { return m_transposed; }
    // Measures of rest in a row shown as one multi-measure rest
    void setMultiRests(bool on) { m_multiRests = on; }
    bool multiRests() const { return m_multiRests; }
    // The staves, top to bottom: their numbers and names (their labels, or
    // their clefs)
    std::vector<std::pair<int, std::string>> staffList() const;
    // Whether an element is on a hidden staff
    bool onHiddenStaff(const std::string &id) const;
    // The chord symbol shown over an event: its own, or one a hidden staff
    // lends at its beat
    std::string chordShownAt(const std::string &eventId) const;

    // The score as a chord grid, measure by measure, as JSON: [{id, n, beats,
    // chords: [{beat, text}], left, right, rehearsal}]. Chords come from the
    // staves shown, or are lent by a hidden one, as on the pages.
    std::string chordGrid() const;
    // Sets the chord symbol on a beat of a measure (from 1), or removes it
    // with ""; the one shown there is replaced. Returns an id to select.
    std::string setChordAt(const std::string &measureId, double beat, const std::string &symbol);
    // Replaces the chords shown in a measure, spread over its beats (two in
    // 4/4 on beats 1 and 3), or removes them with none
    std::string setChordsIn(const std::string &measureId, const std::vector<std::string> &chords);

    bool undo();
    bool redo();
    bool canUndo() const { return !m_undo.empty(); }
    bool canRedo() const { return !m_redo.empty(); }

private:
    struct Event {
        pugi::xml_node node;
        int start; // ticks from the measure's start
        int length;
    };

    void snapshot();
    void renumber(pugi::xml_node section);
    pugi::xml_node eventOf(pugi::xml_node node) const; // a chord's note -> its chord
    pugi::xml_node newMeasure(pugi::xml_node like, pugi::xml_node before, std::string *first);
    std::string newId();
    pugi::xml_node byId(const std::string &id) const;
    pugi::xml_node ancestor(pugi::xml_node node, const char *name) const;

    // Time in ticks: 1920 per whole note
    int measureLength(pugi::xml_node measure) const;
    void meterOf(pugi::xml_node measure, int *count, int *unit) const;
    void hideParts(pugi::xml_node root) const;
    void joinRests(pugi::xml_node root) const;
    void transposeStaves(pugi::xml_node root) const;
    int writtenSteps(pugi::xml_node staff) const; // diatonic steps written above concert
    pugi::xml_node emptyStaffMeasure(pugi::xml_node staff);
    double beatOf(pugi::xml_node measure, pugi::xml_node control) const;
    void addTablature(pugi::xml_node root) const;
    static void clearTablature(pugi::xml_node root);
    int midiOf(pugi::xml_node note) const;
    void setMidi(pugi::xml_node note, int midi);
    // The chord symbols shown in a measure, by beat: from the staves shown
    // first, top down, then from the top hidden staff that has some
    std::vector<std::pair<double, pugi::xml_node>> chordsShown(pugi::xml_node measure) const;
    // Puts a chord symbol on a beat, without an undo step; the id to select
    std::string placeChord(pugi::xml_node measure, double beat, const std::string &symbol);
    // With intoTuplets, a tuplet's events are listed instead of the tuplet
    std::vector<Event> events(pugi::xml_node layer, bool intoTuplets = false) const;
    int eventLength(pugi::xml_node node) const;

    // Replaces an event by another of a new length, adjusting what follows in
    // the measure; returns the new node
    pugi::xml_node replaceEvent(pugi::xml_node event, const char *name, int duration, int dots);
    void fillWithRests(pugi::xml_node after, int position, int ticks);
    void unwrapBeams(pugi::xml_node layer);
    void beam(pugi::xml_node layer);
    void beamAll();
    static void removeOrphans(pugi::xml_node root);
    static void addPageHeader(pugi::xml_node root);

    // Pitch: the clef of a staff, and the key signature
    std::string clefOf(pugi::xml_node staff) const;
    int topLineStep(pugi::xml_node staff) const; // diatonic step of the top line: octave * 7 + letter
    void setPitch(pugi::xml_node note, int step);
    std::string keyAccidental(char pname) const;
    void applyKey(pugi::xml_node note);
    int noteStep(pugi::xml_node note) const;

    pugi::xml_document m_document;
    std::vector<std::string> m_undo;
    std::vector<std::string> m_redo;
    int m_nextId = 1;
    std::unordered_set<std::string> m_ids; // ids loaded or given out, so new ones differ
    std::string m_clipboard; // copied measures, in a <clip>
    std::string m_clipboardFirst; // the first one's id
    int m_clipboardCount = 0;
    std::set<int> m_hiddenStaves;
    bool m_chordSymbolsHidden = false;
    bool m_multiRests = false;
    std::map<int, std::string> m_transposed;
};
