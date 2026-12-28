import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: searchRoot
    objectName: "searchOverlay"

    property string query: ""
    property var results: []
    property int currentIndex: 0

    signal closeRequested()
    signal nodePicked(string nodeId)
    signal nodePreviewed(string nodeId)

    function refresh(previewFirst) {
        results = backend.searchNodes(query)
        currentIndex = results.length > 0 ? 0 : -1
        if (previewFirst && query.trim() !== "" && results.length > 0)
            nodePreviewed(results[0].id)
    }

    function stepNext() {
        if (results.length === 0)
            return
        currentIndex = (currentIndex + 1) % results.length
        resultList.positionViewAtIndex(currentIndex, ListView.Contain)
        nodePreviewed(results[currentIndex].id)
    }

    function stepPrev() {
        if (results.length === 0)
            return
        currentIndex = (currentIndex - 1 + results.length) % results.length
        resultList.positionViewAtIndex(currentIndex, ListView.Contain)
        nodePreviewed(results[currentIndex].id)
    }

    function activateCurrent() {
        if (currentIndex >= 0 && currentIndex < results.length) {
            nodePicked(results[currentIndex].id)
            closeRequested()
        }
    }

    width: Math.min(parent ? parent.width - 32 : 420, 420)
    height: col.implicitHeight + 16
    radius: Math.max(10, theme.radius)
    color: theme.surfaceElevated
    border.width: 1
    border.color: theme.accent
    z: 1800

    Shortcut {
        sequences: ["F3", "Ctrl+G"]
        context: Qt.ApplicationShortcut
        enabled: searchRoot.visible
        onActivated: searchRoot.stepNext()
    }
    Shortcut {
        sequences: ["Shift+F3", "Ctrl+Shift+G"]
        context: Qt.ApplicationShortcut
        enabled: searchRoot.visible
        onActivated: searchRoot.stepPrev()
    }

    onVisibleChanged: {
        if (visible) {
            query = ""
            searchInput.text = ""
            refresh(false)
            searchInput.forceActiveFocus()
        }
    }

    ColumnLayout {
        id: col
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                text: "⌕"
                color: theme.mutedForeground
                font.pixelSize: 15
                Layout.leftMargin: 6
            }

            TextField {
                id: searchInput
                objectName: "searchInput"
                Layout.fillWidth: true
                placeholderText: qsTr("Search cards, groups, links, files…")
                font.pixelSize: 13
                selectionColor: theme.selectionBackground
                selectedTextColor: theme.selectionForeground
                palette.highlight: theme.selectionBackground
                palette.highlightedText: theme.selectionForeground
                background: null
                onTextChanged: {
                    searchRoot.query = text
                    searchRoot.refresh(text.trim() !== "")
                }
                Keys.onDownPressed: searchRoot.stepNext()
                Keys.onUpPressed: searchRoot.stepPrev()
                Keys.onReturnPressed: searchRoot.activateCurrent()
                Keys.onEnterPressed: searchRoot.activateCurrent()
                Keys.onEscapePressed: searchRoot.closeRequested()
            }

            Text {
                readonly property string lang: translator.language
                text: (searchRoot.results.length > 0 && searchRoot.query.trim() !== "")
                      ? (searchRoot.currentIndex + 1) + " / " + searchRoot.results.length
                      : qsTr("%n matches", "", searchRoot.results.length)
                color: theme.mutedForeground
                font.pixelSize: 11
            }

            ToolButton {
                implicitWidth: 24
                implicitHeight: 24
                padding: 0
                enabled: searchRoot.results.length > 0
                opacity: enabled ? 1.0 : 0.35
                Material.roundedScale: Math.max(4, theme.radius)
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Previous match (Shift+F3)")
                contentItem: Text {
                    text: "◀"
                    color: theme.foreground
                    font.pixelSize: 10
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                onClicked: {
                    searchRoot.stepPrev()
                    searchInput.forceActiveFocus()
                }
            }

            ToolButton {
                implicitWidth: 24
                implicitHeight: 24
                padding: 0
                enabled: searchRoot.results.length > 0
                opacity: enabled ? 1.0 : 0.35
                Material.roundedScale: Math.max(4, theme.radius)
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Next match (F3)")
                contentItem: Text {
                    text: "▶"
                    color: theme.foreground
                    font.pixelSize: 10
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                onClicked: {
                    searchRoot.stepNext()
                    searchInput.forceActiveFocus()
                }
            }
        }

        Rectangle {
            visible: searchRoot.results.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: theme.surfaceBorder
        }

        ListView {
            id: resultList
            visible: searchRoot.results.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(7, searchRoot.results.length) * 40
            clip: true
            model: searchRoot.results
            currentIndex: searchRoot.currentIndex

            delegate: Rectangle {
                required property var modelData
                required property int index
                width: resultList.width
                height: 40
                radius: Math.min(6, Math.max(4, theme.radius))
                color: index === searchRoot.currentIndex
                       ? Qt.rgba(Qt.color(theme.accent).r, Qt.color(theme.accent).g, Qt.color(theme.accent).b, 0.16)
                       : (rowHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.06) : "transparent")

                HoverHandler { id: rowHover }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 8

                    Rectangle {
                        Layout.preferredWidth: 8
                        Layout.preferredHeight: 8
                        radius: 4
                        color: modelData.resolvedColor !== "" ? modelData.resolvedColor : theme.mutedForeground
                    }

                    Text {
                        text: modelData.title
                        color: theme.foreground
                        font.pixelSize: 13
                        font.weight: index === searchRoot.currentIndex ? Font.DemiBold : Font.Normal
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        visible: modelData.subtitle !== ""
                        text: modelData.subtitle
                        color: theme.mutedForeground
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.maximumWidth: 120
                    }

                    Rectangle {
                        Layout.preferredWidth: idLbl.implicitWidth + 10
                        Layout.preferredHeight: 20
                        radius: Math.min(4, theme.radius)
                        color: theme.surface
                        border.width: 1
                        border.color: theme.surfaceBorder
                        Text {
                            id: idLbl
                            anchors.centerIn: parent
                            text: "#" + modelData.shortId
                            color: theme.mutedForeground
                            font.pixelSize: 10
                            font.family: "monospace"
                        }
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        searchRoot.currentIndex = index
                        searchRoot.activateCurrent()
                    }
                }
            }
        }
    }
}
