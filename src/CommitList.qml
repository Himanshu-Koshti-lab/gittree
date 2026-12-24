import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Gittree

// The commits, newest first, with the graph down the side. A click selects one.
ListView {
    id: list
    required property var when // Writes a commit's time.
    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // Lanes get narrower when there are many, and at worst share the last place.
    readonly property real graphRoom: Math.max(120, width * 0.3)
    readonly property real laneWidth: Math.max(7, Math.min(16, graphRoom / Math.max(1, backend.commits.lanes)))
    readonly property real graphWidth: Math.min(graphRoom, laneWidth * backend.commits.lanes)
    readonly property int rowHeight: 32

    function step(by: int) {
        if (count === 0)
            return
        const at = backend.commits.rowOf(backend.selected)
        goTo(at < 0 ? firstShown() : Math.max(0, Math.min(count - 1, at + by)))
    }
    function goTo(row: int) {
        if (row < 0 || row >= count)
            return
        backend.select(backend.commits.hashAt(row))
        positionViewAtIndex(row, ListView.Contain)
    }
    function firstShown(): int {
        return Math.max(0, Math.min(count - 1, Math.ceil((contentY - originY) / rowHeight)))
    }
    readonly property int perPage: Math.max(1, Math.floor(height / rowHeight) - 1)

    clip: true
    boundsBehavior: Flickable.StopAtBounds
    reuseItems: true
    model: backend.commits
    currentIndex: -1
    ScrollBar.vertical: ScrollBar { id: bar }

    // New commits arrive on top. Someone reading further down stays where they are.
    property string keep: ""
    property string keptBranch: ""
    Connections {
        target: backend
        function onAboutToLoad() {
            const reading = list.contentY - list.originY > 1 && list.keptBranch === backend.shown
            list.keep = reading ? backend.commits.hashAt(list.firstShown()) : ""
        }
        function onLoaded() {
            const row = list.keep === "" ? -1 : backend.commits.rowOf(list.keep)
            list.keptBranch = backend.shown
            list.forceLayout()
            if (row >= 0)
                list.positionViewAtIndex(row, ListView.Beginning)
            else
                list.positionViewAtBeginning()
        }
    }

    delegate: Rectangle {
        id: row
        required property int index
        required property string hash
        required property string subject
        required property string author
        required property double time
        required property var refs
        readonly property bool selected: hash === backend.selected
        objectName: "commit:" + hash
        width: ListView.view.width
        height: list.rowHeight
        // Opaque, so the graph's dots can be cut out against it.
        color: selected ? Qt.tint(theme.background, Qt.alpha(theme.accent, 0.35))
                        : hover.hovered ? Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.06)) : theme.background

        RowLayout {
            anchors { fill: parent; leftMargin: 10; rightMargin: 16 }
            spacing: 8

            GraphCell {
                Layout.preferredWidth: list.graphWidth
                Layout.fillHeight: true
                commits: backend.commits
                row: row.index
                laneWidth: list.laneWidth
                colors: laneColors.colors
                background: row.color
                mirrored: list.rightToLeft
            }
            // A commit can have a dozen tags; the first few say enough.
            Repeater {
                model: row.refs.slice(0, list.width > 700 ? 3 : 1)
                delegate: RefTag {
                    required property var modelData
                    label: modelData
                    widest: list.width > 700 ? 180 : 110
                }
            }
            PlainLabel {
                readonly property int hidden: row.refs.length - (list.width > 700 ? 3 : 1)
                visible: hidden > 0
                text: "+" + hidden
                font.pixelSize: 11
                opacity: 0.65
            }
            PlainLabel {
                Layout.fillWidth: true
                text: row.subject
            }
            PlainLabel {
                Layout.preferredWidth: 130
                visible: list.width > 620 // Beside an open commit, which names its author too.
                text: row.author
                opacity: 0.65
            }
            PlainLabel {
                Layout.preferredWidth: 78
                text: list.when(row.time)
                horizontalAlignment: Text.AlignRight
                opacity: 0.65
            }
        }
        HoverHandler { id: hover }
        TapHandler { onTapped: backend.select(row.hash) }
    }

    footer: Item {
        width: ListView.view ? ListView.view.width : 0
        height: backend.more ? 58 : 8
        ActionButton {
            objectName: "older"
            anchors.centerIn: parent
            visible: backend.more
            text: qsTr("Show older commits")
            onClicked: backend.showMore()
        }
    }
}
