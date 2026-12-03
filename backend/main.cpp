// Score's backend: holds the score, applies the frontend's edits, engraves it
// with Verovio and draws its pages. AppLoad starts it with its socket path as
// the first argument, in the application directory.
//
// The frontend sends commands as JSON ({"action": …}); after each, the
// backend answers with the editor's state. Page images and the positions of
// what's on them are written to files in /tmp/score, whose paths the state
// carries. Scores are saved as MEI in ~/.local/share/score/scores, after every
// edit.

#include "appload.h"
#include "engraver.h"
#include "score.h"
#include "share.h"
#include "handwriting/chordreader.h"
#include "handwriting/glyphnet.h"
#include "ink.h"
#include "ireal.h"
#include "pen_strokes.h"
#include "pentool.h"
#include "mscz/mscz.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPolygonF>
#include <QPainter>
#include <QFont>
#include <QPageSize>
#include <QPdfWriter>
#include <QRegularExpression>

#include <atomic>
#include <iostream>
#include <locale>
#include <map>
#include <ranges>
#include <set>
#include <thread>

#include <poll.h>

// Must match ui/main.qml
constexpr int MSG_COMMAND = 1;  // frontend -> backend: {action, …}
constexpr int MSG_READY = 100;  // backend -> frontend
constexpr int MSG_STATE = 101;  // the editor's state, after each command
constexpr int MSG_FILES = 102;  // {files: [{path, title, modified}]}
constexpr int MSG_EXPORTED = 103; // {path}
constexpr int MSG_ERROR = 104;  // {message}
constexpr int MSG_SHARING = 105; // {on, url}: sharing over Wi-Fi
constexpr int MSG_FOLDER = 106; // {path, parent, entries: [{name, path, folder}]}
constexpr int MSG_STROKE = 107; // a pen stroke while inking: {eraser, points: [x, y, …]} in screen pixels
constexpr int MSG_INK = 108;    // the page's ink: {strokes: [[x, y, …]], width} in page pixels
constexpr int MSG_SAVED = 110;  // a file exported into a folder: {path}
constexpr int MSG_WEB = 112; // a page fetched for iReal Pro charts: {url, error, playlists: [{index, name, count, added}]}
constexpr int MSG_LIBRARY = 111; // an iReal Pro library's charts: {path, name, query, page, pages, total, charts: [{index, title, composer, style}]}
constexpr int MSG_GRID = 109;   // the chord grid: {measures: [{id, n, beats, chords: [{beat, text}], left, right, rehearsal}]}

namespace {

const QString outputDir = QStringLiteral("/tmp/score");

QString scoresDir()
{
    return QDir::homePath() + QStringLiteral("/.local/share/score/scores");
}

// iReal Pro libraries: playlists of charts kept as their links
QString librariesDir()
{
    return QDir::homePath() + QStringLiteral("/.local/share/score/ireal");
}

QString settingsPath()
{
    return QDir::homePath() + QStringLiteral("/.local/share/score/settings.json");
}

std::string json(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact).toStdString();
}

QString readFile(const QString &path, bool *ok)
{
    QFile file(path);
    *ok = file.open(QIODevice::ReadOnly);
    return *ok ? QString::fromUtf8(file.readAll()) : QString();
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path + QStringLiteral(".new"));
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
        return false;
    }
    file.close();
    QFile::remove(path);
    return QFile::rename(path + QStringLiteral(".new"), path);
}

// A file name for a new score in a folder (the scores' own by default):
// its title, made unique
QString newScorePath(const QString &title, QString dir = {})
{
    if (dir.isEmpty()) {
        dir = scoresDir();
    }
    QString base = title;
    base.replace(QRegularExpression(QStringLiteral("[/\\\\:*?\"<>|]")), QStringLiteral("-"));
    if (base.trimmed().isEmpty()) {
        base = QStringLiteral("Untitled");
    }
    QString path = dir + "/" + base + ".mei";
    for (int n = 2; QFile::exists(path); n++) {
        path = QStringLiteral("%1/%2 %3.mei").arg(dir, base).arg(n);
    }
    return path;
}

// A folder of the scores by its path in them ("" for theirs, "Gigs/2026"),
// or "" if it isn't one of them
QString scoresFolder(const QString &relative)
{
    if (relative.isEmpty()) {
        return scoresDir();
    }
    const QString path = QDir::cleanPath(scoresDir() + "/" + relative);
    return path.startsWith(scoresDir() + "/") ? path : QString();
}

class Editor {
public:
    Editor(appload::Connection &appload)
        : m_appload(appload)
        , m_engraver("backend/verovio")
        , m_share(scoresDir(), "backend/verovio")
    {
        QDir().mkpath(outputDir);
        // Settings kept between sessions
        bool ok = false;
        m_settings = QJsonDocument::fromJson(readFile(settingsPath(), &ok).toUtf8()).object();
        m_engraver.setScale(m_settings.value("scale").toInt(100));
        // MuseScore files, in the Wi-Fi page
        m_share.addConverter({ QStringLiteral("mscz"), QStringLiteral("MuseScore"),
            [](const std::string &mei, QString *error) {
                std::string message;
                const std::string mscx = mscz::meiToMscx(mei, &message);
                std::string zip;
                if (mscx.empty() || !mscz::writeMsczBytes(&zip, "score.mscx", mscx, &message)) {
                    *error = QString::fromStdString(message);
                    return QByteArray();
                }
                return QByteArray::fromStdString(zip);
            },
            [](const QByteArray &file, QString *error) {
                std::string message;
                std::string mscx;
                if (!mscz::readMsczBytes(file.toStdString(), &mscx, &message)) {
                    // A plain .mscx
                    mscx = file.toStdString();
                }
                std::string mei = mscz::mscxToMei(mscx, &message);
                if (mei.empty()) {
                    *error = QString::fromStdString(message);
                }
                return mei;
            } });
        // iReal Pro charts, to download (uploads are read by the page itself)
        m_share.addConverter({ QStringLiteral("html"), QStringLiteral("iReal Pro"),
            [](const std::string &mei, QString *error) {
                Score score;
                std::string message;
                if (!score.load(mei, &message)) {
                    *error = QString::fromStdString(message);
                    return QByteArray();
                }
                return QByteArray::fromStdString(ireal::htmlOf({ ireal::songOf(score.title(), score.composer(), score.keyFifths(),
                    score.chordGrid()) }));
            },
            nullptr });
        // MusicXML, to download (uploads go through Verovio)
        m_share.addConverter({ QStringLiteral("musicxml"), QStringLiteral("MusicXML"),
            [](const std::string &mei, QString *error) {
                std::string message;
                const std::string xml = mscz::meiToMusicXml(mei, &message);
                if (xml.empty()) {
                    *error = QString::fromStdString(message);
                }
                return QByteArray::fromStdString(xml);
            },
            {} });
    }

    void handle(const QJsonObject &command)
    {
        QElapsedTimer timer;
        timer.start();
        handleCommand(command);
        // Kept short: the last commands' durations, to see how fast edits are
        QFile log(outputDir + QStringLiteral("/timing.log"));
        if (log.size() > 20000) {
            log.remove();
        }
        if (log.open(QIODevice::Append)) {
            const Engraver::Timings &t = m_engraver.timings;
            log.write(QStringLiteral("%1 %2 ms (edit %3, save %12, excerpt %4, load %5, svg %6, adapt %7, parse %8, draw %9, elements %10, image %11)\n")
                          .arg(command.value("action").toString()).arg(timer.elapsed())
                          .arg(m_editTime, 0, 'f', 0).arg(m_excerptTime, 0, 'f', 0).arg(t.load, 0, 'f', 0).arg(t.svg, 0, 'f', 0)
                          .arg(t.adapt, 0, 'f', 0).arg(t.parse, 0, 'f', 0).arg(t.draw, 0, 'f', 0).arg(t.elements, 0, 'f', 0)
                          .arg(m_imageTime, 0, 'f', 0).arg(m_saveTime, 0, 'f', 0).toUtf8());
            m_editTime = m_saveTime = m_excerptTime = m_imageTime = 0;
        }
    }

