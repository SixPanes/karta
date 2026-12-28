import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Canvas 1.0
import "qrc:/markdowneditor"

ApplicationWindow {
    id: win
    width: 1120
    height: 740
    minimumWidth: 640
    minimumHeight: 460
    visible: true
    title: (backend.dirty ? "● " : "") + backend.fileName + " — Karta"
    color: theme.canvasBackground

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.surfaceElevated
    Material.foreground: theme.foreground
    Material.roundedScale: theme.radius
    palette.highlight: theme.selectionBackground
    palette.highlightedText: theme.selectionForeground

    property real panX: 0
    property real panY: 0
    property real zoom: 1.0
    property string editingNodeId: ""
    property string editingEdgeId: ""
    property string interactiveNodeId: ""
    property string focusedNodeId: ""
    property bool focusEditing: false
    property bool helpVisible: false
    property bool searchOpen: false
    property bool minimapVisible: false
    property bool initialFitDone: false
    property bool hasUserNavigated: false
    property string pendingAction: "" // "quit" | "new" | "open"
    property string toastText: ""

    // Context menu state
    property real ctxCanvasX: 0
    property real ctxCanvasY: 0
    property string ctxNodeId: ""
    property string ctxEdgeId: ""

    readonly property bool editingActive: editingNodeId !== "" || editingEdgeId !== ""
    readonly property bool interactiveActive: interactiveNodeId !== ""
    readonly property bool focusActive: focusedNodeId !== ""
    readonly property bool confirmOpen: discardDialog.visible
    readonly property var richPalette: ({
        background: theme.canvasBackground.toString(),
        surface: theme.surface.toString(),
        foreground: theme.foreground.toString(),
        muted: theme.mutedForeground.toString(),
        accent: theme.accent,
        border: theme.surfaceBorder.toString(),
        codeBackground: theme.codeBackgroundCss,
        codeForeground: theme.codeForeground.toString(),
        selectionBackground: theme.selectionBackground.toString(),
        selectionForeground: theme.selectionForeground.toString(),
        light: theme.light
    })

    function showToast(msg) {
        if (!msg) return
        toastText = msg
        toastPill.opacity = 1.0
        toastTimer.restart()
    }

    function insertPoint() {
        const sx = canvasHover.hovered ? canvasHover.point.position.x : viewport.width * 0.5
        const sy = canvasHover.hovered ? canvasHover.point.position.y : viewport.height * 0.5
        return { x: (sx - panX) / zoom, y: (sy - panY) / zoom }
    }

    function stopCameraAnimation() {
        if (cameraAnim.running)
            cameraAnim.stop()
    }

    function animateCamera(nextZoom, nextPanX, nextPanY) {
        cameraAnim.stop()
        zoomAnim.to = nextZoom
        panXAnim.to = nextPanX
        panYAnim.to = nextPanY
        cameraAnim.start()
    }

    function zoomAt(factor, screenX, screenY) {
        hasUserNavigated = true
        stopCameraAnimation()
        const newZoom = Math.max(0.15, Math.min(3.0, zoom * factor))
        if (Math.abs(newZoom - zoom) < 0.0001)
            return
        const cx = (screenX - panX) / zoom
        const cy = (screenY - panY) / zoom
        zoom = newZoom
        panX = screenX - cx * zoom
        panY = screenY - cy * zoom
    }

    function fitBounds(b, animate) {
        if (b.empty) {
            if (animate) animateCamera(1.0, 0, 0)
            else { panX = 0; panY = 0; zoom = 1.0 }
            return
        }
        const pad = 64
        const availW = Math.max(100, viewport.width - pad * 2)
        const availH = Math.max(100, viewport.height - pad * 2)
        const nextZoom = Math.max(0.15, Math.min(1.5, Math.min(availW / b.width, availH / b.height)))
        const nextPanX = viewport.width * 0.5 - (b.x + b.width * 0.5) * nextZoom
        const nextPanY = viewport.height * 0.5 - (b.y + b.height * 0.5) * nextZoom
        if (animate) {
            animateCamera(nextZoom, nextPanX, nextPanY)
        } else {
            zoom = nextZoom
            panX = nextPanX
            panY = nextPanY
        }
    }

    function fitToContent() {
        fitBounds(backend.contentBounds(), false)
    }

    function fitToContentAnimated() {
        hasUserNavigated = true
        fitBounds(backend.contentBounds(), true)
    }

    function fitSelection() {
        const b = backend.selectionBounds()
        if (!b.empty) {
            hasUserNavigated = true
            fitBounds(b, true)
        }
    }

    function resetZoom() {
        hasUserNavigated = true
        const b = backend.contentBounds()
        if (b.empty) {
            animateCamera(1.0, 0, 0)
        } else {
            const nx = viewport.width * 0.5 - (b.x + b.width * 0.5)
            const ny = viewport.height * 0.5 - (b.y + b.height * 0.5)
            animateCamera(1.0, nx, ny)
        }
    }

    function focusNode(nodeId) {
        const b = backend.nodeBounds(nodeId)
        if (b.empty) return
        backend.selectNode(nodeId, false)
        const targetZoom = Math.max(0.75, Math.min(1.15, zoom))
        const nx = viewport.width * 0.5 - (b.x + b.width * 0.5) * targetZoom
        const ny = viewport.height * 0.5 - (b.y + b.height * 0.5) * targetZoom
        animateCamera(targetZoom, nx, ny)
    }

    function requestQuit() {
        backend.autoSavePaused = true
        backend.flushEditors()
        if (backend.dirty) {
            pendingAction = "quit"
            discardDialog.open()
        } else {
            backend.autoSavePaused = false
            Qt.quit()
        }
    }

    function requestNew() {
        backend.autoSavePaused = true
        backend.flushEditors()
        if (backend.dirty) {
            pendingAction = "new"
            discardDialog.open()
        } else {
            backend.autoSavePaused = false
            backend.newCanvas()
        }
    }

    function requestOpen() {
        backend.autoSavePaused = true
        backend.flushEditors()
        if (backend.dirty) {
            pendingAction = "open"
            discardDialog.open()
        } else {
            backend.autoSavePaused = false
            backend.openFile()
        }
    }

    onClosing: (close) => {
        backend.autoSavePaused = true
        backend.flushEditors()
        if (backend.dirty) {
            close.accepted = false
            pendingAction = "quit"
            discardDialog.open()
        } else {
            backend.autoSavePaused = false
        }
    }

    ParallelAnimation {
        id: cameraAnim
        NumberAnimation { id: zoomAnim; target: win; property: "zoom"; duration: 180; easing.type: Easing.OutCubic }
        NumberAnimation { id: panXAnim; target: win; property: "panX"; duration: 180; easing.type: Easing.OutCubic }
        NumberAnimation { id: panYAnim; target: win; property: "panY"; duration: 180; easing.type: Easing.OutCubic }
    }

    Timer {
        id: toastTimer
        interval: 2000
        onTriggered: toastPill.opacity = 0.0
    }

    Binding {
        target: backend
        property: "editingActive"
        value: win.editingActive || win.focusEditing
    }

    Connections {
        target: backend
        function onRequestEditNode(nodeId) {
            win.interactiveNodeId = ""
            win.editingNodeId = nodeId
        }
        function onFocusNodeRequested(nodeId) {
            win.focusNode(nodeId)
        }
        function onDocumentChanged() {
            win.initialFitDone = true
            win.hasUserNavigated = false
            Qt.callLater(win.fitToContent)
        }
        function onFileReloaded() {
            win.showToast(qsTr("Reloaded from disk"))
        }
        function onToastRequested(message) {
            win.showToast(message)
        }
        function onSelectionChanged() {
            if (win.interactiveNodeId !== "" && backend.singleSelectedNodeId !== win.interactiveNodeId)
                win.interactiveNodeId = ""
        }
    }

    // Application shortcuts
    Shortcut { sequence: "?"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Q"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible && !win.confirmOpen; onActivated: win.requestQuit() }
    Shortcut { sequence: "Escape"; context: Qt.ApplicationShortcut; onActivated: {
        if (win.helpVisible) win.helpVisible = false
        else if (win.focusActive && win.focusEditing) win.focusEditing = false
        else if (win.focusActive) win.focusedNodeId = ""
        else if (win.searchOpen) win.searchOpen = false
        else if (win.editingNodeId !== "") win.editingNodeId = ""
        else if (win.editingEdgeId !== "") win.editingEdgeId = ""
        else if (win.interactiveNodeId !== "") win.interactiveNodeId = ""
        else backend.clearSelection()
    }}

    Shortcut {
        sequence: "Ctrl+F"
        context: Qt.ApplicationShortcut
        enabled: !win.editingActive && !win.confirmOpen
        onActivated: {
            win.helpVisible = false
            win.searchOpen = !win.searchOpen
        }
    }
    Shortcut {
        sequence: "M"
        context: Qt.ApplicationShortcut
        enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible && !win.confirmOpen
        onActivated: win.minimapVisible = !win.minimapVisible
    }

    Shortcut {
        sequence: "Space"
        context: Qt.ApplicationShortcut
        enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible && !win.confirmOpen
        onActivated: {
            const p = win.insertPoint()
            const id = backend.addTextNode(p.x, p.y, "")
            win.editingNodeId = id
        }
    }
    Shortcut {
        sequence: "G"
        context: Qt.ApplicationShortcut
        enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible && !win.confirmOpen
        onActivated: {
            const p = win.insertPoint()
            const id = backend.addGroupNode(p.x, p.y, "")
            win.editingNodeId = id
        }
    }
    Shortcut {
        sequence: "L"
        context: Qt.ApplicationShortcut
        enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible && !win.confirmOpen
        onActivated: {
            const p = win.insertPoint()
            const id = backend.addLinkNode(p.x, p.y, "https://")
            win.editingNodeId = id
        }
    }
    Shortcut {
        sequence: "I"
        context: Qt.ApplicationShortcut
        enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible && !win.confirmOpen
        onActivated: {
            const p = win.insertPoint()
            backend.pickAndAddFileNode(p.x, p.y)
        }
    }
    Shortcut {
        sequences: ["B", "Tab"]
        context: Qt.ApplicationShortcut
        enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible && !win.confirmOpen && backend.selectedNodeCount === 1
        onActivated: {
            const id = backend.branchFromSelected()
            if (id !== "")
                win.editingNodeId = id
        }
    }
    Shortcut {
        sequence: "T"
        context: Qt.ApplicationShortcut
        enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible && !win.confirmOpen
        onActivated: backend.tidyLayout()
    }
    Shortcut {
        sequence: "Ctrl+Shift+T"
        context: Qt.ApplicationShortcut
        enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible && !win.confirmOpen
        onActivated: backend.tidyCanvas()
    }
    Shortcut {
        sequences: ["Return", "E"]
        context: Qt.ApplicationShortcut
        enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible && !win.confirmOpen
        onActivated: {
            if (backend.singleSelectedNodeId !== "")
                win.editingNodeId = backend.singleSelectedNodeId
            else if (backend.selectedEdgeId !== "")
                win.editingEdgeId = backend.selectedEdgeId
        }
    }
    Shortcut {
        sequences: [StandardKey.Delete, "Backspace"]
        context: Qt.ApplicationShortcut
        enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible && !win.confirmOpen
        onActivated: backend.deleteSelected()
    }
    Shortcut { sequences: [StandardKey.Undo]; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.searchOpen; onActivated: backend.undo() }
    Shortcut { sequences: [StandardKey.Redo, "Ctrl+Shift+Z"]; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.searchOpen; onActivated: backend.redo() }
    Shortcut {
        sequences: [StandardKey.Save]
        context: Qt.ApplicationShortcut
        onActivated: {
            backend.flushEditors()
            backend.save()
        }
    }
    Shortcut {
        sequences: [StandardKey.SaveAs]
        context: Qt.ApplicationShortcut
        onActivated: {
            backend.flushEditors()
            backend.saveAs()
        }
    }
    Shortcut { sequences: [StandardKey.Open]; context: Qt.ApplicationShortcut; onActivated: win.requestOpen() }
    Shortcut { sequences: [StandardKey.New]; context: Qt.ApplicationShortcut; onActivated: win.requestNew() }
    Shortcut { sequence: "Ctrl+D"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.searchOpen; onActivated: backend.duplicateSelected() }
    Shortcut { sequences: [StandardKey.Copy]; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.searchOpen; onActivated: backend.copySelectedToClipboard() }
    Shortcut { sequences: [StandardKey.Cut]; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.searchOpen; onActivated: backend.cutSelectedToClipboard() }
    Shortcut {
        sequences: [StandardKey.Paste]
        context: Qt.ApplicationShortcut
        enabled: !win.editingActive && !win.searchOpen
        onActivated: {
            const p = win.insertPoint()
            backend.pasteFromClipboard(p.x, p.y)
        }
    }
    Shortcut { sequences: [StandardKey.SelectAll]; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.searchOpen; onActivated: backend.selectAll() }
    Shortcut { sequence: "Ctrl+]"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.searchOpen; onActivated: backend.bringSelectedForward() }
    Shortcut { sequence: "Ctrl+["; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.searchOpen; onActivated: backend.sendSelectedBackward() }

    Shortcut { sequence: "1"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: backend.setSelectedColor("1") }
    Shortcut { sequence: "2"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: backend.setSelectedColor("2") }
    Shortcut { sequence: "3"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: backend.setSelectedColor("3") }
    Shortcut { sequence: "4"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: backend.setSelectedColor("4") }
    Shortcut { sequence: "5"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: backend.setSelectedColor("5") }
    Shortcut { sequence: "6"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: backend.setSelectedColor("6") }
    Shortcut { sequence: "0"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: backend.setSelectedColor("") }
    Shortcut { sequence: "A"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: { if (backend.selectedEdgeId !== "") backend.cycleEdgeArrows(backend.selectedEdgeId) } }
    Shortcut { sequence: "F"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: win.fitToContentAnimated() }
    Shortcut { sequence: "Shift+F"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: win.fitSelection() }
    Shortcut { sequence: "+"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: win.zoomAt(1.18, viewport.width * 0.5, viewport.height * 0.5) }
    Shortcut { sequence: "="; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: win.zoomAt(1.18, viewport.width * 0.5, viewport.height * 0.5) }
    Shortcut { sequence: "-"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: win.zoomAt(1 / 1.18, viewport.width * 0.5, viewport.height * 0.5) }
    Shortcut { sequence: "Ctrl+0"; context: Qt.ApplicationShortcut; onActivated: win.resetZoom() }

    // Arrow key nudging (or panning when nothing selected)
    Shortcut { sequence: "Left"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: { if (backend.selectedNodeCount > 0) backend.nudgeSelected(-10, 0); else { win.hasUserNavigated = true; win.panX += 40 } } }
    Shortcut { sequence: "Right"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: { if (backend.selectedNodeCount > 0) backend.nudgeSelected(10, 0); else { win.hasUserNavigated = true; win.panX -= 40 } } }
    Shortcut { sequence: "Up"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: { if (backend.selectedNodeCount > 0) backend.nudgeSelected(0, -10); else { win.hasUserNavigated = true; win.panY += 40 } } }
    Shortcut { sequence: "Down"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: { if (backend.selectedNodeCount > 0) backend.nudgeSelected(0, 10); else { win.hasUserNavigated = true; win.panY -= 40 } } }
    Shortcut { sequence: "Shift+Left"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: backend.nudgeSelected(-1, 0) }
    Shortcut { sequence: "Shift+Right"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: backend.nudgeSelected(1, 0) }
    Shortcut { sequence: "Shift+Up"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: backend.nudgeSelected(0, -1) }
    Shortcut { sequence: "Shift+Down"; context: Qt.ApplicationShortcut; enabled: !win.editingActive && !win.interactiveActive && !win.searchOpen && !win.helpVisible; onActivated: backend.nudgeSelected(0, 1) }

    // Right-to-left languages mirror the window; Translator sets the layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // TOP BAR
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                color: theme.barBackground

                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: theme.surfaceBorder
                }

                RowLayout {
                    objectName: "topBarRow"
                    anchors.fill: parent
                    anchors.leftMargin: win.width < 700 ? 8 : 14
                    anchors.rightMargin: win.width < 700 ? 6 : 10
                    spacing: win.width < 700 ? 1 : 4

                    Rectangle {
                        visible: backend.dirty
                        Layout.preferredWidth: 8
                        Layout.preferredHeight: 8
                        Layout.rightMargin: 4
                        radius: 4
                        color: theme.accent
                    }

                    Text {
                        objectName: "topBarFileName"
                        text: backend.fileName
                        color: theme.foreground
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                        Layout.minimumWidth: 32
                        Layout.maximumWidth: 260
                    }

                    Rectangle {
                        id: forgetTrustBtn
                        objectName: "forgetTrustButton"
                        visible: backend.canvasTrusted && backend.canvasHasWebContent && (win.width >= 700 || backend.externalAssetCount === 0)
                        Layout.leftMargin: 4
                        Layout.preferredWidth: forgetTrustLbl.implicitWidth + 14
                        Layout.preferredHeight: 22
                        radius: Math.max(4, Math.min(11, theme.radius))
                        color: forgetTrustMouse.containsMouse ? theme.dangerBackground : theme.surface
                        border.width: 1
                        border.color: theme.surfaceBorder
                        Text {
                            id: forgetTrustLbl
                            anchors.centerIn: parent
                            text: qsTr("Untrust")
                            color: forgetTrustMouse.containsMouse ? theme.dangerForeground : theme.mutedForeground
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                        MouseArea {
                            id: forgetTrustMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.forgetCanvasTrust()
                        }
                    }

                    Rectangle {
                        id: collectAssetsPill
                        objectName: "collectAssetsPill"
                        visible: backend.externalAssetCount > 0
                        Layout.leftMargin: 4
                        Layout.preferredWidth: collectAssetsLbl.implicitWidth + 14
                        Layout.preferredHeight: 22
                        radius: Math.max(4, Math.min(11, theme.radius))
                        color: collectAssetsMouse.containsMouse
                               ? theme.accent
                               : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                        border.width: 1
                        border.color: collectAssetsMouse.containsMouse
                                      ? theme.accent
                                      : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.45)
                        Text {
                            id: collectAssetsLbl
                            anchors.centerIn: parent
                            text: "↓ " + backend.externalAssetCount + " ext"
                            color: collectAssetsMouse.containsMouse ? theme.accentForeground : theme.accent
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        MouseArea {
                            id: collectAssetsMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.text: qsTr("Collect all external assets alongside this canvas for Obsidian/portability")
                            onClicked: backend.collectExternalAssets()
                        }
                    }

                    Text {
                        visible: win.width >= 860
                        readonly property string lang: translator.language
                        text: qsTr("%n nodes", "", backend.nodeCount) + " · " + qsTr("%n edges", "", backend.edgeCount)
                        color: theme.mutedForeground
                        font.pixelSize: 12
                        Layout.leftMargin: 6
                    }

                    Item { Layout.fillWidth: true }

                    ToolButton {
                        implicitWidth: 32
                        implicitHeight: 32
                        Material.roundedScale: Math.max(6, theme.radius)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("New text card (Space)")
                        contentItem: Canvas {
                            id: addIconCanvas
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.strokeStyle = theme.foreground
                                ctx.lineWidth = 1.6
                                ctx.lineCap = "round"
                                const cx = width * 0.5
                                const cy = height * 0.5
                                ctx.beginPath()
                                ctx.moveTo(cx - 5, cy)
                                ctx.lineTo(cx + 5, cy)
                                ctx.moveTo(cx, cy - 5)
                                ctx.lineTo(cx, cy + 5)
                                ctx.stroke()
                            }
                            Connections { target: theme; function onChanged() { addIconCanvas.requestPaint() } }
                        }
                        onClicked: {
                            const p = win.insertPoint()
                            const id = backend.addTextNode(p.x, p.y, "")
                            win.editingNodeId = id
                        }
                    }

                    ToolButton {
                        implicitWidth: 32
                        implicitHeight: 32
                        enabled: backend.canUndo
                        opacity: enabled ? 1.0 : 0.35
                        Material.roundedScale: Math.max(6, theme.radius)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Undo (Ctrl+Z)")
                        contentItem: Canvas {
                            id: undoIconCanvas
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.strokeStyle = theme.foreground
                                ctx.lineWidth = 1.5
                                ctx.lineCap = "round"
                                ctx.lineJoin = "round"
                                const cx = width * 0.5
                                const cy = height * 0.5
                                ctx.beginPath()
                                ctx.moveTo(cx - 5, cy - 1)
                                ctx.lineTo(cx + 2, cy - 1)
                                ctx.arc(cx + 2, cy + 2.5, 3.5, -Math.PI * 0.5, Math.PI * 0.5, false)
                                ctx.lineTo(cx - 2, cy + 6)
                                ctx.moveTo(cx - 2.5, cy - 4)
                                ctx.lineTo(cx - 5.5, cy - 1)
                                ctx.lineTo(cx - 2.5, cy + 2)
                                ctx.stroke()
                            }
                            Connections { target: theme; function onChanged() { undoIconCanvas.requestPaint() } }
                        }
                        onClicked: backend.undo()
                    }

                    ToolButton {
                        implicitWidth: 32
                        implicitHeight: 32
                        enabled: backend.canRedo
                        opacity: enabled ? 1.0 : 0.35
                        Material.roundedScale: Math.max(6, theme.radius)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Redo (Ctrl+Shift+Z)")
                        contentItem: Canvas {
                            id: redoIconCanvas
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.strokeStyle = theme.foreground
                                ctx.lineWidth = 1.5
                                ctx.lineCap = "round"
                                ctx.lineJoin = "round"
                                const cx = width * 0.5
                                const cy = height * 0.5
                                ctx.beginPath()
                                ctx.moveTo(cx + 5, cy - 1)
                                ctx.lineTo(cx - 2, cy - 1)
                                ctx.arc(cx - 2, cy + 2.5, 3.5, -Math.PI * 0.5, Math.PI * 0.5, true)
                                ctx.lineTo(cx + 2, cy + 6)
                                ctx.moveTo(cx + 2.5, cy - 4)
                                ctx.lineTo(cx + 5.5, cy - 1)
                                ctx.lineTo(cx + 2.5, cy + 2)
                                ctx.stroke()
                            }
                            Connections { target: theme; function onChanged() { redoIconCanvas.requestPaint() } }
                        }
                        onClicked: backend.redo()
                    }

                    ToolButton {
                        implicitWidth: 32
                        implicitHeight: 32
                        Material.roundedScale: Math.max(6, theme.radius)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Search cards (Ctrl+F)")
                        contentItem: Canvas {
                            id: searchIconCanvas
                            property color strokeCol: win.searchOpen ? theme.accent : theme.foreground
                            onStrokeColChanged: requestPaint()
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.strokeStyle = strokeCol
                                ctx.lineWidth = 1.5
                                ctx.lineCap = "round"
                                const cx = width * 0.5 - 1.5
                                const cy = height * 0.5 - 1.5
                                ctx.beginPath()
                                ctx.arc(cx, cy, 4.5, 0, Math.PI * 2)
                                ctx.moveTo(cx + 3.2, cy + 3.2)
                                ctx.lineTo(cx + 7, cy + 7)
                                ctx.stroke()
                            }
                            Connections { target: theme; function onChanged() { searchIconCanvas.requestPaint() } }
                        }
                        onClicked: win.searchOpen = !win.searchOpen
                    }

                    ToolButton {
                        implicitWidth: 32
                        implicitHeight: 32
                        Material.roundedScale: Math.max(6, theme.radius)
                        ToolTip.visible: hovered
                        ToolTip.text: backend.snapToGrid ? qsTr("Snap to grid: On") : qsTr("Snap to grid: Off")
                        contentItem: Canvas {
                            id: snapIconCanvas
                            property color dotCol: backend.snapToGrid ? theme.accent : theme.mutedForeground
                            onDotColChanged: requestPaint()
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.fillStyle = dotCol
                                const cx = width * 0.5
                                const cy = height * 0.5
                                for (let ix = -1; ix <= 1; ++ix) {
                                    for (let iy = -1; iy <= 1; ++iy) {
                                        ctx.beginPath()
                                        ctx.arc(cx + ix * 4.5, cy + iy * 4.5, 1.15, 0, Math.PI * 2)
                                        ctx.fill()
                                    }
                                }
                            }
                            Connections { target: theme; function onChanged() { snapIconCanvas.requestPaint() } }
                        }
                        onClicked: backend.snapToGrid = !backend.snapToGrid
                    }

                    ToolButton {
                        implicitWidth: 32
                        implicitHeight: 32
                        Material.roundedScale: Math.max(6, theme.radius)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Toggle minimap (M)")
                        contentItem: Canvas {
                            id: minimapIconCanvas
                            property color strokeCol: win.minimapVisible ? theme.accent : theme.foreground
                            onStrokeColChanged: requestPaint()
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.strokeStyle = strokeCol
                                ctx.fillStyle = strokeCol
                                ctx.lineWidth = 1.5
                                const ox = (width - 14) * 0.5
                                const oy = (height - 11) * 0.5
                                ctx.strokeRect(ox, oy, 14, 11)
                                ctx.fillRect(ox + 7, oy + 5, 5, 4)
                            }
                            Connections { target: theme; function onChanged() { minimapIconCanvas.requestPaint() } }
                        }
                        onClicked: win.minimapVisible = !win.minimapVisible
                    }

                    ToolButton {
                        implicitWidth: 32
                        implicitHeight: 32
                        Material.roundedScale: Math.max(6, theme.radius)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Fit to content (F)")
                        contentItem: Canvas {
                            id: fitIconCanvas
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.strokeStyle = theme.foreground
                                ctx.lineWidth = 1.5
                                ctx.lineCap = "round"
                                ctx.lineJoin = "round"
                                const x1 = (width - 12) * 0.5
                                const y1 = (height - 12) * 0.5
                                const x2 = x1 + 12
                                const y2 = y1 + 12
                                const d = 3.5
                                ctx.beginPath()
                                ctx.moveTo(x1, y1 + d); ctx.lineTo(x1, y1); ctx.lineTo(x1 + d, y1)
                                ctx.moveTo(x2 - d, y1); ctx.lineTo(x2, y1); ctx.lineTo(x2, y1 + d)
                                ctx.moveTo(x1, y2 - d); ctx.lineTo(x1, y2); ctx.lineTo(x1 + d, y2)
                                ctx.moveTo(x2 - d, y2); ctx.lineTo(x2, y2); ctx.lineTo(x2, y2 - d)
                                ctx.stroke()
                            }
                            Connections { target: theme; function onChanged() { fitIconCanvas.requestPaint() } }
                        }
                        onClicked: win.fitToContentAnimated()
                    }

                    ToolButton {
                        objectName: "tidyCanvasButton"
                        implicitWidth: 32
                        implicitHeight: 32
                        Material.roundedScale: Math.max(6, theme.radius)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Tidy Canvas (Ctrl+Shift+T)")
                        contentItem: Canvas {
                            id: tidyIconCanvas
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.strokeStyle = theme.foreground
                                ctx.lineWidth = 1.4
                                ctx.lineJoin = "round"
                                const ox = (width - 13) * 0.5
                                const oy = (height - 13) * 0.5
                                ctx.strokeRect(ox, oy, 5.5, 5.5)
                                ctx.strokeRect(ox + 7.5, oy, 5.5, 5.5)
                                ctx.strokeRect(ox, oy + 7.5, 5.5, 5.5)
                                ctx.strokeRect(ox + 7.5, oy + 7.5, 5.5, 5.5)
                            }
                            Connections { target: theme; function onChanged() { tidyIconCanvas.requestPaint() } }
                        }
                        onClicked: backend.tidyCanvas()
                    }

                    Button {
                        readonly property string lang: translator.language
                        text: Math.round(win.zoom * 100).toLocaleString(Qt.locale(), 'f', 0) + "%"
                        flat: true
                        Material.roundedScale: Math.max(6, theme.radius)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Reset zoom (Ctrl+0)")
                        onClicked: win.resetZoom()
                    }

                    ToolButton {
                        implicitWidth: 32
                        implicitHeight: 32
                        Material.roundedScale: Math.max(6, theme.radius)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Open (Ctrl+O)")
                        contentItem: Canvas {
                            id: openIconCanvas
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.strokeStyle = theme.foreground
                                ctx.lineWidth = 1.5
                                ctx.lineJoin = "round"
                                const ox = (width - 15) * 0.5
                                const oy = (height - 12) * 0.5
                                ctx.beginPath()
                                ctx.moveTo(ox, oy + 2)
                                ctx.lineTo(ox, oy + 11)
                                ctx.lineTo(ox + 15, oy + 11)
                                ctx.lineTo(ox + 15, oy + 3)
                                ctx.lineTo(ox + 7, oy + 3)
                                ctx.lineTo(ox + 5, oy)
                                ctx.lineTo(ox + 1, oy)
                                ctx.closePath()
                                ctx.stroke()
                            }
                            Connections { target: theme; function onChanged() { openIconCanvas.requestPaint() } }
                        }
                        onClicked: win.requestOpen()
                    }

                    ToolButton {
                        implicitWidth: 32
                        implicitHeight: 32
                        Material.roundedScale: Math.max(6, theme.radius)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Save (Ctrl+S)")
                        contentItem: Canvas {
                            id: saveIconCanvas
                            property color strokeCol: backend.dirty ? theme.accent : theme.foreground
                            onStrokeColChanged: requestPaint()
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.strokeStyle = strokeCol
                                ctx.fillStyle = strokeCol
                                ctx.lineWidth = 1.5
                                const ox = (width - 13) * 0.5
                                const oy = (height - 13) * 0.5
                                ctx.strokeRect(ox, oy, 13, 13)
                                ctx.strokeRect(ox + 3, oy, 7, 4.5)
                                ctx.fillRect(ox + 3, oy + 8, 7, 5)
                            }
                            Connections { target: theme; function onChanged() { saveIconCanvas.requestPaint() } }
                        }
                        onClicked: {
                            backend.flushEditors()
                            backend.save()
                        }
                    }

                    ToolButton {
                        implicitWidth: 32
                        implicitHeight: 32
                        Material.roundedScale: Math.max(6, theme.radius)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Keyboard shortcuts (?)")
                        contentItem: Text {
                            text: "?"
                            color: win.helpVisible ? theme.accent : theme.foreground
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        onClicked: win.helpVisible = !win.helpVisible
                    }
                }
            }

            // ERROR BANNER
            Rectangle {
                visible: backend.lastError !== ""
                Layout.fillWidth: true
                Layout.preferredHeight: 36
                color: theme.dangerBackground

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 10
                    Text {
                        text: backend.lastError
                        color: theme.dangerForeground
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Button {
                        objectName: "errorSaveAsButton"
                        text: qsTr("Save As…")
                        flat: true
                        onClicked: {
                            backend.flushEditors()
                            backend.saveAs()
                        }
                    }
                    Button {
                        text: qsTr("Dismiss")
                        flat: true
                        onClicked: backend.clearError()
                    }
                }
            }

            // TRUST BANNER (only shown for untrusted canvases containing web/HTML cards)
            Rectangle {
                id: trustBanner
                objectName: "trustBanner"
                visible: backend.trustPromptVisible
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                color: theme.surfaceElevated

                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: theme.surfaceBorder
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 10
                    spacing: 8
                    Text {
                        text: qsTr("This canvas contains web or HTML cards. Load them live?")
                        color: theme.foreground
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Button {
                        objectName: "trustKeepSafeBtn"
                        text: qsTr("Keep Safe (Click to Interact)")
                        flat: true
                        onClicked: backend.keepActiveCanvasSafe()
                    }
                    Button {
                        objectName: "trustAlwaysBtn"
                        text: qsTr("Trust Always")
                        highlighted: true
                        onClicked: backend.trustActiveCanvas()
                    }
                }
            }

            // CANVAS VIEWPORT
            Item {
                id: viewport
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                function tryInitialFit() {
                    if (!win.hasUserNavigated && width > 0 && height > 0) {
                        win.initialFitDone = true
                        if (backend.nodeCount > 0)
                            win.fitToContent()
                    }
                }
                onWidthChanged: tryInitialFit()
                onHeightChanged: tryInitialFit()

                GridCanvas {
                    z: 0
                    anchors.fill: parent
                    panX: win.panX
                    panY: win.panY
                    zoom: win.zoom
                    dotColor: theme.gridDot
                }

                HoverHandler {
                    id: canvasHover
                }

                PinchHandler {
                    target: null
                    property real baseZoom: 1.0
                    onActiveChanged: {
                        if (active) {
                            win.stopCameraAnimation()
                            baseZoom = win.zoom
                        }
                    }
                    onScaleChanged: {
                        const targetZ = Math.max(0.15, Math.min(3.0, baseZoom * scale))
                        const factor = targetZ / win.zoom
                        win.zoomAt(factor, centroid.position.x, centroid.position.y)
                    }
                }

                DropArea {
                    anchors.fill: parent
                    onDropped: (drop) => {
                        const cx = (drop.x - win.panX) / win.zoom
                        const cy = (drop.y - win.panY) / win.zoom
                        const urls = []
                        if (drop.hasUrls) {
                            for (let i = 0; i < drop.urls.length; ++i)
                                urls.push(drop.urls[i].toString())
                        }
                        const count = backend.dropExternalData(urls, drop.hasText ? drop.text : "", cx, cy)
                        if (count > 0)
                            drop.acceptProposedAction()
                    }
                }

                // Background pan, zoom, marquee select, edge hit-test, and context menu
                MouseArea {
                    id: bgMouse
                    z: 1
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                    hoverEnabled: true
                    cursorShape: panning ? Qt.ClosedHandCursor : (edgeCanvas.hoveredEdgeId !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor)

                    property bool panning: false
                    property bool rightButtonDown: false
                    property bool rightDragged: false
                    property bool marqueeing: false
                    property real lastX: 0
                    property real lastY: 0
                    property real pressX: 0
                    property real pressY: 0
                    property real marqueeStartX: 0
                    property real marqueeStartY: 0
                    property real marqueeCurX: 0
                    property real marqueeCurY: 0

                    onPressed: (mouse) => {
                        win.stopCameraAnimation()
                        viewport.forceActiveFocus()
                        win.editingNodeId = ""
                        win.editingEdgeId = ""
                        win.interactiveNodeId = ""
                        win.searchOpen = false
                        lastX = mouse.x
                        lastY = mouse.y
                        pressX = mouse.x
                        pressY = mouse.y

                        if (mouse.button === Qt.MiddleButton) {
                            panning = true
                            return
                        }
                        if (mouse.button === Qt.RightButton) {
                            rightButtonDown = true
                            rightDragged = false
                            return
                        }

                        const cx = (mouse.x - win.panX) / win.zoom
                        const cy = (mouse.y - win.panY) / win.zoom
                        const hitEdge = backend.hitTestEdge(cx, cy, 10.0 / win.zoom)
                        if (hitEdge !== "") {
                            backend.selectEdge(hitEdge, (mouse.modifiers & Qt.ShiftModifier) !== 0)
                            return
                        }

                        if (!(mouse.modifiers & Qt.ShiftModifier))
                            backend.clearSelection()
                        marqueeing = true
                        marqueeStartX = mouse.x
                        marqueeStartY = mouse.y
                        marqueeCurX = mouse.x
                        marqueeCurY = mouse.y
                    }

                    onPositionChanged: (mouse) => {
                        if (panning) {
                            win.panX += mouse.x - lastX
                            win.panY += mouse.y - lastY
                            lastX = mouse.x
                            lastY = mouse.y
                            return
                        }
                        if (rightButtonDown) {
                            if (!rightDragged && (Math.abs(mouse.x - pressX) > 4 || Math.abs(mouse.y - pressY) > 4)) {
                                rightDragged = true
                                panning = true
                                win.panX += mouse.x - lastX
                                win.panY += mouse.y - lastY
                            }
                            lastX = mouse.x
                            lastY = mouse.y
                            return
                        }
                        if (marqueeing) {
                            marqueeCurX = mouse.x
                            marqueeCurY = mouse.y
                            return
                        }
                        const cx = (mouse.x - win.panX) / win.zoom
                        const cy = (mouse.y - win.panY) / win.zoom
                        edgeCanvas.hoveredEdgeId = backend.hitTestEdge(cx, cy, 10.0 / win.zoom)
                    }

                    onReleased: (mouse) => {
                        if (mouse.button === Qt.RightButton) {
                            const wasDrag = rightDragged
                            rightButtonDown = false
                            panning = false
                            rightDragged = false
                            if (wasDrag) {
                                win.hasUserNavigated = true
                            } else {
                                const cx = (mouse.x - win.panX) / win.zoom
                                const cy = (mouse.y - win.panY) / win.zoom
                                const hitEdge = backend.hitTestEdge(cx, cy, 10.0 / win.zoom)
                                win.ctxCanvasX = cx
                                win.ctxCanvasY = cy
                                win.ctxNodeId = ""
                                win.ctxEdgeId = hitEdge
                                if (hitEdge !== "")
                                    backend.selectEdge(hitEdge, false)
                                canvasContextMenu.popup(mouse.x, mouse.y)
                            }
                            return
                        }
                        if (panning) {
                            win.hasUserNavigated = true
                            panning = false
                        } else if (marqueeing) {
                            marqueeing = false
                            const x1 = (Math.min(marqueeStartX, marqueeCurX) - win.panX) / win.zoom
                            const y1 = (Math.min(marqueeStartY, marqueeCurY) - win.panY) / win.zoom
                            const x2 = (Math.max(marqueeStartX, marqueeCurX) - win.panX) / win.zoom
                            const y2 = (Math.max(marqueeStartY, marqueeCurY) - win.panY) / win.zoom
                            if (Math.abs(marqueeCurX - marqueeStartX) > 4 || Math.abs(marqueeCurY - marqueeStartY) > 4)
                                backend.selectInRect(x1, y1, x2 - x1, y2 - y1, (mouse.modifiers & Qt.ShiftModifier) !== 0)
                        }
                    }

                    onExited: edgeCanvas.hoveredEdgeId = ""

                    onDoubleClicked: (mouse) => {
                        if (mouse.button !== Qt.LeftButton)
                            return
                        const cx = (mouse.x - win.panX) / win.zoom
                        const cy = (mouse.y - win.panY) / win.zoom
                        const hitEdge = backend.hitTestEdge(cx, cy, 10.0 / win.zoom)
                        if (hitEdge !== "") {
                            backend.selectEdge(hitEdge, false)
                            win.editingEdgeId = hitEdge
                            return
                        }
                        const id = backend.addTextNode(cx, cy, "")
                        win.editingNodeId = id
                    }

                    onWheel: (wheel) => {
                        win.stopCameraAnimation()
                        if (wheel.modifiers & Qt.ControlModifier) {
                            win.hasUserNavigated = true
                            let dx = (wheel.pixelDelta.x !== 0 || wheel.pixelDelta.y !== 0)
                                     ? wheel.pixelDelta.x
                                     : wheel.angleDelta.x * 0.5
                            let dy = (wheel.pixelDelta.x !== 0 || wheel.pixelDelta.y !== 0)
                                     ? wheel.pixelDelta.y
                                     : wheel.angleDelta.y * 0.5
                            if ((wheel.modifiers & Qt.ShiftModifier) && dx === 0 && dy !== 0) {
                                dx = dy
                                dy = 0
                            }
                            win.panX += dx
                            win.panY += dy
                        } else {
                            let factor = 1.0
                            if (wheel.angleDelta.y !== 0)
                                factor = Math.pow(1.12, wheel.angleDelta.y / 120.0)
                            else if (wheel.pixelDelta.y !== 0)
                                factor = Math.pow(1.12, wheel.pixelDelta.y / 60.0)
                            factor = Math.max(0.5, Math.min(2.0, factor))
                            if (factor !== 1.0)
                                win.zoomAt(factor, wheel.x, wheel.y)
                        }
                        wheel.accepted = true
                    }
                }

                // Shared edge-drag controller
                QtObject {
                    id: edgeDragState
                    property string fromNode: ""
                    property string fromSide: ""
                    property real startX: 0
                    property real startY: 0

                    function begin(fromNodeId, side) {
                        fromNode = fromNodeId
                        fromSide = side
                        const p = backend.portPosition(fromNodeId, side)
                        startX = p.x
                        startY = p.y
                        draftEdgeCanvas.draftFromX = p.x
                        draftEdgeCanvas.draftFromY = p.y
                        draftEdgeCanvas.draftFromSide = side
                        draftEdgeCanvas.draftToX = p.x
                        draftEdgeCanvas.draftToY = p.y
                        draftEdgeCanvas.draftToSide = ""
                        draftEdgeCanvas.draftActive = true
                    }

                    function update(cx, cy) {
                        const snap = backend.nearestPortAt(cx, cy, fromNode, 28.0 / win.zoom)
                        if (snap.nodeId) {
                            draftEdgeCanvas.draftToX = snap.x
                            draftEdgeCanvas.draftToY = snap.y
                            draftEdgeCanvas.draftToSide = snap.side
                        } else {
                            draftEdgeCanvas.draftToX = cx
                            draftEdgeCanvas.draftToY = cy
                            draftEdgeCanvas.draftToSide = ""
                        }
                    }

                    function end(cx, cy) {
                        draftEdgeCanvas.draftActive = false
                        const snap = backend.nearestPortAt(cx, cy, fromNode, 28.0 / win.zoom)
                        if (snap.nodeId) {
                            backend.addEdge(fromNode, fromSide, snap.nodeId, snap.side)
                        } else {
                            const dist = Math.hypot(cx - startX, cy - startY)
                            if (dist >= 40.0) {
                                const newId = backend.branchFromPort(fromNode, fromSide, cx, cy)
                                if (newId !== "")
                                    win.editingNodeId = newId
                            }
                        }
                        fromNode = ""
                        fromSide = ""
                    }
                }

                // Group layer (behind edges)
                Item {
                    id: groupWorld
                    z: 2
                    x: win.panX
                    y: win.panY
                    scale: win.zoom
                    transformOrigin: Item.TopLeft

                    Repeater {
                        model: backend.nodeModel
                        delegate: Loader {
                            required property var model
                            active: model.nodeType === "group"
                            sourceComponent: nodeDelegateComponent
                        }
                    }
                }

                // Edges layer (above groups, below cards)
                EdgeCanvas {
                    id: edgeCanvas
                    objectName: "edgeCanvas"
                    z: 3
                    anchors.fill: parent
                    canvasBackend: backend
                    canvasTheme: theme
                    panX: win.panX
                    panY: win.panY
                    zoom: win.zoom
                    accentColor: theme.accent
                    defaultStrokeColor: theme.edgeStroke
                    labelBgColor: theme.surface
                    labelBorderColor: theme.surfaceBorder
                    labelTextColor: theme.foreground
                    draftOnly: false
                }

                // Card layer (above edges)
                Item {
                    id: cardWorld
                    z: 4
                    x: win.panX
                    y: win.panY
                    scale: win.zoom
                    transformOrigin: Item.TopLeft

                    Repeater {
                        model: backend.nodeModel
                        delegate: Loader {
                            required property var model
                            active: model.nodeType !== "group"
                            sourceComponent: nodeDelegateComponent
                        }
                    }
                }

                Component {
                    id: nodeDelegateComponent
                    BoardNode {
                        nodeId: parent.model.nodeId
                        nodeType: parent.model.nodeType
                        nodeX: parent.model.nodeX
                        nodeY: parent.model.nodeY
                        nodeWidth: parent.model.nodeWidth
                        nodeHeight: parent.model.nodeHeight
                        nodeColor: parent.model.nodeColor
                        resolvedColor: parent.model.resolvedColor
                        nodeText: parent.model.nodeText
                        nodeFile: parent.model.nodeFile
                        nodeSubpath: parent.model.nodeSubpath
                        nodeUrl: parent.model.nodeUrl
                        nodeLabel: parent.model.nodeLabel
                        nodeBackground: parent.model.nodeBackground
                        nodeBackgroundStyle: parent.model.nodeBackgroundStyle
                        shortId: parent.model.shortId
                        isSelected: parent.model.isSelected
                        isSingleSelected: Boolean(parent.model.isSelected) && backend.selectedNodeCount === 1 && backend.selectedEdgeCount === 0
                        zOrder: parent.model.zOrder
                        zoom: win.zoom
                        panX: win.panX
                        panY: win.panY
                        viewportWidth: viewport.width
                        viewportHeight: viewport.height
                        richPalette: win.richPalette
                        isEditing: win.editingNodeId === nodeId
                        isInteractive: win.interactiveNodeId === nodeId
                        isFocused: win.focusedNodeId === nodeId
                        onRequestEdit: (id) => {
                            win.interactiveNodeId = ""
                            win.editingNodeId = id
                        }
                        onFinishEdit: () => {
                            if (win.editingNodeId === nodeId)
                                win.editingNodeId = ""
                        }
                        onRequestInteractive: (id) => {
                            backend.selectNode(id, false)
                            win.editingNodeId = ""
                            if (backend.isNodeWebApproved(id))
                                win.interactiveNodeId = id
                        }
                        onExitInteractive: () => {
                            if (win.interactiveNodeId === nodeId)
                                win.interactiveNodeId = ""
                        }
                        onRequestFocus: (id) => {
                            win.editingNodeId = ""
                            win.interactiveNodeId = ""
                            win.focusEditing = false
                            win.focusedNodeId = id
                        }
                        onStartEdgeDrag: (fromNode, fromSide, cx, cy) => edgeDragState.begin(fromNode, fromSide)
                        onUpdateEdgeDrag: (cx, cy) => edgeDragState.update(cx, cy)
                        onEndEdgeDrag: (cx, cy) => edgeDragState.end(cx, cy)
                        onRequestContextMenu: (id, sx, sy) => {
                            win.ctxCanvasX = sx
                            win.ctxCanvasY = sy
                            win.ctxNodeId = id
                            win.ctxEdgeId = ""
                            canvasContextMenu.popup(sx * win.zoom + win.panX, sy * win.zoom + win.panY)
                        }
                        onStartDuplicateDrag: (id) => {
                            dupGhost.rects = backend.selectedNodeRects()
                            dupGhost.dx = 0
                            dupGhost.dy = 0
                            dupGhost.active = true
                        }
                        onUpdateDuplicateDrag: (id, dx, dy, bypassSnap) => {
                            const s = backend.snapOffsetForNode(id, dx, dy, bypassSnap)
                            dupGhost.dx = s.dx
                            dupGhost.dy = s.dy
                        }
                        onEndDuplicateDrag: (id, dx, dy, bypassSnap) => {
                            const s = backend.snapOffsetForNode(id, dx, dy, bypassSnap)
                            dupGhost.active = false
                            dupGhost.rects = []
                            if (Math.hypot(s.dx, s.dy) > 4)
                                backend.duplicateSelectedWithOffset(s.dx, s.dy)
                        }
                        onCancelDuplicateDrag: () => {
                            dupGhost.active = false
                            dupGhost.rects = []
                        }
                    }
                }

                // Ctrl+Drag outline-only duplicate ghost preview layer
                Item {
                    id: dupGhost
                    objectName: "duplicateGhostOverlay"
                    z: 5
                    visible: active
                    x: win.panX
                    y: win.panY
                    scale: win.zoom
                    transformOrigin: Item.TopLeft

                    property bool active: false
                    property real dx: 0
                    property real dy: 0
                    property var rects: []

                    Repeater {
                        model: dupGhost.active ? dupGhost.rects : []
                        delegate: Canvas {
                            required property var modelData
                            x: modelData.x + dupGhost.dx
                            y: modelData.y + dupGhost.dy
                            width: modelData.w
                            height: modelData.h
                            onWidthChanged: requestPaint()
                            onHeightChanged: requestPaint()
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                const r = Math.min(Math.max(10, theme.radius), Math.min(width, height) * 0.5)
                                ctx.beginPath()
                                ctx.moveTo(r, 1)
                                ctx.lineTo(width - r, 1)
                                ctx.quadraticCurveTo(width - 1, 1, width - 1, r)
                                ctx.lineTo(width - 1, height - r)
                                ctx.quadraticCurveTo(width - 1, height - 1, width - r, height - 1)
                                ctx.lineTo(r, height - 1)
                                ctx.quadraticCurveTo(1, height - 1, 1, height - r)
                                ctx.lineTo(1, r)
                                ctx.quadraticCurveTo(1, 1, r, 1)
                                ctx.closePath()
                                ctx.fillStyle = Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.06)
                                ctx.fill()
                                ctx.strokeStyle = Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.72)
                                ctx.lineWidth = Math.max(1.0, 1.5 / Math.max(0.4, win.zoom))
                                ctx.setLineDash([6, 4])
                                ctx.stroke()
                            }
                            Connections { target: theme; function onChanged() { requestPaint() } }
                        }
                    }
                }

                // Draft edge & alignment guide overlay (above cards)
                EdgeCanvas {
                    id: draftEdgeCanvas
                    z: 5
                    anchors.fill: parent
                    canvasBackend: backend
                    panX: win.panX
                    panY: win.panY
                    zoom: win.zoom
                    accentColor: theme.accent
                    draftOnly: true
                    drawGuides: true
                    draftShowsNewCardGhost: true
                }

                // Marquee selection box
                Rectangle {
                    objectName: "marqueeBox"
                    z: 6
                    visible: bgMouse.marqueeing
                    x: Math.min(bgMouse.marqueeStartX, bgMouse.marqueeCurX)
                    y: Math.min(bgMouse.marqueeStartY, bgMouse.marqueeCurY)
                    width: Math.abs(bgMouse.marqueeCurX - bgMouse.marqueeStartX)
                    height: Math.abs(bgMouse.marqueeCurY - bgMouse.marqueeStartY)
                    color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.10)
                    border.width: 1
                    border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.65)
                    radius: Math.min(2, theme.radius)
                }

                // Empty state hint
                Rectangle {
                    z: 6
                    visible: backend.nodeCount === 0
                    anchors.centerIn: parent
                    width: emptyCol.implicitWidth + 48
                    height: emptyCol.implicitHeight + 40
                    radius: Math.max(12, theme.radius)
                    color: Qt.rgba(theme.surfaceElevated.r, theme.surfaceElevated.g, theme.surfaceElevated.b, 0.88)
                    border.width: 1
                    border.color: theme.surfaceBorder

                    ColumnLayout {
                        id: emptyCol
                        anchors.centerIn: parent
                        spacing: 12

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: qsTr("Start your canvas")
                            color: theme.foreground
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: qsTr("Press Space or double-click anywhere to add a card")
                            color: theme.foreground
                            opacity: 0.72
                            font.pixelSize: 13
                        }

                        Row {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 8
                            Repeater {
                                model: [
                                    { k: "Space", l: qsTr("Card") },
                                    { k: "G", l: qsTr("Group") },
                                    { k: "L", l: qsTr("Link") },
                                    { k: "?", l: qsTr("Shortcuts") }
                                ]
                                delegate: Row {
                                    required property var modelData
                                    spacing: 4
                                    Rectangle {
                                        width: kTxt.implicitWidth + 10
                                        height: 20
                                        radius: Math.min(4, theme.radius)
                                        color: theme.surface
                                        border.width: 1
                                        border.color: theme.surfaceBorder
                                        Text {
                                            id: kTxt
                                            anchors.centerIn: parent
                                            text: modelData.k
                                            color: theme.accent
                                            font.pixelSize: 11
                                            font.family: "monospace"
                                        }
                                    }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData.l
                                        color: theme.foreground
                                        opacity: 0.72
                                        font.pixelSize: 11
                                    }
                                }
                            }
                        }

                        Row {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 8
                            Button {
                                text: qsTr("New card")
                                highlighted: true
                                Material.roundedScale: Math.max(6, theme.radius)
                                contentItem: Text {
                                    text: qsTr("New card")
                                    color: theme.accentForeground
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                                onClicked: {
                                    const p = win.insertPoint()
                                    win.editingNodeId = backend.addTextNode(p.x, p.y, "")
                                }
                            }
                            Button {
                                text: qsTr("Open canvas…  Ctrl+O")
                                flat: true
                                Material.roundedScale: Math.max(6, theme.radius)
                                onClicked: win.requestOpen()
                            }
                        }
                    }
                }

                // Toast notification pill
                Rectangle {
                    id: toastPill
                    z: 960
                    anchors.top: parent.top
                    anchors.topMargin: 14
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: toastLbl.implicitWidth + 24
                    height: 30
                    radius: Math.max(8, theme.radius)
                    color: theme.surfaceElevated
                    border.width: 1
                    border.color: theme.accent
                    opacity: 0.0
                    visible: opacity > 0.01

                    Behavior on opacity { NumberAnimation { duration: 160 } }

                    Text {
                        id: toastLbl
                        anchors.centerIn: parent
                        text: win.toastText
                        color: theme.foreground
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }
                }

                // Icon-only floating bottom selection bar (multi-node & edge selection ONLY;
                // single-node controls live in the floating card/group header)
                Item {
                    id: bottomBarWrapper
                    z: 900
                    visible: (backend.selectedNodeCount >= 2 || backend.selectedEdgeCount > 0) && !win.editingActive && !win.focusActive
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 16
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: bottomSelectionBar.width
                    height: bottomSelectionBar.height

                    property bool colorOpen: false
                    onVisibleChanged: { if (!visible) colorOpen = false }

                    Rectangle {
                        id: bottomSelectionBar
                        objectName: "bottomSelectionBar"
                        height: 36
                        width: selRow.implicitWidth + 14
                        radius: Math.max(9, theme.radius)
                        color: theme.surfaceElevated
                        border.width: 1
                        border.color: theme.surfaceBorder

                        Row {
                            id: selRow
                            anchors.centerIn: parent
                            spacing: 4

                            // Color popover button (multi-node & edge)
                            Rectangle {
                                objectName: "barColorBtn"
                                width: 26; height: 26
                                radius: Math.min(5, theme.radius)
                                color: (bottomBarWrapper.colorOpen || barColorMouse.containsMouse)
                                       ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12) : "transparent"

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 12; height: 12; radius: 6
                                    readonly property color resolved: (backend.selectedColor !== "" && backend.selectedColor !== "mixed")
                                                                      ? theme.resolveNodeColor(backend.selectedColor) : Qt.rgba(0, 0, 0, 0)
                                    color: (backend.selectedColor !== "" && backend.selectedColor !== "mixed" && resolved.valid) ? resolved : theme.surfaceBorder
                                    border.width: 1.5
                                    border.color: (backend.selectedColor !== "" && backend.selectedColor !== "mixed" && resolved.valid) ? resolved : theme.mutedForeground
                                }

                                MouseArea {
                                    id: barColorMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    ToolTip.visible: containsMouse && !bottomBarWrapper.colorOpen
                                    ToolTip.text: qsTr("Color")
                                    onClicked: bottomBarWrapper.colorOpen = !bottomBarWrapper.colorOpen
                                }
                            }

                            Rectangle { width: 1; height: 16; anchors.verticalCenter: parent.verticalCenter; color: theme.surfaceBorder }

                            // Edge: Edit label icon
                            Rectangle {
                                objectName: "barEdgeLabelBtn"
                                visible: backend.selectedEdgeId !== ""
                                width: 26; height: 26
                                radius: Math.min(5, theme.radius)
                                color: barLabelMouse.containsMouse
                                       ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12) : "transparent"

                                Canvas {
                                    id: barLabelCanvas
                                    anchors.centerIn: parent
                                    width: 14; height: 14
                                    onPaint: {
                                        const ctx = getContext("2d")
                                        ctx.clearRect(0, 0, width, height)
                                        ctx.strokeStyle = theme.foreground
                                        ctx.lineWidth = 1.4
                                        ctx.lineCap = "round"
                                        ctx.lineJoin = "round"
                                        ctx.beginPath()
                                        ctx.moveTo(2.5, 11.5); ctx.lineTo(5, 11); ctx.lineTo(11.5, 4.5); ctx.lineTo(9.5, 2.5); ctx.lineTo(3, 9); ctx.closePath()
                                        ctx.stroke()
                                    }
                                    Connections { target: theme; function onChanged() { barLabelCanvas.requestPaint() } }
                                }

                                MouseArea {
                                    id: barLabelMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    ToolTip.visible: containsMouse
                                    ToolTip.text: qsTr("Edit label")
                                    onClicked: win.editingEdgeId = backend.selectedEdgeId
                                }
                            }

                            // Multi-node: Group icon
                            Rectangle {
                                objectName: "barGroupBtn"
                                visible: backend.selectedNodeCount >= 2
                                width: 26; height: 26
                                radius: Math.min(5, theme.radius)
                                color: barGroupMouse.containsMouse
                                       ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12) : "transparent"

                                Canvas {
                                    id: barGroupCanvas
                                    anchors.centerIn: parent
                                    width: 14; height: 14
                                    onPaint: {
                                        const ctx = getContext("2d")
                                        ctx.clearRect(0, 0, width, height)
                                        ctx.strokeStyle = theme.foreground
                                        ctx.lineWidth = 1.3
                                        ctx.setLineDash([2.5, 2])
                                        ctx.strokeRect(1.5, 1.5, 11, 11)
                                        ctx.setLineDash([])
                                        ctx.fillStyle = theme.foreground
                                        ctx.fillRect(4, 4, 2.5, 2.5)
                                        ctx.fillRect(7.5, 7.5, 2.5, 2.5)
                                    }
                                    Connections { target: theme; function onChanged() { barGroupCanvas.requestPaint() } }
                                }

                                MouseArea {
                                    id: barGroupMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    ToolTip.visible: containsMouse
                                    ToolTip.text: qsTr("Group")
                                    onClicked: {
                                        const p = win.insertPoint()
                                        backend.addGroupNode(p.x, p.y, "")
                                    }
                                }
                            }

                            // Multi-node: Duplicate icon
                            Rectangle {
                                objectName: "barDuplicateBtn"
                                visible: backend.selectedNodeCount >= 2
                                width: 26; height: 26
                                radius: Math.min(5, theme.radius)
                                color: barDupMouse.containsMouse
                                       ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12) : "transparent"

                                Canvas {
                                    id: barDupCanvas
                                    anchors.centerIn: parent
                                    width: 14; height: 14
                                    onPaint: {
                                        const ctx = getContext("2d")
                                        ctx.clearRect(0, 0, width, height)
                                        ctx.strokeStyle = theme.foreground
                                        ctx.lineWidth = 1.3
                                        ctx.lineJoin = "round"
                                        ctx.strokeRect(4.5, 4.5, 7.5, 7.5)
                                        ctx.beginPath()
                                        ctx.moveTo(2, 9.5); ctx.lineTo(2, 2); ctx.lineTo(9.5, 2)
                                        ctx.stroke()
                                    }
                                    Connections { target: theme; function onChanged() { barDupCanvas.requestPaint() } }
                                }

                                MouseArea {
                                    id: barDupMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    ToolTip.visible: containsMouse
                                    ToolTip.text: qsTr("Duplicate")
                                    onClicked: backend.duplicateSelected()
                                }
                            }

                            // Delete icon (multi-node & edge)
                            Rectangle {
                                objectName: "barDeleteBtn"
                                width: 26; height: 26
                                radius: Math.min(5, theme.radius)
                                color: barDelMouse.containsMouse ? theme.dangerBackground : "transparent"

                                Canvas {
                                    id: barDelCanvas
                                    anchors.centerIn: parent
                                    width: 14; height: 14
                                    property color col: barDelMouse.containsMouse ? theme.dangerForeground : theme.foreground
                                    onColChanged: requestPaint()
                                    onPaint: {
                                        const ctx = getContext("2d")
                                        ctx.clearRect(0, 0, width, height)
                                        ctx.strokeStyle = col
                                        ctx.lineWidth = 1.35
                                        ctx.lineCap = "round"
                                        ctx.lineJoin = "round"
                                        ctx.beginPath()
                                        ctx.moveTo(2.5, 4); ctx.lineTo(11.5, 4)
                                        ctx.moveTo(5, 4); ctx.lineTo(5, 2.5); ctx.lineTo(9, 2.5); ctx.lineTo(9, 4)
                                        ctx.moveTo(3.8, 4); ctx.lineTo(4.4, 11.8); ctx.lineTo(9.6, 11.8); ctx.lineTo(10.2, 4)
                                        ctx.moveTo(6, 6.2); ctx.lineTo(6, 9.8)
                                        ctx.moveTo(8, 6.2); ctx.lineTo(8, 9.8)
                                        ctx.stroke()
                                    }
                                    Connections { target: theme; function onChanged() { barDelCanvas.requestPaint() } }
                                }

                                MouseArea {
                                    id: barDelMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    ToolTip.visible: containsMouse
                                    ToolTip.text: qsTr("Delete")
                                    onClicked: backend.deleteSelected()
                                }
                            }
                        }
                    }

                    // Compact Color Popover for bottom bar
                    Rectangle {
                        objectName: "barColorPopover"
                        visible: bottomBarWrapper.colorOpen
                        anchors.bottom: bottomSelectionBar.top
                        anchors.bottomMargin: 6
                        anchors.horizontalCenter: bottomSelectionBar.horizontalCenter
                        width: barColorPopRow.implicitWidth + 14
                        height: 30
                        radius: Math.max(8, theme.radius)
                        color: theme.surfaceElevated
                        border.width: 1
                        border.color: theme.surfaceBorder

                        Row {
                            id: barColorPopRow
                            anchors.centerIn: parent
                            spacing: 5

                            Repeater {
                                model: [
                                    { code: "",  tip: qsTr("Clear color (0)") },
                                    { code: "1", tip: qsTr("Red (1)") },
                                    { code: "2", tip: qsTr("Orange (2)") },
                                    { code: "3", tip: qsTr("Yellow (3)") },
                                    { code: "4", tip: qsTr("Green (4)") },
                                    { code: "5", tip: qsTr("Cyan (5)") },
                                    { code: "6", tip: qsTr("Purple (6)") }
                                ]
                                delegate: Item {
                                    required property var modelData
                                    width: 18; height: 18
                                    anchors.verticalCenter: parent.verticalCenter
                                    readonly property bool activeColor: backend.selectedColor === modelData.code

                                    Rectangle {
                                        visible: parent.activeColor
                                        anchors.centerIn: parent
                                        width: 18; height: 18; radius: 9
                                        color: "transparent"
                                        border.width: 1.5
                                        border.color: theme.foreground
                                    }
                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 12; height: 12; radius: 6
                                        color: modelData.code === "" ? theme.surfaceBorder : theme.resolveNodeColor(modelData.code)
                                        border.width: 1
                                        border.color: theme.surfaceBorder
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        ToolTip.visible: containsMouse
                                        ToolTip.text: modelData.tip
                                        onClicked: {
                                            backend.setSelectedColor(modelData.code)
                                            bottomBarWrapper.colorOpen = false
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Inline Edge Label editor pill
                Rectangle {
                    z: 950
                    visible: win.editingEdgeId !== ""
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 20
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 280
                    height: 56
                    radius: Math.max(10, theme.radius)
                    color: theme.surfaceElevated
                    border.width: 1
                    border.color: theme.accent

                    TextField {
                        id: edgeLabelField
                        anchors.fill: parent
                        anchors.margins: 8
                        placeholderText: qsTr("Edge label")
                        text: backend.selectedEdgeLabel
                        selectionColor: theme.selectionBackground
                        selectedTextColor: theme.selectionForeground
                        palette.highlight: theme.selectionBackground
                        palette.highlightedText: theme.selectionForeground
                        onVisibleChanged: {
                            if (visible) {
                                text = backend.selectedEdgeLabel
                                forceActiveFocus()
                                selectAll()
                            }
                        }
                        onAccepted: {
                            backend.setEdgeLabel(win.editingEdgeId, text)
                            backend.autoSaveIfBacked()
                            win.editingEdgeId = ""
                        }
                        Keys.onEscapePressed: win.editingEdgeId = ""
                    }
                }

                // Minimap
                Minimap {
                    visible: win.minimapVisible
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.rightMargin: 16
                    anchors.bottomMargin: 16
                    panX: win.panX
                    panY: win.panY
                    zoom: win.zoom
                    viewportWidth: viewport.width
                    viewportHeight: viewport.height
                    onPanRequested: (nx, ny) => {
                        win.hasUserNavigated = true
                        win.stopCameraAnimation()
                        win.panX = nx
                        win.panY = ny
                    }
                }

                // Focus / Fullscreen Card Overlay
                Rectangle {
                    id: focusOverlay
                    objectName: "focusOverlay"
                    z: 1600
                    visible: win.focusActive
                    anchors.fill: parent
                    color: Qt.rgba(0, 0, 0, theme.light ? 0.36 : 0.62)

                    property int _rev: 0
                    property var focusedData: {
                        const _r = _rev
                        if (!win.focusActive)
                            return null
                        const count = backend.nodeModel.rowCount()
                        for (let i = 0; i < count; ++i) {
                            const idx = backend.nodeModel.index(i, 0)
                            const id = backend.nodeModel.data(idx, 257) // IdRole
                            if (id === win.focusedNodeId) {
                                return {
                                    id: id,
                                    type: backend.nodeModel.data(idx, 258),
                                    color: backend.nodeModel.data(idx, 263),
                                    text: backend.nodeModel.data(idx, 265),
                                    file: backend.nodeModel.data(idx, 266),
                                    subpath: backend.nodeModel.data(idx, 267),
                                    url: backend.nodeModel.data(idx, 268),
                                    label: backend.nodeModel.data(idx, 269),
                                    shortId: backend.nodeModel.data(idx, 272)
                                }
                            }
                        }
                        return null
                    }
                    Connections {
                        target: backend
                        function onGraphChanged() { focusOverlay._rev++ }
                        function onLinkedFilesChanged() { focusOverlay._rev++ }
                        function onTrustChanged() { focusOverlay._rev++ }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: win.focusedNodeId = ""
                    }

                    Rectangle {
                        id: focusCard
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 64, 980)
                        height: Math.min(parent.height - 64, 860)
                        radius: Math.max(12, theme.radius)
                        color: theme.canvasBackground
                        border.width: 1.5
                        border.color: {
                            const d = focusOverlay.focusedData
                            if (d && d.color !== "") {
                                const c = theme.resolveNodeColor(d.color)
                                if (c.valid) return c
                            }
                            return theme.foreground
                        }

                        // Swallow clicks inside the card
                        MouseArea { anchors.fill: parent }

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 0

                            // Header bar
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 42
                                color: theme.surfaceElevated
                                radius: Math.max(12, theme.radius)

                                Rectangle {
                                    anchors.bottom: parent.bottom
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: 1
                                    color: theme.surfaceBorder
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 16
                                    anchors.rightMargin: 10
                                    spacing: 8

                                    Text {
                                        text: {
                                            const d = focusOverlay.focusedData
                                            if (!d) return ""
                                            if (d.type === "link") return d.url
                                            if (d.type === "file") return d.file + d.subpath
                                            return qsTr("Focus card")
                                        }
                                        color: theme.foreground
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideMiddle
                                        Layout.fillWidth: true
                                    }

                                    Rectangle {
                                        visible: focusOverlay.focusedData !== null && focusOverlay.focusedData.shortId !== ""
                                        Layout.preferredWidth: fIdLbl.implicitWidth + 10
                                        Layout.preferredHeight: 22
                                        radius: Math.min(4, theme.radius)
                                        color: theme.surface
                                        border.width: 1
                                        border.color: theme.surfaceBorder
                                        Text {
                                            id: fIdLbl
                                            anchors.centerIn: parent
                                            text: focusOverlay.focusedData ? "#" + focusOverlay.focusedData.shortId : ""
                                            color: theme.mutedForeground
                                            font.pixelSize: 11
                                            font.family: "monospace"
                                        }
                                    }

                                    ToolButton {
                                        objectName: "focusEditBtn"
                                        visible: focusOverlay.focusedData !== null && focusOverlay.focusedData.type === "text"
                                        implicitWidth: 28
                                        implicitHeight: 28
                                        Material.roundedScale: Math.max(4, theme.radius)
                                        ToolTip.visible: hovered
                                        ToolTip.text: win.focusEditing ? qsTr("Done (Esc)") : qsTr("Edit")
                                        contentItem: Text {
                                            text: win.focusEditing ? "✓" : "✎"
                                            color: win.focusEditing ? theme.accent : theme.foreground
                                            font.pixelSize: 13
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                        onClicked: {
                                            if (win.focusEditing && focusOverlay.focusedData !== null) {
                                                backend.setNodeText(focusOverlay.focusedData.id, focusMdEditor.editorItem.text)
                                                backend.autoSaveIfBacked()
                                            }
                                            win.focusEditing = !win.focusEditing
                                        }
                                    }

                                    ToolButton {
                                        objectName: "focusCloseBtn"
                                        implicitWidth: 28
                                        implicitHeight: 28
                                        Material.roundedScale: Math.max(4, theme.radius)
                                        ToolTip.visible: hovered
                                        ToolTip.text: qsTr("Close (Esc)")
                                        contentItem: Text {
                                            text: "✕"
                                            color: theme.foreground
                                            font.pixelSize: 13
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                        onClicked: {
                                            if (win.focusEditing && focusOverlay.focusedData !== null) {
                                                backend.setNodeText(focusOverlay.focusedData.id, focusMdEditor.editorItem.text)
                                                backend.autoSaveIfBacked()
                                            }
                                            win.focusEditing = false
                                            win.focusedNodeId = ""
                                        }
                                    }
                                }
                            }

                            // Content area
                            Item {
                                id: focusContent
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true

                                readonly property var d: focusOverlay.focusedData
                                readonly property bool canWeb: typeof webEngineAvailable !== "undefined" && webEngineAvailable === true
                                readonly property bool isLiveLink: d !== null && d.type === "link" && /^https?:\/\/[^\/\s]+/i.test(d.url)
                                readonly property bool isLiveTextHtml: d !== null && d.type === "text" && backend.textNeedsWebView(d.text)
                                readonly property string fKind: d !== null && d.type === "file" ? backend.fileKind(d.file) : ""
                                readonly property string fUrl: d !== null && d.type === "file" ? backend.resolveFileUrl(d.file) : ""
                                readonly property bool isWebFile: (fKind === "html" || fKind === "pdf") && fUrl !== ""

                                // Scrollable rich markdown text (view mode)
                                Flickable {
                                    visible: !win.focusEditing && focusContent.d !== null && focusContent.d.type === "text" && !(focusContent.isLiveTextHtml && focusContent.canWeb)
                                    anchors.fill: parent
                                    anchors.margins: 24
                                    clip: true
                                    contentWidth: width
                                    contentHeight: focusTextView.implicitHeight

                                    Text {
                                        id: focusTextView
                                        width: parent.width
                                        text: focusContent.d !== null && focusContent.d.type === "text"
                                              ? backend.renderMarkdownRichText(focusContent.d.text, win.richPalette, true)
                                              : ""
                                        textFormat: Text.RichText
                                        color: theme.foreground
                                        linkColor: theme.accent
                                        font.pixelSize: 16
                                        wrapMode: Text.Wrap
                                        onLinkActivated: (link) => {
                                            if (focusContent.d !== null)
                                                backend.activateLink(focusContent.d.id, link)
                                        }
                                        HoverHandler {
                                            cursorShape: focusTextView.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        }
                                    }
                                }

                                // Live Preview Markdown Editor (Focus edit mode)
                                LiveMarkdownEditor {
                                    id: focusMdEditor
                                    objectName: "focusMarkdownEditor"
                                    z: 5
                                    visible: win.focusEditing && focusContent.d !== null && focusContent.d.type === "text"
                                    anchors.fill: parent
                                    anchors.margins: 20
                                    text: ""
                                    foreground: theme.foreground
                                    muted: theme.mutedForeground
                                    accent: theme.accent
                                    codeBackground: theme.light ? Qt.rgba(0, 0, 0, 0.06) : Qt.rgba(1, 1, 1, 0.09)
                                    codeForeground: theme.codeForeground
                                    selectionBackground: theme.selectionBackground
                                    selectionForeground: theme.selectionForeground
                                    surfaceColor: theme.surfaceElevated
                                    borderColor: theme.surfaceBorder
                                    hoverColor: theme.surface
                                    basePixelSize: 16
                                    focusOnShow: false

                                    Connections {
                                        target: backend
                                        function onFlushEditorsRequested() {
                                            if (win.focusEditing && focusContent.d !== null && focusContent.d.type === "text")
                                                backend.setNodeText(focusContent.d.id, focusMdEditor.editorItem.text)
                                        }
                                    }

                                    onVisibleChanged: {
                                        if (visible && focusContent.d !== null) {
                                            setContent(focusContent.d.text)
                                            forceEditFocus()
                                        }
                                    }
                                    onTextEdited: (currentText) => {
                                        if (win.focusEditing && focusContent.d !== null) {
                                            backend.setNodeText(focusContent.d.id, currentText)
                                            backend.autoSaveIfBacked()
                                        }
                                    }
                                    onCommitRequested: (currentText) => {
                                        if (focusContent.d !== null) {
                                            backend.setNodeText(focusContent.d.id, currentText)
                                            backend.autoSaveIfBacked()
                                        }
                                        win.focusEditing = false
                                    }
                                    onCancelRequested: (currentText) => {
                                        if (focusContent.d !== null) {
                                            backend.setNodeText(focusContent.d.id, currentText)
                                            backend.autoSaveIfBacked()
                                        }
                                        win.focusEditing = false
                                    }
                                }

                                // Safe placeholder for unapproved web/HTML/PDF cards in Focus mode
                                Rectangle {
                                    id: focusSafePlaceholder
                                    objectName: "focusSafePlaceholder"
                                    visible: !win.focusEditing && focusContent.d !== null && focusContent.canWeb && !backend.isNodeWebApproved(focusContent.d.id) && (focusContent.isLiveLink || focusContent.isLiveTextHtml || focusContent.isWebFile)
                                    anchors.centerIn: parent
                                    width: Math.min(parent.width - 64, 420)
                                    implicitHeight: safeCol.implicitHeight + 48
                                    radius: Math.max(10, theme.radius)
                                    color: theme.surfaceElevated
                                    border.width: 1
                                    border.color: theme.surfaceBorder

                                    ColumnLayout {
                                        id: safeCol
                                        anchors.centerIn: parent
                                        width: parent.width - 48
                                        spacing: 12

                                        Text {
                                            Layout.fillWidth: true
                                            horizontalAlignment: Text.AlignHCenter
                                            text: focusContent.d ? (focusContent.d.url || focusContent.d.file || qsTr("HTML card")) : ""
                                            color: theme.foreground
                                            font.pixelSize: 15
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideMiddle
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            horizontalAlignment: Text.AlignHCenter
                                            text: qsTr("Preview paused")
                                            color: theme.mutedForeground
                                            font.pixelSize: 13
                                        }

                                        Button {
                                            objectName: "focusInteractButton"
                                            Layout.alignment: Qt.AlignHCenter
                                            text: qsTr("Interact")
                                            highlighted: true
                                            Material.roundedScale: Math.max(6, theme.radius)
                                            onClicked: {
                                                if (focusContent.d !== null)
                                                    backend.approveNodeWebForSession(focusContent.d.id)
                                            }
                                        }
                                    }
                                }

                                // Live WebView (link card, live HTML card, or HTML/PDF file)
                                Loader {
                                    id: focusWebLoader
                                    visible: !win.focusEditing
                                    active: win.focusActive && !win.focusEditing && focusContent.d !== null && focusContent.canWeb && backend.isNodeWebApproved(focusContent.d.id) && (focusContent.isLiveLink || focusContent.isLiveTextHtml || focusContent.isWebFile)
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    source: "qrc:/WebCardView.qml"

                                    Binding { target: focusWebLoader.item; property: "nodeId"; value: focusContent.d ? focusContent.d.id : ""; when: focusWebLoader.item !== null }
                                    Binding { target: focusWebLoader.item; property: "urlString"; value: focusContent.isLiveLink ? focusContent.d.url : (focusContent.isWebFile ? focusContent.fUrl : ""); when: focusWebLoader.item !== null }
                                    Binding { target: focusWebLoader.item; property: "htmlContent"; value: focusContent.isLiveTextHtml ? backend.renderWebCardHtml(focusContent.d.text, win.richPalette) : ""; when: focusWebLoader.item !== null }
                                    Binding { target: focusWebLoader.item; property: "baseUrl"; value: backend.canvasBaseUrl(); when: focusWebLoader.item !== null }
                                    Binding { target: focusWebLoader.item; property: "interactive"; value: true; when: focusWebLoader.item !== null }
                                }

                                // File image preview
                                Image {
                                    visible: focusContent.d !== null && focusContent.d.type === "file" && (focusContent.fKind === "image" || focusContent.fKind === "gif")
                                    anchors.fill: parent
                                    anchors.margins: 16
                                    source: visible ? focusContent.fUrl : ""
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                }

                                // File video / audio player in Focus mode
                                Loader {
                                    id: focusMediaLoader
                                    objectName: "focusMediaLoader"
                                    active: win.focusActive && focusContent.d !== null && focusContent.d.type === "file" && (focusContent.fKind === "video" || focusContent.fKind === "audio") && focusContent.fUrl !== ""
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    source: "qrc:/MediaCardView.qml"

                                    Binding { target: focusMediaLoader.item; property: "sourceUrl"; value: focusContent.fUrl; when: focusMediaLoader.item !== null }
                                    Binding { target: focusMediaLoader.item; property: "title"; value: focusContent.d ? focusContent.d.file.split("/").pop() : ""; when: focusMediaLoader.item !== null }
                                    Binding { target: focusMediaLoader.item; property: "isAudio"; value: focusContent.fKind === "audio"; when: focusMediaLoader.item !== null }
                                    Binding { target: focusMediaLoader.item; property: "interactive"; value: true; when: focusMediaLoader.item !== null }
                                }

                                // File markdown / plain text preview
                                Flickable {
                                    visible: focusContent.d !== null && focusContent.d.type === "file" && (focusContent.fKind === "markdown" || focusContent.fKind === "text")
                                    anchors.fill: parent
                                    anchors.margins: 24
                                    clip: true
                                    contentWidth: width
                                    contentHeight: focusFileText.implicitHeight

                                    Text {
                                        id: focusFileText
                                        width: parent.width
                                        readonly property string raw: visible && focusContent.d !== null
                                                                      ? backend.readFileContent(focusContent.d.file, focusContent.d.subpath) : ""
                                        text: focusContent.fKind === "markdown"
                                              ? backend.renderMarkdownRichText(raw, win.richPalette, false)
                                              : raw
                                        textFormat: focusContent.fKind === "markdown" ? Text.RichText : Text.PlainText
                                        color: theme.foreground
                                        linkColor: theme.accent
                                        font.pixelSize: focusContent.fKind === "markdown" ? 16 : 14
                                        font.family: focusContent.fKind === "text" ? "monospace" : ""
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }
                        }
                    }
                }

                // Search overlay
                SearchOverlay {
                    id: searchOverlay
                    visible: win.searchOpen
                    anchors.top: parent.top
                    anchors.topMargin: 16
                    anchors.horizontalCenter: parent.horizontalCenter
                    onCloseRequested: {
                        win.searchOpen = false
                        viewport.forceActiveFocus()
                    }
                    onNodePreviewed: (nodeId) => win.focusNode(nodeId)
                    onNodePicked: (nodeId) => win.focusNode(nodeId)
                }

                // Context menu
                Menu {
                    id: canvasContextMenu
                    Material.roundedScale: Math.max(6, theme.radius)

                    MenuItem {
                        visible: win.ctxNodeId === "" && win.ctxEdgeId === ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("New text card")
                        onTriggered: win.editingNodeId = backend.addTextNode(win.ctxCanvasX, win.ctxCanvasY, "")
                    }
                    MenuItem {
                        visible: win.ctxNodeId === "" && win.ctxEdgeId === ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("New group")
                        onTriggered: win.editingNodeId = backend.addGroupNode(win.ctxCanvasX, win.ctxCanvasY, "")
                    }
                    MenuItem {
                        visible: win.ctxNodeId === "" && win.ctxEdgeId === ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("New link card")
                        onTriggered: win.editingNodeId = backend.addLinkNode(win.ctxCanvasX, win.ctxCanvasY, "https://")
                    }
                    MenuItem {
                        visible: win.ctxNodeId === "" && win.ctxEdgeId === ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("Paste")
                        onTriggered: backend.pasteFromClipboard(win.ctxCanvasX, win.ctxCanvasY)
                    }
                    MenuItem {
                        visible: win.ctxNodeId === "" && win.ctxEdgeId === ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("Tidy layout")
                        onTriggered: backend.tidyLayout()
                    }
                    MenuItem {
                        visible: backend.externalAssetCount > 0
                        height: visible ? implicitHeight : 0
                        text: qsTr("Collect External Assets")
                        onTriggered: backend.collectExternalAssets()
                    }
                    MenuItem {
                        visible: win.ctxNodeId !== ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("Edit")
                        onTriggered: win.editingNodeId = win.ctxNodeId
                    }
                    MenuItem {
                        visible: win.ctxNodeId !== ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("Copy ID") + " (#" + win.ctxNodeId.slice(0, 6) + ")"
                        onTriggered: backend.copyTextToClipboard(win.ctxNodeId.slice(0, 6))
                    }
                    MenuItem {
                        visible: win.ctxNodeId !== ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("Branch connected card")
                        onTriggered: {
                            const id = backend.branchFromSelected()
                            if (id !== "") win.editingNodeId = id
                        }
                    }
                    MenuItem {
                        visible: win.ctxNodeId !== ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("Duplicate")
                        onTriggered: backend.duplicateSelected()
                    }
                    MenuItem {
                        visible: win.ctxEdgeId !== ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("Edit label")
                        onTriggered: win.editingEdgeId = win.ctxEdgeId
                    }
                    MenuItem {
                        visible: win.ctxEdgeId !== ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("Cycle arrows")
                        onTriggered: backend.cycleEdgeArrows(win.ctxEdgeId)
                    }
                    MenuItem {
                        visible: win.ctxEdgeId !== ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("Reverse direction")
                        onTriggered: backend.reverseEdge(win.ctxEdgeId)
                    }
                    MenuItem {
                        visible: win.ctxNodeId !== "" || win.ctxEdgeId !== ""
                        height: visible ? implicitHeight : 0
                        text: qsTr("Delete")
                        onTriggered: backend.deleteSelected()
                    }
                }
            }
        }

        ShortcutOverlay {
            visible: win.helpVisible
            onCloseRequested: win.helpVisible = false
        }
    }

    Dialog {
        id: discardDialog
        anchors.centerIn: parent
        modal: true
        title: qsTr("Unsaved Changes")
        Material.roundedScale: Math.max(10, theme.radius)
        standardButtons: Dialog.Discard | Dialog.Cancel

        Label {
            text: qsTr("You have unsaved changes. Discard them?")
        }

        onDiscarded: {
            if (win.pendingAction === "quit") {
                backend.newCanvas()
                backend.autoSavePaused = false
                Qt.quit()
            } else if (win.pendingAction === "new") {
                backend.newCanvas()
                backend.autoSavePaused = false
            } else if (win.pendingAction === "open") {
                backend.openFile()
            } else {
                backend.autoSavePaused = false
            }
            win.pendingAction = ""
        }
        onRejected: {
            win.pendingAction = ""
            backend.autoSavePaused = false
        }
    }
}
