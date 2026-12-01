// Checks that each page engraved from an excerpt (as after an edit) shows the
// same notes and rests as the full layout's page:
//   excerpt_test <verovio data> <score.mei>
#include "engraver.h"
#include "score.h"

#include <QElapsedTimer>
#include <QGuiApplication>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

// The page's notes and rests, and where they are
static std::map<std::string, QPointF> events(const std::vector<PageElement> &elements)
{
    std::map<std::string, QPointF> found;
    for (const PageElement &element : elements) {
        if (element.kind == "note" || element.kind == "rest" || element.kind == "mRest" || element.kind == "chord") {
            found[element.id] = element.rect.topLeft();
        }
    }
    return found;
}

// The same notes and rests (and with EXCERPT_POSITIONS, at the same places,
// give or take a few pixels; Verovio spaces them a little differently with
// encoded breaks): what differs, or ""
static std::string difference(const std::map<std::string, QPointF> &full, const std::map<std::string, QPointF> &part)
{
    for (const auto &[id, at] : full) {
        const auto other = part.find(id);
        if (other == part.end()) {
            return id + " missing from the excerpt";
        }
        if (std::getenv("EXCERPT_POSITIONS") && (std::abs(other->second.x() - at.x()) > 8 || std::abs(other->second.y() - at.y()) > 8)) {
            char text[160];
            std::snprintf(text, sizeof text, "%s at %.0f,%.0f instead of %.0f,%.0f", id.c_str(), other->second.x(),
                other->second.y(), at.x(), at.y());
            return text;
        }
    }
    return part.size() == full.size() ? "" : "the excerpt has more";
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
        if (const std::string different = difference(events(full), events(part)); !different.empty()) {
            std::printf("page %d: %s\n", page, different.c_str());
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
