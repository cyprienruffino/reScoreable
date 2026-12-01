// Edits and undoes a score like the app does, re-engraving after each step,
// and checks that the page's music glyphs are still defined and used:
//   engraver_reload <verovio data> <score.mei> <output prefix>
#include "engraver.h"
#include "score.h"

#include <QGuiApplication>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <sstream>

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    std::ifstream f(argv[2]);
    std::stringstream b;
    b << f.rdbuf();
    Score score;
    score.load(b.str());
    Engraver e(argv[1]);
    e.setPageSize(954, 1330);
    std::string id = score.firstEvent();
    const char *steps[] = { "load", "note", "note", "note", "undo", "undo", "undo" };
    int failures = 0;
    for (int i = 0; i < 7; i++) {
        const std::string step = steps[i];
        if (step == "note") {
            id = score.setNote(score.nextEvent(id, 1), 4, 4, 0);
        } else if (step == "undo") {
            score.undo();
        }
        e.loadMei(score.mei());
        const std::string dump = std::string(argv[3]) + std::to_string(i) + ".svg";
        setenv("SCORE_DUMP_SVG", dump.c_str(), 1);
        e.renderPage(1).save(QString::fromStdString(std::string(argv[3]) + std::to_string(i) + ".png"));
        std::ifstream d(dump);
        std::stringstream s;
        s << d.rdbuf();
        const std::string svg = s.str();
        auto count = [&](const char *pattern) {
            const std::regex re(pattern);
            return long(std::distance(std::sregex_iterator(svg.begin(), svg.end(), re), std::sregex_iterator()));
        };
        const long defs = count("<g id=\"E[0-9A-F]{3}-");
        const long uses = count("<use ");
        std::printf("%s: glyph definitions %ld, uses %ld\n", step.c_str(), defs, uses);
        failures += defs == 0 || uses == 0;
    }
    return failures;
}
