import QtQuick
import org.kde.kirigami as Kirigami
import "."

// Plays a downloaded audio or video file
Kirigami.Page {
  id: page
  required property url file
  required property string kind
  required property string name
  title: name

  actions: [
    Kirigami.Action {
      text: i18n("Open externally")
      icon.name: "window-new"
      tooltip: i18n("Open the file with another application")
      onTriggered: Qt.openUrlExternally(page.file)
    }
  ]

  // a video is kept within the page, so that its controls stay in view
  ArticleEnclosure {
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.bottom: page.kind === "video" ? parent.bottom : undefined
    fitHeight: true
    mediaUrl: page.file
    mediaType: page.kind === "video" ? "video/*" : "audio/*"
    mediaTitle: page.name
  }
}
