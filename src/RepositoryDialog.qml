import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Which repository to open: type to narrow the list down, or a path to go there.
Popup {
    id: dialog
    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property string typed: field.text.trim()
    readonly property bool isPath: typed.startsWith("/") || typed.startsWith("~")
    readonly property var matches: {
        const all = backend.repositories.list
        if (typed === "" || isPath)
            return all
        const words = typed.toLowerCase().split(/\s+/)
        // What the name has in it goes before what only the path does.
        const named = all.filter(r => words.every(w => r.name.toLowerCase().includes(w)))
        return named.concat(all.filter(r => !named.includes(r) && words.every(w => r.shown.toLowerCase().includes(w))))
    }

    function accept() {
        if (isPath)
            backend.openPath(typed)
        else if (list.currentIndex >= 0 && list.currentIndex < matches.length)
            backend.openPath(matches[list.currentIndex].path)
    }

    anchors.centerIn: Overlay.overlay
    width: Math.min(560, parent ? parent.width - 48 : 560)
    height: Math.min(540, parent ? parent.height - 48 : 540)
    modal: true
    focus: true
    padding: 20
    // Material dims a dark window with a light veil, which glares.
    Overlay.modal: Rectangle { color: Qt.alpha("black", theme.light ? 0.3 : 0.55) }
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }

    onAboutToShow: {
        field.text = ""
        list.currentIndex = 0
        backend.clearError()
        backend.repositories.search()
    }
    onOpened: field.forceActiveFocus()
    Connections {
        target: backend
        function onRepositoryChanged() { dialog.close() }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12
        LayoutMirroring.enabled: dialog.rightToLeft
        LayoutMirroring.childrenInherit: true

        TextField {
            id: field
            objectName: "repositoryField"
            Layout.fillWidth: true
            placeholderText: qsTr("Name, or a path")
            onTextChanged: { list.currentIndex = 0; backend.clearError() }
            onAccepted: dialog.accept()
            Keys.onUpPressed: list.decrementCurrentIndex()
            Keys.onDownPressed: list.incrementCurrentIndex()
        }
        PlainLabel {
            objectName: "repositoryError"
            Layout.fillWidth: true
            visible: backend.error !== ""
            text: backend.error
            wrapMode: Text.Wrap
            color: theme.colors.bright_red || theme.colors.red || theme.foreground
        }

        ListView {
            id: list
            objectName: "repositoryList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: dialog.matches
            opacity: dialog.isPath ? 0.4 : 1
            highlightMoveDuration: 0
            ScrollBar.vertical: ScrollBar {}

            delegate: Rectangle {
                id: entry
                required property var modelData
                required property int index
                objectName: "repository:" + modelData.name
                width: ListView.view.width
                height: 46
                radius: theme.radius
                color: ListView.isCurrentItem && !dialog.isPath ? Qt.alpha(theme.accent, 0.35)
                    : hover.hovered ? Qt.alpha(theme.foreground, 0.07) : "transparent"
                ColumnLayout {
                    anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 12 }
                    spacing: 1
                    PlainLabel { Layout.fillWidth: true; text: entry.modelData.name }
                    PlainLabel {
                        Layout.fillWidth: true
                        text: entry.modelData.shown
                        elide: Text.ElideMiddle
                        font.pixelSize: 11
                        opacity: 0.65
                    }
                }
                HoverHandler { id: hover }
                TapHandler { onTapped: backend.openPath(entry.modelData.path) }
            }

            PlainLabel {
                anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 24 }
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                opacity: 0.65
                text: backend.repositories.searching ? qsTr("Looking for repositories…")
                    : qsTr("No repository found. Type its path, or browse to it.")
            }
        }

        RowLayout {
            Layout.fillWidth: true
            ActionButton { text: qsTr("Browse…"); onClicked: backend.browse() }
            Item { Layout.fillWidth: true }
            ActionButton { text: qsTr("Cancel"); onClicked: dialog.close() }
            ActionButton { text: qsTr("Open"); highlighted: true; onClicked: dialog.accept() }
        }
    }
}
