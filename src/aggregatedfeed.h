#ifndef AGGREGATEDFEED_H
#define AGGREGATEDFEED_H

#include "menuitem.h"
#include <QQmlListProperty>
#include <QTimer>

class Feed;
class FeedFolder;
class FeedArticle;
class ArticleListModel;

class AggregatedFeed : public MenuItem
{
    Q_OBJECT
    Q_PROPERTY(QQmlListProperty<QObject> articles READ qmlArticles NOTIFY articlesChanged)
    Q_PROPERTY(QObject *articleModel READ articleModel CONSTANT)
    Q_PROPERTY(bool hasMoreArticles READ hasMoreArticles NOTIFY articlesChanged)
    Q_PROPERTY(bool hasTextInput READ hasTextInput CONSTANT)
    Q_PROPERTY(bool onlyUnread MEMBER m_onlyUnread NOTIFY onlyUnreadChanged)
public:
    AggregatedFeed(QObject *parent = nullptr);

    qint64 unreadCount() const override;
    bool fetching() const override;
    double progress() const override;
    ItemType itemType() const override;
    QString view() const override;
    void markAsRead() override;
    int indexOf(const QObject *) const override;
    int childCount() const override;
    void fetch() override;
    const QList<FeedArticle *> &articles() const;
    QObject *articleModel() const;
    bool hasTextInput() const;
    qint64 listMaxLength() const;
    bool hasMoreArticles() const;

    Q_INVOKABLE FeedArticle *findNextArticle(const FeedArticle *);
    Q_INVOKABLE FeedArticle *findPreviousArticle(const FeedArticle *);

public Q_SLOTS:
    void addRoot(FeedFolder *);
    void addFolder(FeedFolder *);
    void addFeeds(const QList<Feed *> &);
    void addFeed(Feed *);
    void removeFeed(Feed *);
    void removeFolder(FeedFolder *);
    void removeAggregatedResource(QObject *);
    void removeDestroyedAggregatedResource(QObject *);
    void updateArticles();
    // for the feeds: a refresh of a few hundred feeds updates the list once, not once per feed
    void updateArticlesSoon();
    void loadMore();

Q_SIGNALS:
    void articlesChanged();
    void feedsChanged();
    void onlyUnreadChanged();

private:
    QQmlListProperty<QObject> qmlArticles();

    ArticleListModel *m_model;
    QTimer m_updateTimer;
    QList<Feed *> m_feeds;
    QList<FeedArticle *> m_articles;
    qint64 m_listMaxLength;
    bool m_onlyUnread = false;
};

#endif
