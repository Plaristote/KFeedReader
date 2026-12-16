import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.fluxkap
import "."

Kirigami.Page {
  property QtObject model
  property var nextPage: window.getNextPageInStack(this, window.pageStack.lastItem)
  id: page
  title: model.name
  actions: folderActions.actions

  FolderActions {
    id: folderActions
    model: page.model
  }

  ColumnLayout {
    spacing: 0
    anchors.fill: parent

    Controls.ProgressBar {
      visible: model.fetching
      from: 0
      to: 1
      value: model.progress
      Layout.fillWidth: true
    }

    AllFeedListItem {
      label: i18n("All")
      iconSource: "mail-message-new-list"
      model: page.model
      nextPage: page.nextPage
      Layout.fillWidth: true
    }

    AllFeedListItem {
      unreadOnly: true
      label: i18n("Unread")
      iconSource: "mail-mark-unread-new"
      model: page.model
      nextPage: page.nextPage
      Layout.fillWidth: true
    }

    Controls.ItemDelegate {
      visible: page.model == App.rootFolder
      highlighted: action.checked
      Layout.fillWidth: true
      contentItem: ListItemDelegate {
        title: i18n("Saved")
        subtitle: App.offlineLibrary.pendingCount > 0 ? i18n("Downloading %1…", App.offlineLibrary.pendingCount) : ""
        iconSource: "bookmarks"
        trailing: Controls.BusyIndicator {
          running: App.offlineLibrary.pendingCount > 0
          visible: running
          implicitWidth: 24
          implicitHeight: 24
        }
      }
      action: Controls.Action {
        checkable: true
        checked: page.nextPage != null && page.nextPage.isSavedList === true
        onTriggered: window.pushListView(page, Qt.resolvedUrl("./SavedList.qml"), {})
      }
    }

    TreeView {
      id: treeView
      Layout.fillWidth: true
      Layout.fillHeight: true

      Timer {
        id: elTimer
        interval: 300
        running: true
        onTriggered: {
          parent.model = null
          parent.model = page.model
        }
      }

      Connections {
        target: page.model
        function onItemsChanged() { elTimer.running = true }
      }

      delegate: Controls.ItemDelegate {
        id: treeItem
        required property bool expanded
        required property bool hasChildren
        required property int depth
        required property string displayName
        required property url iconUrl
        required property QtObject menuItem

        Component.onCompleted: {
          if (menuItem.expanded)
            treeView.expand(row)
        }

        onExpandedChanged: menuItem.expanded = expanded

        implicitWidth: treeView.width

        contentItem: TreeItemDelegate {
          title: displayName
          iconSource: iconUrl
          trailing: UnreadCountBox { model: menuItem }
        }

        action: Controls.Action {
          checkable: true
          checked: nextPage != null && nextPage.model == menuItem
          onTriggered: window.pushListView(page, menuItem.view, { model: menuItem })
        }
      }
    }
  }

  footer: ColumnLayout {
    Controls.ProgressBar {
      visible: model.fetching
      from: 0
      to: 1
      value: model.progress
      Layout.fillWidth: true
      Layout.preferredHeight: 30
    }
  }
}
