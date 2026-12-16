import QtQuick 2.15
import org.kde.fluxkap 1.0 as FluxKap
import "."

FeedForm {
  property QtObject source

  Component.onCompleted: {
    feedModel.copy(source);
    reset();
  }
  Component.onDestruction: feedModel.discardPreview()

  feed: FluxKap.Feed {
    id: feedModel
  }
  onConfirmed: {
    save();
    source.applySettings(feedModel);
  }
}