    void handleCommand(const QJsonObject &command)
    {
        const QString action = command.value("action").toString();
        const std::string id = command.value("id").toString().toStdString();
        const int steps = command.value("steps").toInt();
        const int duration = command.value("dur").toInt(4);
        const int dots = command.value("dots").toInt(0);
        std::string selected;
        bool edited = true;
        bool gridEdited = false;
        QElapsedTimer editTimer;
        editTimer.start();

        if (action == "size") {
            m_width = command.value("width").toInt(954);
            m_height = command.value("height").toInt(1500);
            m_screenWidth = command.value("screenWidth").toInt(m_screenWidth);
            m_screenHeight = command.value("screenHeight").toInt(m_screenHeight);
            m_engraver.setPageSize(m_width, m_height);
            edited = false;
        } else if (action == "files") {
            if (command.contains("folder") && !scoresFolder(command.value("folder").toString()).isEmpty()
                && QFileInfo(scoresFolder(command.value("folder").toString())).isDir()) {
                m_folder = command.value("folder").toString();
            }
            sendFiles();
            return;
        } else if (action == "fetchIreal") {
            // A web page with iReal Pro links (by default, iReal Pro's own
            // main playlists): its playlists, to add one by one
            fetchIreal(command.value("url").toString());
            return;
        } else if (action == "addIreal") {
            // One of them, or (no index) everything on the page, as Open… would
            const std::vector<std::string> links = ireal::links(m_fetched.toStdString());
            const int index = command.value("index").toInt(-1);
            QString saved;
            QString result;
            if (index >= 0 && index < int(links.size())) {
                const std::string name = ireal::playlistName(links[index]);
                result = m_share.importText(QString::fromStdString(name.empty() ? "iReal Pro" : name) + ".txt",
                    QByteArray::fromStdString(links[index]), &saved);
            } else {
                result = m_share.importText(QStringLiteral("iReal Pro.html"), m_fetched, &saved);
            }
            if (saved.isEmpty()) {
                sendFetched(m_fetchedUrl, result); // shown in the panel
                return;
            }
            if (saved.startsWith(librariesDir() + "/")) {
                m_appload.send(MSG_SAVED, json({ { "path", saved }, { "library", true }, { "message", result } }));
                sendFiles();
                sendFetched(m_fetchedUrl, {});
                return;
            }
            handleCommand(QJsonObject { { "action", "open" }, { "path", saved } });
            return;
        } else if (action == "library") {
            // Charts of a library, found by title or composer, a page at a time
            sendLibrary(command.value("path").toString(), command.value("query").toString(), command.value("page").toInt(0));
            return;
        } else if (action == "libraryOpen") {
            // A chart as a score, in a folder named after its library; opened
            // again as it was left, if already there
            const std::vector<ireal::Song> &songs = library(command.value("path").toString());
            const int index = command.value("index").toInt(-1);
            if (index < 0 || index >= int(songs.size())) {
                sendError(QStringLiteral("That chart isn't in the library"));
                return;
            }
            const QString folder = scoresDir() + "/" + QFileInfo(command.value("path").toString()).completeBaseName();
            QDir().mkpath(folder);
            QString name = QString::fromStdString(songs[index].title.empty() ? "Untitled" : songs[index].title);
            name.replace(QRegularExpression(QStringLiteral("[/\\\\:*?\"<>|]")), QStringLiteral("-"));
            const QString path = folder + "/" + name + ".mei";
            if (!QFile::exists(path) && !writeFile(path, QByteArray::fromStdString(ireal::meiOf(songs[index])))) {
                sendError(QStringLiteral("Couldn't save %1").arg(name));
                return;
            }
            handleCommand(QJsonObject { { "action", "open" }, { "path", path } });
            return;
        } else if (action == "deleteLibrary") {
            const QString path = command.value("path").toString();
            if (path.startsWith(librariesDir() + "/")) {
                const QString trash = QDir::homePath() + QStringLiteral("/.local/share/score/trash");
                QDir().mkpath(trash);
                QFile::rename(path, trash + "/" + QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss ") + QFileInfo(path).fileName());
                m_libraries.erase(path);
            }
            sendFiles();
            return;
        } else if (action == "newFolder") {
            // In the folder shown
            QString name = command.value("name").toString().trimmed();
            name.replace(QRegularExpression(QStringLiteral("[/\\\\:*?\"<>|]")), QStringLiteral("-"));
            const QString path = scoresFolder(m_folder.isEmpty() ? name : m_folder + "/" + name);
            if (name.isEmpty() || name.startsWith('.') || path.isEmpty() || QFileInfo::exists(path) || !QDir().mkpath(path)) {
                sendError(QStringLiteral("Couldn't make the folder %1").arg(name));
            }
            sendFiles();
            return;
        } else if (action == "deleteFolder") {
            // Only empty ones
            const QString path = scoresFolder(command.value("folder").toString());
            if (path.isEmpty() || path == scoresDir() || !QDir().rmdir(path)) {
                sendError(QStringLiteral("Only empty folders can be deleted"));
            }
            sendFiles();
            return;
        } else if (action == "moveScore") {
            // Into another folder of the scores, its ink and settings along
            const QString path = command.value("path").toString();
            const QString folder = scoresFolder(command.value("folder").toString());
            if (!path.startsWith(scoresDir() + "/") || !QFile::exists(path) || folder.isEmpty() || !QFileInfo(folder).isDir()) {
                sendError(QStringLiteral("Couldn't move that score"));
                sendFiles();
                return;
            }
            const QString target = newScorePath(QFileInfo(path).completeBaseName(), folder);
            if (QFileInfo(path).absolutePath() != folder) {
                if (!QFile::rename(path, target)) {
                    sendError(QStringLiteral("Couldn't move %1").arg(QFileInfo(path).completeBaseName()));
                } else {
                    moved(path, target);
                }
            }
            sendFiles();
            return;
        } else if (action == "browse") {
            sendFolder(command.value("path").toString());
            return;
        } else if (action == "import") {
            QString saved;
            const QString result = m_share.importFile(command.value("path").toString(), &saved);
            if (saved.isEmpty()) {
                sendError(result);
                return;
            }
            // Into the folder shown
            if (!m_folder.isEmpty()) {
                const QString target = newScorePath(QFileInfo(saved).completeBaseName(), scoresFolder(m_folder));
                if (QFile::rename(saved, target)) {
                    saved = target;
                }
            }
            // Many charts: a library, shown in the score list
            if (saved.startsWith(librariesDir() + "/")) {
                m_appload.send(MSG_SAVED, json({ { "path", saved }, { "library", true }, { "message", result } }));
                sendFiles();
                return;
            }
            handleCommand(QJsonObject { { "action", "open" }, { "path", saved } });
            return;
        } else if (action == "deleteScore") {
            // Into a trash folder rather than gone
            const QString path = command.value("path").toString();
            if (path.startsWith(scoresDir() + "/") && QFile::exists(path)) {
                const QString trash = QDir::homePath() + QStringLiteral("/.local/share/score/trash");
                QDir().mkpath(trash);
                const QString target = trash + "/" + QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss ") + QFileInfo(path).fileName();
                if (!QFile::rename(path, target)) {
                    sendError(QStringLiteral("Couldn't delete %1").arg(QFileInfo(path).completeBaseName()));
                } else if (QFile::exists(inkPath(path))) {
                    QFile::rename(inkPath(path), target + ".ink.json");
                }
            }
            sendFiles();
            return;
        } else if (action == "share") {
            QString url;
            if (command.value("on").toBool()) {
                url = m_share.start();
                if (url.isEmpty()) {
                    sendError(QStringLiteral("Couldn't share over Wi-Fi: port 8080 is in use"));
                }
            } else {
                m_share.stop();
            }
            m_appload.send(MSG_SHARING, json({ { "on", m_share.running() }, { "url", url } }));
            return;
        } else if (action == "open") {
            const QString path = command.value("path").toString();
            bool ok = false;
            const QString mei = readFile(path, &ok);
            std::string error;
            if (!ok || !m_score.load(mei.toStdString(), &error)) {
                sendError(QStringLiteral("Couldn't open %1 %2").arg(QFileInfo(path).fileName(), QString::fromStdString(error)));
                return;
            }
            // Samples open as new scores, so they aren't changed
            m_path = path.startsWith(scoresDir()) ? path : newScorePath(QString::fromStdString(m_score.title()));
            loadView();
            m_ink.load(inkPath(m_path));
            m_selected = m_score.firstEvent();
            m_page = 1;
            edited = false;
            reengrave();
            // Going back through a setlist: on its last page
            if (command.value("last").toBool()) {
                m_page = std::max(1, m_engraver.pageCount());
            }
        } else if (action == "setlists") {
            // The setlists, from the score list: [{name, paths}]
            m_settings["setlists"] = command.value("setlists").toArray();
            writeFile(settingsPath(), QJsonDocument(m_settings).toJson());
            sendFiles();
            return;
        } else if (action == "new") {
            NewScoreOptions options;
            options.title = command.value("title").toString("Untitled").toStdString();
            options.composer = command.value("composer").toString().toStdString();
            options.instrument = command.value("instrument").toString("treble").toStdString();
            options.fifths = command.value("fifths").toInt(0);
            options.beats = command.value("beats").toInt(4);
            options.beatUnit = command.value("beatUnit").toInt(4);
            options.measures = command.value("measures").toInt(8);
            options.pickup = command.value("pickup").toInt(0);
            m_score.create(options);
            m_path = newScorePath(QString::fromStdString(options.title), scoresFolder(m_folder));
            loadView();
            m_ink.clear();
            m_selected = m_score.firstEvent();
            m_page = 1;
            save();
            reengrave();
            edited = false;
        } else if (action == "grid") {
            sendGrid();
            return;
        } else if (action == "gridChord") {
            // A chord set from the grid, on a beat of a measure
            selected = m_score.setChordAt(command.value("measure").toString().toStdString(), command.value("beat").toDouble(1),
                command.value("symbol").toString().toStdString());
            gridEdited = true;
        } else if (action == "gridWrite") {
            // Chords written by hand in a box of the grid, in its pixels
            std::vector<handwriting::Stroke> strokes;
            for (const QJsonValue &value : command.value("strokes").toArray()) {
                handwriting::Stroke stroke;
                const QJsonArray points = value.toArray();
                for (int i = 0; i + 1 < points.size(); i += 2) {
                    stroke.push_back({ float(points[i].toDouble()), float(points[i + 1].toDouble()) });
                }
                strokes.push_back(stroke);
            }
            if (!m_glyphs.loaded() && !m_glyphs.load("backend/glyphs.dat")) {
                sendError(QStringLiteral("Handwriting recognition is missing (backend/glyphs.dat)"));
                sendGrid();
                return;
            }
            if (qEnvironmentVariableIsSet("SCORE_DEBUG_HANDWRITING")) {
                for (const handwriting::Stroke &stroke : strokes) {
                    std::cerr << "stroke:";
                    for (const handwriting::Point &p : stroke) {
                        std::cerr << " " << p.x << "," << p.y;
                    }
                    std::cerr << std::endl;
                }
            }
            const handwriting::ChordReader reader([this](const std::vector<handwriting::Stroke> &glyph) { return m_glyphs.classify(glyph); });
            const std::vector<std::string> chords = reader.read(strokes, float(command.value("width").toDouble(230)),
                float(command.value("height").toDouble(140)));
            if (chords.empty()) {
                sendError(QStringLiteral("Couldn't read a chord there"));
                sendGrid();
                return;
            }
            selected = m_score.setChordsIn(command.value("measure").toString().toStdString(), chords);
            gridEdited = true;
        } else if (action == "gridClear") {
            selected = m_score.setChordsIn(command.value("measure").toString().toStdString(), {});
            gridEdited = true;
        } else if (action == "exportFile") {
            exportFile(command.value("format").toString(), command.value("folder").toString());
            return;
        } else if (action == "exportGrid") {
            exportGrid();
            return;
        } else if (action == "inking") {
            // The pen draws ink instead of writing notes
            m_inking = command.value("on").toBool();
            if (m_inking && m_strokes.fd() == -1) {
                m_strokes.open(m_screenWidth, m_screenHeight);
            }
            return;
        } else if (action == "ink") {
            // A stroke drawn on the page, or erased with the eraser end
            std::vector<float> points;
            for (const QJsonValue &value : command.value("points").toArray()) {
                points.push_back(float(value.toDouble()));
            }
            const bool changed = command.value("eraser").toBool() ? m_ink.erase(points, m_pageStaves, m_pageElements, 14)
                                                                  : m_ink.add(points, m_pageStaves, m_pageElements);
            if (changed && !m_ink.save(inkPath(m_path))) {
                sendError(QStringLiteral("Couldn't save the ink"));
            }
            sendInk();
            return;
        } else if (action == "transposeStaff") {
            // Shown written for a transposing instrument
            const QJsonObject described = QJsonDocument::fromJson(QByteArray::fromStdString(m_score.describe(Score::sourceId(id)))).object();
            m_score.setTransposed(described.value("staff").toInt(), command.value("instrument").toString().toStdString());
            saveView();
            reengrave();
            edited = false;
        } else if (action == "multiRests") {
            m_score.setMultiRests(command.value("on").toBool());
            saveView();
            reengrave();
            if (const int page = m_engraver.pageOf(m_selected); page > 0) {
                m_page = page;
            }
            edited = false;
        } else if (action == "showStaff" || action == "showChords") {
            // What's shown: not an edit of the score, but kept for it
            std::set<int> hidden = m_score.hiddenStaves();
            bool chordsHidden = m_score.chordSymbolsHidden();
            const bool shown = command.value("shown").toBool();
            if (action == "showChords") {
                chordsHidden = !shown;
            } else if (shown) {
                hidden.erase(command.value("n").toInt());
            } else {
                hidden.insert(command.value("n").toInt());
            }
            m_score.setHidden(hidden, chordsHidden);
            saveView();
            if (m_selected.empty() || m_score.onHiddenStaff(m_selected)) {
                m_selected = m_score.firstEvent();
            }
            reengrave();
            if (const int page = m_engraver.pageOf(m_selected); page > 0) {
                m_page = page;
            }
            edited = false;
        } else if (action == "gridScale") {
            // The chord grid's size, kept for every score
            m_settings["gridScale"] = std::clamp(command.value("size").toInt(100), 40, 100);
            writeFile(settingsPath(), QJsonDocument(m_settings).toJson());
            edited = false;
        } else if (action == "zoom") {
            m_engraver.setScale(command.value("scale").toInt(100));
            m_settings["scale"] = m_engraver.scale();
            writeFile(settingsPath(), QJsonDocument(m_settings).toJson());
            edited = false;
            if (const int page = m_engraver.pageOf(m_selected); page > 0) {
                m_page = page;
            }
        } else if (action == "page") {
            m_page = command.value("page").toInt(1);
            edited = false;
        } else if (action == "select") {
            m_selected = Score::sourceId(id); // a tablature note: its staff's note
            edited = false;
        } else if (action == "move") {
            selected = m_score.nextEvent(id, command.value("direction").toInt(1));
            if (!selected.empty()) {
                m_selected = selected;
            }
            edited = false;
        } else if (action == "note" && m_pen.eraser()) {
            // The eraser end deletes what it touches
            selected = m_score.makeRest(id);
        } else if (action == "note") {
            // In another voice than the event's, the voice's first event in
            // that measure (made on demand)
            std::string target = id;
            const int voice = command.value("voice").toInt(0);
            if (voice > 0 && command.value("layer").toInt(1) != voice) {
                target = m_score.voiceEvent(id, voice);
            }
            selected = m_score.setNote(target, steps, duration, dots);
        } else if (action == "fret") {
            selected = m_score.writeFret(id, command.value("course").toInt(), command.value("fret").toInt(), duration, dots,
                command.value("adding").toBool());
        } else if (action == "fretWrite") {
            // A fret written by hand in the fret pad
            std::vector<handwriting::Stroke> strokes;
            for (const QJsonValue &value : command.value("strokes").toArray()) {
                handwriting::Stroke stroke;
                const QJsonArray points = value.toArray();
                for (int i = 0; i + 1 < points.size(); i += 2) {
                    stroke.push_back({ float(points[i].toDouble()), float(points[i + 1].toDouble()) });
                }
                strokes.push_back(stroke);
            }
            if (!m_digits.loaded() && !m_digits.load("backend/digits.dat", 10)) {
                sendError(QStringLiteral("Handwriting recognition is missing (backend/digits.dat)"));
                return;
            }
            const int fret = handwriting::readFret(strokes, [this](const std::vector<handwriting::Stroke> &glyph) { return m_digits.classify(glyph); }, 24);
            if (fret < 0) {
                sendError(QStringLiteral("Couldn't read a fret there"));
                return;
            }
            selected = m_score.writeFret(id, command.value("course").toInt(), fret, duration, dots, command.value("adding").toBool());
        } else if (action == "addTablature") {
            selected = m_score.addTablatureTo(id, command.value("tuning").toString().toStdString());
        } else if (action == "removeTablature") {
            selected = m_score.removeTablature(id);
        } else if (action == "chordNote") {
            selected = m_score.addToChord(id, steps);
        } else if (action == "duration") {
            selected = m_score.setDuration(id, duration, dots);
        } else if (action == "rest") {
            selected = m_score.makeRest(id);
        } else if (action == "accidental") {
            selected = m_score.setAccidental(id, command.value("accid").toString().toStdString());
        } else if (action == "transpose") {
            selected = m_score.transpose(id, steps);
        } else if (action == "tie") {
            selected = m_score.toggleTie(id);
        } else if (action == "addMeasure") {
            selected = m_score.appendMeasure();
        } else if (action == "insertMeasure") {
            selected = m_score.insertMeasureBefore(id);
        } else if (action == "deleteMeasure") {
            selected = m_score.deleteMeasure(id);
        } else if (action == "clef") {
            selected = m_score.setClef(id, command.value("clef").toString().toStdString());
        } else if (action == "copyMeasure") {
            m_score.copyMeasure(id, command.value("extending").toBool());
            edited = false;
        } else if (action == "pasteMeasure") {
            selected = m_score.pasteMeasure(id);
        } else if (action == "barline") {
            selected = m_score.setBarline(id, command.value("barline").toString().toStdString());
        } else if (action == "transposeScore") {
            selected = m_score.transposeScore(id, command.value("semitones").toInt());
        } else if (action == "key") {
            selected = m_score.setKey(id, command.value("fifths").toInt());
        } else if (action == "artic") {
            selected = m_score.toggleArticulation(id, command.value("artic").toString().toStdString());
        } else if (action == "fermata") {
            selected = m_score.toggleFermata(id);
        } else if (action == "dynamic") {
            selected = m_score.setDynamic(id, command.value("dynamic").toString().toStdString());
        } else if (action == "slur") {
            selected = m_score.toggleSlur(id);
        } else if (action == "lyric") {
            selected = m_score.setLyric(id, command.value("text").toString().trimmed().toStdString());
            // Typing lyrics moves on to the next note
            if (!selected.empty() && command.value("advance").toBool()) {
                for (std::string next = m_score.nextEvent(selected, 1); !next.empty(); next = m_score.nextEvent(next, 1)) {
                    const QJsonObject described = QJsonDocument::fromJson(QByteArray::fromStdString(m_score.describe(next))).object();
                    if (described.value("kind").toString() == "note") {
                        selected = next;
                        break;
                    }
                }
            }
        } else if (action == "text") {
            selected = m_score.setText(id, command.value("kind").toString().toStdString(),
                command.value("text").toString().trimmed().toStdString());
        } else if (action == "slashes") {
            selected = m_score.toggleSlashes(id);
        } else if (action == "stageMark") {
            selected = m_score.toggleStageMark(id, command.value("mark").toString().toStdString());
        } else if (action == "measureRepeat") {
            selected = m_score.toggleMeasureRepeat(id);
        } else if (action == "triplet") {
            selected = m_score.toggleTriplet(id);
        } else if (action == "chordSymbol") {
            selected = m_score.setChordSymbol(id, command.value("symbol").toString().trimmed().toStdString());
        } else if (action == "undo" || action == "redo") {
            if (action == "undo" ? m_score.undo() : m_score.redo()) {
                selected = m_selected; // kept if it still exists
            } else {
                edited = false;
            }
        } else if (action == "metadata") {
            m_score.setMetadata(command.value("title").toString().trimmed().toStdString(),
                command.value("composer").toString().trimmed().toStdString());
            // The file is named after the title
            if (m_path.startsWith(scoresDir())) {
                const QString renamed = newScorePath(QString::fromStdString(m_score.title()), QFileInfo(m_path).absolutePath());
                if (QFileInfo(m_path).completeBaseName() != QString::fromStdString(m_score.title()) && QFile::rename(m_path, renamed)) {
                    moved(m_path, renamed);
                    m_path = renamed;
                }
            }
            selected = m_selected.empty() ? m_score.firstEvent() : m_selected;
        } else if (action == "exportPdf") {
            exportPdf(command.value("path").toString());
            return;
        } else {
            sendError(QStringLiteral("Unknown action %1").arg(action));
            return;
        }

        if (edited) {
            if (selected.empty()) {
                sendState(); // nothing changed
                return;
            }
            m_selected = selected;
            m_editTime = editTimer.nsecsElapsed() / 1e6;
            editTimer.restart();
            save();
            m_saveTime = editTimer.nsecsElapsed() / 1e6;
            // Follow the selection to its page, in the layout before the edit
            if (const int page = m_engraver.pageOf(m_selected); page > 0) {
                m_page = page;
            }
            reengraveQuickly();
        }
        sendState();
        if (gridEdited || action == "undo" || action == "redo") {
            sendGrid();
        }
    }

    // Called regularly while the full layout is being redone in the background:
    // when it's done, shows it if it differs from the quick one
    void idle()
    {
        // A page fetched
        if (m_fetching && m_fetchDone) {
            m_fetchThread.join();
            m_fetching = false;
            if (m_fetchError.isEmpty()) {
                m_fetched = m_fetchData;
                m_fetchedUrl = m_fetchUrl;
            }
            sendFetched(m_fetchUrl, !m_fetchError.isEmpty() ? m_fetchError
                    : ireal::links(m_fetched.toStdString()).empty() ? QStringLiteral("No iReal Pro charts on that page")
                                                                     : QString());
        }
        if (m_engraver.backgroundFinished()) {
            if (const int page = m_engraver.pageOf(m_selected); page > 0) {
                m_page = page;
            }
            sendState();
        }
    }

    // Work going on beside the commands: the main loop wakes up for it
    bool engraving() const { return m_engraver.engravingInBackground() || m_fetching; }

    // The pen's strokes, while inking: the frontend places them on the page
    int strokesFd() const { return m_strokes.fd(); }
    void readStrokes()
    {
        m_strokes.read([this](const rmpen::Stroke &stroke) {
            if (!m_inking) {
                return;
            }
            QJsonArray points;
            for (const rmpen::Point &point : stroke.points) {
                points << point.x << point.y;
            }
            m_appload.send(MSG_STROKE, json({ { "eraser", stroke.eraser }, { "points", points } }));
        });
    }

    void sendError(const QString &message)
    {
        std::cerr << message.toStdString() << std::endl;
        m_appload.send(MSG_ERROR, json({ { "message", message } }));
    }

private:
    void reengrave()
    {
        m_engraver.setTablature(m_score.hasTablature());
        if (!m_engraver.loadMei(m_score.engravingMei())) {
            sendError(QStringLiteral("Verovio couldn't engrave the score"));
        }
    }

    // The score as a file in a folder of the tablet: MuseScore, MusicXML, MEI
    // or MIDI.
    // All its staves, whatever is shown; the folder is remembered.
    void exportFile(const QString &format, QString folder)
    {
        if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
            folder = QDir::homePath();
        }
        m_settings["exportFolder"] = folder;
        writeFile(settingsPath(), QJsonDocument(m_settings).toJson());
        const std::string mei = m_score.mei();
        QByteArray data;
        QString message;
        if (format == "mscz") {
            std::string error, zip;
            const std::string mscx = mscz::meiToMscx(mei, &error);
            if (mscx.empty() || !mscz::writeMsczBytes(&zip, "score.mscx", mscx, &error)) {
                message = QString::fromStdString(error);
            }
            data = QByteArray::fromStdString(zip);
        } else if (format == "mei") {
            data = QByteArray::fromStdString(mei);
        } else if (format == "mid") {
            data = m_engraver.midi(m_score.playedMei()); // no tab notes sounding twice, no slashes
        } else if (format == "musicxml") {
            std::string warnings;
            data = QByteArray::fromStdString(mscz::meiToMusicXml(mei, &warnings));
            message = QString::fromStdString(warnings);
        } else if (format == "html") {
            // An iReal Pro chart: the chord grid
            data = QByteArray::fromStdString(ireal::htmlOf({ ireal::songOf(m_score.title(), m_score.composer(), m_score.keyFifths(),
                m_score.chordGrid()) }));
        }
        if (data.isEmpty()) {
            sendError(QStringLiteral("Couldn't export as %1 %2").arg(format, message));
            return;
        }
        // A name of its own, not over an earlier export
        const QString title = QString::fromStdString(m_score.title()).replace('/', '-');
        QString path = folder + "/" + title + "." + format;
        for (int n = 2; QFile::exists(path); n++) {
            path = folder + "/" + title + " (" + QString::number(n) + ")." + format;
        }
        if (!writeFile(path, data)) {
            sendError(QStringLiteral("Couldn't write %1").arg(path));
            return;
        }
        m_appload.send(MSG_SAVED, json({ { "path", path } }));
    }

