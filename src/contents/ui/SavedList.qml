import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.fluxkap
import "."

Kirigami.ScrollablePage {
  readonly property bool isSavedList: true
  id: page
  title: i18n("Saved")

  actions: [
    Kirigami.Action {
      text: i18n("Configure")
      icon.name: "configure"
      tooltip: i18n("Configure offline reading")
      onTriggered: pageStack.layers.push(Qt.resolvedUrl("./OfflineSettings.qml"))
    }
  ]

  Component.onCompleted: App.offlineLibrary.linkAll()

  ListView {
    id: list
    model: App.offlineLibrary

    Controls.Label {
      anchors.centerIn: parent
      width: parent.width - 32
      visible: list.count === 0
      horizontalAlignment: Text.AlignHCenter
      wrapMode: Text.WordWrap
      text: i18n("Articles you save for later appear here and can be read offline.")
    }

    delegate: Controls.ItemDelegate {
      id: entry
      required property QtObject savedArticle
      width: ListView.view.width
      highlighted: {
        const open = window.pageStack.lastItem;
        const saved = entry.savedArticle;

        if (open === null || saved === null)
          return false;
        return open.savedArticle === saved || (saved.source !== null && open.model === saved.source);
      }
      readonly property color textColor: highlighted || down ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor

      onClicked: window.pushListView(page, Qt.resolvedUrl("./SavedArticleView.qml"), { savedArticle: entry.savedArticle })

      contentItem: RowLayout {
        ColumnLayout {
          Layout.fillWidth: true

          Controls.Label {
            text: entry.savedArticle ? entry.savedArticle.title : ""
            color: entry.textColor
            font.bold: entry.savedArticle !== null && !entry.savedArticle.read
            elide: Text.ElideRight
            Layout.fillWidth: true
          }
          RowLayout {
            Kirigami.Icon {
              readonly property QtObject feedArticle: entry.savedArticle ? entry.savedArticle.source : null

              visible: feedArticle !== null
              source: feedArticle ? feedArticle.faviconUrl : ""
              Layout.preferredWidth: Kirigami.Units.iconSizes.small
              Layout.preferredHeight: Kirigami.Units.iconSizes.small
            }

            Controls.Label {
              opacity: 0.7
              color: entry.textColor
              elide: Text.ElideRight
              Layout.fillWidth: true
              text: {
                if (!entry.savedArticle)
                  return "";
                switch (entry.savedArticle.state) {
                case SavedArticle.Queued: return i18n("Waiting");
                case SavedArticle.Downloading: return i18n("Downloading...");
                case SavedArticle.Incomplete: return i18n("Partly downloaded: %1", entry.savedArticle.error);
                case SavedArticle.Failed: return i18n("Failed: %1", entry.savedArticle.error);
                }
                return entry.savedArticle.feedName;
              }
            }

            Repeater {
              model: entry.savedArticle ? entry.savedArticle.fileIcons : []

              delegate: Kirigami.Icon {
                required property string modelData
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                source: modelData
                fallback: "unknown"
              }
            }
          }
          Controls.ProgressBar {
            visible: entry.savedArticle !== null && entry.savedArticle.state <= SavedArticle.Downloading
            value: entry.savedArticle ? entry.savedArticle.progress : 0
            Layout.fillWidth: true
          }
        }

        Controls.ToolButton {
          visible: entry.savedArticle !== null && entry.savedArticle.state >= SavedArticle.Incomplete
          icon.name: "view-refresh"
          text: i18n("Retry")
          display: Controls.AbstractButton.IconOnly
          onClicked: App.offlineLibrary.retry(entry.savedArticle)
        }
        Controls.ToolButton {
          icon.name: "edit-delete"
          text: i18n("Remove")
          display: Controls.AbstractButton.IconOnly
          onClicked: App.offlineLibrary.remove(entry.savedArticle)
        }
      }
    }
  }
}
