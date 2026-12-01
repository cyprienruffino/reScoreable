// Browses the tablet's files for scores to open: MEI, MuseScore and
// MusicXML files. Opening one imports it into the score list.
import QtQuick

Rectangle {
    id: browser
    color: "white"
    visible: false

    property string path: ""
    property string parentPath: ""
    property var entries: []
    property int page: 0
    readonly property int perPage: 12
    readonly property int pages: Math.max(1, Math.ceil(entries.length / perPage))

    signal browse(string path)
    signal choose(string path)

    function show(folder) {
        path = folder.path
        parentPath = folder.parent
        entries = folder.entries
        page = 0
    }

    MouseArea { anchors.fill: parent }

    Column {
        anchors { fill: parent; margins: 40 }
        spacing: 16

        Item {
            width: parent.width
            height: 80
            Text { anchors.verticalCenter: parent.verticalCenter; text: "Open a score"; font.pixelSize: 48; font.bold: true }
            Chip { anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: "Cancel"; onClicked: browser.visible = false }
        }
        Text {
            width: parent.width
            text: browser.path
            elide: Text.ElideLeft
            font.pixelSize: 26
            color: "#555555"
        }
        Row {
            spacing: 12
            Chip { text: "‹ Up"; enabled: browser.parentPath !== ""; onClicked: browser.browse(browser.parentPath) }
            Chip { text: "Home"; onClicked: browser.browse("") }
        }

        Column {
            width: parent.width
            Repeater {
                model: browser.entries.slice(browser.page * browser.perPage, (browser.page + 1) * browser.perPage)
                delegate: Rectangle {
                    width: parent.width
                    height: 80
                    color: tap.pressed ? "black" : "white"
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: "black" }
                    Text {
                        anchors { left: parent.left; leftMargin: 8; right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: (modelData.folder ? "▸ " : "") + modelData.name + (modelData.folder ? "/" : "")
                        elide: Text.ElideMiddle
                        font.pixelSize: 32
                        font.bold: modelData.folder
                        color: tap.pressed ? "white" : "black"
                    }
                    MouseArea {
                        id: tap
                        anchors.fill: parent
                        onClicked: modelData.folder ? browser.browse(modelData.path) : browser.choose(modelData.path)
                    }
                }
            }
            Text {
                visible: browser.entries.length === 0
                text: "No folders or scores here"
                font.pixelSize: 30
            }
        }
        Row {
            spacing: 12
            visible: browser.pages > 1
            Chip { width: 72; text: "‹"; enabled: browser.page > 0; onClicked: browser.page-- }
            Text { height: 72; verticalAlignment: Text.AlignVCenter; text: (browser.page + 1) + " / " + browser.pages; font.pixelSize: 26 }
            Chip { width: 72; text: "›"; enabled: browser.page < browser.pages - 1; onClicked: browser.page++ }
        }
        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            text: "MEI, MuseScore (.mscz, .mscx) and MusicXML (.musicxml, .xml, .mxl) files. Opening one adds a copy to your scores."
            font.pixelSize: 24
            color: "#555555"
        }
    }
}
