import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtMultimedia
import org.kde.kirigami as Kirigami

ColumnLayout {
  property bool fullScreen: false
  property bool fitHeight: false
  property url mediaUrl: model.url
  property string mediaType: model.type
  property string mediaTitle: model.title
  readonly property bool withVideo: mediaType.startsWith("video/")
  id: layout

  function durationToTime(duration) {
    duration = Math.ceil(duration / 1000);
    let seconds = duration % 60;
    let minutes = Math.floor(duration / 60) % 60;
    let hours   = Math.floor(duration / 3600);
    let pad     = value => String(value).padStart(2, '0');
    return `${hours}:${pad(minutes)}:${pad(seconds)}`;
  }

  states: [
    State {
      name: "fullscreen"
      when: layout.fullScreen
      ParentChange { target: content; parent: window.fullScreenContainer }
      StateChangeScript { script: window.showFullScreen() }
    },
    State {
      name: "default"
      when: !layout.fullScreen
      ParentChange { target: content; parent: contentContainer }
      StateChangeScript { script: window.showNormal() }
    }
  ]

  Kirigami.Action {
    id: togglePlayAction
    text: i18n("Play")
    shortcut: "space"
    icon.name: mediaPlayer.playbackState != MediaPlayer.PlayingState
      ? "media-playback-start"
      : "media-playback-pause"
    onTriggered: {
      if (mediaPlayer.playbackState == MediaPlayer.PlayingState)
        mediaPlayer.pause();
      else
        mediaPlayer.play();
    }
  }

  Kirigami.Action {
    id: toggleFullScreenAction
    text: i18n("Full screen")
    shortcut: "F11"
    icon.name: "view-fullscreen"
    enabled: layout.withVideo
    onTriggered: layout.fullScreen = !layout.fullScreen
  }

  Kirigami.Action {
    id: exitFullScreen
    text: i18n("Exit full screen")
    shortcut: "ESC"
    enabled: layout.fullScreen
    onTriggered: toggleFullScreenAction.trigger()
  }

  Kirigami.Separator {
    Layout.fillWidth: true
  }

  Kirigami.Heading {
    text: layout.mediaTitle
    level: 3
    visible: layout.mediaTitle.length > 0
  }

  MediaPlayer {
    id: mediaPlayer
    source: layout.mediaUrl
    videoOutput: videoOutputComponent
    audioOutput: AudioOutput { }
  }

  Item {
    id: contentContainer
    Layout.fillWidth: true
    Layout.fillHeight: layout.fitHeight && layout.withVideo
    Layout.preferredHeight: withVideo ? width * 0.6 : 50

    ColumnLayout {
      id: content
      anchors.fill: parent

      Rectangle {
        color: "black"
        border.width: 1
        border.color: "lightgray"
        visible: layout.withVideo
        Layout.fillWidth: true
        Layout.fillHeight: true

        VideoOutput {
          id: videoOutputComponent
          fillMode: VideoOutput.PreserveAspectFit
          anchors.fill: parent
        }

        MouseArea {
          anchors.fill: parent
          onDoubleClicked: toggleFullScreenAction.trigger()
        }
      }

      Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: videoControlsRow.height
        color: layout.fullScreen ? "black" : "transparent"

        RowLayout {
          id: videoControlsRow
          width: parent.width

          Controls.Button {
            action: togglePlayAction
          }

          Controls.Slider {
            Layout.fillWidth: true
            from: 0
            to: mediaPlayer.duration
            value: mediaPlayer.position
            onMoved: mediaPlayer.position = value // seek on user input only
          }

          Controls.Label {
            text: durationToTime(mediaPlayer.position) + " / " + durationToTime(mediaPlayer.duration)
          }

          Controls.Button {
            action: toggleFullScreenAction
            visible: withVideo
          }
        } // END videoControlsRow
      } // END Rectangle
    }
  }

  Kirigami.InlineMessage {
    Layout.fillWidth: true
    text: mediaPlayer.errorString
    visible: mediaPlayer.errorString.length > 0
  }
}
