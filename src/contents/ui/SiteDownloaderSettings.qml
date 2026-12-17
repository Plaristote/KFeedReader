import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.fluxkap

ColumnLayout {
  id: site
  required property var modelData

  Kirigami.Separator {
    Layout.fillWidth: true
  }
  Kirigami.Heading {
    level: 3
    text: site.modelData.name
  }
  Repeater {
    model: site.modelData.settings

    delegate: RowLayout {
      id: row
      required property var modelData

      Controls.Label {
        Layout.preferredWidth: Kirigami.Units.gridUnit * 9
        text: row.modelData.label
      }
      Controls.ComboBox {
        objectName: site.modelData.id + "-" + row.modelData.key
        Layout.fillWidth: true
        Layout.maximumWidth: Kirigami.Units.gridUnit * 20
        textRole: "label"
        valueRole: "value"
        model: row.modelData.options
        Component.onCompleted: currentIndex = indexOfValue(row.modelData.value)
        onActivated: App.offlineLibrary.setSiteSetting(site.modelData.id, row.modelData.key, currentValue)
      }
    }
  }
}