    void sendGrid()
    {
        m_appload.send(MSG_GRID, "{\"measures\":" + m_score.chordGrid() + "}");
    }

    // The chord grid on A4, into My files: four measures a row, the chords
    // placed by beat (two split the box), with repeats and rehearsal marks
    void exportGrid()
    {
        const QJsonArray measures = QJsonDocument::fromJson(QByteArray::fromStdString(m_score.chordGrid())).array();
        QString name = QString::fromStdString(m_score.title()) + " (chords)";
        const QString path = outputDir + "/" + name + ".pdf";
        QPdfWriter writer(path);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageMargins(QMarginsF(0, 0, 0, 0));
        writer.setResolution(300);
        writer.setTitle(name);
        QPainter painter;
        if (!painter.begin(&writer)) {
            sendError(QStringLiteral("Couldn't write %1").arg(path));
            return;
        }
        painter.setRenderHint(QPainter::Antialiasing);
        const double margin = 150, width = writer.width() - 2 * margin, box = width / 4, rowHeight = box * 0.62;
        auto font = [&](double pixels, bool bold) {
            QFont f(QStringLiteral("Noto Sans"));
            f.setPixelSize(int(pixels));
            f.setBold(bold);
            painter.setFont(f);
        };
        double y = margin;
        auto header = [&] {
            font(90, true);
            painter.drawText(QRectF(margin, y, width, 120), Qt::AlignHCenter | Qt::AlignVCenter, QString::fromStdString(m_score.title()));
            y += 130;
            if (!m_score.composer().empty()) {
                font(50, false);
                painter.drawText(QRectF(margin, y, width, 70), Qt::AlignRight | Qt::AlignVCenter, QString::fromStdString(m_score.composer()));
                y += 80;
            }
            y += 40;
        };
        header();
        for (int i = 0; i < measures.size(); i++) {
            if (i % 4 == 0 && i > 0) {
                y += rowHeight + 40;
                if (y + rowHeight > writer.height() - margin) {
                    writer.newPage();
                    y = margin;
                }
            }
            const QJsonObject measure = measures[i].toObject();
            const QRectF cell(margin + (i % 4) * box, y, box, rowHeight);
            painter.setPen(QPen(Qt::black, 4));
            painter.drawRect(cell);
            // Barlines: repeats and double or final bars
            const QString left = measure.value("left").toString(), right = measure.value("right").toString();
            painter.setBrush(Qt::black);
            if (left == "rptstart") {
                painter.fillRect(QRectF(cell.left(), cell.top(), 14, cell.height()), Qt::black);
                painter.drawEllipse(QPointF(cell.left() + 34, cell.center().y() - 30), 9, 9);
                painter.drawEllipse(QPointF(cell.left() + 34, cell.center().y() + 30), 9, 9);
            }
            if (right == "rptend") {
                painter.fillRect(QRectF(cell.right() - 14, cell.top(), 14, cell.height()), Qt::black);
                painter.drawEllipse(QPointF(cell.right() - 34, cell.center().y() - 30), 9, 9);
                painter.drawEllipse(QPointF(cell.right() - 34, cell.center().y() + 30), 9, 9);
            } else if (right == "dbl") {
                painter.drawLine(QPointF(cell.right() - 12, cell.top()), QPointF(cell.right() - 12, cell.bottom()));
            } else if (right == "end") {
                painter.fillRect(QRectF(cell.right() - 14, cell.top(), 14, cell.height()), Qt::black);
            }
            painter.setBrush(Qt::NoBrush);
            font(32, false);
            painter.setPen(Qt::darkGray);
            painter.drawText(QRectF(cell.left() + 12, cell.top() + 6, 120, 40), Qt::AlignLeft | Qt::AlignTop, measure.value("n").toString());
            painter.setPen(Qt::black);
            if (const QString rehearsal = measure.value("rehearsal").toString(); !rehearsal.isEmpty()) {
                font(48, true);
                const QRectF mark(cell.left(), cell.top() - 70, 70, 64);
                painter.drawRect(mark);
                painter.drawText(mark, Qt::AlignCenter, rehearsal);
            }
            const QJsonArray chords = measure.value("chords").toArray();
            auto chordText = [&](const QRectF &area, const QString &text, int flags) {
                double size = chords.size() <= 2 ? 64 : 48;
                font(size, true);
                while (size > 30 && painter.fontMetrics().horizontalAdvance(text) > area.width() - 20) {
                    font(size -= 4, true);
                }
                painter.drawText(area.adjusted(10, 0, -10, 0), flags, text);
            };
            if (chords.size() == 1) {
                chordText(cell, chords[0].toObject().value("text").toString(), Qt::AlignCenter);
            } else if (chords.size() == 2) {
                painter.setPen(QPen(Qt::black, 2));
                painter.drawLine(cell.bottomLeft(), cell.topRight());
                chordText(QRectF(cell.left(), cell.top(), cell.width() / 2 + 40, cell.height() / 2 + 10),
                    chords[0].toObject().value("text").toString(), Qt::AlignCenter);
                chordText(QRectF(cell.center().x() - 40, cell.center().y() - 10, cell.width() / 2 + 40, cell.height() / 2 + 10),
                    chords[1].toObject().value("text").toString(), Qt::AlignCenter);
            } else {
                // Side by side, in order
                const double slice = cell.width() / chords.size();
                for (int c = 0; c < chords.size(); c++) {
                    chordText(QRectF(cell.left() + c * slice, cell.top(), slice, cell.height()),
                        chords[c].toObject().value("text").toString(), Qt::AlignCenter);
                }
            }
        }
        painter.end();
        m_appload.send(MSG_EXPORTED, json({ { "path", path } }));
    }

