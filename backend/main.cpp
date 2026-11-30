// Score's backend: holds the score, engraves it with Verovio and draws its
// pages for the frontend. AppLoad starts it with its socket path as the first
// argument, in the application directory.
//
// Messages carry JSON. Page images and their element lists are written to
// files in /tmp/score, whose paths the messages carry.

#include "appload.h"
#include "engraver.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <iostream>

// Must match ui/main.qml
constexpr int MSG_OPEN = 1;       // {path?, width, height}: load a score, laid out for that page size
constexpr int MSG_PAGE = 2;       // {page}: draw a page
constexpr int MSG_EXPORT_PDF = 3; // {path}: write the score as a PDF
constexpr int MSG_READY = 100;
constexpr int MSG_OPENED = 101;   // {path, title, pages}
constexpr int MSG_DRAWN = 102;    // {page, pages, image, elements}
constexpr int MSG_EXPORTED = 103; // {path}
constexpr int MSG_ERROR = 104;    // {message}

namespace {

const QString outputDir = QStringLiteral("/tmp/score");

std::string json(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact).toStdString();
}

QJsonObject parse(const std::string &contents)
{
    return QJsonDocument::fromJson(QByteArray::fromStdString(contents)).object();
}

QString readFile(const QString &path, bool *ok)
{
    QFile file(path);
    *ok = file.open(QIODevice::ReadOnly);
    return *ok ? QString::fromUtf8(file.readAll()) : QString();
}

} // namespace

int main(int argc, char *argv[])
{
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <appload socket path>" << std::endl;
        return 1;
    }
    // Drawing needs a Gui application, but no screen
    qputenv("QT_QPA_PLATFORM", "offscreen");
    int qtArgc = 1;
    QGuiApplication app(qtArgc, argv);

    appload::Connection appload;
    if (!appload.connect(argv[1])) {
        perror("connect");
        return 1;
    }

    Engraver engraver("backend/verovio");
    QDir().mkpath(outputDir);
    int drawCount = 0;

    auto error = [&](const QString &message) {
        std::cerr << message.toStdString() << std::endl;
        appload.send(MSG_ERROR, json({ { "message", message } }));
    };

    appload::Message message;
    while (appload.receive(&message)) {
        switch (message.type) {
        case appload::MSG_TERMINATE:
            return 0;
        case appload::MSG_NEW_FRONTEND:
            appload.send(MSG_READY, "{}");
            break;
        case MSG_OPEN: {
            const QJsonObject request = parse(message.contents);
            const QString path = request.value("path").toString("backend/samples/sample.mei");
            bool ok = false;
            const QString mei = readFile(path, &ok);
            if (!ok || !engraver.loadMei(mei.toStdString())) {
                error(QStringLiteral("Couldn't open %1").arg(path));
                break;
            }
            engraver.setPageSize(request.value("width").toInt(954), request.value("height").toInt(1500));
            const auto title = QRegularExpression(QStringLiteral("<title[^>]*>([^<]*)</title>")).match(mei);
            appload.send(MSG_OPENED, json({ { "path", path }, { "pages", engraver.pageCount() },
                { "title", title.hasMatch() ? title.captured(1).trimmed() : QStringLiteral("Untitled") } }));
            break;
        }
        case MSG_PAGE: {
            const int page = std::clamp(parse(message.contents).value("page").toInt(1), 1, std::max(1, engraver.pageCount()));
            std::vector<PageElement> elements;
            const QImage image = engraver.renderPage(page, &elements);
            // A new name each time, so the frontend doesn't show a cached image
            for (const QString &old : QDir(outputDir).entryList({ "page-*" })) {
                QFile::remove(outputDir + "/" + old);
            }
            const QString imagePath = QStringLiteral("%1/page-%2.png").arg(outputDir).arg(++drawCount);
            image.save(imagePath);
            QJsonArray list;
            for (const PageElement &element : elements) {
                list.append(QJsonObject { { "id", QString::fromStdString(element.id) },
                    { "kind", QString::fromStdString(element.kind) },
                    { "x", element.rect.x() }, { "y", element.rect.y() },
                    { "w", element.rect.width() }, { "h", element.rect.height() } });
            }
            const QString elementsPath = QStringLiteral("%1/page-%2.json").arg(outputDir).arg(drawCount);
            QFile file(elementsPath);
            if (file.open(QIODevice::WriteOnly)) {
                file.write(QJsonDocument(list).toJson(QJsonDocument::Compact));
            }
            appload.send(MSG_DRAWN, json({ { "page", page }, { "pages", engraver.pageCount() },
                { "image", imagePath }, { "elements", elementsPath } }));
            break;
        }
        case MSG_EXPORT_PDF: {
            const QString path = parse(message.contents).value("path").toString(outputDir + "/score.pdf");
            if (engraver.exportPdf(path)) {
                appload.send(MSG_EXPORTED, json({ { "path", path } }));
            } else {
                error(QStringLiteral("Couldn't write %1").arg(path));
            }
            break;
        }
        default:
            std::cerr << "Unknown message type " << message.type << std::endl;
        }
    }
    return 0;
}
