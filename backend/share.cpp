#include "share.h"

#include "ireal.h"

#include "toolkit.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QUrl>

#include <algorithm>
#include <mutex>
#include <vector>

namespace {

constexpr qint64 MAX_UPLOAD = 32 * 1024 * 1024;

QString htmlEscape(const QString &text)
{
    return text.toHtmlEscaped();
}

// Splits a multipart/form-data body into (filename, contents) pairs
std::vector<std::pair<QString, QByteArray>> parseMultipart(const QByteArray &body, const QByteArray &boundary)
{
    std::vector<std::pair<QString, QByteArray>> files;
    const QByteArray delimiter = "--" + boundary;
    qsizetype at = body.indexOf(delimiter);
    while (at >= 0) {
        at += delimiter.size();
        if (body.mid(at, 2) == "--") {
            break;
        }
        const qsizetype headersEnd = body.indexOf("\r\n\r\n", at);
        const qsizetype next = body.indexOf(delimiter, headersEnd);
        if (headersEnd < 0 || next < 0) {
            break;
        }
        const QByteArray headers = body.mid(at, headersEnd - at);
        const qsizetype nameAt = headers.indexOf("filename=\"");
        if (nameAt >= 0) {
            const qsizetype nameEnd = headers.indexOf('"', nameAt + 10);
            const QString filename = QString::fromUtf8(headers.mid(nameAt + 10, nameEnd - nameAt - 10));
            // The part ends with \r\n before the next delimiter
            const QByteArray contents = body.mid(headersEnd + 4, next - headersEnd - 4 - 2);
            if (!filename.isEmpty()) {
                files.emplace_back(QFileInfo(filename).fileName(), contents);
            }
        }
        at = next;
    }
    return files;
}

QString uniquePath(const QString &dir, QString base, const QString &extension)
{
    base.replace(QRegularExpression(QStringLiteral("[/\\\\:*?\"<>|]")), QStringLiteral("-"));
    QString path = dir + "/" + base + "." + extension;
    for (int n = 2; QFile::exists(path); n++) {
        path = QStringLiteral("%1/%2 %3.%4").arg(dir, base).arg(n).arg(extension);
    }
    return path;
}

} // namespace

struct ShareServer::State {
    QString scoresDir;
    std::string resources;
    std::vector<Converter> converters;
    std::mutex verovio; // one MusicXML conversion at a time

