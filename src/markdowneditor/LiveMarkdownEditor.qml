import QtQuick
import QtQuick.Controls
import MarkdownEditor 1.0

Item {
    id: editorRoot
    objectName: "liveMarkdownEditor"

    property string text: ""
    property color foreground: "#e8e8ee"
    property color muted: "#8a8a98"
    property color accent: "#81a1c1"
    property color codeBackground: Qt.rgba(1, 1, 1, 0.09)
    property color codeForeground: "#e8e8ee"
    property color selectionBackground: "#e8e8ee"
    property color selectionForeground: "#191c23"
    property color surfaceColor: "#1f232b"
    property color borderColor: Qt.rgba(1, 1, 1, 0.14)
    property color hoverColor: Qt.rgba(1, 1, 1, 0.08)
    property real basePixelSize: 16
    property bool focusOnShow: true
    property bool moveCursorToEndOnShow: true

    readonly property alias editorItem: textEdit
    readonly property alias highlighterItem: mdHighlighter
    readonly property int cursorBlock: textEdit.activeFocus ? textEdit.blockOfPos(textEdit.cursorPosition) : -1

    signal textEdited(string currentText)
    signal commitRequested(string currentText)
    signal cancelRequested(string currentText)

    property int hoveredLine: -1
    property int dragSrcStart: -1
    property int dragSrcEnd: -1
    property int dragTargetLine: -1
    property bool draggingBlock: false
    property bool _applyingLayout: false
    property int _layoutRev: 0
    property int activeCursorBlock: -1
    property int activeSelStartBlock: -1
    property int activeSelEndBlock: -1
    property int savedSelStart: 0
    property int savedSelEnd: 0
    readonly property bool contextMenuOpen: editContextMenu.visible

    function applyLayoutSafe() {
        if (_applyingLayout)
            return
        _applyingLayout = true
        blockOps.applyDocumentLayout(textEdit.textDocument, 152.0, 6.0, 8.0)
        _applyingLayout = false
        _layoutRev += 1
    }

    function isLineActive(lineIndex) {
        if (lineIndex === activeCursorBlock)
            return true
        if (activeSelStartBlock >= 0 && activeSelEndBlock >= 0) {
            const lo = Math.min(activeSelStartBlock, activeSelEndBlock)
            const hi = Math.max(activeSelStartBlock, activeSelEndBlock)
            if (lineIndex >= lo && lineIndex <= hi)
                return true
        }
        return false
    }

    function setContent(value) {
        if (editorRoot.text !== value)
            editorRoot.text = value
        if (textEdit.text !== value)
            textEdit.text = value
        applyLayoutSafe()
        syncCursorState()
    }

    function forceEditFocus() {
        textEdit.forceActiveFocus()
        if (moveCursorToEndOnShow)
            textEdit.cursorPosition = textEdit.text.length
        syncCursorState()
    }

    function lineCount() {
        return textEdit.text.split("\n").length
    }

    function lineStartOffset(lineIndex) {
        const lines = textEdit.text.split("\n")
        let pos = 0
        const limit = Math.max(0, Math.min(lineIndex, lines.length - 1))
        for (let i = 0; i < limit; ++i)
            pos += lines[i].length + 1
        return pos
    }

    function rectForLine(lineIndex) {
        if (lineIndex < 0)
            return Qt.rect(0, 0, 0, 0)
        return textEdit.positionToRectangle(lineStartOffset(lineIndex))
    }

    function lineAtY(contentY) {
        const pos = textEdit.positionAt(4, Math.max(0, Math.min(contentY, textEdit.height - 1)))
        return textEdit.blockOfPos(pos)
    }

    function syncCursorState() {
        const cb = textEdit.activeFocus ? textEdit.blockOfPos(textEdit.cursorPosition) : -1
        mdHighlighter.cursorBlock = cb
        editorRoot.activeCursorBlock = cb
        if (textEdit.selectionStart !== textEdit.selectionEnd) {
            const s = textEdit.blockOfPos(textEdit.selectionStart)
            const e = textEdit.blockOfPos(textEdit.selectionEnd)
            mdHighlighter.selectionStartBlock = s
            mdHighlighter.selectionEndBlock = e
            editorRoot.activeSelStartBlock = s
            editorRoot.activeSelEndBlock = e
        } else {
            mdHighlighter.selectionStartBlock = -1
            mdHighlighter.selectionEndBlock = -1
            editorRoot.activeSelStartBlock = -1
            editorRoot.activeSelEndBlock = -1
        }
    }

    MarkdownBlockOps {
        id: blockOps
    }

    LiveMarkdownHighlighter {
        id: mdHighlighter
        document: textEdit.textDocument
        foreground: editorRoot.foreground
        muted: editorRoot.muted
        accent: editorRoot.accent
        codeBackground: editorRoot.codeBackground
        codeForeground: editorRoot.codeForeground
        basePixelSize: editorRoot.basePixelSize
    }

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: Math.max(height, textEdit.implicitHeight + 24)
        boundsBehavior: Flickable.StopAtBounds

        // 18px left gutter for Logseq-style ⋮⋮ drag handle
        Item {
            id: gutter
            width: 18
            height: flick.contentHeight
            z: 2

            // Hover / drag handle (⋮⋮)
            Rectangle {
                id: dragHandle
                objectName: "blockDragHandle"
                readonly property bool showHandle: editorRoot.draggingBlock || (editorRoot.hoveredLine >= 0 && textEdit.text.split("\n")[editorRoot.hoveredLine] !== undefined && textEdit.text.split("\n")[editorRoot.hoveredLine].trim() !== "")
                visible: showHandle
                width: 16
                height: 20
                x: 1
                y: {
                    const ln = editorRoot.draggingBlock ? editorRoot.dragSrcStart : editorRoot.hoveredLine
                    if (ln < 0) return 0
                    const r = editorRoot.rectForLine(ln)
                    return Math.max(0, r.y + (r.height - height) * 0.5)
                }
                radius: 3
                color: (handleMouse.containsMouse || editorRoot.draggingBlock)
                       ? Qt.rgba(editorRoot.foreground.r, editorRoot.foreground.g, editorRoot.foreground.b, 0.12)
                       : "transparent"

                Canvas {
                    id: dotsCanvas
                    anchors.centerIn: parent
                    width: 8
                    height: 12
                    property color dotColor: (handleMouse.containsMouse || editorRoot.draggingBlock)
                                             ? editorRoot.accent : editorRoot.muted
                    onDotColorChanged: requestPaint()
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        ctx.fillStyle = dotColor
                        for (let r = 0; r < 3; ++r) {
                            for (let c = 0; c < 2; ++c) {
                                ctx.beginPath()
                                ctx.arc(2 + c * 4, 2 + r * 4, 1.1, 0, Math.PI * 2)
                                ctx.fill()
                            }
                        }
                    }
                }

                MouseArea {
                    id: handleMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: editorRoot.draggingBlock ? Qt.ClosedHandCursor : Qt.OpenHandCursor

                    onPressed: (mouse) => {
                        const ln = editorRoot.hoveredLine >= 0 ? editorRoot.hoveredLine : 0
                        const range = blockOps.blockRangeAtLine(textEdit.text, ln)
                        editorRoot.dragSrcStart = range.startLine
                        editorRoot.dragSrcEnd = range.endLine
                        editorRoot.dragTargetLine = range.startLine
                        editorRoot.draggingBlock = true
                        mouse.accepted = true
                    }
                    onPositionChanged: (mouse) => {
                        if (!editorRoot.draggingBlock)
                            return
                        const pt = mapToItem(textEdit, mouse.x, mouse.y)
                        const ln = editorRoot.lineAtY(pt.y)
                        const r = editorRoot.rectForLine(ln)
                        editorRoot.dragTargetLine = (pt.y > r.y + r.height * 0.5) ? (ln + 1) : ln
                    }
                    onReleased: {
                        if (editorRoot.draggingBlock) {
                            const moved = blockOps.moveBlockRange(
                                textEdit.textDocument,
                                editorRoot.dragSrcStart,
                                editorRoot.dragSrcEnd,
                                editorRoot.dragTargetLine)
                            if (moved !== editorRoot.dragSrcStart) {
                                editorRoot.text = textEdit.text
                                editorRoot.textEdited(textEdit.text)
                                editorRoot.applyLayoutSafe()
                                editorRoot.syncCursorState()
                            }
                            editorRoot.draggingBlock = false
                            editorRoot.dragSrcStart = -1
                            editorRoot.dragSrcEnd = -1
                            editorRoot.dragTargetLine = -1
                        }
                    }
                    onCanceled: {
                        editorRoot.draggingBlock = false
                        editorRoot.dragSrcStart = -1
                        editorRoot.dragSrcEnd = -1
                        editorRoot.dragTargetLine = -1
                    }
                }
            }
        }

        // Hover tracking across lines inside flickable
        HoverHandler {
            id: editorHover
            onPointChanged: {
                if (editorRoot.draggingBlock)
                    return
                const y = point.position.y + flick.contentY
                editorRoot.hoveredLine = editorRoot.lineAtY(y)
            }
            onHoveredChanged: {
                if (!hovered && !editorRoot.draggingBlock && !handleMouse.containsMouse)
                    editorRoot.hoveredLine = -1
            }
        }

        // Obsidian-style per-row inactive checklist checkboxes & bullet dots
        // (raw prefix is revealed on the active cursor/selection row only)
        Item {
            id: listOverlayLayer
            x: 18
            y: 0
            width: Math.max(0, flick.width - 18)
            height: flick.contentHeight
            z: 3

            readonly property var listItems: {
                const _rev = editorRoot._layoutRev
                const lines = textEdit.text.split("\n")
                const items = []
                let inFence = false
                let fenceChar = ""
                let fenceLen = 0
                for (let i = 0; i < lines.length; ++i) {
                    const line = lines[i]
                    const fm = line.match(/^\s*(`{3,}|~{3,})/)
                    if (fm) {
                        const marker = fm[1]
                        if (!inFence) {
                            inFence = true
                            fenceChar = marker[0]
                            fenceLen = marker.length
                        } else if (marker[0] === fenceChar && marker.length >= fenceLen && line.trim().length === marker.length) {
                            inFence = false
                            fenceChar = ""
                            fenceLen = 0
                        }
                        continue
                    }
                    if (inFence)
                        continue
                    const tm = line.match(/^(\s*)[-*]\s+\[([ xX])\]\s+/)
                    if (tm) {
                        items.push({
                            line: i,
                            kind: "task",
                            checked: tm[2].toLowerCase() === "x",
                            indent: tm[1].length
                        })
                        continue
                    }
                    const bm = line.match(/^(\s*)[-*]\s+/)
                    if (bm) {
                        items.push({
                            line: i,
                            kind: "bullet",
                            checked: false,
                            indent: bm[1].length
                        })
                    }
                }
                return items
            }

            Repeater {
                model: listOverlayLayer.listItems
                delegate: Item {
                    required property var modelData
                    readonly property bool rowActive: editorRoot.isLineActive(modelData.line)
                    readonly property rect lineRect: {
                        const _rev = editorRoot._layoutRev
                        return editorRoot.rectForLine(modelData.line)
                    }
                    visible: !rowActive && textEdit.text.length > 0
                    x: Math.min(modelData.indent * 7, 56) + 2
                    y: Math.max(0, lineRect.y + (Math.min(lineRect.height, editorRoot.basePixelSize * 1.45) - 16) * 0.5 + 2)
                    width: 16
                    height: 16

                    // Checkbox overlay (clickable to toggle [ ] <-> [x])
                    Rectangle {
                        visible: modelData.kind === "task"
                        anchors.centerIn: parent
                        width: 15
                        height: 15
                        radius: 3
                        color: modelData.checked ? editorRoot.accent : "transparent"
                        border.width: 1.5
                        border.color: modelData.checked ? editorRoot.accent : editorRoot.muted

                        Canvas {
                            id: checkMarkCanvas
                            visible: modelData.checked
                            anchors.fill: parent
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.strokeStyle = editorRoot.selectionForeground
                                ctx.lineWidth = 2
                                ctx.lineCap = "round"
                                ctx.lineJoin = "round"
                                ctx.beginPath()
                                ctx.moveTo(3.8, 7.8)
                                ctx.lineTo(6.6, 10.6)
                                ctx.lineTo(11.3, 4.9)
                                ctx.stroke()
                            }
                            Connections {
                                target: editorRoot
                                function onSelectionForegroundChanged() { checkMarkCanvas.requestPaint() }
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -2
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (blockOps.toggleCheckboxAtLine(textEdit.textDocument, modelData.line)) {
                                    editorRoot.text = textEdit.text
                                    editorRoot.textEdited(textEdit.text)
                                    editorRoot.applyLayoutSafe()
                                    editorRoot.syncCursorState()
                                }
                            }
                        }
                    }

                    // Bullet dot overlay
                    Rectangle {
                        visible: modelData.kind === "bullet"
                        anchors.centerIn: parent
                        width: 5
                        height: 5
                        radius: 2.5
                        color: editorRoot.muted
                    }
                }
            }
        }

        // Crisp 2px accent horizontal drop-indicator line between blocks
        Rectangle {
            objectName: "blockDropIndicator"
            visible: editorRoot.draggingBlock && editorRoot.dragTargetLine >= 0
            x: 18
            width: Math.max(0, flick.width - 20)
            height: 2
            radius: 1
            color: editorRoot.accent
            z: 5
            y: {
                const count = editorRoot.lineCount()
                if (editorRoot.dragTargetLine >= count) {
                    const lastR = editorRoot.rectForLine(Math.max(0, count - 1))
                    return lastR.y + lastR.height + 1
                }
                const r = editorRoot.rectForLine(editorRoot.dragTargetLine)
                return Math.max(0, r.y - 1)
            }
        }

        TextEdit {
            id: textEdit
            objectName: "liveMarkdownTextEdit"
            x: 18
            y: 0
            width: Math.max(40, flick.width - 18)
            height: Math.max(flick.height, implicitHeight + 16)
            text: editorRoot.text
            color: editorRoot.foreground
            selectionColor: editorRoot.selectionBackground
            selectedTextColor: editorRoot.selectionForeground
            palette.highlight: editorRoot.selectionBackground
            palette.highlightedText: editorRoot.selectionForeground
            font.pixelSize: editorRoot.basePixelSize
            wrapMode: TextEdit.Wrap
            selectByMouse: true
            textFormat: TextEdit.PlainText

            MouseArea {
                objectName: "editorContextMenuArea"
                anchors.fill: parent
                acceptedButtons: Qt.RightButton
                onPressed: (mouse) => {
                    mouse.accepted = true
                    editorRoot.savedSelStart = Math.min(textEdit.selectionStart, textEdit.selectionEnd)
                    editorRoot.savedSelEnd = Math.max(textEdit.selectionStart, textEdit.selectionEnd)
                    editContextMenu.popup(mouse.x, mouse.y)
                }
            }

            Menu {
                id: editContextMenu
                objectName: "editorContextMenu"
                focus: false
                modal: false
                dim: false
                background: Rectangle {
                    implicitWidth: 160
                    radius: 8
                    color: editorRoot.surfaceColor
                    border.width: 1
                    border.color: editorRoot.borderColor
                }
                MenuItem {
                    objectName: "editorMenuCut"
                    text: qsTr("Cut")
                    enabled: editorRoot.savedSelEnd > editorRoot.savedSelStart
                    background: Rectangle {
                        color: parent.hovered && parent.enabled ? editorRoot.hoverColor : "transparent"
                        radius: 6
                    }
                    contentItem: Text {
                        text: parent.text
                        color: parent.enabled ? editorRoot.foreground : editorRoot.muted
                        font.pixelSize: 13
                        verticalAlignment: Text.AlignVCenter
                        leftPadding: 8
                    }
                    onTriggered: {
                        if (editorRoot.savedSelEnd > editorRoot.savedSelStart)
                            textEdit.select(editorRoot.savedSelStart, editorRoot.savedSelEnd)
                        textEdit.cut()
                        textEdit.forceActiveFocus()
                    }
                }
                MenuItem {
                    objectName: "editorMenuCopy"
                    text: qsTr("Copy")
                    enabled: editorRoot.savedSelEnd > editorRoot.savedSelStart
                    background: Rectangle {
                        color: parent.hovered && parent.enabled ? editorRoot.hoverColor : "transparent"
                        radius: 6
                    }
                    contentItem: Text {
                        text: parent.text
                        color: parent.enabled ? editorRoot.foreground : editorRoot.muted
                        font.pixelSize: 13
                        verticalAlignment: Text.AlignVCenter
                        leftPadding: 8
                    }
                    onTriggered: {
                        if (editorRoot.savedSelEnd > editorRoot.savedSelStart)
                            textEdit.select(editorRoot.savedSelStart, editorRoot.savedSelEnd)
                        textEdit.copy()
                        textEdit.forceActiveFocus()
                    }
                }
                MenuItem {
                    objectName: "editorMenuPaste"
                    text: qsTr("Paste")
                    enabled: textEdit.canPaste
                    background: Rectangle {
                        color: parent.hovered && parent.enabled ? editorRoot.hoverColor : "transparent"
                        radius: 6
                    }
                    contentItem: Text {
                        text: parent.text
                        color: parent.enabled ? editorRoot.foreground : editorRoot.muted
                        font.pixelSize: 13
                        verticalAlignment: Text.AlignVCenter
                        leftPadding: 8
                    }
                    onTriggered: {
                        if (editorRoot.savedSelEnd > editorRoot.savedSelStart)
                            textEdit.select(editorRoot.savedSelStart, editorRoot.savedSelEnd)
                        textEdit.paste()
                        textEdit.forceActiveFocus()
                    }
                }
                MenuSeparator {
                    contentItem: Rectangle {
                        implicitHeight: 1
                        color: editorRoot.borderColor
                    }
                }
                MenuItem {
                    objectName: "editorMenuSelectAll"
                    text: qsTr("Select All")
                    background: Rectangle {
                        color: parent.hovered ? editorRoot.hoverColor : "transparent"
                        radius: 6
                    }
                    contentItem: Text {
                        text: parent.text
                        color: editorRoot.foreground
                        font.pixelSize: 13
                        verticalAlignment: Text.AlignVCenter
                        leftPadding: 8
                    }
                    onTriggered: {
                        textEdit.selectAll()
                        textEdit.forceActiveFocus()
                    }
                }
            }

            function blockOfPos(pos) {
                if (pos <= 0)
                    return 0
                let count = 0
                const t = textEdit.text
                const limit = Math.min(pos, t.length)
                for (let i = 0; i < limit; ++i) {
                    if (t.charCodeAt(i) === 10)
                        ++count
                }
                return count
            }

            onCursorPositionChanged: editorRoot.syncCursorState()
            onSelectionStartChanged: editorRoot.syncCursorState()
            onSelectionEndChanged: editorRoot.syncCursorState()
            onActiveFocusChanged: editorRoot.syncCursorState()

            onTextChanged: {
                if (text !== editorRoot.text) {
                    editorRoot.text = text
                    editorRoot.textEdited(text)
                    editorRoot.applyLayoutSafe()
                    editorRoot.syncCursorState()
                }
            }

            Keys.onPressed: (event) => {
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                        && (event.modifiers & Qt.ControlModifier)) {
                    editorRoot.commitRequested(textEdit.text)
                    event.accepted = true
                    return
                }
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    const nextPos = blockOps.handleSmartEnter(textEdit.textDocument, textEdit.cursorPosition)
                    if (nextPos >= 0) {
                        textEdit.cursorPosition = nextPos
                        editorRoot.applyLayoutSafe()
                        editorRoot.syncCursorState()
                        event.accepted = true
                        return
                    }
                }
                if (event.key === Qt.Key_Tab) {
                    const res = blockOps.indentSelection(textEdit.textDocument, textEdit.selectionStart, textEdit.selectionEnd, false)
                    textEdit.select(res.start, res.end)
                    editorRoot.applyLayoutSafe()
                    editorRoot.syncCursorState()
                    event.accepted = true
                    return
                }
                if (event.key === Qt.Key_Backtab) {
                    const res = blockOps.indentSelection(textEdit.textDocument, textEdit.selectionStart, textEdit.selectionEnd, true)
                    textEdit.select(res.start, res.end)
                    editorRoot.applyLayoutSafe()
                    editorRoot.syncCursorState()
                    event.accepted = true
                    return
                }
                if (event.key === Qt.Key_Escape) {
                    editorRoot.cancelRequested(textEdit.text)
                    event.accepted = true
                    return
                }
            }
        }
    }

    Component.onCompleted: applyLayoutSafe()

    onVisibleChanged: {
        if (visible && focusOnShow) {
            applyLayoutSafe()
            forceEditFocus()
        }
    }
}
