// Setlists: scores in the order of a gig, read one after the other (Read
// turns from a score's last page to the next score's first). Made and
// changed here; kept by the backend.
import QtQuick

Rectangle {
    id: panel
    color: "white"
    visible: false

    property var files: []    // all the scores, as in the score list
    property var setlists: [] // [{name, paths}]
    signal save(var setlists)
    signal play(var setlist)

    // The setlist being changed, by index, or -1 for the list of them
    property int editing: -1
    property int addPage: 0
    readonly property int addPerPage: 5
    readonly property var current: editing >= 0 && editing < setlists.length ? setlists[editing] : null
    readonly property var savedFiles: files.filter(file => !file.sample)

    function titleOf(path) {
        const file = files.find(f => f.path === path)
        return file ? file.title : path.slice(path.lastIndexOf("/") + 1).replace(/\.mei$/, "")
    }

    function changed(list) {
        setlists = list
        save(list)
    }

    function changeCurrent(paths) {
        const list = setlists.slice()
        list[editing] = { name: current.name, paths: paths }
        changed(list)
    }

    // Keeps taps from reaching the score list behind; not on the top edge,
    // where a swipe down opens AppLoad's menu
    MouseArea { anchors { fill: parent; topMargin: 12 } }

    Column {
        anchors { fill: parent; margins: 40 }
        spacing: 20

        Item {
            width: parent.width
            height: 80
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: panel.current ? panel.current.name : "Setlists"
                font.pixelSize: 56
                font.bold: true
            }
            Chip {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: panel.current ? "Done" : "Close"
                onClicked: {
                    if (panel.current) {
                        panel.editing = -1
                    } else {
                        panel.visible = false
                    }
                }
            }
        }

        // The setlists
        Column {
            visible: !panel.current
            width: parent.width
            spacing: 0
            Repeater {
                model: panel.setlists
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: parent.width
                    height: 96
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: "black" }
                    Text {
                        anchors { left: parent.left; leftMargin: 8; right: buttons.left; verticalCenter: parent.verticalCenter }
                        text: modelData.name + "  ·  " + modelData.paths.length + (modelData.paths.length === 1 ? " score" : " scores")
                        elide: Text.ElideRight
                        font.pixelSize: 32
                    }
                    Row {
                        id: buttons
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        spacing: 8
                        Chip { text: "Play"; minimumWidth: 110; enabled: modelData.paths.length > 0; onClicked: panel.play(modelData) }
                        Chip { text: "Change"; minimumWidth: 110; onClicked: { panel.editing = index; panel.addPage = 0 } }
                        Chip {
                            minimumWidth: 110
                            text: confirming ? "Sure?" : "Delete"
                            checked: confirming
                            property bool confirming: false
                            onClicked: {
                                if (confirming) {
                                    panel.changed(panel.setlists.filter((s, i) => i !== index))
                                } else {
                                    confirming = true
                                }
                            }
                        }
                    }
                }
            }
            Text {
                visible: panel.setlists.length === 0
                width: parent.width
                text: "No setlists yet. A setlist plays scores in order: Read turns from one score's last page to the next one's first."
                wrapMode: Text.Wrap
                font.pixelSize: 28
            }
        }
        Chip {
            visible: !panel.current
            text: "New setlist"
            onClicked: {
                let n = panel.setlists.length + 1
                while (panel.setlists.some(s => s.name === "Setlist " + n)) {
                    n++
                }
                panel.changed(panel.setlists.concat([{ name: "Setlist " + n, paths: [] }]))
                panel.editing = panel.setlists.length - 1
                panel.addPage = 0
            }
        }

        // A setlist's scores, in order
        Column {
            visible: !!panel.current
            width: parent.width
            spacing: 0
            Repeater {
                model: panel.current ? panel.current.paths : []
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: parent.width
                    height: 80
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: "black" }
                    Text {
                        anchors { left: parent.left; leftMargin: 8; right: moves.left; verticalCenter: parent.verticalCenter }
                        text: (index + 1) + ". " + panel.titleOf(modelData)
                        elide: Text.ElideRight
                        font.pixelSize: 30
                    }
                    Row {
                        id: moves
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        spacing: 8
                        Chip {
                            text: "▲"; minimumWidth: 72; height: 64; enabled: index > 0
                            onClicked: {
                                const paths = panel.current.paths.slice()
                                paths.splice(index - 1, 0, paths.splice(index, 1)[0])
                                panel.changeCurrent(paths)
                            }
                        }
                        Chip {
                            text: "▼"; minimumWidth: 72; height: 64; enabled: index < panel.current.paths.length - 1
                            onClicked: {
                                const paths = panel.current.paths.slice()
                                paths.splice(index + 1, 0, paths.splice(index, 1)[0])
                                panel.changeCurrent(paths)
                            }
                        }
                        Chip {
                            text: "Remove"; minimumWidth: 110; height: 64
                            onClicked: panel.changeCurrent(panel.current.paths.filter((p, i) => i !== index))
                        }
                    }
                }
            }
            Text {
                visible: !!panel.current && panel.current.paths.length === 0
                text: "Empty: add scores below"
                font.pixelSize: 28
            }
        }

        // Scores to add
        Text { visible: !!panel.current; text: "Add"; font.pixelSize: 30; font.bold: true }
        Column {
            visible: !!panel.current
            width: parent.width
            spacing: 0
            Repeater {
                model: panel.savedFiles.slice(panel.addPage * panel.addPerPage, (panel.addPage + 1) * panel.addPerPage)
                delegate: Rectangle {
                    required property var modelData
                    width: parent.width
                    height: 72
                    color: addTap.pressed ? "black" : "white"
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: "#888" }
                    Text {
                        anchors { left: parent.left; leftMargin: 8; right: parent.right; verticalCenter: parent.verticalCenter }
                        text: "+ " + modelData.title
                        elide: Text.ElideRight
                        font.pixelSize: 28
                        color: addTap.pressed ? "white" : "black"
                    }
                    MouseArea {
                        id: addTap
                        anchors.fill: parent
                        onClicked: panel.changeCurrent(panel.current.paths.concat([modelData.path]))
                    }
                }
            }
        }
        Row {
            visible: !!panel.current && panel.savedFiles.length > panel.addPerPage
            spacing: 12
            readonly property int pages: Math.max(1, Math.ceil(panel.savedFiles.length / panel.addPerPage))
            Chip { width: 72; text: "‹"; enabled: panel.addPage > 0; onClicked: panel.addPage-- }
            Text { height: 72; verticalAlignment: Text.AlignVCenter; text: (panel.addPage + 1) + " / " + parent.pages; font.pixelSize: 26 }
            Chip { width: 72; text: "›"; enabled: panel.addPage < parent.pages - 1; onClicked: panel.addPage++ }
        }
    }
}
