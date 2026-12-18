import QtQuick 2.15
import org.kde.kirigami 2.19 as Kirigami
import org.kde.fluxkap 1.0

QtObject {
  required property QtObject model
  required property QtObject feed
  property QtObject nextArticle: feed.findNextArticle(model)
  property QtObject previousArticle: feed.findPreviousArticle(model)
  property QtObject savedCopy: App.offlineLibrary.count >= 0 ? App.offlineLibrary.find(model) : null
  property int      commentCount: App.syncService.commentRevision >= 0 ? App.syncService.commentCount(model) : 0

  signal requestArticleChange(QtObject article)
  signal requestArticleOpen(QtObject article)

  property list<QtObject> contextualActions: {
    let array = [nextAction, previousAction];

    if (commentsAction.enabled)
      array.push(commentsAction);
    if (shareAction.enabled)
      array.push(shareAction);
    return array.concat(saveAction, openAction, unreadAction);
  }

  property list<QtObject> allActions: [
    Kirigami.Action {
      id: nextAction
      text: i18n("Next")
      icon.name: "arrow-up"
      tooltip: i18n("Go to the next article")
      shortcut: "Alt+Up"
      enabled: nextArticle
      onTriggered: requestArticleChange(nextArticle)
    },
    Kirigami.Action {
      id: previousAction
      text: i18n("Previous")
      icon.name: "arrow-down"
      tooltip: i18n("Go to the previous article")
      shortcut: "Alt+Down"
      enabled: previousArticle
      onTriggered: requestArticleChange(previousArticle)
    },
    Kirigami.Action {
      id: commentsAction
      text: commentCount > 0 ? i18n("Comments (%1)", commentCount) : i18n("Comments")
      icon.name: "comment-symbolic"
      tooltip: i18n("When available, opens the comment section for this article")
      enabled: page.model.comments.toString().length > 0
      onTriggered: pageStack.layers.push(Qt.resolvedUrl("Comments.qml"), { model: page.model })
    },
    Kirigami.Action {
      id: saveAction
      text: savedCopy ? i18n("Saved") : i18n("Save for later")
      icon.name: savedCopy ? "checkmark" : "bookmark-new"
      tooltip: {
        if (!savedCopy)
          return i18n("Keep a copy of this article to read offline");
        return savedCopy.hasChoices ? i18n("Change what is downloaded, or remove the offline copy")
                                    : i18n("Delete the offline copy of this article");
      }
      onTriggered: {
        if (!savedCopy) {
          const copy = App.offlineLibrary.save(model);

          if (copy && copy.hasChoices)
            window.openMediaDialog(copy, false);
        } else if (savedCopy.hasChoices) {
          window.openMediaDialog(savedCopy, true);
        } else {
          App.offlineLibrary.remove(savedCopy);
        }
      }
    },
    Kirigami.Action {
      id: openAction
      text: i18n("Open")
      icon.name: "window-new"
      tooltip: i18n("Open in a web browser")
      shortcut: "Ctrl+Alt+O"
      onTriggered: requestArticleOpen(page.model)
    },
    Kirigami.Action {
      id: unreadAction
      text: i18n("Mark as unread")
      icon.name: "mail-mark-unread"
      onTriggered: page.model.read = false
    },
    Kirigami.Action {
      id: shareAction
      text: i18n("Share")
      icon.name: "document-share"
      enabled: App.sharingService.enabled
      tooltip: i18n("Add this article to your shared feeds using the sharing service")
      onTriggered: window.openSharingDialog(page.model)
    },
    Kirigami.Action {
      id: closeAction
      text: i18n("Close")
      icon.name: "view-right-close"
      shortcut: Shortcut {
        sequence: "Esc"
        onActivatedAmbiguously: {
          if (!window.isFullScreen) { closeAction.trigger() }
          else { window.fullScreenWidget.closeFullScreen() }
        }
        onActivated: closeAction.trigger()
      }
      onTriggered: pageStack.pop()
    }
  ]
}
