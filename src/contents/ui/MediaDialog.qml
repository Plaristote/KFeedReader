import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.fluxkap

// Chooses which attachments of a saved article are kept on the device
Kirigami.Dialog {
  id: dialog
  title: i18n("Choose what to download")
  property QtObject savedArticle: null
  property bool removable: false
  property var selection: ({}) // address -> wanted, only for what the user touched
  property var missing: [] // what has to be installed first
  property var notes: []
  padding: Kirigami.Units.largeSpacing
  standardButtons: Controls.Dialog.Cancel

  function show(article, canRemove) {
    selection = {};
    savedArticle = article;
    removable = canRemove;
    checkSystem();
    App.offlineLibrary.probeSizes(article);
    open();
  }

  function checkSystem() {
    const needed = [], advice = [];
    const items = savedArticle ? savedArticle.attachments : [];

    for (let i = 0; i < items.length; ++i) {
      for (const text of App.offlineLibrary.missingFor(items[i].url))
        if (needed.indexOf(text) < 0)
          needed.push(text);
      for (const text of App.offlineLibrary.notesFor(items[i].url))
        if (advice.indexOf(text) < 0)
          advice.push(text);
    }
    missing = needed;
    notes = advice;
  }

  function formatSize(bytes) {
    if (!(bytes > 0))
      return i18n("unknown size");
    if (bytes >= 1073741824)
      return i18n("%1 GB", (bytes / 1073741824).toFixed(1));
    if (bytes >= 1048576)
      return i18n("%1 MB", (bytes / 1048576).toFixed(1));
    return i18n("%1 KB", Math.max(1, Math.round(bytes / 1024)));
  }

  function apply() {
    const items = savedArticle.attachments;

    for (let i = 0; i < items.length; ++i) {
      const wanted = selection[items[i].url.toString()];

      if (wanted !== undefined)
        App.offlineLibrary.choose(savedArticle, items[i].url, wanted);
    }
    close();
  }

  ColumnLayout {
    Kirigami.InlineMessage {
      Layout.fillWidth: true
      type: Kirigami.MessageType.Warning
      visible: dialog.missing.length > 0
      text: i18n("To download from YouTube, this system still needs: %1.", dialog.missing.join("; "))
    }
    Kirigami.InlineMessage {
      Layout.fillWidth: true
      visible: dialog.missing.length === 0 && dialog.notes.length > 0
      text: dialog.notes.join("\n")
    }
    Controls.Label {
      Layout.preferredWidth: Kirigami.Units.gridUnit * 20
      Layout.fillWidth: true
      wrapMode: Text.WordWrap
      text: i18n("The text and pictures are saved in any case. Unticking a file which was downloaded deletes it.")
    }

    Repeater {
      // a count, so that the boxes stay put while sizes and progress change
      model: dialog.visible && dialog.savedArticle ? dialog.savedArticle.attachments.length : 0

      delegate: ColumnLayout {
        id: entry
        required property int index
        readonly property var attachment: dialog.savedArticle ? dialog.savedArticle.attachments[index] : null
        readonly property bool online: attachment !== null && attachment.kind === "embed"
        // dialog.missing is read so that this follows each new check
        readonly property bool blocked: dialog.missing.length > 0 && attachment !== null
                                        && App.offlineLibrary.missingFor(attachment.url).length > 0
        Layout.fillWidth: true

        Controls.CheckBox {
          Layout.fillWidth: true
          visible: !entry.online
          enabled: !entry.blocked || checked
          text: entry.attachment ? i18n("%1 (%2, %3)", entry.attachment.label, entry.attachment.kind,
                                        dialog.formatSize(entry.attachment.size)) : ""
          // what the user ticked wins over later updates of the list
          checked: entry.attachment !== null && (dialog.selection[entry.attachment.url.toString()] ?? entry.attachment.chosen)
          onToggled: dialog.selection[entry.attachment.url.toString()] = checked
        }
        Controls.Label {
          Layout.fillWidth: true
          visible: entry.online
          opacity: 0.7
          wrapMode: Text.WrapAnywhere
          text: entry.attachment ? i18n("Online only, cannot be downloaded: %1", entry.attachment.url.toString()) : ""
        }
      }
    }
  }

  customFooterActions: [
    Kirigami.Action {
      text: i18n("Remove from saved")
      icon.name: "bookmark-remove"
      visible: dialog.removable
      onTriggered: {
        const article = dialog.savedArticle;

        dialog.close();
        App.offlineLibrary.remove(article);
      }
    },
    Kirigami.Action {
      text: i18n("Apply")
      icon.name: "download"
      enabled: dialog.savedArticle !== null
      onTriggered: dialog.apply()
    }
  ]
}