    QByteArray page(const QString &message) const
    {
        QString html = QStringLiteral(
            "<!doctype html><html><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width\">"
            "<title>Score</title><style>body{font-family:sans-serif;max-width:46rem;margin:2rem auto;padding:0 1rem}"
            "table{border-collapse:collapse;width:100%}td{padding:.4rem;border-bottom:1px solid #ccc}"
            "a{margin-right:.8rem}.msg{background:#eef;padding:.6rem}</style></head><body><h1>Scores on the tablet</h1>");
        if (!message.isEmpty()) {
            html += "<p class=\"msg\">" + htmlEscape(message) + "</p>";
        }
        html += "<table>";
        // Every score, folders included, by path in the scores' folder
        QFileInfoList entries;
        QDirIterator it(scoresDir, { "*.mei" }, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            entries.append(QFileInfo(it.next()));
        }
        std::sort(entries.begin(), entries.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() > b.lastModified(); });
        for (const QFileInfo &entry : entries) {
            const QString name = entry.absoluteFilePath().mid(scoresDir.size() + 1).chopped(4);
            const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(name, "/"));
            html += "<tr><td>" + htmlEscape(name) + "</td><td>" + entry.lastModified().toString("yyyy-MM-dd hh:mm") + "</td><td>";
            html += "<a href=\"/download/" + encoded + ".mei\">MEI</a>";
            for (const Converter &converter : converters) {
                if (converter.fromMei) {
                    html += "<a href=\"/download/" + encoded + "." + converter.extension + "\">" + htmlEscape(converter.label) + "</a>";
                }
            }
            html += "</td></tr>";
        }
        if (entries.isEmpty()) {
            html += "<tr><td>No scores yet</td></tr>";
        }
        QString accepted = ".mei,.musicxml,.xml,.mxl,.html,.htm,.txt";
        for (const Converter &converter : converters) {
            if (converter.toMei) {
                accepted += ",." + converter.extension;
            }
        }
        html += "</table><h2>Add scores</h2><p>MEI, MusicXML, iReal Pro (its HTML exports)";
        for (const Converter &converter : converters) {
            if (converter.toMei) {
                html += ", " + htmlEscape(converter.label);
            }
        }
        html += "</p><form method=\"post\" action=\"/upload\" enctype=\"multipart/form-data\">"
                "<input type=\"file\" name=\"files\" multiple accept=\"" + accepted + "\"> <button>Upload</button></form>"
                "<h2>Add an iReal Pro link</h2><p>Paste an irealb:// link (copy it from a forum or iReal Pro's sharing): one "
                "chart becomes a score; a playlist, like the Jazz 1460, a library to open charts from, in the score list.</p>"
                "<form method=\"post\" action=\"/ireal\" enctype=\"text/plain\"><textarea name=\"link\" rows=\"4\" "
                "style=\"width:100%\"></textarea><br><button>Add</button></form>"
                "</body></html>";
        return html.toUtf8();
    }

    // Saves an uploaded file as an MEI score; returns what happened, and
    // where it went in savedPath (empty on failure)
    QString save(const QString &filename, const QByteArray &contents, QString *savedPath = nullptr)
    {
        const QFileInfo info(filename);
        const QString extension = info.suffix().toLower();
        const QString base = info.completeBaseName();
        // iReal Pro charts: a score each, or a library of them when many
        if (extension == "html" || extension == "htm" || extension == "txt") {
            const std::string text = contents.toStdString();
            std::string error;
            const std::vector<ireal::Song> songs = ireal::parse(text, &error);
            if (songs.empty()) {
                return filename + ": " + QString::fromStdString(error);
            }
            if (songs.size() >= ireal::LIBRARY_SIZE) {
                // Each playlist of many charts its own library; else all of them as one
                const QString dir = QFileInfo(scoresDir).absolutePath() + "/ireal";
                QDir().mkpath(dir);
                std::vector<std::pair<QString, std::string>> libraries;
                for (const std::string &link : ireal::links(text)) {
                    const std::string name = ireal::playlistName(link);
                    if (!name.empty() && ireal::parse(link).size() >= ireal::LIBRARY_SIZE) {
                        libraries.push_back({ QString::fromStdString(name), link });
                    }
                }
                if (libraries.empty()) {
                    std::string all;
                    for (const std::string &link : ireal::links(text)) {
                        all += link + "\n";
                    }
                    libraries.push_back({ base, all });
                }
                QStringList added;
                for (const auto &[name, links] : libraries) {
                    QFile file(uniquePath(dir, name, "txt"));
                    if (!file.open(QIODevice::WriteOnly) || file.write(QByteArray::fromStdString(links)) < 0) {
                        return filename + ": couldn't save the library " + name;
                    }
                    if (savedPath && savedPath->isEmpty()) {
                        *savedPath = file.fileName();
                    }
                    added << QStringLiteral("%1 (%2 charts)").arg(QFileInfo(file.fileName()).completeBaseName())
                                 .arg(ireal::parse(links).size());
                }
                return filename + ": added the iReal Pro library " + added.join(", ");
            }
            QDir().mkpath(scoresDir);
            for (const ireal::Song &song : songs) {
                QFile file(uniquePath(scoresDir, QString::fromStdString(song.title.empty() ? "Untitled" : song.title), "mei"));
                if (!file.open(QIODevice::WriteOnly) || file.write(QByteArray::fromStdString(ireal::meiOf(song))) < 0) {
                    return filename + ": couldn't save " + QString::fromStdString(song.title);
                }
                if (savedPath && savedPath->isEmpty()) {
                    *savedPath = file.fileName();
                }
            }
            return filename + ": added " + (songs.size() == 1 ? QString::fromStdString(songs[0].title)
                                                              : QString::number(songs.size()) + " iReal Pro charts");
        }
        QString error;
        std::string mei;
        if (extension == "mei") {
            mei = contents.toStdString();
        } else if (extension == "musicxml" || extension == "xml" || extension == "mxl") {
            std::lock_guard lock(verovio);
            vrv::Toolkit toolkit(false);
            toolkit.SetResourcePath(resources);
            if (extension == "mxl") {
                toolkit.LoadZipDataBuffer(reinterpret_cast<const unsigned char *>(contents.constData()), int(contents.size()));
            } else {
                toolkit.LoadData(contents.toStdString());
            }
            mei = toolkit.GetPageCount() > 0 ? toolkit.GetMEI() : "";
            if (mei.empty()) {
                error = QStringLiteral("not a MusicXML file Verovio can read");
            }
        } else {
            bool handled = false;
            for (const Converter &converter : converters) {
                // A .mscz converter takes plain .mscx too
                if (converter.toMei && (converter.extension == extension || (extension == "mscx" && converter.extension == "mscz"))) {
                    mei = converter.toMei(contents, &error);
                    handled = true;
                }
            }
            if (!handled) {
                error = QStringLiteral("unknown file type");
            }
        }
        if (mei.empty()) {
            return filename + ": " + (error.isEmpty() ? QStringLiteral("couldn't convert it") : error);
        }
        QDir().mkpath(scoresDir);
        QFile file(uniquePath(scoresDir, base, "mei"));
        if (!file.open(QIODevice::WriteOnly) || file.write(QByteArray::fromStdString(mei)) < 0) {
            return filename + ": couldn't save it";
        }
        if (savedPath) {
            *savedPath = file.fileName();
        }
        return filename + ": added as " + QFileInfo(file.fileName()).completeBaseName();
    }

    void respond(QTcpSocket *socket, const QByteArray &status, const QByteArray &type, const QByteArray &body,
        const QByteArray &extraHeaders = {})
    {
        socket->write("HTTP/1.1 " + status + "\r\nContent-Type: " + type + "\r\nContent-Length: "
            + QByteArray::number(body.size()) + "\r\nConnection: close\r\n" + extraHeaders + "\r\n");
        socket->write(body);
        socket->disconnectFromHost();
    }

    void handle(QTcpSocket *socket, const QByteArray &method, const QString &path, const QByteArray &contentType,
        const QByteArray &body)
    {
        if (method == "GET" && (path == "/" || path.isEmpty())) {
            respond(socket, "200 OK", "text/html; charset=utf-8", page({}));
            return;
        }
        if (method == "GET" && path.startsWith("/download/")) {
            // By its path in the scores' folder, never out of it
            const QString name = path.mid(10);
            const QString extension = QFileInfo(name).suffix().toLower();
            const QString base = name.left(name.size() - extension.size() - 1);
            const QString scorePath = QDir::cleanPath(scoresDir + "/" + base + ".mei");
            QFile file(scorePath.startsWith(scoresDir + "/") ? scorePath : QString());
            if (!file.open(QIODevice::ReadOnly)) {
                respond(socket, "404 Not Found", "text/plain", "No such score");
                return;
            }
            const QByteArray mei = file.readAll();
            QByteArray data;
            QByteArray type = "application/octet-stream";
            QString error;
            if (extension == "mei") {
                data = mei;
                type = "application/mei+xml";
            } else {
                for (const Converter &converter : converters) {
                    if (converter.fromMei && converter.extension == extension) {
                        data = converter.fromMei(mei.toStdString(), &error);
                    }
                }
            }
            if (data.isEmpty()) {
                respond(socket, "500 Internal Server Error", "text/plain; charset=utf-8",
                    ("Couldn't convert " + name + ": " + error).toUtf8());
                return;
            }
            const QByteArray disposition = "Content-Disposition: attachment; filename*=UTF-8''"
                + QUrl::toPercentEncoding(QFileInfo(base).fileName() + "." + extension) + "\r\n";
            respond(socket, "200 OK", type, data, disposition);
            return;
        }
        if (method == "POST" && path == "/ireal") {
            // A pasted link: the body is "link=" and the text as typed
            respond(socket, "200 OK", "text/html; charset=utf-8", page(save(QStringLiteral("iReal Pro.txt"), body)));
            return;
        }
        if (method == "POST" && path == "/upload") {
            const qsizetype at = contentType.indexOf("boundary=");
            QStringList results;
            if (at >= 0) {
                QByteArray boundary = contentType.mid(at + 9).trimmed();
                if (boundary.startsWith('"')) {
                    boundary = boundary.mid(1, boundary.size() - 2);
                }
                for (const auto &[filename, contents] : parseMultipart(body, boundary)) {
                    results << save(filename, contents);
                }
            }
            respond(socket, "200 OK", "text/html; charset=utf-8",
                page(results.isEmpty() ? QStringLiteral("No file received") : results.join(QStringLiteral(" · "))));
            return;
        }
        respond(socket, "404 Not Found", "text/plain", "Not found");
    }
};

