import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The open repository, and which of its branches to show.
Rectangle {
    id: panel
    signal chooseRepository()

    color: Qt.alpha(theme.foreground, 0.03)

    // Every line of the list: all branches, then each kind under a heading.
    readonly property var entries: {
        const lines = [{ full: "", name: qsTr("All branches"), kind: "all", current: false }]
        let kind = ""
        for (const branch of backend.branches) {
            if (branch.kind !== kind) {
                kind = branch.kind
                lines.push({ full: "", name: kind === "remote" ? qsTr("On remotes") : qsTr("Branches"),
                             kind: "heading", current: false })
            }
            lines.push(branch)
        }
        return lines
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // The repository; opens the list of them.
        Rectangle {
            objectName: "repository"
            Layout.fillWidth: true
            Layout.preferredHeight: 60
            color: repositoryHover.hovered ? Qt.alpha(theme.foreground, 0.07) : "transparent"

            RowLayout {
                anchors { fill: parent; leftMargin: 16; rightMargin: 14 }
                spacing: 8
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    PlainLabel {
                        objectName: "repositoryName"
                        Layout.fillWidth: true
                        text: backend.open ? backend.name : qsTr("Open repository")
                        font.pixelSize: 16
                        font.bold: true
                    }
                    PlainLabel {
                        Layout.fillWidth: true
                        visible: backend.open
                        text: backend.shownPath
                        elide: Text.ElideLeft
                        font.pixelSize: 11
                        opacity: 0.65
                    }
                }
                PlainLabel {
                    text: "▾"
                    opacity: 0.65
                }
            }
            HoverHandler { id: repositoryHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: panel.chooseRepository() }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Qt.alpha(theme.foreground, 0.12)
        }

        ListView {
            id: list
            objectName: "branchList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: backend.open
            clip: true
            topMargin: 8
            bottomMargin: 8
            boundsBehavior: Flickable.StopAtBounds
            model: panel.entries
            ScrollBar.vertical: ScrollBar {}

            // Follows the keys that go to the next branch.
            readonly property int shownAt: panel.entries.findIndex(e => e.kind !== "heading" && e.full === backend.shown)
            onShownAtChanged: if (shownAt >= 0) positionViewAtIndex(shownAt, ListView.Contain)

            delegate: Item {
                id: entry
                required property var modelData
                readonly property bool heading: modelData.kind === "heading"
                readonly property bool shown: !heading && modelData.full === backend.shown
                objectName: heading ? "" : "branch:" + modelData.full
                width: ListView.view.width
                height: heading ? 34 : 30

                Rectangle {
                    anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
                    visible: !entry.heading
                    radius: theme.radius
                    color: entry.shown ? Qt.alpha(theme.accent, 0.35)
                                       : hover.hovered ? Qt.alpha(theme.foreground, 0.07) : "transparent"
                }
                PlainLabel {
                    anchors {
                        fill: parent
                        leftMargin: 16
                        rightMargin: check.visible ? 34 : 16
                        topMargin: entry.heading ? 8 : 0
                    }
                    verticalAlignment: Text.AlignVCenter
                    text: entry.modelData.name
                    // The ends of long names tell them apart.
                    elide: Text.ElideMiddle
                    font.pixelSize: entry.heading ? 11 : 13
                    font.bold: entry.heading || entry.modelData.current
                    opacity: entry.heading ? 0.65 : 1
                }
                PlainLabel {
                    id: check
                    visible: entry.modelData.current
                    anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                    text: "✓"
                }
                HoverHandler { id: hover; enabled: !entry.heading }
                TapHandler { enabled: !entry.heading; onTapped: backend.show(entry.modelData.full) }
                ToolTip.visible: hover.hovered && entry.modelData.name.length > 28
                ToolTip.delay: 600
                ToolTip.text: entry.modelData.name
            }
        }
        Item { Layout.fillHeight: true; visible: !backend.open }
    }
}
