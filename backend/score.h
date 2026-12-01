// The score being edited: an MEI document, changed by editing commands that
// address its elements by xml:id, with undo and redo.
//
// Each measure's layers always add up to the measure's length: new measures
// are filled with rests, and a note that replaces an event takes the time it
// needs from the events after it (up to the barline), or leaves rests behind.
#pragma once

#include "pugixml.hpp"

#include <string>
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
};

class Score {
public:
    Score();

    bool load(const std::string &mei, std::string *error = nullptr);
    void create(const NewScoreOptions &options);
    std::string mei() const;
    std::string title() const;

    // Editing. Each returns the id to select afterwards, or "" when nothing
    // changed. Durations are MEI's: 1 whole, 2 half, 4 quarter, 8 eighth…
    // A note's position is a diatonic step from the top line of its staff,
    // counted downwards (0 the top line, 1 the space below it…).
    std::string setNote(const std::string &eventId, int stepsFromTopLine, int duration, int dots);
    std::string addToChord(const std::string &noteId, int stepsFromTopLine);
    std::string setDuration(const std::string &eventId, int duration, int dots);
    std::string makeRest(const std::string &eventId);
    // "s", "f", "n", "ss", "ff", or "" for the key's own accidental
    std::string setAccidental(const std::string &noteId, const std::string &accidental);
    std::string transpose(const std::string &noteId, int steps);
    std::string toggleTie(const std::string &noteId);
    std::string appendMeasure();
    std::string deleteMeasure(const std::string &measureId);

    // The next or previous note, chord or rest in the same staff, across
    // measures
    std::string nextEvent(const std::string &eventId, int direction) const;
    // The first event of the score's first staff
    std::string firstEvent() const;
    // Describes an element for the frontend: kind, duration, pitch…
    std::string describe(const std::string &id) const;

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
    std::string newId();
    pugi::xml_node byId(const std::string &id) const;
    pugi::xml_node ancestor(pugi::xml_node node, const char *name) const;

    // Time in ticks: 1920 per whole note
    int measureLength(pugi::xml_node measure) const;
    std::vector<Event> events(pugi::xml_node layer) const;
    int eventLength(pugi::xml_node node) const;

    // Replaces an event by another of a new length, adjusting what follows in
    // the measure; returns the new node
    pugi::xml_node replaceEvent(pugi::xml_node event, const char *name, int duration, int dots);
    void fillWithRests(pugi::xml_node after, int position, int ticks);
    void unwrapBeams(pugi::xml_node layer);
    void beam(pugi::xml_node layer);
    void beamAll();

    // Pitch: the clef of a staff, and the key signature
    std::string clefOf(pugi::xml_node staff) const;
    int topLineStep(pugi::xml_node staff) const; // diatonic step of the top line: octave * 7 + letter
    void setPitch(pugi::xml_node note, int step);
    int keyFifths() const;
    std::string keyAccidental(char pname) const;
    void applyKey(pugi::xml_node note);
    int noteStep(pugi::xml_node note) const;

    pugi::xml_document m_document;
    std::vector<std::string> m_undo;
    std::vector<std::string> m_redo;
    int m_nextId = 1;
};
