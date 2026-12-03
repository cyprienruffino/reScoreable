// reScoreable's frontend: the list of scores, and the editor. The backend holds the
// score, applies edits and draws the pages; this sends it commands and shows
// what it sends back.
import QtQuick
import net.asivery.AppLoad 1.0

Rectangle {
    id: root
    anchors.fill: parent
    color: "white"

    // Must match backend/main.cpp
    readonly property int msgCommand: 1
    readonly property int msgReady: 100
    readonly property int msgState: 101
    readonly property int msgFiles: 102
    readonly property int msgExported: 103
    readonly property int msgError: 104
    readonly property int msgSharing: 105
    readonly property int msgFolder: 106
    readonly property int msgStroke: 107
    readonly property int msgInk: 108
    readonly property int msgGrid: 109
    readonly property int msgSaved: 110
    readonly property int msgLibrary: 111
    readonly property int msgWeb: 112

    // AppLoad closes the app when its root item sends this
    signal close()

    property bool ready: false
    property bool editing: false
    property var files: []
    // The editor's state, from the backend
    property var state: ({})
    // What's on the current page: {elements, staves}
    property var layout: ({ elements: [], staves: [] })
    property string status: ""
    property bool exporting: false // a PDF, until it's in My files
    property bool sharing: false
    property string shareUrl: ""
    property var setlists: []
    property string folder: ""
    property var folders: []
    property var allFolders: []
    property var allFiles: []
    property var libraries: []
    // The setlist playing, and where in it
    property var setlist: null
    property int setlistIndex: 0

    function unloading() {
        backend.terminate()
    }

    function command(action, args) {
        const message = Object.assign({ action: action }, args || {})
        backend.sendMessage(msgCommand, JSON.stringify(message))
    }

    function readJson(path) {
        const request = new XMLHttpRequest()
        request.open("GET", "file://" + path, false)
        request.send()
        try {
            return JSON.parse(request.responseText)
        } catch (error) {
            return null
        }
    }

    // The first requests: the page size, and the scores
    function hello() {
        command("size", { width: Math.round(editor.pageWidth), height: Math.round(editor.pageHeight),
            screenWidth: Math.round(root.width), screenHeight: Math.round(root.height) })
        command("files")
    }

    // The backend's "ready" is lost when it connects before this frontend
    // has loaded, so say hello until it answers
    Timer {
        interval: 1000
        repeat: true
        triggeredOnStart: true
        running: !root.ready
        onTriggered: root.hello()
    }

    function openScore(path) {
        status = "Opening…"
        editing = true
        command("open", { path: path })
    }

    function playSetlist(list, index, last) {
        setlist = list
        setlistIndex = index
        editor.setlistText = (index + 1) + "/" + list.paths.length
        status = "Opening…"
        editing = true
        editor.reading = true
        command("open", { path: list.paths[index], last: last })
    }

    function newScore(options) {
        status = "Creating…"
        editing = true
        command("new", options)
    }

    AppLoad {
        id: backend
        applicationID: "rescoreable" // manifest.json's id
        onMessageReceived: (type, contents) => {
            const message = JSON.parse(contents || "{}")
            switch (type) {
            case root.msgReady:
                root.hello()
                break
            case root.msgState:
                root.ready = true
                root.layout = root.readJson(message.layout) || { elements: [], staves: [] }
                root.state = message
                root.status = ""
                break
            case root.msgFiles:
                root.files = message.files
                root.setlists = message.setlists || []
                root.folder = message.folder || ""
                root.folders = message.folders || []
                root.allFolders = message.allFolders || [""]
                root.allFiles = message.all || []
                root.libraries = message.libraries || []
                break
            case root.msgExported:
                root.status = "Adding the PDF to My files…"
                library.importFiles([message.path])
                break
            case root.msgError:
                root.status = message.message
                if (root.exporting) {
                    root.exporting = false
                    toast.show(message.message)
                }
                break
            case root.msgStroke:
                if (editor.fretPadOpen) {
                    editor.fretStroke(message)
                } else if (editor.gridShown) {
                    editor.gridStroke(message)
                } else {
                    editor.inkStroke(message)
                }
                break
            case root.msgInk:
                editor.ink = message
                break
            case root.msgSaved:
                if (message.library) {
                    // An iReal Pro playlist imported: its library, in the list
                    root.editing = false
                    root.status = ""
                    toast.show(message.message)
                    root.command("library", { path: message.path, query: "", page: 0 })
                } else {
                    toast.show("Saved:\n" + message.path)
                }
                break
            case root.msgWeb:
                scores.showFetched(message)
                break
            case root.msgLibrary:
                scores.showLibrary(message)
                break
            case root.msgGrid:
                editor.grid = message.measures
                break
            case root.msgFolder:
                browser.show(message)
                browser.visible = true
                break
            case root.msgSharing:
                root.sharing = message.on
                root.shareUrl = message.url
                break
            }
        }
    }

    Library {
        id: library
        onImported: (documentId, name) => {
            root.status = ""
            root.exporting = false
            toast.show("PDF saved to My files:\n" + name)
        }
        onFailed: path => {
            root.status = ""
            root.exporting = false
            toast.show("Couldn't add the PDF to My files")
        }
    }

    Scores {
        id: scores
        anchors.fill: parent
        visible: !root.editing
        files: root.files
        onOpen: path => root.openScore(path)
        onQuit: root.close()
        onRemove: path => root.command("deleteScore", { path: path })
        onBrowse: { browser.choosingFolder = false; root.command("browse", { path: "" }) }
        sharing: root.sharing
        shareUrl: root.shareUrl
        onShare: on => root.command("share", { on: on })
        onCreate: options => root.newScore(options)
        setlists: root.setlists
        folder: root.folder
        folders: root.folders
        allFolders: root.allFolders
        allFiles: root.allFiles
        libraries: root.libraries
        onFetchIreal: url => root.command("fetchIreal", { url: url })
        onAddIreal: index => root.command("addIreal", { index: index })
        onOpenLibrary: path => root.command("library", { path: path, query: "", page: 0 })
        onDeleteLibrary: path => root.command("deleteLibrary", { path: path })
        onSearchLibrary: (path, query, page) => root.command("library", { path: path, query: query, page: page })
        onOpenChart: (path, index) => {
            root.status = "Opening…"
            root.editing = true
            root.command("libraryOpen", { path: path, index: index })
        }
        onOpenFolder: folder => root.command("files", { folder: folder })
        onNewFolder: name => root.command("newFolder", { name: name })
        onDeleteFolder: folder => root.command("deleteFolder", { folder: folder })
        onMoveScore: (path, folder) => root.command("moveScore", { path: path, folder: folder })
        onSaveSetlists: list => root.command("setlists", { setlists: list })
        onPlay: list => root.playSetlist(list, 0, false)
    }

    FileBrowser {
        id: browser
        anchors.fill: parent
        z: 10
        onBrowse: path => root.command("browse", { path: path })
        onChooseFolder: path => {
            browser.choosingFolder = false
            editor.exportFolder = path
        }
        onChoose: path => {
            browser.visible = false
            root.status = "Opening…"
            root.editing = true
            root.command("import", { path: path })
        }
    }

    // Uploads arrive in the scores folder: the list follows while sharing
    Timer {
        interval: 4000
        repeat: true
        running: root.sharing && !root.editing
        onTriggered: root.command("files")
    }

    Editor {
        id: editor
        anchors.fill: parent
        visible: root.editing
        state: root.state
        layout: root.layout
        status: root.status
        onCommand: (action, args) => root.command(action, args)
        onClose: {
            root.editing = false
            root.setlist = null
            editor.setlistText = ""
            root.command("files")
        }
        onReadPast: direction => {
            const index = root.setlistIndex + direction
            if (root.setlist && index >= 0 && index < root.setlist.paths.length) {
                root.playSetlist(root.setlist, index, direction < 0)
            }
        }
        onExportPdf: {
            root.status = "Exporting…"
            root.exporting = true
            root.command("exportPdf")
        }
        onExportFile: (format, folder) => root.command("exportFile", { format: format, folder: folder })
        onChooseExportFolder: {
            browser.choosingFolder = true
            root.command("browse", { path: editor.exportFolder || editor.state.exportFolder || "" })
        }
        onExportGrid: {
            root.exporting = true
            root.command("exportGrid")
        }
    }

    // A short message over everything, such as when a PDF is saved; it goes
    // away by itself, or when tapped
    Rectangle {
        id: toast
        z: 20
        visible: false
        anchors.centerIn: parent
        width: Math.min(parent.width - 80, toastText.implicitWidth + 64)
        height: toastText.implicitHeight + 48
        radius: 12
        color: "white"
        border { color: "black"; width: 3 }

        function show(text) {
            toastText.text = text
            visible = true
            toastTimer.restart()
        }

        Text {
            id: toastText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, toast.parent.width - 144)
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 30
        }
        Timer {
            id: toastTimer
            interval: 3000
            onTriggered: toast.visible = false
        }
        MouseArea {
            anchors.fill: parent
            onClicked: toast.visible = false
        }
    }
}
