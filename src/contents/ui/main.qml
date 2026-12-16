import QtCore
import QtQuick 2.15
import QtQuick.Controls 2.15 as Controls
import QtQuick.Layouts 1.15
import org.kde.kirigami 2.19 as Kirigami
import org.kde.fluxkap 1.0
import "."
import QtQuick.Dialogs

Kirigami.ApplicationWindow {
    property alias fullScreenContainer: fullScreenContainer
    property bool isFullScreen: visibility === Window.FullScreen
    property var fullScreenWidget
    property int titleMaxLength: 40
    id: window

    title: {
        if (pageStack.currentItem.model != App.rootFolder)
            return pageStack.currentItem.fullTitle || pageStack.currentItem.title;
        return i18n("FluxKap");
    }

    minimumWidth: Kirigami.Units.gridUnit * 20
    minimumHeight: Kirigami.Units.gridUnit * 20

    onClosing: App.saveWindowGeometry(window)

    onWidthChanged: saveWindowGeometryTimer.restart()
    onHeightChanged: saveWindowGeometryTimer.restart()
    onXChanged: saveWindowGeometryTimer.restart()
    onYChanged: saveWindowGeometryTimer.restart()

    Component.onCompleted: App.restoreWindowGeometry(window)

    // This timer allows to batch update the window size change to reduce
    // the io load and also work around the fact that x/y/width/height are
    // changed when loading the page and overwrite the saved geometry from
    // the previous session.
    Timer {
        id: saveWindowGeometryTimer
        interval: 1000
        onTriggered: App.saveWindowGeometry(window)
    }

    menuBar: MainMenuBar {
      globalActions: window.globalDrawer.actions
      pageStack: window.pageStack
      visible: false
    }

    function getNextPageInStack(page) {
        for (let i = 0 ; i < window.pageStack.items.length ; ++i) {
            if (window.pageStack.items[i] == page) {
                return window.pageStack.items[i + 1];
            }
        }
        return null;
    }

    function pushListView(fromView, newView, attributes) {
        let deleteViews = false;
        for (let i = 0 ; i < window.pageStack.items.length ; ++i) {
            const view = window.pageStack.items[i];
            if (!deleteViews) {
                if (view == fromView) {
                    deleteViews = true;
                }
            } else {
                pageStack.removePage(view);
            }
        }
        pageStack.push(newView, attributes);
    }

    function openSharingDialog(article) {
        sharingDialog.model = article;
        sharingDialog.open();
    }

    function openMediaDialog(savedArticle, removable) {
        mediaDialog.show(savedArticle, removable);
    }

    globalDrawer: Kirigami.GlobalDrawer {
        title: i18n("FluxKap")
        titleIcon: "applications-graphics"
        isMenu: !window.isMobile
        actions: [
            Kirigami.Action {
                text: i18n("Import feeds...")
                icon.name: "document-import"
                onTriggered: importFeedsDialog.open()
            },
            Kirigami.Action {
                text: i18n("Export feeds...")
                icon.name: "document-export"
                onTriggered: exportFeedsDialog.open()
            },
            Kirigami.Action {
                text: i18n("Stop fetching")
                icon.name: "stop"
                onTriggered: App.stopFetching();
            },
            Kirigami.Action {
                text: i18n("Toggle menu")
                icon.name: "show-menu"
                shortcut: "Ctrl+M"
                onTriggered: window.menuBar.visible = !window.menuBar.visible
            },
            Kirigami.Action {
                text: i18n("Configure sharing service")
                icon.name: "preferences-system-network-share"
                onTriggered: pageStack.layers.push("qrc:SharingServiceSettings.qml")
            },
            Kirigami.Action {
                text: i18n("About FluxKap")
                icon.name: "help-about"
                //onTriggered: pageStack.layers.pushDialogLayer('qrc:About.qml')
                onTriggered: pageStack.layers.push('qrc:About.qml')
            },
            Kirigami.Action {
                text: i18n("Quit")
                icon.name: "application-exit"
                onTriggered: Qt.quit()
            }
        ]
    }

    contextDrawer: Kirigami.ContextDrawer {
        id: contextDrawer
    }

    pageStack.initialPage: treeRootPage

    Component {
      id: treeRootPage
      FolderTreePage {
        model: App.rootFolder
      }
    }

    Rectangle {
        id: fullScreenContainer
        color: children.length ? "black" : "transparent"
        anchors.fill: parent
    }

    SharingDialog {
        id: sharingDialog
    }

    MediaDialog {
        id: mediaDialog
    }

    FileDialog {
        id: importFeedsDialog
        title: i18n("Pick a feed source to import")
        fileMode: FileDialog.OpenFile
        nameFilters: [i18n("OPML structures") + " (*.opml)"]
        currentFolder: StandardPaths.standardLocations(StandardPaths.HomeLocation)[0]
        onAccepted: App.importOpml(selectedFile)
    }

    FileDialog {
        id: exportFeedsDialog
        title: i18n("Pick a file to export your feeds to")
        fileMode: FileDialog.SaveFile
        nameFilters: [i18n("OPML structures") + " (*.opml)"]
        currentFolder: StandardPaths.standardLocations(StandardPaths.HomeLocation)[0]
        onAccepted: App.exportOpml(selectedFile)
    }
}
