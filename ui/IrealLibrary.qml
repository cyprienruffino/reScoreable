// An iReal Pro library (a playlist such as the Jazz 1460): its charts found
// by title or composer, a page at a time; one tapped becomes a score.
import QtQuick

Rectangle {
    id: panel
    color: "white"
    visible: false

    // From the backend: {path, name, query, page, pages, total, charts: [{index, title, composer, style}]}
    property var library: ({ charts: [] })
    signal search(string path, string query, int page)
    signal openChart(string path, int index)

    function show(message) {
        library = message
        visible = true
    }

    // Not on the top edge, where a swipe down opens AppLoad's menu
    MouseArea { anchors { fill: parent; topMargin: 12 } }

    // Searches once typing pauses
    Timer {
        id: searchTimer
        interval: 600
        onTriggered: panel.search(panel.library.path, input.text, 0)
    }

    Column {
        anchors { fill: parent; margins: 40 }
        spacing: 16

        Item {
            width: parent.width
            height: 80
            Text {
                anchors { left: parent.left; right: closeChip.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
                text: panel.library.name || ""
                elide: Text.ElideRight
                font.pixelSize: 48
                font.bold: true
            }
            Chip {
                id: closeChip
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: "Close"
                onClicked: {
                    Qt.inputMethod.hide()
                    panel.visible = false
                }
            }
        }

        // The search: title or composer
        Row {
            width: parent.width
            spacing: 12
            Rectangle {
                width: parent.width - clearChip.width - 12
                height: 72
                border.width: 2
                radius: 8
                TextInput {
                    id: input
                    anchors { fill: parent; leftMargin: 16; rightMargin: 16 }
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: 30
                    onTextEdited: searchTimer.restart()
                    onAccepted: {
                        searchTimer.stop()
                        Qt.inputMethod.hide()
                        panel.search(panel.library.path, text, 0)
                    }
                }
                Text {
                    anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                    visible: !input.text && !input.activeFocus
                    text: "Search titles and composers"
                    font.pixelSize: 28
                    color: "#888"
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        input.forceActiveFocus()
                        Qt.inputMethod.show()
                    }
                }
            }
            Chip {
                id: clearChip
                text: "Clear"
                enabled: !!input.text
                onClicked: {
                    input.text = ""
                    panel.search(panel.library.path, "", 0)
                }
            }
        }

        Text {
            text: (panel.library.total || 0) + ((panel.library.total || 0) === 1 ? " chart" : " charts")
                + (panel.library.query ? " found" : "") + " · tap one to open it as a score"
            font.pixelSize: 24
            color: "#555"
        }

        Column {
            width: parent.width
            spacing: 0
            Repeater {
                model: panel.library.charts || []
                delegate: Rectangle {
                    required property var modelData
                    width: parent.width
                    height: 92
                    color: chartTap.pressed ? "black" : "white"
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: "black" }
                    Column {
                        anchors { left: parent.left; leftMargin: 8; right: parent.right; verticalCenter: parent.verticalCenter }
                        Text {
                            width: parent.width
                            text: modelData.title
                            elide: Text.ElideRight
                            font.pixelSize: 32
                            color: chartTap.pressed ? "white" : "black"
                        }
                        Text {
                            width: parent.width
                            text: [modelData.composer, modelData.style].filter(t => t).join(" · ")
                            elide: Text.ElideRight
                            font.pixelSize: 22
                            color: chartTap.pressed ? "white" : "#555"
                        }
                    }
                    MouseArea {
                        id: chartTap
                        anchors.fill: parent
                        onClicked: {
                            Qt.inputMethod.hide()
                            panel.openChart(panel.library.path, modelData.index)
                        }
                    }
                }
            }
        }

        Row {
            spacing: 12
            Chip { width: 72; text: "‹"; enabled: (panel.library.page || 0) > 0; onClicked: panel.search(panel.library.path, panel.library.query || "", panel.library.page - 1) }
            Text {
                height: 72
                verticalAlignment: Text.AlignVCenter
                text: ((panel.library.page || 0) + 1) + " / " + (panel.library.pages || 1)
                font.pixelSize: 26
            }
            Chip { width: 72; text: "›"; enabled: (panel.library.page || 0) < (panel.library.pages || 1) - 1; onClicked: panel.search(panel.library.path, panel.library.query || "", panel.library.page + 1) }
        }
    }
}
