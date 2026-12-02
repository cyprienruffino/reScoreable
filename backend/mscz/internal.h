#pragma once

#include "model.h"
#include "mscz.h"

namespace pugi {
class xml_node;
class xml_document;
} // namespace pugi

namespace mscz {

bool readMei(const std::string &mei, Score *score, Warnings *warnings, std::string *error);
std::string writeMei(const Score &score, Warnings *warnings);
bool readMscx(const std::string &mscx, Score *score, Warnings *warnings, std::string *error);
// MuseScore 1.x (no <Score>) -> a document in the layout of newer files
bool upgradeMscx114(const pugi::xml_node &root, pugi::xml_document *out, Warnings *warnings, std::string *error);
std::string writeMscx(const Score &score, const Options &options, Warnings *warnings);
std::string writeMusicXml(const Score &score, Warnings *warnings);

// Ids of every event and note, in score order: id -> location.
struct Loc {
    int measure = -1, staff = -1, layer = -1, event = -1, note = -1;
};
std::map<std::string, Loc> indexIds(const Score &score);

// Fills Event::onset and Event::len from durations and tuplets, and
// Measure::len when it is zero.
void computeTiming(Score &score);

} // namespace mscz
