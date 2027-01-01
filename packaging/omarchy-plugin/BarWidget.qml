import QtQuick
import QtQuick.Layouts
import Quickshell
import qs.Commons
import qs.Ui

// The Omavein bar widget and its popup of places, in the first-party pattern.
// It is a Panel base (open/close lifecycle and IPC) with a button that shows or
// hides a PopupCard attached to the bar. Each place starts the omavein binary.
// Because the binary sends folders to its open window, each selection only adds a tab
// there.
Panel {
    id: root
    moduleName: "io.github.davidsmorais.omavein"
    ipcTarget: "io.github.davidsmorais.omavein"

    readonly property string home: Quickshell.env("HOME") || ""
    readonly property color foreground: bar ? bar.foreground : Color.foreground

    // The XDG user folders. If they are not set, the usual names below $HOME.
    function xdgDir(envName, fallback) {
        var v = Quickshell.env(envName);
        if (v) return v;
        return root.home ? root.home + "/" + fallback : "/" + fallback;
    }
    readonly property var places: [
        { name: "Home", path: root.home },
        { name: "Desktop", path: root.xdgDir("XDG_DESKTOP_DIR", "Desktop") },
        { name: "Downloads", path: root.xdgDir("XDG_DOWNLOADS_DIR", "Downloads") },
        { name: "Documents", path: root.xdgDir("XDG_DOCUMENTS_DIR", "Documents") },
        { name: "Pictures", path: root.xdgDir("XDG_PICTURES_DIR", "Pictures") },
        { name: "Music", path: root.xdgDir("XDG_MUSIC_DIR", "Music") },
        { name: "Videos", path: root.xdgDir("XDG_VIDEOS_DIR", "Videos") },
        { name: "Root", path: "/" }
    ]

    function openPlace(path) {
        if (!path) return;
        Quickshell.execDetached(["omavein", path]);
        root.close();
    }

    implicitWidth: button.implicitWidth
    implicitHeight: button.implicitHeight

    WidgetButton {
        id: button
        anchors.fill: parent
        bar: root.bar
        text: "🩸"
        horizontalMargin: 8.5
        tooltipText: "Omavein: file explorer"

        onPressed: function(code) {
            if (code === Qt.LeftButton)
                root.toggle();
        }
    }

    PopupCard {
        id: card
        anchorItem: button
        owner: root
        bar: root.bar
        open: root.opened
        contentWidth: card.fittedContentWidth(Style.space(300))
        contentHeight: card.fittedContentHeight(menuColumn.implicitHeight)

        ColumnLayout {
            id: menuColumn
            anchors.fill: parent
            spacing: Style.space(4)

            Text {
                text: "🩸 Omavein"
                color: Color.accent
                font.family: Style.font.family
                font.pixelSize: Style.font.body
                font.bold: true
            }

            Text {
                text: "Open a folder in the file explorer"
                color: Color.muted
                font.family: Style.font.family
                font.pixelSize: Style.font.caption
                Layout.bottomMargin: Style.space(6)
            }

            Repeater {
                model: root.places

                delegate: Item {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: Style.space(32)

                    Rectangle {
                        anchors.fill: parent
                        radius: Style.space(6)
                        color: Qt.rgba(Color.muted.r, Color.muted.g, Color.muted.b, rowMouse.containsMouse ? 0.22 : 0.0)
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: Style.space(8)
                        anchors.rightMargin: Style.space(8)
                        Text {
                            text: modelData.name || ""
                            color: root.foreground
                            font.family: Style.font.family
                            font.pixelSize: Style.font.body
                            font.bold: true
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: modelData.path || ""
                            color: Color.muted
                            font.family: Style.font.family
                            font.pixelSize: Style.font.caption
                            elide: Text.ElideLeft
                            Layout.maximumWidth: Style.space(180)
                        }
                    }
                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.openPlace(modelData.path)
                    }
                }
            }

            Text {
                text: "Tip: `omavein .` in a terminal opens the current directory."
                color: Color.muted
                font.family: Style.font.family
                font.pixelSize: Style.font.caption
                wrapMode: Text.Wrap
                Layout.fillWidth: true
                Layout.topMargin: Style.space(6)
            }
        }
    }
}