    // A score's ink is kept beside it, in the ink folder
    static QString inkPath(const QString &scorePath)
    {
        const QString dir = QDir::homePath() + QStringLiteral("/.local/share/score/ink");
        QDir().mkpath(dir);
        // Named after the score's path in the scores' folder
        QString name = scorePath.startsWith(scoresDir() + "/") ? scorePath.mid(scoresDir().size() + 1) : QFileInfo(scorePath).fileName();
        name.replace('/', QStringLiteral(" ∕ "));
        return dir + "/" + name + ".json";
    }

    // A score moved or renamed: its ink, view and place in setlists follow
    void moved(const QString &from, const QString &to)
    {
        if (QFile::exists(inkPath(from))) {
            QFile::remove(inkPath(to));
            QFile::rename(inkPath(from), inkPath(to));
        }
        QJsonObject views = m_settings.value("views").toObject();
        if (views.contains(from)) {
            views[to] = views.value(from);
            views.remove(from);
            m_settings["views"] = views;
        }
        QJsonArray setlists = m_settings.value("setlists").toArray();
        for (int i = 0; i < setlists.size(); i++) {
            QJsonObject setlist = setlists[i].toObject();
            QJsonArray paths = setlist.value("paths").toArray();
            for (int j = 0; j < paths.size(); j++) {
                if (paths[j].toString() == from) {
                    paths[j] = to;
                }
            }
            setlist["paths"] = paths;
            setlists[i] = setlist;
        }
        m_settings["setlists"] = setlists;
        writeFile(settingsPath(), QJsonDocument(m_settings).toJson());
        if (m_path == from) {
            m_path = to;
        }
    }

