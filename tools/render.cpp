// Renders a page of an MEI file the way the app does, into a PNG, on a PC:
//   render <verovio data> <score.mei> <out.png> [page] [width height] [notation size %]
#include "engraver.h"

#include <QFile>
#include <QGuiApplication>

#include <cstdio>

int main(int argc, char **argv)
{
    if (argc < 4) {
        std::fprintf(stderr, "usage: render <verovio data> <score.mei> <out.png> [page] [width height]\n");
        return 1;
    }
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QFile file(QString::fromLocal8Bit(argv[2]));
    if (!file.open(QIODevice::ReadOnly)) {
        std::fprintf(stderr, "can't read %s\n", argv[2]);
        return 1;
    }
    Engraver engraver(argv[1]);
    if (!engraver.loadMei(file.readAll().toStdString())) {
        std::fprintf(stderr, "Verovio couldn't load %s\n", argv[2]);
        return 1;
    }
    engraver.setPageSize(argc > 6 ? std::atoi(argv[5]) : 954, argc > 6 ? std::atoi(argv[6]) : 1500);
    if (argc > 7) {
        engraver.setScale(std::atoi(argv[7]));
    }
    std::vector<PageElement> elements;
    const QImage image = engraver.renderPage(argc > 4 ? std::atoi(argv[4]) : 1, &elements);
    for (const PageElement &element : elements) {
        if (element.kind != "measure" && element.kind != "note" && element.kind != "rest" && element.kind != "chord") {
            std::printf("%s %s %.0f,%.0f %.0fx%.0f\n", element.kind.c_str(), element.id.c_str(), element.rect.x(), element.rect.y(), element.rect.width(), element.rect.height());
        }
    }
    return image.save(QString::fromLocal8Bit(argv[3])) ? 0 : 1;
}
