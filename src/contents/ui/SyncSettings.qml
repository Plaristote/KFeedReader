import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.fluxkap

Kirigami.ScrollablePage {
  id: page
  title: i18n("Synchronization")

  ColumnLayout {
    spacing: Kirigami.Units.largeSpacing

    Controls.Label {
      Layout.fillWidth: true
      wrapMode: Text.WordWrap
      text: i18n("Subscriptions, read articles and shared spaces are kept in step through a FluxKap server.")
    }

    Controls.Label {
      text: i18n("Server address")
    }
    Controls.TextField {
      id: urlField
      objectName: "serverUrl"
      Layout.fillWidth: true
      placeholderText: "https://"
      text: App.syncService.url
      inputMethodHints: Qt.ImhUrlCharactersOnly
    }

    Controls.Label {
      text: i18n("Application token")
    }
    Controls.TextField {
      id: tokenField
      objectName: "serverToken"
      Layout.fillWidth: true
      echoMode: TextInput.Password
      text: App.syncService.authToken
    }

    RowLayout {
      Controls.Button {
        objectName: "connectButton"
        text: i18n("Connect")
        icon.name: "network-connect"
        onClicked: App.syncService.setSettings(urlField.text, tokenField.text)
      }
      Controls.Button {
        text: i18n("Synchronize now")
        icon.name: "view-refresh"
        enabled: App.syncService.configured && !App.syncService.inProgress
        onClicked: App.syncService.syncNow()
      }
      Controls.BusyIndicator {
        visible: App.syncService.inProgress
      }
    }

    Controls.Label {
      objectName: "syncStatus"
      Layout.fillWidth: true
      wrapMode: Text.WordWrap
      color: App.syncService.error.length > 0 ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.textColor
      text: {
        if (App.syncService.error.length > 0)
          return App.syncService.error;
        if (!App.syncService.configured)
          return i18n("Not connected");
        if (!App.syncService.lastSync || isNaN(App.syncService.lastSync.getTime()))
          return i18n("Not synchronized yet");
        return i18n("Last synchronized on %1", App.syncService.lastSync.toLocaleString(Qt.locale(), Locale.ShortFormat));
      }
    }

    Kirigami.Separator {
      Layout.fillWidth: true
      visible: App.sharingService.feedNames.length > 0
    }
    Kirigami.Heading {
      level: 3
      text: i18n("Shared spaces")
      visible: App.sharingService.feedNames.length > 0
    }
    Repeater {
      model: App.sharingService.feedNames

      delegate: Controls.Label {
        required property string modelData
        text: modelData
      }
    }
  }
}