ShareServer::ShareServer(const QString &scoresDir, const std::string &verovioResources)
    : m_state(std::make_shared<State>())
{
    m_state->scoresDir = scoresDir;
    m_state->resources = verovioResources;
}

ShareServer::~ShareServer()
{
    stop();
}

void ShareServer::addConverter(const Converter &converter)
{
    m_state->converters.push_back(converter);
}

QString ShareServer::importFile(const QString &path, QString *savedPath)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QFileInfo(path).fileName() + ": couldn't read it";
    }
    return m_state->save(QFileInfo(path).fileName(), file.readAll(), savedPath);
}

QString ShareServer::importText(const QString &filename, const QByteArray &contents, QString *savedPath)
{
    return m_state->save(filename, contents, savedPath);
}

QStringList ShareServer::importableExtensions() const
{
    QStringList extensions { "mei", "musicxml", "xml", "mxl", "html", "htm", "txt" };
    for (const Converter &converter : m_state->converters) {
        if (converter.toMei) {
            extensions << converter.extension;
            if (converter.extension == "mscz") {
                extensions << "mscx";
            }
        }
    }
    return extensions;
}

bool ShareServer::running() const
{
    return m_thread != nullptr;
}

QString ShareServer::start(quint16 port)
{
    if (m_thread) {
        stop();
    }
    m_thread = new QThread;
    m_thread->start();
    std::shared_ptr<State> state = m_state;
    bool listening = false;
    QTcpServer *server = nullptr;
    // The server lives in the thread, so its sockets are handled there
    QObject *context = new QObject;
    context->moveToThread(m_thread);
    QMetaObject::invokeMethod(context, [&] {
        server = new QTcpServer;
        listening = server->listen(QHostAddress::AnyIPv4, port);
        QObject::connect(server, &QTcpServer::newConnection, server, [server, state] {
            while (QTcpSocket *socket = server->nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, buffer, state] {
                    *buffer += socket->readAll();
                    const qsizetype headersEnd = buffer->indexOf("\r\n\r\n");
                    if (headersEnd < 0) {
                        if (buffer->size() > 64 * 1024) {
                            socket->abort();
                        }
                        return;
                    }
                    const QList<QByteArray> lines = buffer->left(headersEnd).split('\n');
                    const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
                    qint64 length = 0;
                    QByteArray contentType;
                    for (const QByteArray &line : lines.mid(1)) {
                        const qsizetype colon = line.indexOf(':');
                        const QByteArray name = line.left(colon).trimmed().toLower();
                        if (name == "content-length") {
                            length = line.mid(colon + 1).trimmed().toLongLong();
                        } else if (name == "content-type") {
                            contentType = line.mid(colon + 1).trimmed();
                        }
                    }
                    if (length > MAX_UPLOAD) {
                        state->respond(socket, "413 Payload Too Large", "text/plain", "Too large");
                        return;
                    }
                    if (buffer->size() - headersEnd - 4 < length) {
                        return; // the rest of the body is coming
                    }
                    const QString path = QUrl::fromPercentEncoding(request.value(1).split('?').value(0));
                    state->handle(socket, request.value(0), path, contentType, buffer->mid(headersEnd + 4, length));
                    buffer->clear();
                });
            }
        });
    }, Qt::BlockingQueuedConnection);
    context->deleteLater();
    m_server = server;
    if (!listening) {
        stop();
        return {};
    }
    // The tablet's address on Wi-Fi, or else on another network (USB is
    // 10.11.99.1)
    QString fallback;
    for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces()) {
        if (!(interface.flags() & QNetworkInterface::IsUp) || (interface.flags() & QNetworkInterface::IsLoopBack)) {
            continue;
        }
        for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol) {
                continue;
            }
            const QString url = QStringLiteral("http://%1:%2").arg(entry.ip().toString()).arg(port);
            if (interface.name().startsWith(QStringLiteral("wlan")) || interface.type() == QNetworkInterface::Wifi) {
                return url;
            }
            if (fallback.isEmpty()) {
                fallback = url;
            }
        }
    }
    return fallback.isEmpty() ? QStringLiteral("http://localhost:%1").arg(port) : fallback;
}

void ShareServer::stop()
{
    if (!m_thread) {
        return;
    }
    if (m_server) {
        QTcpServer *server = m_server;
        QObject *context = new QObject;
        context->moveToThread(m_thread);
        QMetaObject::invokeMethod(context, [server, context] {
            server->close();
            delete server;
            delete context;
        }, Qt::BlockingQueuedConnection);
        m_server = nullptr;
    }
    m_thread->quit();
    m_thread->wait();
    delete m_thread;
    m_thread = nullptr;
}
