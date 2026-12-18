#ifndef FEEDFOLDER_H
#define FEEDFOLDER_H

#include "menuitem.h"
#include <QQmlListProperty>
#include <QUrl>

class FeedFolder : public MenuItem
{
    Q_OBJECT
    Q_PROPERTY(QUrl faviconUrl READ faviconUrl CONSTANT)
    Q_PROPERTY(QQmlListProperty<QObject> items READ items NOTIFY itemsChanged)
    Q_PROPERTY(FeedFolder::DisplayType displayType READ displayType WRITE setDisplayType NOTIFY viewChanged)
    Q_PROPERTY(bool expanded READ expanded WRITE setExpanded NOTIFY expandedChanged)
public:
    enum DisplayType { ListDisplay = 1, TreeDisplay };
    Q_ENUM(DisplayType)

    FeedFolder(QObject *parent = nullptr);
    FeedFolder(FeedFolder &parent);
    ~FeedFolder();

    QModelIndex selfIndex() const;
    QString view() const override;
    QUrl faviconUrl() const override;
    qint64 unreadCount() const override;
    bool fetching() const override;
    double progress() const override;
    ItemType itemType() const override;
    void loadFromJson(const QJsonObject &) override;
    void saveToJson(QJsonObject &) const override;
    static FeedFolder *createFromJson(const QJsonObject &, FeedFolder *parent = nullptr);
    int indexOf(const QObject *) const override;
    int childCount() const override;
    MenuItem *childAt(int) const override;
    DisplayType displayType() const;
    bool expanded() const;
    void markAsRead() override;

    Q_INVOKABLE bool matchSearch(const QString &) const override;

public Q_SLOTS:
    void setDisplayType(DisplayType);
    void setExpanded(bool);
    void addItem(QObject *);
    void addItemAfter(QObject *, QObject *);
    void addItemBefore(QObject *, QObject *);
    void removeItem(QObject *);
    // the given children come first, in that order; the others keep theirs
    void setItemOrder(const QList<MenuItem *> &);
    void fetch() override;
    void remove() override;
    void triggerBeforeSave() override;
    void synchronizeWithYouTube(const QUrl &takeoutUrl);

Q_SIGNALS:
    void itemsChanged();
    void expandedChanged();

private:
    void connectItem(MenuItem *);
    void disconnectItem(MenuItem *);
    void insertItemAt(QList<QObject *>::iterator, MenuItem *);

    QQmlListProperty<QObject> items()
    {
        return QQmlListProperty<QObject>(this, &m_items);
    }

    QList<QObject *> m_items;
    DisplayType m_displayType = ListDisplay;
    bool m_expanded = false;
};

#endif // FEEDFOLDER_H
