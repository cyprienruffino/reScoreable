// MuseScore (.mscz / .mscx) import and export for Score's MEI files.
//
// Qt-free; depends on pugixml and miniz (both bundled with Verovio).
// Conversions are best effort: what the converter can't represent is dropped
// and reported in *error as warnings (one per line), with a non-empty result.
// An empty result means failure, with the reason in *error.
#pragma once

#include <string>

namespace mscz {

struct Options {
    // museScore@version of written .mscx files. 4.60 is read by MuseScore
    // 4.6 and later; MuseScore refuses files newer than itself.
    std::string museScoreVersion = "4.60";
    std::string programVersion = "4.6.0";
};

// MEI 5 -> MuseScore .mscx text.
std::string meiToMscx(const std::string &mei, std::string *error, const Options &options = {});

// MuseScore .mscx text (MuseScore 3 or 4) -> MEI 5.
std::string mscxToMei(const std::string &mscx, std::string *error);

// MEI 5 -> MusicXML 4.0 (partwise), for other apps.
std::string meiToMusicXml(const std::string &mei, std::string *error);

// Writes a .mscz archive holding `mscx` as <basename of path>.mscx, plus the
// META-INF/container.xml that MuseScore 3 needs.
bool writeMscz(const std::string &path, const std::string &mscx, std::string *error);

// Reads the score of a .mscz archive.
bool readMscz(const std::string &path, std::string *mscx, std::string *error);

// In-memory variants.
bool writeMsczBytes(std::string *zip, const std::string &mscxName, const std::string &mscx, std::string *error);
bool readMsczBytes(const std::string &zip, std::string *mscx, std::string *error);

// Convenience: whole files, the direction chosen by extensions.
// .mei -> .mscz/.mscx/.musicxml, .mscz/.mscx -> .mei.
bool convertFile(const std::string &in, const std::string &out, std::string *error, const Options &options = {});

} // namespace mscz
