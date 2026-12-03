// Shares the scores folder over Wi-Fi while it's on: a small web page lists
// the scores for download (as MEI, or another format through a converter)
// and takes uploads (MEI, MusicXML through Verovio, or a converter's formats).
// It runs in its own thread, beside the editor.
#pragma once

#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <string>

class QThread;
class QTcpServer;

class ShareServer {
public:
    // Converts between MEI and another format, for downloads and uploads;
    // returns "" and sets error on failure
    struct Converter {
        QString extension; // "mscz"
        QString label;     // "MuseScore"
        std::function<QByteArray(const std::string &mei, QString *error)> fromMei;
        std::function<std::string(const QByteArray &file, QString *error)> toMei;
    };

    ShareServer(const QString &scoresDir, const std::string &verovioResources);
    ~ShareServer();

    void addConverter(const Converter &converter);
    // Imports a file from the tablet as a score, like an upload: returns what
    // happened, and the new score's path in savedPath (empty on failure)
    QString importFile(const QString &path, QString *savedPath);
    // The same for a file's contents, such as a page fetched from the web
    QString importText(const QString &filename, const QByteArray &contents, QString *savedPath);
    QStringList importableExtensions() const;
    // Starts listening; returns the page's address, or "" if it couldn't
    QString start(quint16 port = 8080);
    void stop();
    bool running() const;

private:
    struct State;
    std::shared_ptr<State> m_state;
    QThread *m_thread = nullptr;
    QTcpServer *m_server = nullptr;
};
