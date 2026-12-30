#include "articlelistmodel.h"
#include "aggregatedfeed.h"
#include "feedarticle.h"
#include <QSet>

ArticleListModel::ArticleListModel(AggregatedFeed &feed)
    : QAbstractListModel(&feed)
    , m_feed(feed)
{
}

int ArticleListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_shown.size();
}

QVariant ArticleListModel::data(const QModelIndex &index, int role) const
{
    if (role == Qt::UserRole && index.isValid() && index.row() < m_shown.size())
        return QVariant::fromValue<QObject *>(m_shown.at(index.row()));
    return QVariant();
}

QHash<int, QByteArray> ArticleListModel::roleNames() const
{
    // named like the role of a list of objects, so that the views do not care which one they get
    return {{Qt::UserRole, "modelData"}};
}

QList<FeedArticle *> ArticleListModel::targetList() const
{
    const QList<FeedArticle *> &all = m_feed.articles();

    return all.mid(0, static_cast<int>(m_feed.listMaxLength()));
}

void ArticleListModel::sync()
{
    const QList<FeedArticle *> target = targetList();
    const QSet<FeedArticle *> wanted(target.begin(), target.end());
    QList<FeedArticle *> kept;

    for (FeedArticle *article : std::as_const(m_shown)) {
        if (wanted.contains(article))
            kept << article;
    }
    // the articles in both lists must come in the same order, or the lists are too different to be patched
    QList<FeedArticle *> targetKept;
    const QSet<FeedArticle *> have(kept.begin(), kept.end());

    for (FeedArticle *article : target) {
        if (have.contains(article))
            targetKept << article;
    }
    if (targetKept != kept) {
        beginResetModel();
        m_shown = target;
        endResetModel();
        return;
    }
    for (int i = m_shown.size() - 1; i >= 0; --i) {
        if (!wanted.contains(m_shown.at(i))) {
            beginRemoveRows(QModelIndex(), i, i);
            m_shown.removeAt(i);
            endRemoveRows();
        }
    }
    // insert by runs: a whole batch (loading more) is a single notification
    for (int i = 0; i < target.size();) {
        if (i < m_shown.size() && m_shown.at(i) == target.at(i)) {
            ++i;
            continue;
        }
        int end = i;

        while (end < target.size() && !have.contains(target.at(end)))
            ++end;
        beginInsertRows(QModelIndex(), i, end - 1);
        for (int j = i; j < end; ++j)
            m_shown.insert(j, target.at(j));
        endInsertRows();
        i = end;
    }
}
