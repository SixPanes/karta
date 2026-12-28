import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import "qrc:/markdowneditor"

Item {
    id: root

    required property string nodeId
    required property string nodeType
    required property real nodeX
    required property real nodeY
    required property real nodeWidth
    required property real nodeHeight
    required property string nodeColor
    required property string resolvedColor
    required property string nodeText
    required property string nodeFile
    required property string nodeSubpath
    required property string nodeUrl
    required property string nodeLabel
    required property string nodeBackground
    required property string nodeBackgroundStyle
    required property string shortId
    required property bool isSelected
    property bool isSingleSelected: false
    required property int zOrder

    required property real zoom
    required property real panX
    required property real panY
    required property real viewportWidth
    required property real viewportHeight
    required property var richPalette
    required property bool isEditing
    required property bool isInteractive
    signal requestEdit(string id)
    signal finishEdit()
    signal requestInteractive(string id)
    signal exitInteractive()
    signal requestFocus(string id)
    signal startEdgeDrag(string fromNode, string fromSide, real canvasX, real canvasY)
    signal updateEdgeDrag(real canvasX, real canvasY)
    signal endEdgeDrag(real canvasX, real canvasY)
    signal requestContextMenu(string id, real sceneX, real sceneY)
    signal startDuplicateDrag(string id)
    signal updateDuplicateDrag(string id, real dx, real dy, bool bypassSnap)
    signal endDuplicateDrag(string id, real dx, real dy, bool bypassSnap)
    signal cancelDuplicateDrag()

    property bool fullHeightPreview: false
    readonly property real contentPreferredHeight: {
        if (nodeType === "text" && !hasLiveHtml)
            return Math.max(nodeHeight, textView.implicitHeight + 28)
        if (nodeType === "file")
            return Math.max(nodeHeight, fileTextView.implicitHeight + 52)
        return nodeHeight
    }

    x: nodeX
    y: nodeY
    width: nodeWidth
    height: (!isGroup && fullHeightPreview && !isEditing) ? contentPreferredHeight : nodeHeight
    z: fullHeightPreview ? zOrder + 650 : (isSelected ? zOrder + 500 : zOrder)

    readonly property bool isGroup: nodeType === "group"
    readonly property int cornerRadius: Math.max(10, theme.radius)
    readonly property real invScale: 1.0 / Math.max(0.55, Math.min(1.8, zoom))
    readonly property real headerScale: 1.0 / Math.max(0.35, Math.min(1.6, zoom))
    readonly property bool canUseWeb: typeof webEngineAvailable !== "undefined" && webEngineAvailable === true
    readonly property bool hasLiveHtml: nodeType === "text" && backend.textNeedsWebView(nodeText)
    readonly property bool inViewport: {
        if (viewportWidth <= 0 || viewportHeight <= 0 || zoom <= 0)
            return true
        const pad = 300.0 / zoom
        const vx1 = -panX / zoom - pad
        const vy1 = -panY / zoom - pad
        const vx2 = (-panX + viewportWidth) / zoom + pad
        const vy2 = (-panY + viewportHeight) / zoom + pad
        return (nodeX + nodeWidth >= vx1) && (nodeX <= vx2) && (nodeY + nodeHeight >= vy1) && (nodeY <= vy2)
    }
    property bool hovered: nodeHover.hovered
    property bool forceSourcePreview: false
    property bool liveLinkPreview: true
    property bool isFocused: false
    property bool testWebPreviewMode: false
    property int _trustRev: 0
    readonly property bool webApproved: {
        const _t = _trustRev
        return backend.isNodeWebApproved(root.nodeId)
    }
    Connections {
        target: backend
        function onTrustChanged() { root._trustRev++ }
        function onFlushEditorsRequested() {
            if (root.isEditing && root.nodeType === "text")
                backend.setNodeText(root.nodeId, textEditor.editorItem.text)
            else if (root.isEditing && root.nodeType === "link")
                backend.setNodeUrl(root.nodeId, urlEditor.text)
        }
    }
    readonly property color themedNodeColor: {
        const _c = theme.colors
        return theme.resolveNodeColor(root.nodeColor)
    }
    readonly property bool hasNodeColor: root.nodeColor !== "" && themedNodeColor.valid

    // Subtle drop shadow for non-group cards
    Rectangle {
        visible: !root.isGroup
        x: 0
        y: 2
        width: parent.width
        height: parent.height
        radius: root.cornerRadius
        color: Qt.rgba(0, 0, 0, theme.light ? 0.08 : 0.28)
    }

    // Soft translucent outer glow when selected / interactive
    Rectangle {
        objectName: "selectionGlow"
        visible: root.isSelected || root.isInteractive
        anchors.fill: parent
        anchors.margins: -6
        radius: root.cornerRadius + 6
        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)
    }

    // Crisp 2px bright foreground outer selection / interactive ring
    Rectangle {
        objectName: "selectionRing"
        visible: root.isSelected || root.isInteractive
        anchors.fill: parent
        anchors.margins: -4
        radius: root.cornerRadius + 4
        color: "transparent"
        border.width: 2
        border.color: theme.foreground
    }

    // Card / Group background
    Rectangle {
        id: surface
        objectName: "cardSurface"
        anchors.fill: parent
        radius: root.cornerRadius
        color: root.isGroup ? theme.groupSurface : theme.canvasBackground
        border.width: root.hasNodeColor ? 1.5 : 1
        border.color: {
            if (root.hasNodeColor)
                return root.themedNodeColor
            if (root.hovered)
                return Qt.lighter(theme.surfaceBorder, theme.light ? 0.88 : 1.25)
            return theme.surfaceBorder
        }

        // Group optional background image clipped to rounded bounds
        Item {
            visible: root.isGroup && root.nodeBackground !== ""
            anchors.fill: parent
            anchors.margins: 1
            clip: true

            Image {
                anchors.fill: parent
                source: root.isGroup && root.nodeBackground !== "" ? backend.resolveFileUrl(root.nodeBackground) : ""
                opacity: theme.light ? 0.22 : 0.18
                asynchronous: true
                fillMode: {
                    if (root.nodeBackgroundStyle === "ratio") return Image.PreserveAspectFit
                    if (root.nodeBackgroundStyle === "repeat") return Image.Tile
                    return Image.PreserveAspectCrop
                }
            }
        }
    }

    HoverHandler {
        id: nodeHover
    }

    // Drag, select, and context-menu handler
    MouseArea {
        id: dragArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        enabled: !root.isEditing && !root.isInteractive
        property real pressSceneX: 0
        property real pressSceneY: 0
        property bool dragging: false
        property bool dupDragging: false
        property bool forwardedToEdge: false
        property double lastClickMs: 0
        property int clickStreak: 0

        onClicked: (mouse) => {
            if (mouse.button !== Qt.LeftButton || !root.isGroup || forwardedToEdge)
                return
            const now = Date.now()
            if (now - lastClickMs < 450)
                clickStreak += 1
            else
                clickStreak = 1
            lastClickMs = now
            if (clickStreak >= 3) {
                clickStreak = 0
                backend.selectGroupWithContents(root.nodeId)
            }
        }

        onPressed: (mouse) => {
            const pt = mapToItem(root.parent, mouse.x, mouse.y)
            forwardedToEdge = false

            if (mouse.button === Qt.RightButton) {
                if (!root.isSelected)
                    backend.selectNode(root.nodeId, false)
                root.requestContextMenu(root.nodeId, pt.x, pt.y)
                mouse.accepted = true
                return
            }

            if (root.isGroup) {
                const inLabel = mouse.x >= groupLabelPill.x && mouse.x <= groupLabelPill.x + groupLabelPill.width
                             && mouse.y >= groupLabelPill.y && mouse.y <= groupLabelPill.y + groupLabelPill.height
                if (!inLabel) {
                    const hitEdge = backend.hitTestEdge(pt.x, pt.y, 10.0 / root.zoom)
                    if (hitEdge !== "") {
                        forwardedToEdge = true
                        backend.selectEdge(hitEdge, (mouse.modifiers & Qt.ShiftModifier) !== 0)
                        mouse.accepted = true
                        return
                    }
                }
            }

            const additive = (mouse.modifiers & Qt.ShiftModifier) !== 0
            const ctrlHeld = (mouse.modifiers & Qt.ControlModifier) !== 0
            if (!root.isSelected) {
                backend.selectNode(root.nodeId, additive)
            } else if (additive && !ctrlHeld) {
                backend.selectNode(root.nodeId, true)
            }
            pressSceneX = pt.x
            pressSceneY = pt.y
            dragging = false
            dupDragging = ctrlHeld
            mouse.accepted = true
        }

        onPositionChanged: (mouse) => {
            if (!(mouse.buttons & Qt.LeftButton) || forwardedToEdge)
                return
            const pt = mapToItem(root.parent, mouse.x, mouse.y)
            const dx = pt.x - pressSceneX
            const dy = pt.y - pressSceneY
            if (!dragging && (Math.abs(dx) > 2 || Math.abs(dy) > 2)) {
                dragging = true
                if (dupDragging)
                    root.startDuplicateDrag(root.nodeId)
                else
                    backend.beginMove(root.nodeId, !(mouse.modifiers & Qt.AltModifier))
            }
            if (dragging) {
                if (dupDragging)
                    root.updateDuplicateDrag(root.nodeId, dx, dy, (mouse.modifiers & Qt.AltModifier) !== 0)
                else
                    backend.updateMove(dx, dy, (mouse.modifiers & Qt.AltModifier) !== 0)
            }
        }

        onReleased: (mouse) => {
            if (dragging) {
                if (dupDragging) {
                    const pt = mapToItem(root.parent, mouse.x, mouse.y)
                    root.endDuplicateDrag(root.nodeId, pt.x - pressSceneX, pt.y - pressSceneY, (mouse.modifiers & Qt.AltModifier) !== 0)
                } else {
                    backend.endMove()
                }
                dragging = false
            }
            dupDragging = false
            forwardedToEdge = false
        }

        onCanceled: {
            if (dragging) {
                if (dupDragging)
                    root.cancelDuplicateDrag()
                else
                    backend.endMove()
                dragging = false
            }
            dupDragging = false
            forwardedToEdge = false
        }

        onDoubleClicked: (mouse) => {
            if (mouse.button !== Qt.LeftButton)
                return
            if (root.isGroup) {
                const inLabel = mouse.x >= groupLabelPill.x && mouse.x <= groupLabelPill.x + groupLabelPill.width
                             && mouse.y >= groupLabelPill.y && mouse.y <= groupLabelPill.y + groupLabelPill.height
                if (!inLabel) {
                    const pt = mapToItem(root.parent, mouse.x, mouse.y)
                    const hitEdge = backend.hitTestEdge(pt.x, pt.y, 10.0 / root.zoom)
                    if (hitEdge !== "") {
                        backend.selectEdge(hitEdge, false)
                        return
                    }
                }
            }
            if (root.nodeType === "link" && root.canUseWeb && root.liveLinkPreview && /^https?:\/\/[^\/\s]+/i.test(root.nodeUrl)) {
                root.requestInteractive(root.nodeId)
                return
            }
            root.requestEdit(root.nodeId)
        }
    }

    // GROUP CONTENT
    Item {
        visible: root.isGroup
        anchors.fill: parent

        Rectangle {
            id: groupLabelPill
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.margins: 8
            width: Math.min(parent.width - 16, groupLabelText.implicitWidth + 18)
            height: 26
            radius: Math.min(6, root.cornerRadius)
            color: root.hasNodeColor ? root.themedNodeColor : theme.surfaceElevated
            border.width: root.hasNodeColor ? 0 : 1
            border.color: theme.surfaceBorder

            Text {
                id: groupLabelText
                visible: !root.isEditing
                anchors.centerIn: parent
                width: Math.min(implicitWidth, root.width - 34)
                text: root.nodeLabel !== "" ? root.nodeLabel : qsTr("Group")
                color: root.hasNodeColor ? theme.contrastForeground(root.themedNodeColor) : theme.foreground
                font.pixelSize: 13
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }

            TextInput {
                id: groupLabelInput
                visible: root.isEditing
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                verticalAlignment: TextInput.AlignVCenter
                color: root.hasNodeColor ? theme.contrastForeground(root.themedNodeColor) : theme.foreground
                selectionColor: theme.selectionBackground
                selectedTextColor: theme.selectionForeground
                palette.highlight: theme.selectionBackground
                palette.highlightedText: theme.selectionForeground
                font.pixelSize: 13
                font.weight: Font.DemiBold
                selectByMouse: true
                text: root.nodeLabel

                onVisibleChanged: {
                    if (visible) {
                        text = root.nodeLabel
                        forceActiveFocus()
                        selectAll()
                    }
                }
                onAccepted: {
                    backend.setNodeLabel(root.nodeId, text)
                    backend.autoSaveIfBacked()
                    root.finishEdit()
                }
                Keys.onEscapePressed: {
                    backend.setNodeLabel(root.nodeId, text)
                    backend.autoSaveIfBacked()
                    root.finishEdit()
                }
                onActiveFocusChanged: {
                    if (!activeFocus && root.isEditing) {
                        backend.setNodeLabel(root.nodeId, text)
                        backend.autoSaveIfBacked()
                        root.finishEdit()
                    }
                }
            }
        }
    }

    // TEXT CARD CONTENT
    Item {
        visible: root.nodeType === "text"
        anchors.fill: parent
        anchors.margins: root.hasLiveHtml && !root.forceSourcePreview && root.canUseWeb && !root.isEditing ? 4 : 12

        readonly property bool showLiveWeb: !root.isEditing && root.hasLiveHtml && !root.forceSourcePreview && root.canUseWeb && root.webApproved

        // Live HTML / iframe / SVG codeblock view
        Loader {
            id: textWebLoader
            visible: parent.showLiveWeb
            active: parent.showLiveWeb && root.inViewport
            anchors.fill: parent
            source: "qrc:/WebCardView.qml"

            Binding { target: textWebLoader.item; property: "nodeId"; value: root.nodeId; when: textWebLoader.item !== null }
            Binding { target: textWebLoader.item; property: "htmlContent"; value: (backend.linkedFileRevision >= 0) ? backend.renderWebCardHtml(root.nodeText, root.richPalette) : ""; when: textWebLoader.item !== null }
            Binding { target: textWebLoader.item; property: "baseUrl"; value: backend.canvasBaseUrl(); when: textWebLoader.item !== null }
            Binding { target: textWebLoader.item; property: "interactive"; value: root.isInteractive; when: textWebLoader.item !== null }
        }

        // Rich Markdown view (md4c -> Text.RichText)
        Flickable {
            id: textFlick
            visible: !root.isEditing && !parent.showLiveWeb
            anchors.fill: parent
            clip: true
            interactive: root.isInteractive
            contentWidth: width
            contentHeight: textView.implicitHeight

            Text {
                id: textView
                objectName: "cardTextView"
                width: textFlick.width
                text: root.nodeText !== ""
                      ? ((backend.linkedFileRevision >= 0) ? backend.renderMarkdownRichText(root.nodeText, root.richPalette, true) : "")
                      : qsTr("Double-click to edit")
                textFormat: root.nodeText !== "" ? Text.RichText : Text.PlainText
                color: root.nodeText !== "" ? theme.foreground : theme.mutedForeground
                linkColor: theme.accent
                font.pixelSize: 16
                wrapMode: Text.Wrap
                onLinkActivated: (link) => backend.activateLink(root.nodeId, link)

                HoverHandler {
                    cursorShape: textView.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor
                }
            }
        }

        // Hover/selected action pills for live HTML cards only (never overlap plain text cards)
        Row {
            visible: !root.isEditing && !root.isInteractive && (root.hovered || root.isSelected) && root.hasLiveHtml
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 4
            spacing: 4
            z: 5

            Rectangle {
                visible: root.hasLiveHtml && !root.webApproved && root.canUseWeb
                width: htmlApproveLbl.implicitWidth + 12
                height: 20
                radius: Math.min(4, root.cornerRadius)
                color: htmlApproveMouse.containsMouse ? theme.accent : theme.surfaceElevated
                border.width: 1
                border.color: theme.surfaceBorder
                Text {
                    id: htmlApproveLbl
                    anchors.centerIn: parent
                    text: qsTr("Interact")
                    color: htmlApproveMouse.containsMouse ? theme.accentForeground : theme.foreground
                    font.pixelSize: 10
                    font.weight: Font.Medium
                }
                MouseArea {
                    id: htmlApproveMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        backend.approveNodeWebForSession(root.nodeId)
                        root.requestInteractive(root.nodeId)
                    }
                }
            }

            Rectangle {
                visible: root.hasLiveHtml
                width: srcToggleLbl.implicitWidth + 10
                height: 20
                radius: Math.min(4, root.cornerRadius)
                color: srcToggleMouse.containsMouse ? theme.accent : theme.surfaceElevated
                border.width: 1
                border.color: theme.surfaceBorder
                Text {
                    id: srcToggleLbl
                    anchors.centerIn: parent
                    text: root.forceSourcePreview ? qsTr("Live") : "</>"
                    color: srcToggleMouse.containsMouse ? theme.accentForeground : theme.foreground
                    font.pixelSize: 10
                    font.family: "monospace"
                }
                MouseArea {
                    id: srcToggleMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.forceSourcePreview = !root.forceSourcePreview
                }
            }

            Rectangle {
                visible: root.hasLiveHtml
                width: editHtmlLbl.implicitWidth + 10
                height: 20
                radius: Math.min(4, root.cornerRadius)
                color: editHtmlMouse.containsMouse ? theme.accent : theme.surfaceElevated
                border.width: 1
                border.color: theme.surfaceBorder
                Text {
                    id: editHtmlLbl
                    anchors.centerIn: parent
                    text: qsTr("Edit")
                    color: editHtmlMouse.containsMouse ? theme.accentForeground : theme.foreground
                    font.pixelSize: 10
                }
                MouseArea {
                    id: editHtmlMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.requestEdit(root.nodeId)
                }
            }
        }

        // Subtle overflow indicator when card text exceeds card height
        Rectangle {
            visible: !root.isEditing && !parent.showLiveWeb && !root.isInteractive && textView.implicitHeight > textFlick.height + 4
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            width: 20
            height: 16
            radius: 4
            color: theme.surfaceElevated
            border.width: 1
            border.color: theme.surfaceBorder
            Text {
                anchors.centerIn: parent
                text: "…"
                color: theme.mutedForeground
                font.pixelSize: 11
            }
        }

        LiveMarkdownEditor {
            id: textEditor
            objectName: "inlineMarkdownEditor"
            visible: root.isEditing
            anchors.fill: parent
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

            onVisibleChanged: {
                if (visible) {
                    setContent(root.nodeText)
                    forceEditFocus()
                }
            }

            onCommitRequested: (currentText) => {
                backend.setNodeText(root.nodeId, currentText)
                backend.autoSaveIfBacked()
                root.finishEdit()
            }

            onCancelRequested: (currentText) => {
                backend.setNodeText(root.nodeId, currentText)
                backend.autoSaveIfBacked()
                root.finishEdit()
            }

            Connections {
                target: textEditor.editorItem
                function onActiveFocusChanged() {
                    if (!textEditor.editorItem.activeFocus && root.isEditing && !textEditor.contextMenuOpen) {
                        backend.setNodeText(root.nodeId, textEditor.editorItem.text)
                        if (typeof win === "undefined" || !win.confirmOpen)
                            backend.autoSaveIfBacked()
                        root.finishEdit()
                    }
                }
            }
        }
    }

    // LINK CARD CONTENT
    Column {
        id: linkColumn
        visible: root.nodeType === "link"
        anchors.fill: parent
        anchors.margins: 10
        spacing: 6

        readonly property bool validHttpUrl: /^https?:\/\/[^\/\s]+/i.test(root.nodeUrl)
        readonly property bool showInteractiveSurface: !root.isEditing && (root.canUseWeb || root.testWebPreviewMode) && root.liveLinkPreview && validHttpUrl
        readonly property bool showLiveWeb: !root.isEditing && root.canUseWeb && root.webApproved && root.liveLinkPreview && validHttpUrl
        readonly property string hostLabel: {
            const cleaned = root.nodeUrl.replace(/^https?:\/\//i, "")
            const slash = cleaned.indexOf("/")
            return slash > 0 ? cleaned.slice(0, slash) : cleaned
        }

        Row {
            width: parent.width
            spacing: 5
            Rectangle {
                width: 20
                height: 20
                radius: Math.min(4, root.cornerRadius)
                color: theme.surfaceElevated
                border.width: 1
                border.color: theme.surfaceBorder
                Text {
                    anchors.centerIn: parent
                    text: "↗"
                    color: theme.accent
                    font.pixelSize: 12
                }
            }
            Text {
                width: Math.max(20, parent.width - (linkActionsRow.visible ? linkActionsRow.width + 30 : 28))
                anchors.verticalCenter: parent.verticalCenter
                text: linkColumn.hostLabel !== "" ? linkColumn.hostLabel : qsTr("Link")
                color: theme.mutedForeground
                font.pixelSize: 12
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
            Row {
                id: linkActionsRow
                visible: (root.hovered || root.isSelected || linkColumn.showInteractiveSurface) && !root.isEditing && root.nodeUrl !== ""
                spacing: 4

                Rectangle {
                    id: linkInteractButton
                    objectName: "linkInteractButton"
                    visible: linkColumn.showInteractiveSurface && !root.isInteractive
                    width: linkInteractLbl.implicitWidth + 12
                    height: 20
                    radius: Math.min(4, root.cornerRadius)
                    color: linkInteractMouse.containsMouse ? theme.accent : theme.surfaceElevated
                    border.width: 1
                    border.color: theme.surfaceBorder
                    Text {
                        id: linkInteractLbl
                        anchors.centerIn: parent
                        text: qsTr("Interact")
                        color: linkInteractMouse.containsMouse ? theme.accentForeground : theme.foreground
                        font.pixelSize: 10
                        font.weight: Font.Medium
                    }
                    MouseArea {
                        id: linkInteractMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            backend.approveNodeWebForSession(root.nodeId)
                            root.requestInteractive(root.nodeId)
                        }
                    }
                }

                Rectangle {
                    visible: linkColumn.showLiveWeb
                    width: 20; height: 20
                    radius: Math.min(4, root.cornerRadius)
                    color: linkReloadMouse.containsMouse ? theme.accent : theme.surfaceElevated
                    border.width: 1; border.color: theme.surfaceBorder
                    Text {
                        anchors.centerIn: parent; text: "↻"
                        color: linkReloadMouse.containsMouse ? theme.accentForeground : theme.foreground
                        font.pixelSize: 11
                    }
                    MouseArea {
                        id: linkReloadMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: { if (linkWebLoader.item) linkWebLoader.item.reload() }
                    }
                }
                Rectangle {
                    visible: root.canUseWeb && linkColumn.validHttpUrl
                    width: 20; height: 20
                    radius: Math.min(4, root.cornerRadius)
                    color: linkModeMouse.containsMouse ? theme.accent : theme.surfaceElevated
                    border.width: 1; border.color: theme.surfaceBorder
                    Text {
                        anchors.centerIn: parent; text: root.liveLinkPreview ? "▣" : "⚡"
                        color: linkModeMouse.containsMouse ? theme.accentForeground : theme.foreground
                        font.pixelSize: 10
                    }
                    MouseArea {
                        id: linkModeMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: root.liveLinkPreview = !root.liveLinkPreview
                    }
                }
                Rectangle {
                    width: 20; height: 20
                    radius: Math.min(4, root.cornerRadius)
                    color: linkEditMouse.containsMouse ? theme.accent : theme.surfaceElevated
                    border.width: 1; border.color: theme.surfaceBorder
                    Text {
                        anchors.centerIn: parent; text: "✎"
                        color: linkEditMouse.containsMouse ? theme.accentForeground : theme.foreground
                        font.pixelSize: 10
                    }
                    MouseArea {
                        id: linkEditMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: root.requestEdit(root.nodeId)
                    }
                }
                Rectangle {
                    width: 20; height: 20
                    radius: Math.min(4, root.cornerRadius)
                    color: linkOpenHover.containsMouse ? theme.accent : theme.surfaceElevated
                    border.width: 1; border.color: theme.surfaceBorder
                    Text {
                        anchors.centerIn: parent; text: "↗"
                        color: linkOpenHover.containsMouse ? theme.accentForeground : theme.foreground
                        font.pixelSize: 11
                    }
                    MouseArea {
                        id: linkOpenHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: Qt.openUrlExternally(root.nodeUrl)
                    }
                }
            }
        }

        Item {
            visible: linkColumn.showInteractiveSurface
            width: parent.width
            height: Math.max(20, root.height - 46)
            clip: true

            Loader {
                id: linkWebLoader
                active: linkColumn.showLiveWeb && root.inViewport
                anchors.fill: parent
                source: "qrc:/WebCardView.qml"

                Binding { target: linkWebLoader.item; property: "nodeId"; value: root.nodeId; when: linkWebLoader.item !== null }
                Binding { target: linkWebLoader.item; property: "urlString"; value: root.nodeUrl; when: linkWebLoader.item !== null }
                Binding { target: linkWebLoader.item; property: "interactive"; value: root.isInteractive; when: linkWebLoader.item !== null }
            }

            // Single-step click-to-interact overlay:
            // - Single click when already selected enters interactive mode immediately.
            // - Double click enters interactive mode even when unselected.
            // - Dragging moves the card cleanly.
            MouseArea {
                id: webInteractOverlay
                objectName: "webInteractOverlay"
                anchors.fill: parent
                visible: linkColumn.showInteractiveSurface && !root.isInteractive
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                hoverEnabled: true
                cursorShape: root.isSelected ? Qt.PointingHandCursor : Qt.OpenHandCursor

                property real pressSceneX: 0
                property real pressSceneY: 0
                property bool dragging: false
                property bool wasSelectedOnPress: false
                property bool dupDragging: false

                onPressed: (mouse) => {
                    const pt = mapToItem(root.parent, mouse.x, mouse.y)
                    if (mouse.button === Qt.RightButton) {
                        if (!root.isSelected)
                            backend.selectNode(root.nodeId, false)
                        root.requestContextMenu(root.nodeId, pt.x, pt.y)
                        mouse.accepted = true
                        return
                    }
                    wasSelectedOnPress = root.isSelected
                    const additive = (mouse.modifiers & Qt.ShiftModifier) !== 0
                    const ctrlHeld = (mouse.modifiers & Qt.ControlModifier) !== 0
                    if (!root.isSelected)
                        backend.selectNode(root.nodeId, additive)
                    else if (additive && !ctrlHeld)
                        backend.selectNode(root.nodeId, true)
                    pressSceneX = pt.x
                    pressSceneY = pt.y
                    dragging = false
                    dupDragging = ctrlHeld
                    mouse.accepted = true
                }

                onPositionChanged: (mouse) => {
                    if (!(mouse.buttons & Qt.LeftButton))
                        return
                    const pt = mapToItem(root.parent, mouse.x, mouse.y)
                    const dx = pt.x - pressSceneX
                    const dy = pt.y - pressSceneY
                    if (!dragging && (Math.abs(dx) > 3 || Math.abs(dy) > 3)) {
                        dragging = true
                        if (dupDragging)
                            root.startDuplicateDrag(root.nodeId)
                        else
                            backend.beginMove(root.nodeId, !(mouse.modifiers & Qt.AltModifier))
                    }
                    if (dragging) {
                        if (dupDragging)
                            root.updateDuplicateDrag(root.nodeId, dx, dy, (mouse.modifiers & Qt.AltModifier) !== 0)
                        else
                            backend.updateMove(dx, dy, (mouse.modifiers & Qt.AltModifier) !== 0)
                    }
                }

                onReleased: (mouse) => {
                    if (dragging) {
                        if (dupDragging) {
                            const pt = mapToItem(root.parent, mouse.x, mouse.y)
                            root.endDuplicateDrag(root.nodeId, pt.x - pressSceneX, pt.y - pressSceneY, (mouse.modifiers & Qt.AltModifier) !== 0)
                        } else {
                            backend.endMove()
                        }
                        dragging = false
                        dupDragging = false
                        return
                    }
                    dupDragging = false
                    if (mouse.button === Qt.LeftButton && wasSelectedOnPress && !(mouse.modifiers & Qt.ShiftModifier))
                        root.requestInteractive(root.nodeId)
                }

                onCanceled: {
                    if (dragging) {
                        if (dupDragging)
                            root.cancelDuplicateDrag()
                        else
                            backend.endMove()
                        dragging = false
                    }
                    dupDragging = false
                }

                onDoubleClicked: (mouse) => {
                    if (mouse.button === Qt.LeftButton)
                        root.requestInteractive(root.nodeId)
                }
            }
        }

        Text {
            visible: !root.isEditing && !linkColumn.showInteractiveSurface
            width: parent.width
            text: root.nodeUrl
            color: theme.accent
            font.pixelSize: 13
            wrapMode: Text.WrapAnywhere
            elide: Text.ElideRight
            maximumLineCount: 3

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                acceptedButtons: Qt.LeftButton
                onClicked: (mouse) => {
                    if (mouse.modifiers & Qt.ControlModifier)
                        Qt.openUrlExternally(root.nodeUrl)
                    else
                        backend.selectNode(root.nodeId, false)
                }
                onDoubleClicked: root.requestEdit(root.nodeId)
            }
        }

        TextField {
            id: urlEditor
            visible: root.isEditing
            width: parent.width
            text: root.nodeUrl
            font.pixelSize: 14
            selectionColor: theme.selectionBackground
            selectedTextColor: theme.selectionForeground
            palette.highlight: theme.selectionBackground
            palette.highlightedText: theme.selectionForeground
            placeholderText: qsTr("URL")
            onVisibleChanged: {
                if (visible) {
                    text = root.nodeUrl
                    forceActiveFocus()
                    selectAll()
                }
            }
            onAccepted: {
                backend.setNodeUrl(root.nodeId, text)
                backend.autoSaveIfBacked()
                root.finishEdit()
            }
            Keys.onEscapePressed: {
                backend.setNodeUrl(root.nodeId, text)
                backend.autoSaveIfBacked()
                root.finishEdit()
            }
            onActiveFocusChanged: {
                if (!activeFocus && root.isEditing) {
                    backend.setNodeUrl(root.nodeId, text)
                    backend.autoSaveIfBacked()
                    root.finishEdit()
                }
            }
        }
    }

    // Obsidian-style floating filename label ABOVE visual media cards (image/gif/video)
    Row {
        id: mediaTitleHeader
        objectName: "mediaFloatingTitle"
        visible: root.nodeType === "file" && fileColumn.isVisualMedia && !root.isEditing
        anchors.left: parent.left
        anchors.right: parent.right
        y: -22
        height: 18
        spacing: 4
        z: 10

        readonly property string baseName: {
            const f = root.nodeFile || ""
            const idx = f.lastIndexOf("/")
            return idx >= 0 ? f.slice(idx + 1) : (f || qsTr("No file"))
        }

        Text {
            width: Math.max(20, parent.width - (mediaExtPill.visible ? mediaExtPill.width + 6 : 0) - (mediaOpenBtn.visible ? mediaOpenBtn.width + 6 : 0))
            anchors.verticalCenter: parent.verticalCenter
            text: mediaTitleHeader.baseName
            color: theme.mutedForeground
            font.pixelSize: 12
            elide: Text.ElideMiddle
            ToolTip.visible: mediaTitleHover.hovered && root.nodeFile !== ""
            ToolTip.text: root.nodeFile
            HoverHandler { id: mediaTitleHover }
        }

        Rectangle {
            id: mediaExtPill
            objectName: "mediaExtPill"
            visible: fileColumn.isExternal
            width: mediaExtLbl.implicitWidth + 10
            height: 16
            anchors.verticalCenter: parent.verticalCenter
            radius: 8
            color: mediaExtMouse.containsMouse ? theme.accent : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
            border.width: 1
            border.color: mediaExtMouse.containsMouse ? theme.accent : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.45)
            Text {
                id: mediaExtLbl
                anchors.centerIn: parent
                text: "ext"
                color: mediaExtMouse.containsMouse ? theme.accentForeground : theme.accent
                font.pixelSize: 9
                font.weight: Font.DemiBold
            }
            MouseArea {
                id: mediaExtMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                ToolTip.visible: containsMouse
                ToolTip.text: qsTr("External file (won't show in Obsidian) — click to collect locally")
                onClicked: backend.collectNodeAsset(root.nodeId)
            }
        }

        Rectangle {
            id: mediaOpenBtn
            visible: (root.hovered || root.isSelected) && fileColumn.resolvedUrl !== ""
            width: 18
            height: 18
            radius: Math.min(4, root.cornerRadius)
            color: mediaOpenMouse.containsMouse ? theme.accent : theme.surfaceElevated
            border.width: 1
            border.color: theme.surfaceBorder
            Text {
                anchors.centerIn: parent
                text: "↗"
                color: mediaOpenMouse.containsMouse ? theme.accentForeground : theme.foreground
                font.pixelSize: 10
            }
            MouseArea {
                id: mediaOpenMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: Qt.openUrlExternally(fileColumn.resolvedUrl)
            }
        }
    }

    // FILE CARD CONTENT
    Column {
        id: fileColumn
        visible: root.nodeType === "file"
        anchors.fill: parent
        anchors.margins: isVisualMedia && !root.isEditing ? 1 : 10
        spacing: isVisualMedia && !root.isEditing ? 0 : 6

        readonly property string kind: backend.fileKind(root.nodeFile)
        readonly property bool isVisualMedia: kind === "image" || kind === "gif" || kind === "video"
        readonly property string resolvedUrl: backend.resolveFileUrl(root.nodeFile)
        readonly property string fileContent: (kind === "markdown" || kind === "text") && (backend.linkedFileRevision >= 0)
                                              ? backend.readFileContent(root.nodeFile, root.nodeSubpath) : ""
        readonly property bool isWebFile: (kind === "html" || kind === "pdf") && root.canUseWeb && root.webApproved && resolvedUrl !== ""
        readonly property bool isMediaFile: (kind === "video" || kind === "audio") && resolvedUrl !== ""
        readonly property bool isExternal: {
            const _f = root.nodeFile
            const _p = backend.filePath
            const _c = backend.externalAssetCount
            return root.nodeType === "file" && _f !== "" && backend.isExternalFile(_f)
        }

        Row {
            visible: !fileColumn.isVisualMedia || root.isEditing
            width: parent.width
            spacing: 5
            Rectangle {
                width: 20
                height: 20
                radius: Math.min(4, root.cornerRadius)
                color: theme.surfaceElevated
                border.width: 1
                border.color: theme.surfaceBorder
                Text {
                    anchors.centerIn: parent
                    text: fileColumn.kind === "pdf" ? "PDF" : (fileColumn.kind === "html" ? "</>" : "▤")
                    color: theme.accent
                    font.pixelSize: (fileColumn.kind === "pdf" || fileColumn.kind === "html") ? 8 : 11
                    font.weight: Font.DemiBold
                }
            }
            Text {
                width: Math.max(20, parent.width - (fileExtPill.visible ? fileExtPill.width + 6 : 0) - (fileActionsRow.visible ? fileActionsRow.width + 30 : 28))
                anchors.verticalCenter: parent.verticalCenter
                text: root.nodeFile !== "" ? (root.nodeFile + root.nodeSubpath) : qsTr("No file")
                color: theme.foreground
                font.pixelSize: 13
                font.weight: Font.DemiBold
                elide: Text.ElideMiddle
            }
            Rectangle {
                id: fileExtPill
                objectName: "fileExtPill"
                visible: fileColumn.isExternal
                width: fileExtLbl.implicitWidth + 10
                height: 16
                anchors.verticalCenter: parent.verticalCenter
                radius: 8
                color: fileExtMouse.containsMouse ? theme.accent : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                border.width: 1
                border.color: fileExtMouse.containsMouse ? theme.accent : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.45)
                Text {
                    id: fileExtLbl
                    anchors.centerIn: parent
                    text: "ext"
                    color: fileExtMouse.containsMouse ? theme.accentForeground : theme.accent
                    font.pixelSize: 9
                    font.weight: Font.DemiBold
                }
                MouseArea {
                    id: fileExtMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    ToolTip.visible: containsMouse
                    ToolTip.text: qsTr("External file (won't show in Obsidian) — click to collect locally")
                    onClicked: backend.collectNodeAsset(root.nodeId)
                }
            }
            Row {
                id: fileActionsRow
                visible: (root.hovered || root.isSelected) && !root.isEditing && fileColumn.resolvedUrl !== ""
                spacing: 4

                Rectangle {
                    visible: (fileColumn.kind === "html" || fileColumn.kind === "pdf") && root.canUseWeb && !root.webApproved
                    width: fileApproveLbl.implicitWidth + 12
                    height: 20
                    radius: Math.min(4, root.cornerRadius)
                    color: fileApproveMouse.containsMouse ? theme.accent : theme.surfaceElevated
                    border.width: 1; border.color: theme.surfaceBorder
                    Text {
                        id: fileApproveLbl
                        anchors.centerIn: parent; text: qsTr("Interact")
                        color: fileApproveMouse.containsMouse ? theme.accentForeground : theme.foreground
                        font.pixelSize: 10
                        font.weight: Font.Medium
                    }
                    MouseArea {
                        id: fileApproveMouse
                        anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            backend.approveNodeWebForSession(root.nodeId)
                            root.requestInteractive(root.nodeId)
                        }
                    }
                }
                Rectangle {
                    width: 20; height: 20
                    radius: Math.min(4, root.cornerRadius)
                    color: fileOpenHover.containsMouse ? theme.accent : theme.surfaceElevated
                    border.width: 1; border.color: theme.surfaceBorder
                    Text {
                        anchors.centerIn: parent; text: "↗"
                        color: fileOpenHover.containsMouse ? theme.accentForeground : theme.foreground
                        font.pixelSize: 11
                    }
                    MouseArea {
                        id: fileOpenHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: Qt.openUrlExternally(fileColumn.resolvedUrl)
                    }
                }
            }
        }

        TextField {
            id: fileEditor
            visible: root.isEditing
            width: parent.width
            text: root.nodeFile
            font.pixelSize: 13
            selectionColor: theme.selectionBackground
            selectedTextColor: theme.selectionForeground
            palette.highlight: theme.selectionBackground
            palette.highlightedText: theme.selectionForeground
            placeholderText: qsTr("File path")
            onVisibleChanged: {
                if (visible) {
                    text = root.nodeFile
                    forceActiveFocus()
                    selectAll()
                }
            }
            onAccepted: {
                backend.setNodeFile(root.nodeId, text, root.nodeSubpath)
                backend.autoSaveIfBacked()
                root.finishEdit()
            }
            Keys.onEscapePressed: {
                backend.setNodeFile(root.nodeId, text, root.nodeSubpath)
                backend.autoSaveIfBacked()
                root.finishEdit()
            }
            onActiveFocusChanged: {
                if (!activeFocus && root.isEditing) {
                    backend.setNodeFile(root.nodeId, text, root.nodeSubpath)
                    backend.autoSaveIfBacked()
                    root.finishEdit()
                }
            }
        }

        // HTML / PDF live view
        Item {
            visible: !root.isEditing && fileColumn.isWebFile
            width: parent.width
            height: Math.max(20, root.height - 46)
            clip: true

            Loader {
                id: fileWebLoader
                active: !root.isEditing && fileColumn.isWebFile && root.inViewport
                anchors.fill: parent
                source: "qrc:/WebCardView.qml"

                Binding { target: fileWebLoader.item; property: "nodeId"; value: root.nodeId; when: fileWebLoader.item !== null }
                Binding { target: fileWebLoader.item; property: "urlString"; value: fileColumn.resolvedUrl; when: fileWebLoader.item !== null }
                Binding { target: fileWebLoader.item; property: "interactive"; value: root.isInteractive; when: fileWebLoader.item !== null }
            }
        }

        // Animated GIF
        Item {
            objectName: "mediaGifContainer"
            visible: !root.isEditing && fileColumn.kind === "gif" && fileColumn.resolvedUrl !== ""
            width: parent.width
            height: fileColumn.isVisualMedia ? parent.height : Math.max(20, root.height - 46)
            clip: true

            AnimatedImage {
                anchors.fill: parent
                source: fileColumn.kind === "gif" ? fileColumn.resolvedUrl : ""
                playing: root.inViewport && fileColumn.kind === "gif"
                fillMode: Image.PreserveAspectFit
                asynchronous: true
            }
        }

        // Static image
        Item {
            objectName: "mediaImageContainer"
            visible: !root.isEditing && fileColumn.kind === "image" && fileColumn.resolvedUrl !== ""
            width: parent.width
            height: fileColumn.isVisualMedia ? parent.height : Math.max(20, root.height - 46)
            clip: true

            Image {
                anchors.fill: parent
                source: fileColumn.kind === "image" ? fileColumn.resolvedUrl : ""
                fillMode: Image.PreserveAspectFit
                asynchronous: true
            }
        }

        // Video / Audio
        Item {
            objectName: "mediaPlayerContainer"
            visible: !root.isEditing && fileColumn.isMediaFile
            width: parent.width
            height: fileColumn.isVisualMedia ? parent.height : Math.max(20, root.height - 46)
            clip: true

            Loader {
                id: fileMediaLoader
                active: !root.isEditing && fileColumn.isMediaFile && root.inViewport
                anchors.fill: parent
                source: "qrc:/MediaCardView.qml"

                Binding { target: fileMediaLoader.item; property: "sourceUrl"; value: fileColumn.resolvedUrl; when: fileMediaLoader.item !== null }
                Binding { target: fileMediaLoader.item; property: "title"; value: mediaTitleHeader.baseName; when: fileMediaLoader.item !== null }
                Binding { target: fileMediaLoader.item; property: "isAudio"; value: fileColumn.kind === "audio"; when: fileMediaLoader.item !== null }
                Binding { target: fileMediaLoader.item; property: "interactive"; value: root.isInteractive; when: fileMediaLoader.item !== null }
                Binding { target: fileMediaLoader.item; property: "pausedExternally"; value: root.isFocused; when: fileMediaLoader.item !== null }
            }
        }

        // Markdown / Plain text file view
        Flickable {
            id: fileFlick
            visible: !root.isEditing && !fileColumn.isWebFile && fileColumn.kind !== "gif" && fileColumn.kind !== "image" && !fileColumn.isMediaFile
            width: parent.width
            height: Math.max(20, root.height - 46)
            clip: true
            interactive: root.isInteractive
            contentWidth: width
            contentHeight: fileTextView.implicitHeight

            Text {
                id: fileTextView
                width: fileFlick.width
                text: {
                    if (fileColumn.fileContent === "")
                        return qsTr("File preview unavailable")
                    if (fileColumn.kind === "markdown")
                        return backend.renderMarkdownRichText(fileColumn.fileContent, root.richPalette)
                    return fileColumn.fileContent
                }
                textFormat: fileColumn.kind === "markdown" && fileColumn.fileContent !== "" ? Text.RichText : Text.PlainText
                linkColor: theme.accent
                color: fileColumn.fileContent !== "" ? theme.foreground : theme.mutedForeground
                opacity: fileColumn.fileContent !== "" ? 0.9 : 1.0
                font.pixelSize: 13
                font.family: fileColumn.kind === "text" ? "monospace" : ""
                wrapMode: Text.Wrap
                onLinkActivated: (link) => backend.activateLink(root.nodeId, link)
            }
        }
    }

    // Floating "Done (Esc)" pill while in interact mode
    Rectangle {
        objectName: "exitInteractivePill"
        visible: root.isInteractive && !root.isEditing
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 8
        width: doneLbl.implicitWidth + 14
        height: 22
        radius: Math.min(6, root.cornerRadius)
        color: theme.accent
        z: 50

        Text {
            id: doneLbl
            anchors.centerIn: parent
            text: qsTr("Done (Esc)")
            color: theme.accentForeground
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: root.exitInteractive()
        }
    }

    // 4 EDGE RESIZE STRIPS (top, bottom, left, right) — always active, behind ports
    Repeater {
        model: [
            { edge: "top",    l: false, t: true,  r: false, b: false, cursor: Qt.SizeVerCursor },
            { edge: "bottom", l: false, t: false, r: false, b: true,  cursor: Qt.SizeVerCursor },
            { edge: "left",   l: true,  t: false, r: false, b: false, cursor: Qt.SizeHorCursor },
            { edge: "right",  l: false, t: false, r: true,  b: false, cursor: Qt.SizeHorCursor }
        ]

        delegate: MouseArea {
            id: edgeStrip
            required property var modelData
            visible: true
            hoverEnabled: true
            cursorShape: modelData.cursor
            readonly property real thickness: 12 * root.invScale
            readonly property real inset: 8 * root.invScale
            x: modelData.edge === "left" ? -thickness * 0.5 : (modelData.edge === "right" ? root.width - thickness * 0.5 : inset)
            y: modelData.edge === "top" ? -thickness * 0.5 : (modelData.edge === "bottom" ? root.height - thickness * 0.5 : inset)
            width: (modelData.l || modelData.r) ? thickness : Math.max(8, root.width - inset * 2)
            height: (modelData.t || modelData.b) ? thickness : Math.max(8, root.height - inset * 2)

            property real startX: 0
            property real startY: 0
            property real origX: 0
            property real origY: 0
            property real origW: 0
            property real origH: 0
            property bool resized: false

            // Subtle foreground highlight bar on hover/drag
            Rectangle {
                visible: edgeStrip.containsMouse || edgeStrip.pressed
                radius: 1 * root.invScale
                color: theme.foreground
                opacity: edgeStrip.pressed ? 0.90 : 0.55
                x: (modelData.l || modelData.r) ? (parent.width - width) * 0.5 : 0
                y: (modelData.t || modelData.b) ? (parent.height - height) * 0.5 : 0
                width: (modelData.l || modelData.r) ? 2 * root.invScale : parent.width
                height: (modelData.t || modelData.b) ? 2 * root.invScale : parent.height
            }

            onPressed: (mouse) => {
                if (!root.isSelected)
                    backend.selectNode(root.nodeId, false)
                const pt = mapToItem(root.parent, mouse.x, mouse.y)
                startX = pt.x
                startY = pt.y
                origX = root.nodeX
                origY = root.nodeY
                origW = root.nodeWidth
                origH = root.nodeHeight
                resized = false
                mouse.accepted = true
            }
            onPositionChanged: (mouse) => {
                if (!(mouse.buttons & Qt.LeftButton))
                    return
                const pt = mapToItem(root.parent, mouse.x, mouse.y)
                const dx = pt.x - startX
                const dy = pt.y - startY
                if (!resized && (Math.abs(dx) > 1 || Math.abs(dy) > 1)) {
                    resized = true
                    backend.beginInteraction()
                }
                if (resized) {
                    backend.resizeNodeWithSnap(root.nodeId, origX, origY, origW, origH,
                                               dx, dy,
                                               modelData.l, modelData.t, modelData.r, modelData.b,
                                               (mouse.modifiers & Qt.AltModifier) !== 0)
                }
            }
            onReleased: {
                if (resized) {
                    backend.commitInteraction()
                    resized = false
                }
            }
            onCanceled: {
                if (resized) {
                    backend.commitInteraction()
                    resized = false
                }
            }
        }
    }

    // 4 CORNER RESIZE HANDLES — always active, behind ports
    Repeater {
        model: [
            { px: 0.0, py: 0.0, l: true,  t: true,  r: false, b: false, cursor: Qt.SizeFDiagCursor },
            { px: 1.0, py: 0.0, l: false, t: true,  r: true,  b: false, cursor: Qt.SizeBDiagCursor },
            { px: 0.0, py: 1.0, l: true,  t: false, r: false, b: true,  cursor: Qt.SizeBDiagCursor },
            { px: 1.0, py: 1.0, l: false, t: false, r: true,  b: true,  cursor: Qt.SizeFDiagCursor }
        ]

        delegate: MouseArea {
            id: cornerArea
            required property var modelData
            visible: true
            hoverEnabled: true
            cursorShape: modelData.cursor
            width: 16 * root.invScale
            height: 16 * root.invScale
            x: root.width * modelData.px - width * 0.5
            y: root.height * modelData.py - height * 0.5

            property real startX: 0
            property real startY: 0
            property real origX: 0
            property real origY: 0
            property real origW: 0
            property real origH: 0
            property bool resized: false

            Rectangle {
                visible: (root.isSelected && !root.isEditing) || cornerArea.containsMouse || cornerArea.pressed
                anchors.centerIn: parent
                width: 9 * root.invScale
                height: 9 * root.invScale
                radius: 4.5 * root.invScale
                color: cornerArea.pressed ? theme.foreground : theme.surface
                border.width: 2 * root.invScale
                border.color: theme.foreground
            }

            onPressed: (mouse) => {
                if (!root.isSelected)
                    backend.selectNode(root.nodeId, false)
                const pt = mapToItem(root.parent, mouse.x, mouse.y)
                startX = pt.x
                startY = pt.y
                origX = root.nodeX
                origY = root.nodeY
                origW = root.nodeWidth
                origH = root.nodeHeight
                resized = false
                mouse.accepted = true
            }
            onPositionChanged: (mouse) => {
                if (!(mouse.buttons & Qt.LeftButton))
                    return
                const pt = mapToItem(root.parent, mouse.x, mouse.y)
                const dx = pt.x - startX
                const dy = pt.y - startY
                if (!resized && (Math.abs(dx) > 1 || Math.abs(dy) > 1)) {
                    resized = true
                    backend.beginInteraction()
                }
                if (resized) {
                    backend.resizeNodeWithSnap(root.nodeId, origX, origY, origW, origH,
                                               dx, dy,
                                               modelData.l, modelData.t, modelData.r, modelData.b,
                                               (mouse.modifiers & Qt.AltModifier) !== 0)
                }
            }
            onReleased: {
                if (resized) {
                    backend.commitInteraction()
                    resized = false
                }
            }
            onCanceled: {
                if (resized) {
                    backend.commitInteraction()
                    resized = false
                }
            }
        }
    }

    // Floating icon-only card / group select header perched above a single selected node
    Item {
        id: floatingHeaderWrapper
        objectName: "cardFloatingHeader"
        visible: root.isSingleSelected && !root.isEditing && !root.isInteractive
        width: headerPill.width
        height: headerPill.height
        x: (root.width - width) * 0.5
        y: -height - ((root.nodeType === "file" && fileColumn.isVisualMedia ? 30 : 12) * root.headerScale)
        z: 100
        scale: root.headerScale
        transformOrigin: Item.Bottom

        property bool colorOpen: false
        property bool widthOpen: false

        onVisibleChanged: {
            if (!visible) {
                colorOpen = false
                widthOpen = false
            }
        }

        Rectangle {
            id: headerPill
            height: 32
            width: headerRow.implicitWidth + 12
            radius: Math.max(8, theme.radius)
            color: theme.surfaceElevated
            border.width: 1
            border.color: theme.surfaceBorder

            Row {
                id: headerRow
                anchors.centerIn: parent
                spacing: 4

                // 1. Color button (opens compact popover with 6 Omarchy presets + None)
                Rectangle {
                    objectName: "hdrColorBtn"
                    width: 24; height: 24
                    radius: Math.min(5, theme.radius)
                    color: (floatingHeaderWrapper.colorOpen || hdrColorMouse.containsMouse)
                           ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12) : "transparent"

                    Rectangle {
                        anchors.centerIn: parent
                        width: 12; height: 12; radius: 6
                        color: root.hasNodeColor ? root.themedNodeColor : theme.surfaceBorder
                        border.width: 1.5
                        border.color: root.hasNodeColor ? root.themedNodeColor : theme.mutedForeground
                    }

                    MouseArea {
                        id: hdrColorMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse && !floatingHeaderWrapper.colorOpen
                        ToolTip.text: qsTr("Color")
                        onClicked: {
                            floatingHeaderWrapper.widthOpen = false
                            floatingHeaderWrapper.colorOpen = !floatingHeaderWrapper.colorOpen
                        }
                    }
                }

                // 2. Width preset button (cards only: S 320 / M 440 / L 600)
                Rectangle {
                    objectName: "hdrWidthBtn"
                    visible: !root.isGroup
                    width: 24; height: 24
                    radius: Math.min(5, theme.radius)
                    color: (floatingHeaderWrapper.widthOpen || hdrWidthMouse.containsMouse)
                           ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12) : "transparent"

                    Canvas {
                        id: hdrWidthCanvas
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
                            ctx.moveTo(2, 7); ctx.lineTo(12, 7)
                            ctx.moveTo(4.5, 4.5); ctx.lineTo(2, 7); ctx.lineTo(4.5, 9.5)
                            ctx.moveTo(9.5, 4.5); ctx.lineTo(12, 7); ctx.lineTo(9.5, 9.5)
                            ctx.moveTo(1, 3); ctx.lineTo(1, 11)
                            ctx.moveTo(13, 3); ctx.lineTo(13, 11)
                            ctx.stroke()
                        }
                        Connections { target: theme; function onChanged() { hdrWidthCanvas.requestPaint() } }
                    }

                    MouseArea {
                        id: hdrWidthMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse && !floatingHeaderWrapper.widthOpen
                        ToolTip.text: qsTr("Card width")
                        onClicked: {
                            floatingHeaderWrapper.colorOpen = false
                            floatingHeaderWrapper.widthOpen = !floatingHeaderWrapper.widthOpen
                        }
                    }
                }

                // 3. Full-height preview toggle (cards only)
                Rectangle {
                    objectName: "hdrFullHeightBtn"
                    visible: !root.isGroup
                    width: 24; height: 24
                    radius: Math.min(5, theme.radius)
                    color: root.fullHeightPreview
                           ? Qt.rgba(Qt.color(theme.accent).r, Qt.color(theme.accent).g, Qt.color(theme.accent).b, 0.22)
                           : (hdrHeightMouse.containsMouse
                              ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12) : "transparent")

                    Canvas {
                        id: hdrHeightCanvas
                        anchors.centerIn: parent
                        width: 14; height: 14
                        property color col: root.fullHeightPreview ? theme.accent : theme.foreground
                        onColChanged: requestPaint()
                        onPaint: {
                            const ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            ctx.strokeStyle = col
                            ctx.lineWidth = 1.4
                            ctx.lineCap = "round"
                            ctx.lineJoin = "round"
                            ctx.beginPath()
                            ctx.moveTo(7, 2); ctx.lineTo(7, 12)
                            ctx.moveTo(4.5, 4.5); ctx.lineTo(7, 2); ctx.lineTo(9.5, 4.5)
                            ctx.moveTo(4.5, 9.5); ctx.lineTo(7, 12); ctx.lineTo(9.5, 9.5)
                            ctx.stroke()
                        }
                        Connections { target: theme; function onChanged() { hdrHeightCanvas.requestPaint() } }
                    }

                    MouseArea {
                        id: hdrHeightMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.text: root.fullHeightPreview ? qsTr("Restore saved height") : qsTr("Expand full height")
                        onClicked: root.fullHeightPreview = !root.fullHeightPreview
                    }
                }

                // 4. Focus / Fullscreen card toggle (cards only)
                Rectangle {
                    objectName: "hdrFocusBtn"
                    visible: !root.isGroup
                    width: 24; height: 24
                    radius: Math.min(5, theme.radius)
                    color: hdrFocusMouse.containsMouse
                           ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12) : "transparent"

                    Canvas {
                        id: hdrFocusCanvas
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
                            ctx.moveTo(2, 5.5); ctx.lineTo(2, 2); ctx.lineTo(5.5, 2)
                            ctx.moveTo(8.5, 2); ctx.lineTo(12, 2); ctx.lineTo(12, 5.5)
                            ctx.moveTo(2, 8.5); ctx.lineTo(2, 12); ctx.lineTo(5.5, 12)
                            ctx.moveTo(12, 8.5); ctx.lineTo(12, 12); ctx.lineTo(8.5, 12)
                            ctx.stroke()
                        }
                        Connections { target: theme; function onChanged() { hdrFocusCanvas.requestPaint() } }
                    }

                    MouseArea {
                        id: hdrFocusMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.text: qsTr("Focus card")
                        onClicked: {
                            floatingHeaderWrapper.colorOpen = false
                            floatingHeaderWrapper.widthOpen = false
                            root.requestFocus(root.nodeId)
                        }
                    }
                }

                // Group-only Tidy icon
                Rectangle {
                    objectName: "hdrTidyBtn"
                    visible: root.isGroup
                    width: 24; height: 24
                    radius: Math.min(5, theme.radius)
                    color: hdrTidyMouse.containsMouse
                           ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12) : "transparent"

                    Canvas {
                        id: hdrTidyCanvas
                        anchors.centerIn: parent
                        width: 14; height: 14
                        onPaint: {
                            const ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            ctx.strokeStyle = theme.foreground
                            ctx.lineWidth = 1.3
                            ctx.strokeRect(2, 2, 4, 4)
                            ctx.strokeRect(8, 2, 4, 4)
                            ctx.strokeRect(2, 8, 4, 4)
                            ctx.strokeRect(8, 8, 4, 4)
                        }
                        Connections { target: theme; function onChanged() { hdrTidyCanvas.requestPaint() } }
                    }

                    MouseArea {
                        id: hdrTidyMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.text: qsTr("Tidy layout")
                        onClicked: {
                            floatingHeaderWrapper.colorOpen = false
                            backend.tidyLayout()
                        }
                    }
                }

                // Duplicate icon (cards only)
                Rectangle {
                    objectName: "hdrDuplicateBtn"
                    visible: !root.isGroup
                    width: 24; height: 24
                    radius: Math.min(5, theme.radius)
                    color: hdrDupMouse.containsMouse
                           ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12) : "transparent"

                    Canvas {
                        id: hdrDupCanvas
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
                        Connections { target: theme; function onChanged() { hdrDupCanvas.requestPaint() } }
                    }

                    MouseArea {
                        id: hdrDupMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.text: qsTr("Duplicate")
                        onClicked: {
                            floatingHeaderWrapper.colorOpen = false
                            floatingHeaderWrapper.widthOpen = false
                            backend.duplicateSelected()
                        }
                    }
                }

                // Compact bordered [ID] badge-icon (cards & groups)
                Rectangle {
                    objectName: "hdrIdBtn"
                    width: 24; height: 24
                    radius: Math.min(5, theme.radius)
                    color: hdrIdMouse.containsMouse
                           ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12) : "transparent"

                    Rectangle {
                        anchors.centerIn: parent
                        width: 19; height: 14
                        radius: 3
                        color: "transparent"
                        border.width: 1.2
                        border.color: theme.mutedForeground

                        Text {
                            anchors.centerIn: parent
                            text: "ID"
                            color: theme.foreground
                            font.pixelSize: 8
                            font.weight: Font.Bold
                            font.family: "monospace"
                        }
                    }

                    MouseArea {
                        id: hdrIdMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.text: qsTr("Copy ID") + " (#" + root.shortId + ")"
                        onClicked: {
                            floatingHeaderWrapper.colorOpen = false
                            floatingHeaderWrapper.widthOpen = false
                            backend.copyTextToClipboard(root.shortId)
                        }
                    }
                }

                Rectangle { width: 1; height: 14; anchors.verticalCenter: parent.verticalCenter; color: theme.surfaceBorder }

                // 5. Delete button (subtle danger hover)
                Rectangle {
                    objectName: "hdrDeleteBtn"
                    width: 24; height: 24
                    radius: Math.min(5, theme.radius)
                    color: hdrDeleteMouse.containsMouse ? theme.dangerBackground : "transparent"

                    Canvas {
                        id: hdrDeleteCanvas
                        anchors.centerIn: parent
                        width: 14; height: 14
                        property color col: hdrDeleteMouse.containsMouse ? theme.dangerForeground : theme.foreground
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
                        Connections { target: theme; function onChanged() { hdrDeleteCanvas.requestPaint() } }
                    }

                    MouseArea {
                        id: hdrDeleteMouse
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

        // Compact Color Popover
        Rectangle {
            objectName: "hdrColorPopover"
            visible: floatingHeaderWrapper.colorOpen
            anchors.bottom: headerPill.top
            anchors.bottomMargin: 6
            anchors.left: headerPill.left
            width: colorPopRow.implicitWidth + 14
            height: 30
            radius: Math.max(8, theme.radius)
            color: theme.surfaceElevated
            border.width: 1
            border.color: theme.surfaceBorder

            Row {
                id: colorPopRow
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
                        readonly property bool activeColor: root.nodeColor === modelData.code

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
                                floatingHeaderWrapper.colorOpen = false
                            }
                        }
                    }
                }
            }
        }

        // Compact Width Preset Popover (S 320, M 440, L 600)
        Rectangle {
            objectName: "hdrWidthPopover"
            visible: floatingHeaderWrapper.widthOpen && !root.isGroup
            anchors.bottom: headerPill.top
            anchors.bottomMargin: 6
            anchors.horizontalCenter: headerPill.horizontalCenter
            width: widthPopRow.implicitWidth + 12
            height: 30
            radius: Math.max(8, theme.radius)
            color: theme.surfaceElevated
            border.width: 1
            border.color: theme.surfaceBorder

            Row {
                id: widthPopRow
                anchors.centerIn: parent
                spacing: 4

                Repeater {
                    model: [
                        { label: "S", px: 320, tip: "320px" },
                        { label: "M", px: 440, tip: "440px" },
                        { label: "L", px: 600, tip: "600px" }
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool isCurrent: Math.abs(root.nodeWidth - modelData.px) < 4
                        width: 26; height: 22
                        radius: Math.min(5, theme.radius)
                        color: isCurrent
                               ? theme.accent
                               : (wPresetMouse.containsMouse
                                  ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
                                  : "transparent")
                        Text {
                            anchors.centerIn: parent
                            text: modelData.label
                            color: isCurrent ? theme.accentForeground : theme.foreground
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        MouseArea {
                            id: wPresetMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.text: modelData.tip
                            onClicked: {
                                backend.setNodeWidth(root.nodeId, modelData.px)
                                floatingHeaderWrapper.widthOpen = false
                            }
                        }
                    }
                }
            }
        }
    }

    // 4 CONNECTION PORTS (top, right, bottom, left) — above edge strips
    Repeater {
        model: [
            { side: "top",    px: 0.5, py: 0.0 },
            { side: "right",  px: 1.0, py: 0.5 },
            { side: "bottom", px: 0.5, py: 1.0 },
            { side: "left",   px: 0.0, py: 0.5 }
        ]

        delegate: Rectangle {
            required property var modelData
            readonly property bool portActive: root.hovered || root.isSelected || portArea.containsMouse || portArea.pressed
            readonly property bool portHot: portArea.containsMouse || portArea.pressed
            visible: portActive && !root.isEditing
            width: (portHot ? 14 : 11) * root.invScale
            height: width
            radius: width * 0.5
            x: root.width * modelData.px - width * 0.5
            y: root.height * modelData.py - height * 0.5
            color: portHot ? theme.accent : theme.surface
            border.width: 2 * root.invScale
            border.color: theme.accent

            Behavior on width { NumberAnimation { duration: 90 } }

            MouseArea {
                id: portArea
                anchors.fill: parent
                anchors.margins: -3 * root.invScale
                hoverEnabled: true
                cursorShape: Qt.CrossCursor
                acceptedButtons: Qt.LeftButton

                onPressed: (mouse) => {
                    const pt = mapToItem(root.parent, mouse.x, mouse.y)
                    root.startEdgeDrag(root.nodeId, modelData.side, pt.x, pt.y)
                    mouse.accepted = true
                }
                onPositionChanged: (mouse) => {
                    if (!(mouse.buttons & Qt.LeftButton))
                        return
                    const pt = mapToItem(root.parent, mouse.x, mouse.y)
                    root.updateEdgeDrag(pt.x, pt.y)
                }
                onReleased: (mouse) => {
                    const pt = mapToItem(root.parent, mouse.x, mouse.y)
                    root.endEdgeDrag(pt.x, pt.y)
                }
                onDoubleClicked: (mouse) => {
                    if (mouse.button !== Qt.LeftButton)
                        return
                    const newId = backend.branchFromSide(root.nodeId, modelData.side)
                    if (newId !== "")
                        root.requestEdit(newId)
                    mouse.accepted = true
                }
            }
        }
    }
}
