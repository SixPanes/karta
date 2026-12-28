import QtQuick
import QtWebEngine

Item {
    id: webRoot

    property string nodeId: ""
    property string urlString: ""
    property string htmlContent: ""
    property string baseUrl: ""
    property bool interactive: false
    readonly property alias isLoading: webView.loading

    function reload() {
        if (htmlContent !== "")
            webView.loadHtml(htmlContent, baseUrl)
        else if (urlString !== "")
            webView.reload()
    }

    function syncContent() {
        if (htmlContent !== "")
            webView.loadHtml(htmlContent, baseUrl)
    }

    Component.onCompleted: syncContent()
    onHtmlContentChanged: syncContent()
    onBaseUrlChanged: syncContent()
    onInteractiveChanged: {
        if (interactive)
            Qt.callLater(() => webView.forceActiveFocus())
    }

    WebEngineView {
        id: webView
        anchors.fill: parent
        backgroundColor: "transparent"
        enabled: webRoot.interactive
        focus: webRoot.interactive
        url: webRoot.htmlContent === "" ? webRoot.urlString : ""

        settings.pluginsEnabled: true
        settings.pdfViewerEnabled: true
        settings.javascriptEnabled: true
        settings.javascriptCanOpenWindows: false
        settings.localContentCanAccessRemoteUrls: false
        settings.localContentCanAccessFileUrls: false

        onNavigationRequested: (request) => {
            const href = request.url.toString()
            if (href.startsWith("canvas-wiki://") || href.startsWith("canvas-file://")) {
                request.reject()
                backend.activateLink(webRoot.nodeId, href)
                return
            }
            if (href.startsWith("file://") && (webRoot.htmlContent !== "" || !webRoot.urlString.startsWith("file://"))) {
                request.reject()
                return
            }
            if (request.navigationType === WebEngineNavigationRequest.LinkClickedNavigation
                    && (href.startsWith("http://") || href.startsWith("https://"))
                    && webRoot.urlString === "") {
                request.reject()
                Qt.openUrlExternally(request.url)
            }
        }

        onNewWindowRequested: (request) => {
            const href = request.requestedUrl.toString()
            if (request.userInitiated && (href.startsWith("http://") || href.startsWith("https://")))
                Qt.openUrlExternally(request.requestedUrl)
        }
    }
}
