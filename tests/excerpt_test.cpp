// Checks that each page engraved from an excerpt (as after an edit) shows the
// same notes and rests as the full layout's page:
//   excerpt_test <verovio data> <score.mei>
#include "engraver.h"
#include "score.h"

#include <QElapsedTimer>
#include <QGuiApplication>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>

static std::set<std::string> events(const std::vector<PageElement> &elements)
{
    std::set<std::string> ids;
    for (const PageElement &element : elements) {
        if (element.kind == "note" || element.kind == "rest" || element.kind == "mRest" || element.kind == "chord") {
            ids.insert(element.id);
        }
    }
    return ids;
}

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    std::ifstream f(argv[2]);
    std::stringstream b;
    b << f.rdbuf();
    Score score;
    score.load(b.str());
    Engraver engraver(argv[1]);
    engraver.setPageSize(954, 1330);
    engraver.loadMei(score.engravingMei());
    int failures = 0;
    double fullTime = 0, excerptTime = 0;
    const int pages = engraver.pageCount();
    for (int page = 1; page <= pages; page++) {
        engraver.loadMei(score.engravingMei());
        fullTime += engraver.timings.load;
        std::vector<PageElement> full, part;
        if (std::getenv("EXCERPT_DEBUG")) {
            setenv("SCORE_DUMP_SVG", ("/tmp/excerpt-full-" + std::to_string(page) + ".svg").c_str(), 1);
        }
        engraver.renderPage(page, &full);
        if (std::getenv("EXCERPT_DEBUG")) {
            setenv("SCORE_DUMP_SVG", ("/tmp/excerpt-part-" + std::to_string(page) + ".svg").c_str(), 1);
        }
        const auto [first, end] = engraver.excerptRange(page);
        engraver.loadExcerpt(score.excerpt(first, end), page);
        excerptTime += engraver.timings.load;
        engraver.renderPage(page, &part);
        if (events(full) != events(part)) {
            std::printf("page %d: %zu events in the full layout, %zu from the excerpt\n", page, events(full).size(), events(part).size());
            if (std::getenv("EXCERPT_DEBUG")) {
                for (const auto *list : { &full, &part }) {
                    std::printf("  measures:");
                    for (const PageElement &element : *list) {
                        if (element.kind == "measure") {
                            std::printf(" %s@%.0f,%.0f", element.id.c_str(), element.rect.x(), element.rect.y());
                        }
                    }
                    std::printf("\n");
                }
            }
            failures++;
        }
    }
    std::printf("%d pages, %d different; layout %.0f ms per page in full, %.0f from excerpts\n", pages, failures,
        fullTime / std::max(1, pages), excerptTime / std::max(1, pages));
    return failures ? 1 : 0;
}
