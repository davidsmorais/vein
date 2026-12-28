import QtQuick
import qs.Ui

// The bar button. Clicking toggles the places panel; the panel launches
// the omavein binary (Quickshell.execDetached in Panel.qml).
BarWidget {
    id: root
    moduleName: "io.github.davidsmorais.omavein"
    readonly property var host: bar

    function open() {
        if (root.host && root.host.shell)
            root.host.shell.toggle(root.moduleName, "{}");
    }
    function togglePanel() { open() }
    function close() {}

    implicitWidth: button.implicitWidth
    implicitHeight: button.implicitHeight

    WidgetButton {
        id: button
        anchors.fill: parent
        bar: root.bar
        text: "🩸"
        horizontalMargin: 8.5
        tooltipText: "Omavein — file explorer"

        onPressed: function(code) {
            if (code === Qt.LeftButton)
                root.open();
        }
    }
}