    // The page's ink, placed on its staves
    void sendInk()
    {
        QJsonArray strokes;
        for (const std::vector<float> &stroke : m_ink.place(m_pageStaves, m_pageElements)) {
            QJsonArray points;
            for (float value : stroke) {
                points.append(value);
            }
            strokes.append(points);
        }
        m_appload.send(MSG_INK, json({ { "strokes", strokes }, { "width", Ink::lineWidth(m_pageStaves) } }));
    }

    // What's shown of each score, kept in the settings by its path
    void loadView()
    {
        const QJsonObject view = m_settings.value("views").toObject().value(m_path).toObject();
        std::set<int> hidden;
        for (const QJsonValue &n : view.value("hiddenStaves").toArray()) {
            hidden.insert(n.toInt());
        }
        m_score.setHidden(hidden, view.value("chordSymbolsHidden").toBool());
        m_score.setMultiRests(view.value("multiRests").toBool());
        for (const auto &[n, instrument] : std::map(m_score.transposedStaves())) {
            m_score.setTransposed(n, ""); // the last score's
        }
        for (int n : m_score.staffList() | std::views::keys) {
            m_score.setTransposed(n, view.value("transposed").toObject().value(QString::number(n)).toString().toStdString());
        }
    }

    void saveView()
    {
        QJsonObject views = m_settings.value("views").toObject();
        QJsonArray hidden;
        for (int n : m_score.hiddenStaves()) {
            hidden.append(n);
        }
        QJsonObject transposed;
        for (const auto &[n, instrument] : m_score.transposedStaves()) {
            transposed[QString::number(n)] = QString::fromStdString(instrument);
        }
        if (hidden.isEmpty() && !m_score.chordSymbolsHidden() && !m_score.multiRests() && transposed.isEmpty()) {
            views.remove(m_path);
        } else {
            views[m_path] = QJsonObject { { "hiddenStaves", hidden }, { "chordSymbolsHidden", m_score.chordSymbolsHidden() },
                { "multiRests", m_score.multiRests() }, { "transposed", transposed } };
        }
        m_settings["views"] = views;
        writeFile(settingsPath(), QJsonDocument(m_settings).toJson());
    }

