import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1240
    height: 780
    minimumWidth: 640
    minimumHeight: 460
    visible: true
    title: backend.open ? backend.name + " - Gittree" : "Gittree"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // Too narrow for three columns: the selected commit goes below the others.
    readonly property bool narrow: width < 980
    // The dialog's field takes every letter while it is open.
    readonly property bool typing: chooser.visible

    // Both read translator.language, so they are written anew when it changes.
    function when(time: double): string {
        const language = translator.language
        const date = new Date(time)
        return date.toDateString() === new Date().toDateString()
            ? date.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
            : date.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }
    function fullTime(time: double): string {
        const language = translator.language
        const date = new Date(time)
        // The long form of the time spells out the time zone.
        return date.toLocaleDateString(Qt.locale(), Locale.LongFormat) + " · "
            + date.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
    }

    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "O"; enabled: !win.typing; onActivated: chooser.open() }
    Shortcut { sequence: "C"; enabled: !win.typing; onActivated: backend.copyId() }
    Shortcut { sequences: [StandardKey.Copy]; enabled: !win.typing; onActivated: backend.copyId() }
    Shortcut { sequence: "A"; enabled: !win.typing; onActivated: backend.show("") }
    Shortcut { sequence: "Shift+Up"; enabled: !win.typing; onActivated: backend.showNext(-1) }
    Shortcut { sequence: "Shift+Down"; enabled: !win.typing; onActivated: backend.showNext(1) }
    Shortcut { sequence: "Up"; enabled: !win.typing; onActivated: commits.step(-1) }
    Shortcut { sequence: "Down"; enabled: !win.typing; onActivated: commits.step(1) }
    Shortcut { sequence: "PgUp"; enabled: !win.typing; onActivated: commits.step(-commits.perPage) }
    Shortcut { sequence: "PgDown"; enabled: !win.typing; onActivated: commits.step(commits.perPage) }
    Shortcut { sequence: "Home"; enabled: !win.typing; onActivated: commits.goTo(0) }
    Shortcut { sequence: "End"; enabled: !win.typing; onActivated: commits.goTo(commits.count - 1) }
    Shortcut { sequence: "Escape"; enabled: !win.typing; onActivated: backend.select("") }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    RowLayout {
        anchors.fill: parent
        spacing: 0
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        BranchList {
            Layout.preferredWidth: win.narrow ? 200 : 250
            Layout.fillHeight: true
            onChooseRepository: chooser.open()
        }
        Rectangle {
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            color: Qt.alpha(theme.foreground, 0.12)
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: win.narrow ? 1 : 3
            rowSpacing: 0
            columnSpacing: 0

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                CommitList {
                    id: commits
                    objectName: "commits"
                    anchors.fill: parent
                    visible: backend.open
                    when: win.when
                }

                // Never a blank pane: what is going on, or what to do.
                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(420, parent.width - 48)
                    visible: commits.count === 0
                    spacing: 16
                    PlainLabel {
                        objectName: "emptyMessage"
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        font.pixelSize: 16
                        text: backend.error !== "" ? backend.error
                            : !backend.open ? qsTr("Open a repository to see its commits")
                            : backend.loading ? qsTr("Reading the commits…")
                            : qsTr("No commits yet")
                    }
                    ActionButton {
                        Layout.alignment: Qt.AlignHCenter
                        visible: !backend.open
                        highlighted: true
                        text: qsTr("Open repository")
                        onClicked: chooser.open()
                    }
                }

                // Something went wrong with commits on screen.
                Rectangle {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12 }
                    height: problem.implicitHeight + 20
                    visible: backend.error !== "" && commits.count > 0 && !chooser.visible
                    color: theme.background
                    border.color: theme.colors.red || theme.foreground
                    radius: theme.radius
                    PlainLabel {
                        id: problem
                        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 12 }
                        wrapMode: Text.Wrap
                        text: backend.error
                    }
                    TapHandler { onTapped: backend.clearError() }
                }
            }
            Rectangle {
                Layout.preferredWidth: win.narrow ? -1 : 1
                Layout.preferredHeight: win.narrow ? 1 : -1
                Layout.fillWidth: win.narrow
                Layout.fillHeight: !win.narrow
                visible: details.visible
                color: Qt.alpha(theme.foreground, 0.12)
            }
            DetailsPanel {
                id: details
                objectName: "details"
                Layout.preferredWidth: win.narrow ? -1 : 400
                Layout.preferredHeight: win.narrow ? win.height * 0.45 : -1
                Layout.fillWidth: win.narrow
                Layout.fillHeight: !win.narrow
                visible: backend.selected !== ""
                fullTime: win.fullTime
                onGoTo: hash => commits.goTo(backend.commits.rowOf(hash))
            }
        }
    }

    RepositoryDialog {
        id: chooser
        objectName: "chooser"
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        // Material dims a dark window with a light veil, which glares.
        Overlay.modal: Rectangle { color: Qt.alpha("black", theme.light ? 0.3 : 0.55) }
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "↑ ↓", action: qsTr("Previous or next commit") },
                    { keys: "PgUp PgDn", action: qsTr("A page up or down") },
                    { keys: "Home End", action: qsTr("First or last commit") },
                    { keys: "C", action: qsTr("Copy the commit ID") },
                    { keys: "Esc", action: qsTr("Close the commit") },
                    { keys: "Shift+↑ ↓", action: qsTr("Previous or next branch") },
                    { keys: "A", action: qsTr("Show all branches") },
                    { keys: "O", action: qsTr("Open another repository") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    PlainLabel {
                        Layout.preferredWidth: 90
                        text: modelData.keys
                        font.bold: true
                    }
                    PlainLabel { text: modelData.action }
                }
            }
        }
    }
}
