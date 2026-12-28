import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia

Item {
    id: mediaRoot
    objectName: "mediaCardView"

    property string sourceUrl: ""
    property string title: ""
    property bool isAudio: false
    property bool interactive: false
    property bool activated: false
    property bool pausedExternally: false
    property bool userMuted: false

    readonly property bool isPlaying: playerLoader.item !== null && playerLoader.item.isPlaying
    readonly property int currentPosition: playerLoader.item !== null ? playerLoader.item.position : 0
    readonly property int currentDuration: playerLoader.item !== null ? playerLoader.item.duration : 0
    readonly property bool currentSeekable: playerLoader.item !== null && playerLoader.item.seekable
    readonly property color scrimBg: theme.light ? Qt.rgba(1, 1, 1, 0.84) : Qt.rgba(0.06, 0.07, 0.09, 0.84)
    readonly property color ctrlFg: theme.foreground

    function formatTime(ms) {
        const totalSec = Math.max(0, Math.floor(ms / 1000))
        const m = Math.floor(totalSec / 60)
        const s = totalSec % 60
        return m + ":" + (s < 10 ? "0" : "") + s
    }

    function activateAndPlay() {
        if (sourceUrl === "")
            return
        if (!activated) {
            activated = true
        } else if (playerLoader.item !== null) {
            playerLoader.item.play()
        }
    }

    function pausePlayback() {
        if (playerLoader.item !== null)
            playerLoader.item.pause()
    }

    function unloadPlayback() {
        if (playerLoader.item !== null)
            playerLoader.item.stop()
        activated = false
    }

    onPausedExternallyChanged: {
        if (pausedExternally && activated)
            unloadPlayback()
    }

    onSourceUrlChanged: {
        if (activated)
            unloadPlayback()
    }

    Component {
        id: playerComponent

        Item {
            id: activePlayer
            anchors.fill: parent

            readonly property bool isPlaying: player.playbackState === MediaPlayer.PlayingState
            readonly property int position: player.position
            readonly property int duration: player.duration
            readonly property bool seekable: player.seekable

            function play() { player.play() }
            function pause() { player.pause() }
            function stop() { player.stop() }
            function seek(ms) { player.position = ms }

            AudioOutput {
                id: audioOut
                muted: mediaRoot.userMuted
            }

            MediaPlayer {
                id: player
                source: mediaRoot.sourceUrl
                audioOutput: audioOut
                videoOutput: mediaRoot.isAudio ? null : videoOut
            }

            VideoOutput {
                id: videoOut
                visible: !mediaRoot.isAudio
                anchors.fill: parent
                fillMode: VideoOutput.PreserveAspectFit
            }

            Component.onCompleted: player.play()
            Component.onDestruction: player.stop()
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: 6
        color: mediaRoot.isAudio
               ? (theme.light ? Qt.rgba(0, 0, 0, 0.04) : Qt.rgba(0, 0, 0, 0.25))
               : (theme.light ? Qt.rgba(0, 0, 0, 0.06) : Qt.rgba(0, 0, 0, 0.55))
        clip: true

        // Lazy MediaPlayer loader — zero FFmpeg threads or decode buffers until user clicks Play
        Loader {
            id: playerLoader
            objectName: "mediaPlayerLoader"
            anchors.fill: parent
            active: mediaRoot.activated && mediaRoot.sourceUrl !== ""
            sourceComponent: playerComponent
        }

        // Audio emblem (when activated audio is playing/paused)
        Text {
            visible: mediaRoot.isAudio && mediaRoot.activated
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -16
            text: "♫"
            color: theme.accent
            font.pixelSize: 28
        }

        // Lightweight unactivated placeholder (zero FFmpeg/GPU overhead)
        Item {
            id: mediaPlaceholder
            objectName: "mediaPlaceholder"
            visible: !mediaRoot.activated
            anchors.fill: parent

            Column {
                anchors.centerIn: parent
                spacing: 8
                width: parent.width - 24

                // Centered clickable play button
                Rectangle {
                    id: placeholderPlayBtn
                    objectName: "mediaCenterPlayBadge"
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: mediaRoot.isAudio ? 38 : 48
                    height: mediaRoot.isAudio ? 38 : 48
                    radius: width * 0.5
                    color: placeholderPlayMouse.containsMouse
                           ? theme.accent
                           : mediaRoot.scrimBg
                    border.width: 1
                    border.color: placeholderPlayMouse.containsMouse ? theme.accent : theme.surfaceBorder

                    Text {
                        anchors.centerIn: parent
                        anchors.horizontalCenterOffset: 2
                        text: "▶"
                        color: placeholderPlayMouse.containsMouse ? theme.accentForeground : theme.accent
                        font.pixelSize: mediaRoot.isAudio ? 15 : 19
                    }

                    MouseArea {
                        id: placeholderPlayMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: mediaRoot.activateAndPlay()
                    }
                }

                Text {
                    visible: !mediaRoot.isAudio || mediaRoot.height >= 96
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: mediaRoot.title !== "" ? mediaRoot.title : (mediaRoot.isAudio ? "♫" : qsTr("Click to play"))
                    color: theme.mutedForeground
                    font.pixelSize: 11
                    elide: Text.ElideMiddle
                }
            }
        }

        // Centered resume badge when activated video is paused
        Rectangle {
            objectName: "mediaResumeBadge"
            visible: mediaRoot.activated && !mediaRoot.isAudio && !mediaRoot.isPlaying
            anchors.centerIn: parent
            width: 44
            height: 44
            radius: 22
            color: mediaRoot.scrimBg
            border.width: 1
            border.color: theme.surfaceBorder
            opacity: resumeBadgeMouse.containsMouse ? 1.0 : 0.88

            Text {
                anchors.centerIn: parent
                anchors.horizontalCenterOffset: 2
                text: "▶"
                color: theme.accent
                font.pixelSize: 18
            }

            MouseArea {
                id: resumeBadgeMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: mediaRoot.activateAndPlay()
            }
        }

        // Bottom control bar (shown once activated; directly clickable on canvas)
        Rectangle {
            objectName: "mediaControlsBar"
            visible: mediaRoot.activated
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 32
            color: mediaRoot.scrimBg

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 8
                spacing: 4

                Rectangle {
                    objectName: "mediaPlayPauseBtn"
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    radius: 4
                    color: playMouse.containsMouse
                           ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.22)
                           : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: mediaRoot.isPlaying ? "❚❚" : "▶"
                        color: mediaRoot.ctrlFg
                        font.pixelSize: 11
                    }
                    MouseArea {
                        id: playMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (mediaRoot.isPlaying)
                                mediaRoot.pausePlayback()
                            else
                                mediaRoot.activateAndPlay()
                        }
                    }
                }

                Rectangle {
                    objectName: "mediaStopUnloadBtn"
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    radius: 4
                    color: stopMouse.containsMouse
                           ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.22)
                           : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: "■"
                        color: mediaRoot.ctrlFg
                        font.pixelSize: 10
                    }
                    MouseArea {
                        id: stopMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.text: qsTr("Stop and unload")
                        onClicked: mediaRoot.unloadPlayback()
                    }
                }

                Slider {
                    id: seekSlider
                    objectName: "mediaSeekSlider"
                    Layout.fillWidth: true
                    from: 0
                    to: Math.max(1, mediaRoot.currentDuration)
                    value: mediaRoot.currentPosition
                    enabled: mediaRoot.currentSeekable
                    onMoved: {
                        if (playerLoader.item !== null)
                            playerLoader.item.seek(value)
                    }

                    background: Rectangle {
                        x: seekSlider.leftPadding
                        y: seekSlider.topPadding + seekSlider.availableHeight * 0.5 - height * 0.5
                        width: seekSlider.availableWidth
                        height: 4
                        radius: 2
                        color: theme.surfaceBorder

                        Rectangle {
                            width: seekSlider.visualPosition * parent.width
                            height: parent.height
                            radius: 2
                            color: theme.accent
                        }
                    }

                    handle: Rectangle {
                        x: seekSlider.leftPadding + seekSlider.visualPosition * (seekSlider.availableWidth - width)
                        y: seekSlider.topPadding + seekSlider.availableHeight * 0.5 - height * 0.5
                        width: 10
                        height: 10
                        radius: 5
                        color: theme.accent
                        border.width: 1
                        border.color: mediaRoot.ctrlFg
                    }
                }

                Text {
                    objectName: "mediaTimeLabel"
                    text: mediaRoot.formatTime(mediaRoot.currentPosition) + " / " + mediaRoot.formatTime(mediaRoot.currentDuration)
                    color: mediaRoot.ctrlFg
                    font.pixelSize: 10
                    font.family: "monospace"
                }

                Rectangle {
                    objectName: "mediaMuteBtn"
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    radius: 4
                    color: muteMouse.containsMouse
                           ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.22)
                           : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: mediaRoot.userMuted ? "🔇" : "🔊"
                        color: mediaRoot.ctrlFg
                        font.pixelSize: 11
                    }
                    MouseArea {
                        id: muteMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: mediaRoot.userMuted = !mediaRoot.userMuted
                    }
                }
            }
        }
    }
}