    // Whether a page of the last layout, from its first measure to the next
    // page's, is still in the score
    bool pageStillThere(const std::string &first, const std::string &end) const
    {
        const std::vector<std::string> measures = m_score.measureIds();
        auto exists = [&](const std::string &id) { return std::find(measures.begin(), measures.end(), id) != measures.end(); };
        return !first.empty() && exists(first) && (end.empty() || exists(end));
    }

    // After an edit: engraves the page being edited with the previous
    // layout's breaks, right away, and the whole score in the background
    void reengraveQuickly()
    {
        const auto [first, end] = m_engraver.excerptRange(m_page);
        if (!pageStillThere(first, end)) {
            reengrave();
            return;
        }
        QElapsedTimer timer;
        timer.start();
        const std::string mei = m_score.engravingMei();
        const std::string excerpt = m_score.excerpt(first, end);
        m_engraver.setTablature(m_score.hasTablature());
        m_excerptTime = timer.nsecsElapsed() / 1e6;
        m_engraver.loadExcerpt(excerpt, m_page);
        m_engraver.loadMeiInBackground(mei);
    }

    void save()
    {
        if (!m_path.isEmpty() && !writeFile(m_path, QByteArray::fromStdString(m_score.mei()))) {
            sendError(QStringLiteral("Couldn't save %1").arg(m_path));
        }
    }

