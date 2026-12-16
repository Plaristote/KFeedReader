import QtQuick
import "."

ArticleMedia {
  id: mediaRoot
  readonly property url mediaUrl: model.contentUrl
  readonly property string mediaType: model.contentType
  // articles saved before the type was recorded are recognized by extension
  readonly property string mediaPath: mediaUrl.toString().split("?")[0].toLowerCase()
  readonly property bool isImage: mediaType.startsWith("image/") || /\.(jpe?g|png|gif|webp|avif|svg)$/.test(mediaPath)
  readonly property bool isAudio: mediaType.startsWith("audio/") || /\.(mp3|ogg|oga|opus|m4a|aac|flac|wav)$/.test(mediaPath)

  contentSize: Qt.size(width, isAudio ? 80 : width * 0.6 + 50)
  contentComponent: isImage ? imageComponent : playerComponent

  Component {
    id: imageComponent
    Image {
      source: mediaRoot.mediaUrl
      fillMode: Image.PreserveAspectFit
    }
  }

  Component {
    id: playerComponent
    ArticleEnclosure {
      mediaUrl: mediaRoot.mediaUrl
      mediaType: mediaRoot.isAudio ? "audio/*" : "video/*"
      mediaTitle: "" // ArticleMedia already displays it
    }
  }
}
