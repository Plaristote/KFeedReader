import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.fluxkap

Kirigami.ScrollablePage {
  id: page
  title: i18n("Offline reading")

  property var use: ({})
  readonly property var sites: App.offlineLibrary.siteSettings()

  function measure() {
    use = App.offlineLibrary.storageUse();
  }

  function size(bytes) {
    if (bytes >= 1073741824)
      return i18n("%1 GB", (bytes / 1073741824).toFixed(2));
    if (bytes >= 1048576)
      return i18n("%1 MB", (bytes / 1048576).toFixed(1));
    return i18n("%1 KB", Math.ceil((bytes || 0) / 1024));
  }

  Component.onCompleted: measure()

  Connections {
    target: App.offlineLibrary
    function onCountChanged() { page.measure(); }
    function onPendingCountChanged() { if (App.offlineLibrary.pendingCount === 0) page.measure(); }
  }

  ColumnLayout {
    spacing: Kirigami.Units.largeSpacing

    Kirigami.Heading {
      level: 2
      text: i18n("%1 used by %2 saved article(s)", page.size(page.use.total), App.offlineLibrary.count)
    }

    Repeater {
      model: [
        { label: i18n("Text and pictures"), bytes: page.use.text },
        { label: i18n("Video"), bytes: page.use.video },
        { label: i18n("Audio"), bytes: page.use.audio },
        { label: i18n("Other files"), bytes: page.use.file }
      ]

      delegate: ColumnLayout {
        id: share
        required property var modelData
        Layout.fillWidth: true

        RowLayout {
          Controls.Label {
            Layout.fillWidth: true
            text: share.modelData.label
          }
          Controls.Label {
            text: page.size(share.modelData.bytes)
          }
        }
        Controls.ProgressBar {
          Layout.fillWidth: true
          value: page.use.total > 0 ? share.modelData.bytes / page.use.total : 0
        }
      }
    }

    Controls.Label {
      opacity: 0.7
      text: i18n("%1 free on this device", page.size(page.use.free))
    }

    Repeater {
      model: page.sites

      delegate: SiteDownloaderSettings {
        Layout.fillWidth: true
      }
    }
  }
}