    void sendState()
    {
        const int pages = std::max(1, m_engraver.pageCount());
        m_page = std::clamp(m_page, 1, pages);
        // Pages are drawn from excerpts, as after edits, so they don't shift
        if (!m_engraver.excerptShows(m_page)) {
            QElapsedTimer timer;
            timer.start();
            const auto [first, end] = m_engraver.excerptRange(m_page);
            if (pageStillThere(first, end)) {
                const std::string excerpt = m_score.excerpt(first, end);
                m_excerptTime = timer.nsecsElapsed() / 1e6;
                m_engraver.loadExcerpt(excerpt, m_page);
            }
        }
        std::vector<PageElement> elements;
        std::vector<PageStaff> staves;
        const QImage image = m_engraver.renderPage(m_page, &elements, &staves);
        m_pageStaves = staves;
        m_pageElements = elements;

        // New file names each time, so the frontend doesn't show cached ones
        for (const QString &old : QDir(outputDir).entryList({ "page-*" })) {
            QFile::remove(outputDir + "/" + old);
        }
        m_drawCount++;
        const QString imagePath = QStringLiteral("%1/page-%2.bmp").arg(outputDir).arg(m_drawCount);
        QElapsedTimer timer;
        timer.start();
        image.save(imagePath);
        m_imageTime = timer.nsecsElapsed() / 1e6;

        QJsonArray elementList;
        for (const PageElement &element : elements) {
            elementList.append(QJsonObject { { "id", QString::fromStdString(element.id) },
                { "kind", QString::fromStdString(element.kind) },
                { "measure", QString::fromStdString(element.measure) },
                { "staff", QString::fromStdString(element.staff) }, { "layer", element.layer },
                { "x", element.rect.x() }, { "y", element.rect.y() },
                { "w", element.rect.width() }, { "h", element.rect.height() } });
        }
        QJsonArray staffList;
        for (const PageStaff &staff : staves) {
            QJsonArray lines;
            for (double line : staff.lines) {
                lines.append(line);
            }
            staffList.append(QJsonObject { { "id", QString::fromStdString(staff.id) },
                { "measure", QString::fromStdString(staff.measure) }, { "n", staff.n },
                { "left", staff.left }, { "right", staff.right }, { "lines", lines } });
        }
        const QString layoutPath = QStringLiteral("%1/page-%2.json").arg(outputDir).arg(m_drawCount);
        writeFile(layoutPath, QJsonDocument(QJsonObject { { "elements", elementList }, { "staves", staffList } })
                                  .toJson(QJsonDocument::Compact));

        QJsonArray shownStaves; // which are on
        for (const auto &[n, name] : m_score.staffList()) {
            shownStaves.append(QJsonObject { { "n", n }, { "name", QString::fromStdString(name) }, { "shown", !m_score.hiddenStaves().count(n) } });
        }
        const QJsonObject selection = QJsonDocument::fromJson(QByteArray::fromStdString(m_score.describe(m_selected))).object();
        m_appload.send(MSG_STATE, json({ { "title", QString::fromStdString(m_score.title()) },
            { "composer", QString::fromStdString(m_score.composer()) },
            { "fifths", m_score.keyFifths() }, { "scale", m_engraver.scale() }, { "gridScale", m_settings.value("gridScale").toInt(100) },
            { "path", m_path }, { "page", m_page }, { "pages", pages },
            { "image", imagePath }, { "layout", layoutPath },
            { "selected", QString::fromStdString(m_selected) }, { "selection", selection },
            { "canUndo", m_score.canUndo() }, { "canRedo", m_score.canRedo() },
            { "canPaste", m_score.hasClipboard() }, { "copied", m_score.clipboardMeasures() }, { "staves", shownStaves },
            { "chordSymbolsShown", !m_score.chordSymbolsHidden() }, { "multiRests", m_score.multiRests() },
            { "exportFolder", m_settings.value("exportFolder").toString(QDir::homePath()) } }));
        sendInk();
    }

    // The folder shown: its folders, then its scores, newest first; the
    // samples at the top level. Every score too, and every folder, for
    // setlists and moving scores.
    void sendFiles()
    {
        QString dir = scoresFolder(m_folder);
        if (dir.isEmpty() || !QFileInfo(dir).isDir()) {
            m_folder.clear();
            dir = scoresDir();
        }
        QDir().mkpath(dir);
        QJsonArray files, folders, all, allFolders { QString() };
        for (const QFileInfo &entry : QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
            const QString relative = m_folder.isEmpty() ? entry.fileName() : m_folder + "/" + entry.fileName();
            const bool empty = QDir(entry.absoluteFilePath()).isEmpty();
            folders.append(QJsonObject { { "name", entry.fileName() }, { "folder", relative }, { "empty", empty } });
        }
        for (const QFileInfo &entry : QDir(dir).entryInfoList({ "*.mei" }, QDir::Files, QDir::Time)) {
            files.append(QJsonObject { { "path", entry.absoluteFilePath() }, { "title", entry.completeBaseName() },
                { "modified", entry.lastModified().toString(Qt::ISODate) } });
        }
        // (a name filter would leave the folders out)
        QDirIterator it(scoresDir(), QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QFileInfo entry(it.next());
            const QString relative = entry.absoluteFilePath().mid(scoresDir().size() + 1);
            if (entry.isDir()) {
                allFolders.append(relative);
            } else if (entry.suffix() == "mei") {
                all.append(QJsonObject { { "path", entry.absoluteFilePath() }, { "title", relative.chopped(4) } });
            }
        }
        // Samples, to try the app
        if (m_folder.isEmpty()) {
            for (const QFileInfo &entry : QDir(QStringLiteral("backend/samples")).entryInfoList({ "*.mei" }, QDir::Files)) {
                files.append(QJsonObject { { "path", entry.absoluteFilePath() }, { "title", entry.completeBaseName() },
                    { "sample", true } });
            }
        }
        // iReal Pro libraries, at the top
        QJsonArray libraries;
        if (m_folder.isEmpty()) {
            for (const QFileInfo &entry : QDir(librariesDir()).entryInfoList({ "*.txt" }, QDir::Files, QDir::Name | QDir::IgnoreCase)) {
                libraries.append(QJsonObject { { "path", entry.absoluteFilePath() }, { "name", entry.completeBaseName() },
                    { "count", int(library(entry.absoluteFilePath()).size()) } });
            }
        }
        m_appload.send(MSG_FILES, json({ { "files", files }, { "folders", folders }, { "folder", m_folder }, { "all", all },
            { "allFolders", allFolders }, { "libraries", libraries }, { "setlists", m_settings.value("setlists").toArray() } }));
    }

    // Fetches a page for its iReal Pro links, in a thread of its own with
    // an event loop (the main loop isn't Qt's); idle() takes the result
    void fetchIreal(QString url)
    {
        if (m_fetching) {
            return;
        }
        url = url.trimmed();
        if (url.isEmpty()) {
            url = QStringLiteral("https://www.irealpro.com/main-playlists");
        } else if (!url.contains("://")) {
            url = "https://" + url;
        }
        m_fetching = true;
        m_fetchDone = false;
        m_fetchUrl = url;
        m_fetchThread = std::thread([this, url] {
            QNetworkAccessManager network;
            QNetworkRequest request { QUrl(url) };
            request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (reScoreable)"));
            request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
            request.setTransferTimeout(60000);
            QNetworkReply *reply = network.get(request);
            QEventLoop loop;
            QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
            loop.exec();
            m_fetchError = reply->error() == QNetworkReply::NoError
                ? QString()
                : QStringLiteral("Couldn't get %1 (is Wi-Fi on?): %2").arg(url, reply->errorString());
            m_fetchData = reply->readAll();
            delete reply;
            m_fetchDone = true;
        });
    }

    // The page's links: a playlist each (or a chart), and whether it's
    // already a library
    void sendFetched(const QString &url, const QString &error)
    {
        QJsonArray playlists;
        if (error.isEmpty()) {
            const std::vector<std::string> links = ireal::links(m_fetched.toStdString());
            for (int i = 0; i < int(links.size()); i++) {
                const std::string name = ireal::playlistName(links[i]);
                const size_t count = ireal::parse(links[i]).size();
                const QString title = QString::fromStdString(name.empty() ? (count == 1 ? ireal::parse(links[i])[0].title : "Charts") : name);
                playlists.append(QJsonObject { { "index", i }, { "name", title }, { "count", int(count) },
                    { "added", count >= ireal::LIBRARY_SIZE && QFile::exists(librariesDir() + "/" + title + ".txt") } });
            }
        }
        m_appload.send(MSG_WEB, json({ { "url", url }, { "error", error }, { "playlists", playlists } }));
    }

