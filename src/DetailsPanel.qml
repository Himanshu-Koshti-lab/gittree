import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The selected commit: its id first, then who, when, why and what changed.
Rectangle {
    id: panel
    required property var fullTime // Writes a time out in full.
    signal goTo(string hash)

    readonly property var commit: backend.details
    // Small text on a dark background needs the bright ones.
    readonly property color added: (!theme.light && theme.colors.bright_green) || theme.colors.green || theme.foreground
    readonly property color removed: (!theme.light && theme.colors.bright_red) || theme.colors.red || theme.foreground

    color: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.03))

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Stays put while the rest scrolls.
        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 20
            Layout.bottomMargin: 16
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                PlainLabel {
                    Layout.fillWidth: true
                    text: qsTr("Commit ID")
                    font.pixelSize: 11
                    font.bold: true
                    opacity: 0.65
                }
                ToolButton {
                    id: closeButton
                    objectName: "close"
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    focusPolicy: Qt.NoFocus
                    padding: 0
                    Accessible.name: qsTr("Close")
                    background: Rectangle {
                        radius: Math.min(4, theme.radius)
                        color: Qt.alpha(theme.foreground, closeButton.hovered ? 0.12 : 0)
                    }
                    contentItem: PlainLabel {
                        text: "✕"
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    onClicked: backend.select("")
                }
            }
            PlainLabel {
                objectName: "commitId"
                Layout.fillWidth: true
                text: panel.commit.hash || ""
                font.family: "monospace"
                font.pixelSize: 15
                font.bold: true
                elide: Text.ElideNone
                wrapMode: Text.WrapAnywhere
            }
            ActionButton {
                objectName: "copy"
                highlighted: true
                text: copiedTimer.running ? qsTr("Copied") : qsTr("Copy ID")
                onClicked: backend.copyId()
                Timer { id: copiedTimer; interval: 1500 }
                Connections {
                    target: backend
                    function onCopied() { copiedTimer.restart() }
                    function onSelectedChanged() { copiedTimer.stop() }
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Qt.alpha(theme.foreground, 0.12)
        }

        ListView {
            id: files
            objectName: "files"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: panel.commit.files || []
            ScrollBar.vertical: ScrollBar {}
            // A header that grows does so upwards, out of view, as it does when
            // the whole message arrives. At the top, the list stays at the top;
            // someone further down keeps their place.
            property real began: 0
            onOriginYChanged: {
                if (Math.abs(contentY - began) < 1)
                    contentY = originY
                began = originY
            }
            property string begun: ""
            Connections {
                target: backend
                function onDetailsChanged() {
                    if (files.begun === backend.selected)
                        return
                    files.begun = backend.selected
                    files.positionViewAtBeginning()
                }
            }

            header: Item {
                width: ListView.view ? ListView.view.width : 0
                height: about.implicitHeight + 32

                ColumnLayout {
                    id: about
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 20; topMargin: 16 }
                    spacing: 12

                    PlainLabel {
                        objectName: "message"
                        Layout.fillWidth: true
                        // The subject is known at once; the rest is read when the selection settles.
                        text: panel.commit.message || panel.commit.subject || ""
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                    }
                    Flow {
                        Layout.fillWidth: true
                        visible: (panel.commit.refs || []).length > 0
                        spacing: 6
                        Repeater {
                            model: panel.commit.refs || []
                            delegate: RefTag {
                                required property var modelData
                                label: modelData
                                widest: about.width
                            }
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        PlainLabel {
                            Layout.fillWidth: true
                            text: panel.commit.author || ""
                            font.bold: true
                        }
                        PlainLabel {
                            Layout.fillWidth: true
                            text: panel.commit.email || ""
                            font.pixelSize: 12
                            opacity: 0.65
                        }
                        PlainLabel {
                            Layout.fillWidth: true
                            text: panel.commit.time !== undefined ? panel.fullTime(panel.commit.time) : ""
                            font.pixelSize: 12
                            opacity: 0.65
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: (panel.commit.parents || []).length > 0
                        spacing: 2
                        PlainLabel {
                            Layout.fillWidth: true
                            text: qsTr("%Ln parents", "", (panel.commit.parents || []).length)
                            font.pixelSize: 11
                            font.bold: true
                            opacity: 0.65
                        }
                        Repeater {
                            model: panel.commit.parents || []
                            delegate: Rectangle {
                                id: parentRow
                                required property var modelData
                                objectName: "parent:" + modelData.hash
                                Layout.fillWidth: true
                                Layout.preferredHeight: 28
                                Layout.leftMargin: -8
                                Layout.rightMargin: -8
                                radius: theme.radius
                                color: parentHover.hovered ? Qt.alpha(theme.foreground, 0.08) : "transparent"
                                RowLayout {
                                    anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
                                    spacing: 10
                                    PlainLabel {
                                        text: parentRow.modelData.hash.slice(0, 8)
                                        font.family: "monospace"
                                    }
                                    PlainLabel {
                                        Layout.fillWidth: true
                                        text: parentRow.modelData.subject
                                        opacity: 0.65
                                    }
                                }
                                HoverHandler {
                                    id: parentHover
                                    enabled: parentRow.modelData.known
                                    cursorShape: Qt.PointingHandCursor
                                }
                                TapHandler {
                                    enabled: parentRow.modelData.known
                                    onTapped: panel.goTo(parentRow.modelData.hash)
                                }
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: panel.commit.ready === true
                        spacing: 10
                        PlainLabel {
                            objectName: "fileCount"
                            Layout.fillWidth: true
                            text: qsTr("%Ln files changed", "", panel.commit.fileCount || 0)
                            font.pixelSize: 11
                            font.bold: true
                            opacity: 0.65
                        }
                        PlainLabel {
                            visible: (panel.commit.fileCount || 0) > 0
                            text: "+" + (panel.commit.added || 0).toLocaleString(Qt.locale(), 'f', 0)
                            color: panel.added
                            font.bold: true
                        }
                        PlainLabel {
                            visible: (panel.commit.fileCount || 0) > 0
                            text: "−" + (panel.commit.removed || 0).toLocaleString(Qt.locale(), 'f', 0)
                            color: panel.removed
                            font.bold: true
                        }
                    }
                }
            }

            delegate: Item {
                id: file
                required property var modelData
                width: ListView.view.width
                height: 26
                RowLayout {
                    anchors { fill: parent; leftMargin: 20; rightMargin: 20 }
                    spacing: 10
                    PlainLabel {
                        Layout.fillWidth: true
                        // The file's own name is at the end.
                        elide: Text.ElideLeft
                        text: file.modelData.path
                        font.pixelSize: 12
                    }
                    PlainLabel {
                        visible: file.modelData.binary
                        text: qsTr("binary")
                        font.pixelSize: 12
                        opacity: 0.65
                    }
                    PlainLabel {
                        visible: file.modelData.added > 0
                        text: "+" + file.modelData.added
                        font.pixelSize: 12
                        color: panel.added
                    }
                    PlainLabel {
                        visible: file.modelData.removed > 0
                        text: "−" + file.modelData.removed
                        font.pixelSize: 12
                        color: panel.removed
                    }
                }
                HoverHandler { id: fileHover }
                ToolTip.visible: fileHover.hovered && (file.modelData.path.length > 40 || file.modelData.from !== "")
                ToolTip.delay: 600
                ToolTip.text: file.modelData.from !== "" ? file.modelData.from + " → " + file.modelData.path
                                                         : file.modelData.path
            }

            footer: Item {
                readonly property int hidden: (panel.commit.fileCount || 0) - (panel.commit.files || []).length
                width: ListView.view ? ListView.view.width : 0
                height: hidden > 0 ? 40 : 16
                PlainLabel {
                    anchors { fill: parent; leftMargin: 20; rightMargin: 20 }
                    visible: parent.hidden > 0
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("and %Ln more", "", parent.hidden)
                    font.pixelSize: 12
                    opacity: 0.65
                }
            }
        }
    }
}
