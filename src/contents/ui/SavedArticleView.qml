import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.fluxkap
import "."

BrowserView {
  // becomes null if the article is removed while it is shown
  required property QtObject savedArticle
  readonly property int articleState: savedArticle ? savedArticle.state : -1
  property url shownUrl
  property string shownState
  // reading count makes the bindings follow additions and removals
  property QtObject nextArticle: App.offlineLibrary.count >= 0 ? App.offlineLibrary.findNextArticle(savedArticle) : null
  property QtObject previousArticle: App.offlineLibrary.count >= 0 ? App.offlineLibrary.findPreviousArticle(savedArticle) : null

  id: page
  url: shownUrl

  // the page file is rewritten as downloads progress
  function showPage() {
    if (!savedArticle)
      return;

    // both change handlers below fire when another article is shown: load it once
    const state = savedArticle.id + ":" + savedArticle.state;

    if (state === shownState)
      return;
    shownState = state;
    if (shownUrl == savedArticle.pageUrl)
      webView.reload();
    else
      shownUrl = savedArticle.pageUrl;
  }

  onArticleStateChanged: showPage()
  onSavedArticleChanged: {
    markRead();
    showPage();
  }
  Component.onCompleted: {
    markRead();
    showPage();
  }

  function markRead() {
    if (!savedArticle)
      return;
    App.offlineLibrary.link(savedArticle);
    savedArticle.read = true;
  }

  // the article's own view while it is still in its feed, the browser otherwise
  function openSource() {
    App.offlineLibrary.link(savedArticle);

    const article = savedArticle.source;

    if (article === null) {
      Qt.openUrlExternally(savedArticle.link);
      return;
    }

    const feed = App.offlineLibrary.sourceFeed(savedArticle);

    // replace() works from the current column: make sure that is not the list
    pageStack.currentIndex = pageStack.depth - 1;
    pageStack.replace(Qt.resolvedUrl(feed.skipPreviewSetting !== 2 ? "./Article.qml" : "./BrowserArticleView.qml"),
                      { model: article, feed: feed });
  }

  // links leave the offline copy: hand them to the system browser
  Connections {
    target: page.webView
    ignoreUnknownSignals: true

    // Qt WebEngine
    function onNavigationRequested(request) {
      if (!request.url.toString().startsWith("file:")) {
        request.reject();
        Qt.openUrlExternally(request.url);
      }
    }

    // Qt WebView
    function onLoadingChanged(loadRequest) {
      const target = loadRequest.url.toString();

      if (typeof page.webView.navigationRequested === "undefined" && target.startsWith("http")) {
        page.webView.stop();
        page.webView.goBack();
        Qt.openUrlExternally(loadRequest.url);
      }
    }
  }

  actions: [
    Kirigami.Action {
      text: i18n("Next")
      icon.name: "arrow-up"
      tooltip: i18n("Go to the next article")
      shortcut: "Alt+Up"
      enabled: page.nextArticle !== null
      onTriggered: page.savedArticle = page.nextArticle
    },
    Kirigami.Action {
      text: i18n("Previous")
      icon.name: "arrow-down"
      tooltip: i18n("Go to the previous article")
      shortcut: "Alt+Down"
      enabled: page.previousArticle !== null
      onTriggered: page.savedArticle = page.previousArticle
    },
    Kirigami.Action {
      text: i18n("Downloads")
      icon.name: "download"
      tooltip: i18n("Choose which attachments are kept on the device")
      visible: savedArticle !== null && savedArticle.hasChoices
      onTriggered: window.openMediaDialog(savedArticle, false)
    },
    Kirigami.Action {
      text: i18n("Retry download")
      icon.name: "view-refresh"
      tooltip: i18n("Download the missing parts of this article again")
      visible: savedArticle !== null && savedArticle.state >= SavedArticle.Incomplete
      onTriggered: App.offlineLibrary.retry(savedArticle)
    },
    Kirigami.Action {
      text: i18n("Remove from saved")
      icon.name: "bookmark-remove"
      tooltip: i18n("Delete the offline copy of this article")
      enabled: savedArticle !== null
      onTriggered: {
        const article = savedArticle;

        pageStack.pop();
        App.offlineLibrary.remove(article);
      }
    },
    Kirigami.Action {
      text: i18n("Open")
      icon.name: "window-new"
      tooltip: savedArticle !== null && savedArticle.source !== null ? i18n("Open the article in its feed") : i18n("Open in a web browser")
      shortcut: "Ctrl+Alt+O"
      enabled: savedArticle !== null && (savedArticle.source !== null || savedArticle.link.toString().length > 0)
      onTriggered: page.openSource()
    },
    Kirigami.Action {
      text: i18n("Mark as unread")
      icon.name: "mail-mark-unread"
      enabled: savedArticle !== null && savedArticle.source !== null
      onTriggered: savedArticle.read = false
    }
  ]

  // same Esc behaviour as the other article views
  Shortcut {
    sequence: "Esc"
    onActivatedAmbiguously: {
      if (!window.isFullScreen) { pageStack.pop() }
      else { window.fullScreenWidget.closeFullScreen() }
    }
    onActivated: pageStack.pop()
  }

  topBar: ColumnLayout {
    Controls.Label {
      visible: text.length > 0
      Layout.fillWidth: true
      wrapMode: Text.WordWrap
      text: {
        if (!savedArticle)
          return i18n("This article was removed.");
        if (savedArticle.state <= SavedArticle.Downloading)
          return i18n("Downloading…");
        return savedArticle.error;
      }
    }

    // everything attached to the article besides its pictures
    Controls.ScrollView {
      id: attachmentScroll
      Layout.fillWidth: true
      Layout.preferredHeight: Math.min(attachmentColumn.implicitHeight, page.height * 0.35)
      visible: attachmentRows.count > 0

      ColumnLayout {
        id: attachmentColumn
        width: attachmentScroll.availableWidth

        Repeater {
          id: attachmentRows
          // a count, so that the rows stay put while progress changes
          model: savedArticle ? savedArticle.attachments.length : 0

          delegate: RowLayout {
            id: row
            required property int index
            readonly property var attachment: savedArticle ? savedArticle.attachments[index] : null
            readonly property bool online: attachment !== null && attachment.kind === "embed"
            readonly property bool busy: attachment !== null && attachment.chosen && !attachment.done && !attachment.error
            readonly property bool playable: attachment !== null && (attachment.kind === "audio" || attachment.kind === "video")
            Layout.fillWidth: true

            Kirigami.Icon {
              Layout.preferredWidth: Kirigami.Units.iconSizes.medium
              Layout.preferredHeight: Kirigami.Units.iconSizes.medium
              source: row.attachment ? row.attachment.icon : ""
              fallback: row.attachment ? row.attachment.fallbackIcon : "unknown"
            }

            ColumnLayout {
              Layout.fillWidth: true

              Controls.Label {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                text: row.attachment ? row.attachment.label : ""
              }
              Controls.Label {
                Layout.fillWidth: true
                opacity: 0.7
                elide: Text.ElideRight
                text: {
                  const item = row.attachment;

                  if (!item)
                    return "";
                  if (row.online)
                    return i18n("Online only");

                  const size = item.size >= 1048576 ? " · " + i18n("%1 MB", (item.size / 1048576).toFixed(1))
                             : item.size > 0 ? " · " + i18n("%1 KB", Math.max(1, Math.round(item.size / 1024))) : "";

                  if (item.error)
                    return i18n("Failed: %1", item.error);
                  if (row.busy)
                    return i18n("Downloading…") + (item.total > 0 ? " " + Math.floor(100 * item.received / item.total) + " %" : "");
                  return (item.done ? i18n("On this device (%1)", item.kind) : i18n("Not downloaded (%1)", item.kind)) + size;
                }
              }
              Controls.ProgressBar {
                Layout.fillWidth: true
                visible: row.busy
                indeterminate: row.attachment !== null && row.attachment.total <= 0
                value: row.attachment && row.attachment.total > 0 ? row.attachment.received / row.attachment.total : 0
              }
            }

            Controls.Button {
              visible: row.attachment !== null && row.attachment.done && row.playable
              icon.name: "media-playback-start"
              text: i18n("Play")
              onClicked: pageStack.layers.push(Qt.resolvedUrl("./SavedMediaView.qml"),
                                               { file: row.attachment.file, kind: row.attachment.kind, name: row.attachment.label })
            }
            Controls.Button {
              visible: row.attachment !== null && row.attachment.done && !row.playable && row.attachment.canOpen
              icon.name: "document-open"
              text: i18n("Open")
              onClicked: Qt.openUrlExternally(row.attachment.file)
            }
            // a file which could run as a program is left for the user to deal with
            Controls.Button {
              visible: row.attachment !== null && row.attachment.done && !row.playable && !row.attachment.canOpen
              icon.name: "folder-open"
              text: i18n("Show folder")
              onClicked: Qt.openUrlExternally(row.attachment.folder)
            }
            Controls.Button {
              visible: row.attachment !== null && !row.online && !row.attachment.done && !row.busy
              icon.name: "download"
              text: row.attachment && row.attachment.error ? i18n("Retry") : i18n("Download")
              // the dialog explains what is missing on this system
              onClicked: {
                if (App.offlineLibrary.missingFor(row.attachment.url).length > 0)
                  window.openMediaDialog(savedArticle, false);
                else
                  App.offlineLibrary.choose(savedArticle, row.attachment.url, true);
              }
            }
            Controls.Button {
              visible: row.busy
              icon.name: "process-stop"
              text: i18n("Cancel")
              onClicked: App.offlineLibrary.choose(savedArticle, row.attachment.url, false)
            }
            Controls.Button {
              visible: row.online
              icon.name: "internet-services"
              text: i18n("Open online")
              onClicked: Qt.openUrlExternally(row.attachment.url)
            }
          }
        }
      }
    }
  }
}
