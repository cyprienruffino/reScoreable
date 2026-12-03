// iReal Pro charts: read, made into scores, written back.
//
//   ireal_test           the checks
//   ireal_test <file>    prints the charts in a file (an iReal Pro export)
#include "ireal.h"
#include "score.h"
#include "toolkit.h"

#include <QUrl>

#include <cstdio>
#include <fstream>
#include <sstream>

using namespace ireal;

static int failures = 0;

static void check(bool ok, const std::string &what, const std::string &detail = {})
{
    if (!ok) {
        std::printf("FAIL: %s\n%s\n", what.c_str(), detail.c_str());
        failures++;
    }
}

static std::string describe(const Song &song)
{
    std::ostringstream out;
    out << song.title << " | " << song.composer << " | " << song.style << " | fifths " << song.fifths << (song.minor ? " minor" : "")
        << " | " << song.measures.size() << " measures\n";
    for (size_t i = 0; i < song.measures.size(); i++) {
        const Measure &m = song.measures[i];
        out << "  " << i + 1 << " " << m.count << "/" << m.unit << (m.left.empty() ? "" : " left=" + m.left)
            << (m.right.empty() ? "" : " right=" + m.right) << (m.rehearsal.empty() ? "" : " [" + m.rehearsal + "]")
            << (m.repeat ? " %" : "") << (m.text.empty() ? "" : " \"" + m.text + "\"");
        for (const std::string &mark : m.marks) {
            out << " <" << mark << ">";
        }
        out << " :";
        for (const Chord &chord : m.chords) {
            out << " " << chord.text << "@" << chord.beat;
        }
        out << "\n";
    }
    return out.str();
}

int main(int argc, char **argv)
{
    // ireal_test --check <file>: every chart loads as a score and engraves
    if (argc > 2 && std::string(argv[1]) == "--check") {
        std::ifstream in(argv[2]);
        std::ostringstream text;
        text << in.rdbuf();
        int bad = 0;
        const std::vector<Song> songs = parse(text.str());
        for (const Song &song : songs) {
            Score score;
            std::string error;
            vrv::Toolkit toolkit(false);
            toolkit.SetResourcePath(VEROVIO_DATA);
            if (!score.load(meiOf(song), &error) || !toolkit.LoadData(score.engravingMei()) || toolkit.GetPageCount() < 1) {
                std::printf("%s: %s\n", song.title.c_str(), error.c_str());
                bad++;
            }
        }
        std::printf("%d of %d charts don't make a score\n", bad, int(songs.size()));
        return bad ? 1 : 0;
    }
    if (argc > 1) {
        std::ifstream in(argv[1]);
        std::ostringstream text;
        text << in.rdbuf();
        std::string error;
        const std::vector<Song> songs = parse(text.str(), &error);
        for (const Song &song : songs) {
            std::printf("%s", describe(song).c_str());
        }
        if (songs.empty()) {
            std::printf("%s\n", error.c_str());
        }
        return songs.empty() ? 1 : 0;
    }

    // Scrambling is its own inverse, and leaves the last 51 characters
    {
        std::string music;
        for (int i = 0; i < 173; i++) {
            music += char('a' + i % 26);
        }
        check(scramble(scramble(music)) == music, "scrambling twice gives the music back");
        check(scramble(music) != music && scramble(music).substr(150) == music.substr(150), "only whole blocks of 50 are scrambled");
    }

    // An old-style chart, as plain text: sections, repeats, a measure
    // repeat, two chords a measure, an ending, stage directions
    const std::string data = "My Tune=Doe John=Medium Swing=F=n="
                             "{*AT44F^7   |G-7 C7 |x   |A-7 D7 }"
                             "[*BSBb^7   |Bb-7 Eb7 |N1Ah7 D7b9 |G-7 C7 <D.S. al Coda>]"
                             "[QF^7   |n   Z";
    // Percent-encoded, as iReal Pro writes its links
    const std::string chart = "<a href=\"irealbook://" + QUrl::toPercentEncoding(QString::fromStdString(data)).toStdString() + "\">My Tune</a>";
    std::string error;
    const std::vector<Song> songs = parse(chart, &error);
    check(songs.size() == 1, "one chart read", error);
    if (songs.size() == 1) {
        const Song &song = songs[0];
        const std::string text = describe(song);
        check(song.title == "My Tune" && song.composer == "John Doe" && song.fifths == -1, "its title, composer and key", text);
        check(song.measures.size() == 10, "ten measures", text);
        if (song.measures.size() == 10) {
            const auto &m = song.measures;
            check(m[0].rehearsal == "A" && m[0].left == "rptstart" && m[0].chords.size() == 1 && m[0].chords[0].text == "F\xCE\x94" "7",
                "a section A, a repeat, F with a triangle", text);
            check(m[1].chords.size() == 2 && m[1].chords[1].text == "C7" && m[1].chords[1].beat == 3, "C7 on beat 3", text);
            check(m[2].repeat && m[3].right == "rptend", "a measure repeat, the repeat's end", text);
            check(m[4].rehearsal == "B" && m[3].right == "rptend" && m[4].marks.size() == 1 && m[4].marks[0] == "segno", "a segno", text);
            check(m[6].text == "1." && m[6].chords[0].text == "A\xC3\xB8" "7", "an ending, A half-diminished", text);
            check(m[7].marks.size() == 1 && m[7].marks[0] == "dsCoda" && m[7].right == "dbl", "D.S. al Coda, a double barline", text);
            check(m[8].marks.size() == 1 && m[8].marks[0] == "coda", "the coda", text);
            check(m[9].chords.size() == 1 && m[9].chords[0].text == "N.C." && m[9].right == "end", "no chord, the end", text);
        }

        // As a score: it loads and engraves, with its chords in the grid
        const std::string mei = meiOf(song);
        Score score;
        std::string loadError;
        check(score.load(mei, &loadError), "the score loads", loadError + "\n" + mei);
        vrv::Toolkit toolkit(false);
        toolkit.SetResourcePath(VEROVIO_DATA);
        check(toolkit.LoadData(score.engravingMei()) && toolkit.GetPageCount() > 0, "and engraves");
        const std::string grid = score.chordGrid();
        check(grid.find(R"({"beat":3,"text":"C7"})") != std::string::npos && grid.find(R"("rehearsal":"B")") != std::string::npos,
            "its chord grid", grid);

        // Back as a chart, read again: the same
        const Song back = songOf(score.title(), score.composer(), score.keyFifths(), grid);
        const std::string link = linkOf({ back });
        const std::vector<Song> again = parse(link, &error);
        check(again.size() == 1, "written as a link and read again", link);
        if (again.size() == 1) {
            const std::string before = describe(song), after = describe(again[0]);
            check(before.substr(before.find('\n')) == after.substr(after.find('\n')), "the same measures", before + "\n" + after);
        }
        check(htmlOf({ back }).find("<a href=\"irealb://") != std::string::npos, "and as a page");
    }

    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
