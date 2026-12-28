import QtQuick

Rectangle {
    id: minimapRoot

    required property real panX
    required property real panY
    required property real zoom
    required property real viewportWidth
    required property real viewportHeight

    signal panRequested(real nextPanX, real nextPanY)

    width: 184
    height: 124
    radius: Math.max(10, theme.radius)
    color: Qt.rgba(theme.surfaceElevated.r, theme.surfaceElevated.g, theme.surfaceElevated.b, 0.92)
    border.width: 1
    border.color: theme.surfaceBorder
    z: 880

    readonly property var nodesList: backend.minimapNodes

    onNodesListChanged: mapCanvas.requestPaint()
    onPanXChanged: mapCanvas.requestPaint()
    onPanYChanged: mapCanvas.requestPaint()
    onZoomChanged: mapCanvas.requestPaint()
    onViewportWidthChanged: mapCanvas.requestPaint()
    onViewportHeightChanged: mapCanvas.requestPaint()

    Connections {
        target: backend
        function onSelectionChanged() { mapCanvas.requestPaint() }
        function onGraphChanged() { mapCanvas.requestPaint() }
    }

    Connections {
        target: theme
        function onChanged() { mapCanvas.requestPaint() }
    }

    function computeTransform() {
        const list = nodesList
        let minX = -panX / zoom
        let minY = -panY / zoom
        let maxX = minX + viewportWidth / zoom
        let maxY = minY + viewportHeight / zoom

        for (let i = 0; i < list.length; ++i) {
            const n = list[i]
            minX = Math.min(minX, n.x)
            minY = Math.min(minY, n.y)
            maxX = Math.max(maxX, n.x + n.width)
            maxY = Math.max(maxY, n.y + n.height)
        }

        const pad = 40
        minX -= pad
        minY -= pad
        maxX += pad
        maxY += pad

        const spanW = Math.max(1, maxX - minX)
        const spanH = Math.max(1, maxY - minY)
        const innerW = width - 16
        const innerH = height - 16
        const scale = Math.min(innerW / spanW, innerH / spanH)
        const offsetX = 8 + (innerW - spanW * scale) * 0.5
        const offsetY = 8 + (innerH - spanH * scale) * 0.5
        return { minX: minX, minY: minY, scale: scale, offsetX: offsetX, offsetY: offsetY }
    }

    function centerViewportAt(mx, my) {
        const tf = computeTransform()
        const wx = tf.minX + (mx - tf.offsetX) / tf.scale
        const wy = tf.minY + (my - tf.offsetY) / tf.scale
        panRequested(viewportWidth * 0.5 - wx * zoom, viewportHeight * 0.5 - wy * zoom)
    }

    Canvas {
        id: mapCanvas
        anchors.fill: parent

        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            const tf = minimapRoot.computeTransform()
            const list = minimapRoot.nodesList

            // Groups first
            for (let i = 0; i < list.length; ++i) {
                const n = list[i]
                if (!n.isGroup) continue
                const rx = tf.offsetX + (n.x - tf.minX) * tf.scale
                const ry = tf.offsetY + (n.y - tf.minY) * tf.scale
                const rw = Math.max(3, n.width * tf.scale)
                const rh = Math.max(2, n.height * tf.scale)
                ctx.fillStyle = n.color !== "" ? n.color : theme.surfaceBorder
                ctx.globalAlpha = 0.08
                ctx.fillRect(rx, ry, rw, rh)
                ctx.strokeStyle = n.isSelected ? theme.accent : (n.color !== "" ? n.color : theme.surfaceBorder)
                ctx.globalAlpha = 0.55
                ctx.lineWidth = 1
                ctx.strokeRect(rx, ry, rw, rh)
            }

            // Cards — uniform card surface with colored outlines matching the main board
            for (let i = 0; i < list.length; ++i) {
                const n = list[i]
                if (n.isGroup) continue
                const rx = tf.offsetX + (n.x - tf.minX) * tf.scale
                const ry = tf.offsetY + (n.y - tf.minY) * tf.scale
                const rw = Math.max(3, n.width * tf.scale)
                const rh = Math.max(2, n.height * tf.scale)
                ctx.globalAlpha = 0.88
                ctx.fillStyle = theme.surface
                ctx.fillRect(rx, ry, rw, rh)
                ctx.globalAlpha = n.isSelected ? 1.0 : 0.85
                ctx.strokeStyle = n.isSelected ? theme.accent : (n.color !== "" ? n.color : theme.surfaceBorder)
                ctx.lineWidth = n.isSelected ? 1.5 : 1.15
                ctx.strokeRect(rx, ry, rw, rh)
            }

            // Viewport rectangle
            const vx = tf.offsetX + ((-minimapRoot.panX / minimapRoot.zoom) - tf.minX) * tf.scale
            const vy = tf.offsetY + ((-minimapRoot.panY / minimapRoot.zoom) - tf.minY) * tf.scale
            const vw = (minimapRoot.viewportWidth / minimapRoot.zoom) * tf.scale
            const vh = (minimapRoot.viewportHeight / minimapRoot.zoom) * tf.scale
            ctx.globalAlpha = 1.0
            ctx.strokeStyle = theme.accent
            ctx.lineWidth = 1.5
            ctx.strokeRect(vx, vy, vw, vh)
        }
    }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onPressed: (mouse) => minimapRoot.centerViewportAt(mouse.x, mouse.y)
        onPositionChanged: (mouse) => {
            if (mouse.buttons & Qt.LeftButton)
                minimapRoot.centerViewportAt(mouse.x, mouse.y)
        }
    }
}
