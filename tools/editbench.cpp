// Times an edit the way the app does it, stage by stage, on a PC or on the
// tablet (no frontend needed):
//   editbench <verovio data> <score.mei> [page] [edits]
#include "engraver.h"
#include "score.h"

#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdio>
#include <fstream>
#include <sstream>

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    std::ifstream f(argv[2]);
    std::stringstream b;
    b << f.rdbuf();
    const int page = argc > 3 ? std::atoi(argv[3]) : 1;
    const int edits = argc > 4 ? std::atoi(argv[4]) : 5;
    Score score;
    score.load(b.str());
    Engraver engraver(argv[1]);
    engraver.setPageSize(954, 1330);
    engraver.loadMei(score.mei());
    std::string id = score.firstEvent();
    QElapsedTimer timer;
    auto lap = [&] {
        const double ms = timer.nsecsElapsed() / 1e6;
        timer.restart();
        return ms;
    };
    std::printf("%8s %8s %8s %8s %8s %8s %8s %8s %8s %8s %8s\n", "edit", "mei", "save", "load", "svg", "adapt", "parse", "draw", "elems", "png", "total");
    for (int i = 0; i < edits; i++) {
        QElapsedTimer total;
        total.start();
        timer.start();
        id = score.setNote(score.nextEvent(id, 1), 4, 4, 0);
        const double edit = lap();
        const std::string mei = score.mei();
        const double serialize = lap();
        QFile out(QStringLiteral("/tmp/editbench.mei"));
        out.open(QIODevice::WriteOnly);
        out.write(QByteArray::fromStdString(mei));
        out.close();
        const double save = lap();
        engraver.loadMei(mei);
        lap();
        std::vector<PageElement> elements;
        std::vector<PageStaff> staves;
        const QImage image = engraver.renderPage(page, &elements, &staves);
        lap();
        image.save(QStringLiteral("/tmp/editbench.bmp"));
        QJsonArray list;
        for (const PageElement &e : elements) {
            list.append(QJsonObject { { "id", QString::fromStdString(e.id) }, { "x", e.rect.x() } });
        }
        QFile json(QStringLiteral("/tmp/editbench.json"));
        json.open(QIODevice::WriteOnly);
        json.write(QJsonDocument(list).toJson(QJsonDocument::Compact));
        const double png = lap();
        const Engraver::Timings &t = engraver.timings;
        std::printf("%8.1f %8.1f %8.1f %8.1f %8.1f %8.1f %8.1f %8.1f %8.1f %8.1f %8.1f\n", edit, serialize, save, t.load, t.svg,
            t.adapt, t.parse, t.draw, t.elements, png, total.nsecsElapsed() / 1e6);
    }
    std::printf("%d pages, %zu elements on page %d\n", engraver.pageCount(), 0ul, page);
    return 0;
}
