import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Quickshell
import qs.Commons
import qs.Ui

// The places panel. Each row opens that folder in Omavein; because the
// binary hands folders to its running window, repeated rows just add tabs.
Item {
    id: root
    property var bar: null
    property var shell: null
    property var manifest: null
    property bool opened: false
    property bool closingFromHost: false
    readonly property string pluginId: "io.github.davidsmorais.omavein"
    readonly property string home: Quickshell.env("HOME") || ""
    readonly property color fg: bar ? bar.foreground : Color.foreground
    readonly property color bg: bar ? bar.background : Color.background

    // XDG user folders, falling back to the usual names under $HOME.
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

    function open(payloadJson) {
        closingFromHost = false
        opened = true
    }
    function close() {
        closingFromHost = true
        opened = false
        closingFromHost = false
    }
    function requestClose() {
        if (root.shell && typeof root.shell.hide === "function")
            root.shell.hide(root.pluginId)
        else
            root.opened = false
    }
    function openPlace(path) {
        if (!path) return
        Quickshell.execDetached(["omavein", path])
        root.requestClose()
    }

    FloatingWindow {
        id: window
        title: "Omavein"
        color: root.bg
        implicitWidth: 380
        implicitHeight: 430
        minimumSize: Qt.size(320, 360)
        maximumSize: Qt.size(380, 430)
        visible: root.opened

        onVisibleChanged: {
            if (!visible && root.opened && !root.closingFromHost)
                root.opened = false
        }

        FocusScope {
            anchors.fill: parent
            focus: true
            Keys.onEscapePressed: root.requestClose()

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Style.space(16)
                spacing: Style.space(10)

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: "🩸 Omavein"
                        color: root.fg
                        font.family: Style.font.family
                        font.pixelSize: Style.font.title
                        font.bold: true
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        text: "×"
                        onClicked: root.requestClose()
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: "Open a folder in the file explorer"
                    color: Color.muted
                    font.family: Style.font.family
                    font.pixelSize: Style.font.caption
                }

                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: root.places
                    ScrollBar.vertical: ScrollBar {}

                    delegate: Item {
                        required property var modelData
                        width: ListView.view.width
                        height: 36
                        Rectangle {
                            anchors.fill: parent
                            radius: 6
                            color: rowMouse.containsMouse ? Color.muted : "transparent"
                            opacity: rowMouse.containsMouse ? 0.35 : 1.0
                        }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            Text {
                                text: modelData.name || ""
                                color: root.fg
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
                                Layout.maximumWidth: 220
                            }
                        }
                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.openPlace(parent.modelData.path)
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: "Tip: `omavein .` in a terminal opens the current directory."
                    color: Color.muted
                    font.family: Style.font.family
                    font.pixelSize: Style.font.caption
                    wrapMode: Text.Wrap
                }
            }
        }
    }
}
