#ifndef ARTICLELISTMODEL_H
#define ARTICLELISTMODEL_H

#include <QAbstractListModel>

class AggregatedFeed;
class FeedArticle;

// The articles an AggregatedFeed shows, as a model which only tells what changed.
// A QQmlListProperty makes a Repeater build all of its rows again each time it changes: with hundreds
// of rows, loading the next ones or receiving a feed update froze the window for seconds.
class ArticleListModel : public QAbstractListModel
{
    Q_OBJECT
public:
    ArticleListModel(AggregatedFeed &feed);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // follows the aggregated list: inserts and removes the rows which differ, resets only if the order changed
    void sync();

private:
    QList<FeedArticle *> targetList() const;

    AggregatedFeed &m_feed;
    QList<FeedArticle *> m_shown;
};

#endif