    // A library's charts, read once
    const std::vector<ireal::Song> &library(const QString &path)
    {
        const QDateTime modified = QFileInfo(path).lastModified();
        auto found = m_libraries.find(path);
        if (found == m_libraries.end() || found->second.first != modified) {
            bool ok = false;
            const QString text = path.startsWith(librariesDir() + "/") ? readFile(path, &ok) : QString();
            found = m_libraries.insert_or_assign(path, std::make_pair(modified, ireal::parse(text.toStdString()))).first;
        }
        return found->second.second;
    }

    // Its charts whose title or composer have every word searched, by title
    void sendLibrary(const QString &path, const QString &query, int page)
    {
        const std::vector<ireal::Song> &songs = library(path);
        const QStringList words = query.toLower().split(' ', Qt::SkipEmptyParts);
        std::vector<int> matches;
        for (int i = 0; i < int(songs.size()); i++) {
            const QString text = QString::fromStdString(songs[i].title + " " + songs[i].composer).toLower();
            if (std::all_of(words.begin(), words.end(), [&](const QString &word) { return text.contains(word); })) {
                matches.push_back(i);
            }
        }
        std::stable_sort(matches.begin(), matches.end(), [&](int a, int b) {
            return QString::fromStdString(songs[a].title).compare(QString::fromStdString(songs[b].title), Qt::CaseInsensitive) < 0;
        });
        constexpr int perPage = 10;
        const int pages = std::max(1, int(matches.size() + perPage - 1) / perPage);
        page = std::clamp(page, 0, pages - 1);
        QJsonArray charts;
        for (int k = page * perPage; k < std::min(int(matches.size()), (page + 1) * perPage); k++) {
            const ireal::Song &song = songs[matches[k]];
            charts.append(QJsonObject { { "index", matches[k] }, { "title", QString::fromStdString(song.title) },
                { "composer", QString::fromStdString(song.composer) }, { "style", QString::fromStdString(song.style) } });
        }
        m_appload.send(MSG_LIBRARY, json({ { "path", path }, { "name", QFileInfo(path).completeBaseName() }, { "query", query },
            { "page", page }, { "pages", pages }, { "total", int(matches.size()) }, { "charts", charts } }));
    }

    // A folder of the tablet: its folders and the files that can be imported
    void sendFolder(QString path)
    {
        if (path.isEmpty() || !QFileInfo(path).isDir()) {
            path = QDir::homePath();
        }
        const QDir dir(path);
        QStringList filters;
        for (const QString &extension : m_share.importableExtensions()) {
            filters << "*." + extension << "*." + extension.toUpper();
        }
        QJsonArray entries;
        for (const QFileInfo &entry : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
            entries.append(QJsonObject { { "name", entry.fileName() }, { "path", entry.absoluteFilePath() }, { "folder", true } });
        }
        for (const QFileInfo &entry : dir.entryInfoList(filters, QDir::Files, QDir::Name | QDir::IgnoreCase)) {
            entries.append(QJsonObject { { "name", entry.fileName() }, { "path", entry.absoluteFilePath() }, { "folder", false } });
        }
        QDir parent = dir;
        const bool hasParent = parent.cdUp();
        m_appload.send(MSG_FOLDER, json({ { "path", dir.absolutePath() },
            { "parent", hasParent ? parent.absolutePath() : QString() }, { "entries", entries } }));
    }

    void exportPdf(QString path)
    {
        if (path.isEmpty()) {
            // A part's PDF is named after its staves: "Title (Bass)"
            QString name = QString::fromStdString(m_score.title());
            if (!m_score.hiddenStaves().empty()) {
                QStringList shown;
                for (const auto &[n, staff] : m_score.staffList()) {
                    if (!m_score.hiddenStaves().count(n)) {
                        shown << QString::fromStdString(staff);
                    }
                }
                name += " (" + shown.join(", ") + ")";
            }
            path = outputDir + "/" + name + ".pdf";
        }
        const auto drawInk = [this](QPainter &painter, const std::vector<PageStaff> &staves, const std::vector<PageElement> &elements) {
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(Qt::black, Ink::lineWidth(staves), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            for (const std::vector<float> &stroke : m_ink.place(staves, elements)) {
                QPolygonF line;
                for (size_t i = 0; i + 1 < stroke.size(); i += 2) {
                    line << QPointF(stroke[i], stroke[i + 1]);
                }
                if (line.size() == 1) {
                    painter.drawPoint(line.front());
                } else {
                    painter.drawPolyline(line);
                }
            }
            painter.restore();
        };
        if (m_engraver.exportPdf(path, drawInk)) {
            m_appload.send(MSG_EXPORTED, json({ { "path", path } }));
        } else {
            sendError(QStringLiteral("Couldn't write %1").arg(path));
        }
    }

    appload::Connection &m_appload;
    Score m_score;
    Engraver m_engraver;
    ShareServer m_share;
    PenTool m_pen;
    Ink m_ink;
    GlyphNet m_glyphs; // loaded the first time it reads handwriting
    GlyphNet m_digits; // the frets', the same
    std::vector<PageStaff> m_pageStaves; // the current page's, to place ink on
    std::vector<PageElement> m_pageElements;
    rmpen::StrokeReader m_strokes;      // the pen's strokes, for ink
    bool m_inking = false;
    int m_screenWidth = 954;
    int m_screenHeight = 1696;
    QJsonObject m_settings;
    QString m_path;
    QString m_folder; // the score list's, in the scores' folder ("" for it)
    QByteArray m_fetched; // the last page fetched for iReal Pro charts
    QString m_fetchedUrl;
    // The page being fetched, by m_fetchThread: done when m_fetchDone
    std::thread m_fetchThread;
    bool m_fetching = false;
    std::atomic<bool> m_fetchDone = false;
    QString m_fetchUrl, m_fetchError;
    QByteArray m_fetchData;
    std::map<QString, std::pair<QDateTime, std::vector<ireal::Song>>> m_libraries; // iReal Pro libraries read, by path
    std::string m_selected;
    int m_page = 1;
    int m_width = 954;
    int m_height = 1500;
    int m_drawCount = 0;
    double m_editTime = 0, m_saveTime = 0, m_excerptTime = 0, m_imageTime = 0; // for timing.log, in ms
};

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
    // Verovio switches the global locale to C while it works and back after,
    // from two threads here: C all along, so neither sees the other's
    std::locale::global(std::locale::classic());

    appload::Connection appload;
    if (!appload.connect(argv[1])) {
        perror("connect");
        return 1;
    }
    Editor editor(appload);
    // For testing on a PC: share from the start
    if (qEnvironmentVariableIsSet("SCORE_SHARE")) {
        editor.handle(QJsonObject { { "action", "share" }, { "on", true } });
    }

    appload::Message message;
    for (;;) {
        // While the layout is redone in the background, wakes up to show it
        pollfd waiting[2] = { { appload.fd(), POLLIN, 0 }, { editor.strokesFd(), POLLIN, 0 } };
        const int ready = poll(waiting, editor.strokesFd() == -1 ? 1 : 2, editor.engraving() ? 20 : -1);
        if (ready == 0) {
            editor.idle();
            continue;
        }
        if (editor.strokesFd() != -1 && (waiting[1].revents & POLLIN)) {
            editor.readStrokes();
        }
        if (!(waiting[0].revents & (POLLIN | POLLHUP | POLLERR))) {
            continue; // only the pen
        }
        if (!appload.receive(&message)) {
            break;
        }
        switch (message.type) {
        case appload::MSG_TERMINATE:
            return 0;
        case appload::MSG_NEW_FRONTEND:
            appload.send(MSG_READY, "{}");
            break;
        case MSG_COMMAND:
            editor.handle(QJsonDocument::fromJson(QByteArray::fromStdString(message.contents)).object());
            break;
        default:
            std::cerr << "Unknown message type " << message.type << std::endl;
        }
    }
    return 0;
}
