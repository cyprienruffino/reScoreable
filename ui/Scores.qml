// The list of scores, and the form for a new one.
import QtQuick

Rectangle {
    id: scores
    color: "white"

    property var files: []
    // Folders: the one shown ("" for the top), its folders, and all of them
    property string folder: ""
    property var folders: []
    property var allFolders: []
    property var allFiles: [] // every score, for setlists
    // iReal Pro libraries (playlists of charts), at the top
    property var libraries: []
    signal openLibrary(string path)
    signal deleteLibrary(string path)
    signal searchLibrary(string path, string query, int page)
    signal openChart(string path, int index)
    signal fetchIreal(string url)
    signal addIreal(int index)
    function showFetched(message) {
        webPanel.show(message)
    }
    function showLibrary(message) {
        libraryPanel.show(message)
    }
    signal openFolder(string folder)
    signal newFolder(string name)
    signal deleteFolder(string folder)
    signal moveScore(string path, string folder)
    property string moving: "" // the score being moved, while choosing where
    // The rows: going up, the folders, then the scores
    readonly property var rows: (folder ? [{ up: true }] : []).concat(libraries.map(l => Object.assign({ isLibrary: true }, l)))
        .concat(folders.map(f => Object.assign({ isFolder: true }, f))).concat(files)
    onFolderChanged: listPage = 0
    signal open(string path)
    signal create(var options)
    signal quit()
    signal remove(string path)
    signal browse()
    property bool editingList: false
    property string confirming: ""
    property int listPage: 0
    readonly property int perPage: 6
    readonly property int listPages: Math.max(1, Math.ceil(rows.length / perPage))
    onRowsChanged: Qt.callLater(() => listPage = Math.min(listPage, listPages - 1))
    signal share(bool on)
    property var setlists: []
    signal saveSetlists(var list)
    signal play(var list)
    property bool sharing: false
    property string shareUrl: ""

    // The new score's settings
    property string instrument: "treble"
    property int fifths: 0
    property var meter: [4, 4]
    property int measures: 16
    property int pickup: 0

    readonly property var instruments: [
        { id: "treble", label: "Treble" },
        { id: "bass", label: "Bass" },
        { id: "piano", label: "Piano" },
        { id: "treble8vb", label: "Treble 8vb" },
        { id: "bass8vb", label: "Bass 8vb" },
        { id: "bass-tab", label: "Bass + tab" },
        { id: "guitar-tab", label: "Guitar + tab" },
        { id: "alto", label: "Alto" },
        { id: "tenor", label: "Tenor" }
    ]
    readonly property var meters: [[4, 4], [3, 4], [2, 4], [6, 8], [2, 2], [12, 8]]
    readonly property var majorKeys: ["C♭", "G♭", "D♭", "A♭", "E♭", "B♭", "F", "C", "G", "D", "A", "E", "B", "F♯", "C♯"]

    function keyName(fifths) {
        if (fifths === 0) {
            return "C major, no sharps or flats"
        }
        const count = Math.abs(fifths)
        return majorKeys[fifths + 7] + " major, " + count + (fifths > 0 ? " sharp" : " flat") + (count > 1 ? "s" : "")
    }

    Column {
        anchors { fill: parent; margins: 40 }
        spacing: 20

        Item {
            width: parent.width
            height: 80
            Text {
                anchors { left: parent.left; right: closeChip.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
                text: scores.folder ? scores.folder.slice(scores.folder.lastIndexOf("/") + 1) : "Scores"
                elide: Text.ElideMiddle
                font.pixelSize: 56
                font.bold: true
            }
            Chip { id: closeChip; anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: "Close"; onClicked: scores.quit() }
        }

        // Saved scores, newest first, then the samples
        Column {
            width: parent.width
            spacing: 0
            Repeater {
                model: scores.rows.slice(scores.listPage * scores.perPage, (scores.listPage + 1) * scores.perPage)
                delegate: Rectangle {
                    width: parent.width
                    height: 84
                    color: tap.pressed ? "black" : "white"
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: "black" }
                    Text {
                        anchors { left: parent.left; leftMargin: 8; right: date.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        text: modelData.up ? "‹  Back" : modelData.isFolder ? "▸  " + modelData.name
                            : modelData.isLibrary ? "♫  " + modelData.name : modelData.title
                        font.bold: !!modelData.isFolder || !!modelData.isLibrary
                        elide: Text.ElideRight
                        font.pixelSize: 34
                        color: tap.pressed ? "white" : "black"
                    }
                    Text {
                        id: date
                        anchors { right: deleteButton.visible ? deleteButton.left : parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: modelData.up ? "" : modelData.isFolder ? "Folder" : modelData.isLibrary ? "iReal Pro · " + modelData.count + " charts" : modelData.sample ? "Sample" : modelData.modified.replace("T", " ").slice(0, 16)
                        font.pixelSize: 24
                        color: tap.pressed ? "white" : "#555555"
                    }
                    MouseArea {
                        id: tap
                        anchors.fill: parent
                        enabled: !scores.editingList || modelData.up || ((modelData.isFolder || modelData.isLibrary) && !deleteButton.visible)
                        onClicked: {
                            if (modelData.isLibrary) {
                                scores.openLibrary(modelData.path)
                            } else if (modelData.up) {
                                scores.openFolder(scores.folder.slice(0, Math.max(0, scores.folder.lastIndexOf("/"))))
                            } else if (modelData.isFolder) {
                                scores.openFolder(modelData.folder)
                            } else {
                                scores.open(modelData.path)
                            }
                        }
                    }
                    // Moving goes to a folder chosen next
                    Chip {
                        id: moveButton
                        anchors { right: deleteButton.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        width: 130
                        height: 64
                        visible: scores.editingList && !modelData.sample && !modelData.up && !modelData.isFolder && !modelData.isLibrary
                        text: "Move"
                        onClicked: scores.moving = modelData.path
                    }
                    // Deleting asks again
                    Chip {
                        id: deleteButton
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        width: 150
                        height: 64
                        // Folders only when empty
                        visible: scores.editingList && !modelData.sample && !modelData.up && (!modelData.isFolder || modelData.empty)
                        readonly property string key: modelData.isFolder ? "folder:" + modelData.folder : (modelData.path || "")
                        text: scores.confirming === key ? "Sure?" : "Delete"
                        checked: scores.confirming === key
                        onClicked: {
                            if (scores.confirming === key) {
                                scores.confirming = ""
                                if (modelData.isLibrary) {
                                    scores.deleteLibrary(modelData.path)
                                } else if (modelData.isFolder) {
                                    scores.deleteFolder(modelData.folder)
                                } else {
                                    scores.remove(modelData.path)
                                }
                            } else {
                                scores.confirming = key
                            }
                        }
                    }
                }
            }
            Text {
                visible: scores.rows.length === 0 || (scores.folder && scores.rows.length === 1)
                text: scores.folder ? "Empty folder" : "No scores yet"
                font.pixelSize: 30
            }
        }
        Row {
            spacing: 12
            Chip { width: 72; text: "‹"; enabled: scores.listPage > 0; onClicked: scores.listPage-- }
            Text {
                height: 72
                verticalAlignment: Text.AlignVCenter
                text: (scores.listPage + 1) + " / " + scores.listPages
                font.pixelSize: 26
            }
            Chip { width: 72; text: "›"; enabled: scores.listPage < scores.listPages - 1; onClicked: scores.listPage++ }
            Item { width: 24; height: 1 }
            Chip { text: "Open…"; onClicked: scores.browse() }
            Chip { text: "iReal Pro…"; onClicked: webPanel.visible = true }
            Chip {
                text: scores.editingList ? "Done" : "Edit list"
                checked: scores.editingList
                onClicked: { scores.editingList = !scores.editingList; scores.confirming = "" }
            }
        }

        Row {
            spacing: 16
            Chip { id: shareChip; text: scores.sharing ? "Stop sharing" : "Share over Wi-Fi"; checked: scores.sharing; onClicked: scores.share(!scores.sharing) }
            // Browsers try https first, which this page doesn't speak: the
            // address is given whole, http:// included
            Column {
                visible: scores.sharing
                width: scores.width - shareChip.width - 16 - 80
                spacing: 4
                Text { text: "In a browser on the same Wi-Fi, open"; font.pixelSize: 24 }
                Text { text: scores.shareUrl; font.pixelSize: 30; font.bold: true }
                Text {
                    width: parent.width
                    text: "Type the http:// too: without it, browsers try https://, and the page won't load."
                    wrapMode: Text.Wrap
                    font.pixelSize: 22
                    color: "#444"
                }
            }
        }

        Row {
            spacing: 16
            Chip { text: "New score…"; onClicked: newScore.visible = true }
            Chip { text: "New folder…"; onClicked: folderName.open("folder", "Name of the new folder", "") }
            Chip { text: "Setlists…"; onClicked: setlistPanel.visible = true }
        }
    }

    TextPanel {
        id: folderName
        z: 6
        removable: false
        anchors { left: parent.left; right: parent.right }
        y: scores.height - Math.max(Qt.inputMethod.keyboardRectangle.height, 450) - height
        height: 280
        onApply: (kind, text) => {
            if (text.trim()) {
                scores.newFolder(text.trim())
            }
        }
    }

    // Where to move a score: one of the folders
    Rectangle {
        anchors.fill: parent
        z: 7
        visible: !!scores.moving
        color: "white"
        // Not on the top edge, where a swipe down opens AppLoad's menu
        MouseArea { anchors { fill: parent; topMargin: 12 } }
        Column {
            anchors { fill: parent; margins: 40 }
            spacing: 20
            Item {
                width: parent.width
                height: 80
                Text {
                    anchors { left: parent.left; right: cancelMove.left; verticalCenter: parent.verticalCenter }
                    text: "Move " + scores.moving.slice(scores.moving.lastIndexOf("/") + 1).replace(/\.mei$/, "") + " to"
                    elide: Text.ElideRight
                    font.pixelSize: 40
                    font.bold: true
                }
                Chip { id: cancelMove; anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: "Cancel"; onClicked: scores.moving = "" }
            }
            Repeater {
                model: scores.allFolders
                delegate: Rectangle {
                    required property var modelData
                    width: parent.width
                    height: 80
                    color: moveTap.pressed ? "black" : "white"
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: "black" }
                    Text {
                        anchors { left: parent.left; leftMargin: 8; verticalCenter: parent.verticalCenter }
                        text: modelData ? "▸  " + modelData : "Scores (the top)"
                        font.pixelSize: 32
                        color: moveTap.pressed ? "white" : "black"
                    }
                    MouseArea {
                        id: moveTap
                        anchors.fill: parent
                        onClicked: {
                            scores.moveScore(scores.moving, modelData)
                            scores.moving = ""
                        }
                    }
                }
            }
        }
    }

    IrealWeb {
        id: webPanel
        anchors.fill: parent
        z: 5
        onFetch: url => scores.fetchIreal(url)
        onAdd: index => scores.addIreal(index)
    }

    IrealLibrary {
        id: libraryPanel
        anchors.fill: parent
        z: 5
        onSearch: (path, query, page) => scores.searchLibrary(path, query, page)
        onOpenChart: (path, index) => scores.openChart(path, index)
    }

    Setlists {
        id: setlistPanel
        anchors.fill: parent
        z: 5
        files: scores.allFiles
        setlists: scores.setlists
        onSave: list => scores.saveSetlists(list)
        onPlay: list => { setlistPanel.visible = false; scores.play(list) }
    }

    // The new score's settings, over the list
    Rectangle {
        id: newScore
        anchors.fill: parent
        visible: false
        color: "white"
        // Not on the top edge, where a swipe down opens AppLoad's menu
        MouseArea { anchors { fill: parent; topMargin: 12 } }
        Column {
            anchors { fill: parent; margins: 40 }
            spacing: 20
                Item {
                    width: parent.width
                    height: 80
                    Text { anchors.verticalCenter: parent.verticalCenter; text: "New score"; font.pixelSize: 48; font.bold: true }
                    Chip { anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: "Cancel"; onClicked: newScore.visible = false }
                }

                Text { text: "Staff"; font.pixelSize: 26 }
                Flow {
                    width: parent.width
                    spacing: 12
                    Repeater {
                        model: scores.instruments
                        delegate: Chip { text: modelData.label; checked: scores.instrument === modelData.id; onClicked: scores.instrument = modelData.id }
                    }
                }

                Text { text: "Key: " + scores.keyName(scores.fifths); font.pixelSize: 26 }
                Row {
                    spacing: 12
                    Chip { text: "♭"; width: 90; onClicked: scores.fifths = Math.max(-7, scores.fifths - 1) }
                    Chip { text: "C"; width: 90; checked: scores.fifths === 0; onClicked: scores.fifths = 0 }
                    Chip { text: "♯"; width: 90; onClicked: scores.fifths = Math.min(7, scores.fifths + 1) }
                }

                Text { text: "Time"; font.pixelSize: 26 }
                Flow {
                    width: parent.width
                    spacing: 12
                    Repeater {
                        model: scores.meters
                        delegate: Chip {
                            width: 110
                            text: modelData[0] + "/" + modelData[1]
                            checked: scores.meter[0] === modelData[0] && scores.meter[1] === modelData[1]
                            onClicked: scores.meter = modelData
                        }
                    }
                }

                Text { text: "Measures"; font.pixelSize: 26 }
                Row {
                    spacing: 12
                    Repeater {
                        model: [8, 16, 32, 64]
                        delegate: Chip { width: 110; text: modelData; checked: scores.measures === modelData; onClicked: scores.measures = modelData }
                    }
                }

                Text { text: "Pickup measure"; font.pixelSize: 26 }
                Row {
                    spacing: 12
                    Repeater {
                        model: [[0, "None"], [8, "Eighth"], [4, "Quarter"], [2, "Half"]]
                        delegate: Chip { text: modelData[1]; checked: scores.pickup === modelData[0]; onClicked: scores.pickup = modelData[0] }
                    }
                }

                Chip {
                    width: 360
                    height: 96
                    text: "Create"
                    onClicked: {
                        newScore.visible = false
                        scores.create({
                            title: "Untitled",
                            instrument: scores.instrument,
                            fifths: scores.fifths,
                            beats: scores.meter[0],
                            beatUnit: scores.meter[1],
                            measures: scores.measures,
                            pickup: scores.pickup
                        })
                    }
                }

        }
    }
}
