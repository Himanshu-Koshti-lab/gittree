import QtQuick

// The name of a branch or tag, on the commit it points at. The checked out
// branch is filled; one on a remote is outlined only, and a tag is in another color.
Rectangle {
    id: tag
    required property var label // { name, kind, current }
    property real widest: 180
    readonly property color tint: label.kind === "tag" ? (theme.colors.yellow || theme.foreground) : theme.accent

    implicitWidth: Math.min(widest, name.implicitWidth + 14)
    implicitHeight: 20
    radius: Math.min(4, theme.radius)
    color: label.current ? theme.accent : label.kind === "remote" ? "transparent" : Qt.alpha(tint, 0.22)
    border.color: label.current ? "transparent" : Qt.alpha(tint, 0.75)

    PlainLabel {
        id: name
        anchors { fill: parent; leftMargin: 7; rightMargin: 7 }
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignHCenter
        text: tag.label.name
        elide: Text.ElideMiddle
        font.pixelSize: 11
        font.bold: tag.label.current
        color: tag.label.current ? theme.accentForeground : theme.foreground
    }
}
