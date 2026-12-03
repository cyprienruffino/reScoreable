// iReal Pro charts from the web, on the tablet: iReal Pro's main playlists
// (the Jazz 1460…), or the links on any page, such as a forum thread.
import QtQuick

Rectangle {
    id: panel
    color: "white"
    visible: false

    signal fetch(string url)
    signal add(int index)

    // From the backend: {url, error, playlists: [{index, name, count, added}]}
    property var page: ({ playlists: [] })
    property bool fetching: false

    function show(message) {
        page = message
        fetching = false
    }

    function get(url) {
        Qt.inputMethod.hide()
        fetching = true
        page = { playlists: [] }
        fetch(url)
    }

    // Not on the top edge, where a swipe down opens AppLoad's menu
    MouseArea { anchors { fill: parent; topMargin: 12 } }

    Column {
        anchors { fill: parent; margins: 40 }
        spacing: 18

        Item {
            width: parent.width
            height: 80
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "iReal Pro charts"
                font.pixelSize: 48
                font.bold: true
            }
            Chip {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: "Close"
                onClicked: {
                    Qt.inputMethod.hide()
                    panel.visible = false
                }
            }
        }

        Text {
            width: parent.width
            text: "Over Wi-Fi. A playlist becomes a library at the top of the score list; a chart alone, a score."
            wrapMode: Text.Wrap
            font.pixelSize: 24
            color: "#555"
        }

        Chip {
            text: "iReal Pro's main playlists"
            enabled: !panel.fetching
            onClicked: panel.get("")
        }

        // Any page with irealb:// links, such as a forum thread
        Row {
            width: parent.width
            spacing: 12
            Rectangle {
                width: parent.width - getChip.width - 12
                height: 72
                border.width: 2
                radius: 8
                TextInput {
                    id: address
                    anchors { fill: parent; leftMargin: 16; rightMargin: 16 }
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: 26
                    clip: true
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
                    onAccepted: panel.get(text)
                }
                Text {
                    anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                    visible: !address.text && !address.activeFocus
                    text: "Or a page's address: forums.irealpro.com/…"
                    font.pixelSize: 24
                    color: "#888"
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        address.forceActiveFocus()
                        Qt.inputMethod.show()
                    }
                }
            }
            Chip {
                id: getChip
                text: "Get"
                enabled: !!address.text && !panel.fetching
                onClicked: panel.get(address.text)
            }
        }

        Text {
            width: parent.width
            visible: panel.fetching || !!panel.page.error
            text: panel.fetching ? "Getting the page…" : (panel.page.error || "")
            wrapMode: Text.Wrap
            font.pixelSize: 26
        }

        // What the page has, biggest first; scrolls
        ListView {
            id: list
            width: parent.width
            height: panel.height - y - 80
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: (panel.page.playlists || []).slice().sort((a, b) => b.count - a.count)
            delegate: Rectangle {
                    required property var modelData
                    width: list.width
                    height: 92
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: "black" }
                    Column {
                        anchors { left: parent.left; leftMargin: 8; right: addChip.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        Text { width: parent.width; text: modelData.name; elide: Text.ElideRight; font.pixelSize: 32 }
                        Text {
                            text: modelData.count + (modelData.count === 1 ? " chart" : " charts")
                            font.pixelSize: 22
                            color: "#555"
                        }
                    }
                    Chip {
                        id: addChip
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        text: modelData.added ? "Added" : "Add"
                        enabled: !modelData.added
                        onClicked: panel.add(modelData.index)
                    }
                }
        }
    }
}
