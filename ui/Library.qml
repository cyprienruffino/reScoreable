// Imports files into the reMarkable library (My files) from the tablet's
// filesystem, the way xochitl imports dropped files: they appear right away,
// without restarting xochitl. PDFs and EPUBs are supported.
//
//   Library {
//       id: library
//       onImported: (documentId, name) => console.log("imported", name, documentId)
//       onFailed: path => console.log("couldn't import", path)
//   }
//   library.importFiles(["/home/root/some.pdf"])          // into My files
//   library.importFiles(["/home/root/some.pdf"], folderId)
//
// A document's original file stays in xochitl's folder, at
// documentFile(documentId, "pdf"), for the backend to read; the ink written
// on it is stored separately.
//
// On a PC, e.g. in appload-run, the library doesn't exist: available is false
// and imports fail.
import QtQuick

Item {
    id: library

    // Whether xochitl's importer is reachable
    readonly property bool available: importer !== null
    readonly property string documentsFolder: "/home/root/.local/share/remarkable/xochitl"

    // documentId is the new document's id, name its name in the library
    signal imported(string documentId, string name)
    signal failed(string path)
    // Once all the files being imported have been imported or failed
    signal finished()

    // Paths or file:// URLs; folderId is the folder to import into, "" for My files
    function importFiles(paths, folderId) {
        const urls = paths.map(path => String(path).startsWith("file:") ? path : "file://" + path)
        if (!importer) {
            urls.forEach(url => failed(url.replace(/^file:\/\//, "")))
            finished()
            return
        }
        pending += urls.length
        importer.importFromUrls(urls, folderId || "")
    }

    // xochitl's own finished signal comes before the files' results, so
    // finished is sent once each file has been reported
    property int pending: 0

    function settle() {
        pending = Math.max(0, pending - 1)
        if (pending === 0) {
            finished()
        }
    }

    function documentFile(documentId, extension) {
        return documentsFolder + "/" + documentId + "." + extension
    }

    // xochitl's DocumentImporter, a singleton in its own QML module; created
    // through createQmlObject so the app still loads where it doesn't exist
    property var importer: null

    Component.onCompleted: {
        try {
            const holder = Qt.createQmlObject(
                "import QtQml; import xofm.libs.library; QtObject { property var value: DocumentImporter }", library)
            importer = holder.value
            holder.destroy()
        } catch (error) {
            return
        }
        importer.imported.connect(onImported)
        importer.failed.connect(onFailed)
    }

    // The importer outlives the app: without this, its signals would keep
    // calling the handlers of closed apps
    Component.onDestruction: {
        if (importer) {
            importer.imported.disconnect(onImported)
            importer.failed.disconnect(onFailed)
        }
    }

    // The document arrives as an opaque C++ pointer, whose description reads:
    // Document(0x…) "name""id""page=0/1""pdf"
    function onImported(document) {
        const fields = String(document).match(/"([^"]*)"/g) || []
        const values = fields.map(field => field.slice(1, -1))
        const id = values.find(value => /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/.test(value)) || ""
        library.imported(id, values[0] || "")
        settle()
    }

    function onFailed(url) {
        library.failed(String(url).replace(/^file:\/\//, ""))
        settle()
    }
}
