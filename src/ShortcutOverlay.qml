import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: overlay
    anchors.fill: parent
    color: Qt.rgba(0, 0, 0, theme.light ? 0.45 : 0.72)
    z: 2000

    signal closeRequested()

    MouseArea {
        anchors.fill: parent
        onClicked: overlay.closeRequested()
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 760)
        height: Math.min(parent.height - 48, contentCol.implicitHeight + 44)
        radius: Math.max(10, theme.radius)
        color: theme.surfaceElevated
        border.width: 1
        border.color: theme.surfaceBorder

        MouseArea {
            anchors.fill: parent
            // Eat clicks inside the card so they don't dismiss the overlay.
        }

        ColumnLayout {
            id: contentCol
            anchors.fill: parent
            anchors.margins: 22
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: qsTr("Keyboard Shortcuts")
                    color: theme.foreground
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
                Button {
                    text: qsTr("Close")
                    flat: true
                    Material.roundedScale: Math.max(6, theme.radius)
                    onClicked: overlay.closeRequested()
                }
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 20
                rowSpacing: 8

                Repeater {
                    model: [
                        { key: "Space", desc: qsTr("New text card at pointer") },
                        { key: "G", desc: qsTr("New group (or wrap selection)") },
                        { key: "L", desc: qsTr("New link card") },
                        { key: "I", desc: qsTr("Insert file card") },
                        { key: "Tab / B", desc: qsTr("Branch connected card") },
                        { key: "Enter / E", desc: qsTr("Edit card or edge label") },
                        { key: "3x Click", desc: qsTr("Select group with contents") },
                        { key: "1 – 6 / 0", desc: qsTr("Set color / clear color") },
                        { key: "A", desc: qsTr("Cycle arrow style on selected edge") },
                        { key: "T", desc: qsTr("Tidy layout & edge anchors") },
                        { key: "Ctrl+Shift+T", desc: qsTr("Tidy canvas") },
                        { key: "Ctrl+Drag", desc: qsTr("Duplicate card by dragging") },
                        { key: "Ctrl+F", desc: qsTr("Search cards and jump to match") },
                        { key: "M", desc: qsTr("Toggle minimap") },
                        { key: "Arrows", desc: qsTr("Nudge 10px (Shift: 1px) or pan") },
                        { key: "Ctrl+[ / ]", desc: qsTr("Send back / bring forward") },
                        { key: "Ctrl+C / V", desc: qsTr("Copy / paste cards or text") },
                        { key: "Ctrl+D", desc: qsTr("Duplicate selection") },
                        { key: "Delete", desc: qsTr("Delete selection") },
                        { key: "Ctrl+Z / Shift+Z", desc: qsTr("Undo / Redo") },
                        { key: "F / Shift+F", desc: qsTr("Fit all cards / fit selection") },
                        { key: "+ / - / Ctrl+0", desc: qsTr("Zoom in / out / reset") },
                        { key: "Wheel", desc: qsTr("Zoom at cursor") },
                        { key: "Ctrl+Wheel", desc: qsTr("Pan (Shift: horizontal)") },
                        { key: "Ctrl+O / Ctrl+S", desc: qsTr("Open / Save canvas") },
                        { key: "? / Q", desc: qsTr("Toggle help / Quit") }
                    ]

                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 10

                        Rectangle {
                            Layout.preferredWidth: Math.max(54, keyText.implicitWidth + 12)
                            Layout.preferredHeight: 24
                            radius: Math.min(4, theme.radius)
                            color: theme.surface
                            border.width: 1
                            border.color: theme.surfaceBorder
                            Text {
                                id: keyText
                                anchors.centerIn: parent
                                text: modelData.key
                                color: theme.accent
                                font.pixelSize: 11
                                font.family: "monospace"
                                font.weight: Font.DemiBold
                            }
                        }

                        Text {
                            text: modelData.desc
                            color: theme.foreground
                            opacity: 0.88
                            font.pixelSize: 13
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }
            }
        }
    }
}
