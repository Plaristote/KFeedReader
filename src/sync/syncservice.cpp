#include "syncservice.h"
#include "../feed.h"
#include "../feedarticle.h"
#include "../feedfetch.h"
#include "../feedfolder.h"
#include <KLocalizedString>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QSaveFile>
#include <QSettings>
#include <fluxkap/protocol/version.hpp>

namespace Protocol = FluxKap::Protocol;
using Protocol::Change;

static constexpr int maxWaitingMarks = 5000; // for each feed

static QStringList toList(const Protocol::FolderPath &path)
{
    QStringList list;

    for (const std::string &name : path)
        list << QString::fromStdString(name);
    return list;
}

static Protocol::FolderPath toPath(const QStringList &list)
{
    Protocol::FolderPath path;

    for (const QString &name : list)
        path.push_back(name.toStdString());
    return path;
}

static QString folderKey(const QStringList &path)
{
    return path.join(QChar(0x1f));
}

static bool isSynchronized(const Feed *feed)
{
    const QString scheme = feed->property("xmlUrl").toUrl().scheme();

    return scheme == QStringLiteral("http") || scheme == QStringLiteral("https");
}

static QString feedAddress(const Feed *feed)
{
    return feed->property("xmlUrl").toUrl().toString(QUrl::FullyEncoded);
}

SyncService::SyncService(FeedFolder *root, const QString &directory, QObject *parent)
    : QObject(parent)
    , m_root(root)
    , m_directory(directory)
{
    QDir().mkpath(m_directory);

    const QSettings account(m_directory + QStringLiteral("/account.ini"), QSettings::IniFormat);

    if (account.contains(QStringLiteral("url"))) {
        m_url = account.value(QStringLiteral("url")).toUrl();
        m_token = account.value(QStringLiteral("token")).toByteArray();
    } else {
        // as configured for the former sharing service
        const QSettings former(QStringLiteral("sharingService"));

        m_url = former.value(QStringLiteral("url")).toUrl();
        m_token = former.value(QStringLiteral("token")).toByteArray();
    }
    m_delayed.setSingleShot(true);
    m_delayed.setInterval(5000);
    m_periodic.setInterval(5 * 60 * 1000);
    m_marksTimer.setSingleShot(true);
    m_marksTimer.setInterval(0);
    m_stateTimer.setSingleShot(true);
    m_stateTimer.setInterval(1000);
    connect(&m_delayed, &QTimer::timeout, this, &SyncService::syncNow);
    connect(&m_periodic, &QTimer::timeout, this, &SyncService::syncNow);
    connect(&m_marksTimer, &QTimer::timeout, this, &SyncService::flushMarks);
    connect(&m_stateTimer, &QTimer::timeout, this, &SyncService::saveState);
    loadState();
}

SyncService::~SyncService()
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_queue.release();
    }
    flushMarks();
    if (m_started && isConfigured())
        saveState();
}

bool SyncService::isConfigured() const
{
    const QString host = m_url.host();
    const bool local = host == QStringLiteral("localhost") || host == QStringLiteral("127.0.0.1") || host == QStringLiteral("::1");

    // the token is never sent in clear over a network
    return !m_token.isEmpty() && !host.isEmpty() && (m_url.scheme() == QStringLiteral("https") || (local && m_url.scheme() == QStringLiteral("http")));
}

QUrl SyncService::endpoint(const char *path) const
{
    QUrl url = m_url;
    QString base = url.path();

    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    url.setPath(base + QString::fromLatin1(path));
    return url;
}

void SyncService::setSettings(const QUrl &url, const QByteArray &token)
{
    if (url == m_url && token == m_token) {
        syncNow();
        return;
    }

    // what came from the former account is of no use with this one
    removeSpaceFeeds();
    m_url = url;
    m_token = token;

    QSettings account(m_directory + QStringLiteral("/account.ini"), QSettings::IniFormat);

    account.setValue(QStringLiteral("url"), m_url);
    account.setValue(QStringLiteral("token"), m_token);
    forgetProgress();
    Q_EMIT saveRequested();
    Q_EMIT settingsChanged();
    if (m_started)
        start();
}

void SyncService::removeSpaceFeeds()
{
    const QList<quint32> numbers = m_spaces.keys();

    m_applying = true;
    m_root->beginTreeChange();
    for (quint32 number : numbers) {
        for (Feed *feed : feedsNumbered(number))
            feed->remove();
    }
    m_root->endTreeChange();
    m_applying = false;
}

// A snapshot which knows none of our subscriptions comes from a server which lost the account,
// or from another one: following it would remove every feed
bool SyncService::isUnknownAccount(const Protocol::SyncResponse &response) const
{
    QSet<quint32> listed;
    bool subscribed = false;

    if (!response.reset)
        return false;
    for (const Change &change : response.changes) {
        if (change.type == Change::Subscribe)
            listed.insert(change.feed);
    }
    for (const Subscription &subscription : m_subscriptions) {
        if (subscription.number && !m_spaces.contains(subscription.number)) {
            if (listed.contains(subscription.number))
                return false;
            subscribed = true;
        }
    }
    return subscribed;
}

void SyncService::forgetProgress()
{
    ++m_generation;
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    m_cursor = 0;
    m_queue = {};
    m_subscriptions.clear();
    m_folders.clear();
    m_orders.clear();
    m_staleOrders.clear();
    m_spaces.clear();
    m_comments.clear();
    m_waiting.clear();
    m_fresh.clear();
    m_lastSync = {};
    m_error.clear();
    QFile::remove(m_directory + QStringLiteral("/state.json"));
    Q_EMIT spacesChanged();
    Q_EMIT statusChanged();
}

void SyncService::start()
{
    m_started = true;
    if (isConfigured()) {
        FeedFetcher::setServerCredentials(m_url, m_token);
        watch(m_root);
        m_periodic.start();
        syncNow();
    } else {
        FeedFetcher::setServerCredentials({}, {});
        m_periodic.stop();
        m_delayed.stop();
        if (!m_token.isEmpty() || !m_url.isEmpty())
            setError(i18n("The server needs an https address and a token"));
    }
}

// Signals of new feeds and articles are only connected once
void SyncService::watch(MenuItem *item)
{
    connect(item, &MenuItem::nameChanged, this, &SyncService::schedule, Qt::UniqueConnection);
    if (auto *folder = qobject_cast<FeedFolder *>(item)) {
        connect(folder, &FeedFolder::itemsChanged, this, &SyncService::schedule, Qt::UniqueConnection);
        for (int i = 0; i < folder->childCount(); ++i)
            watch(folder->childAt(i));
    } else if (auto *feed = qobject_cast<Feed *>(item)) {
        connect(feed, &Feed::xmlUrlChanged, this, &SyncService::schedule, Qt::UniqueConnection);
        // a lambda cannot be a unique connection
        if (!feed->property("syncWatched").toBool()) {
            feed->setProperty("syncWatched", true);
            connect(feed, &Feed::articlesChanged, this, [this, feed]() {
                onArticlesChanged(feed);
            });
        }
        onArticlesChanged(feed);
    }
}

void SyncService::schedule()
{
    if (!m_applying && m_started && isConfigured())
        m_delayed.start();
}

void SyncService::onArticlesChanged(Feed *feed)
{
    const quint32 number = m_subscriptions.value(feed->uuid()).number;
    auto waiting = number ? m_waiting.find(number) : m_waiting.end();

    for (FeedArticle *article : feed->articles()) {
        if (waiting != m_waiting.end()) {
            const auto mark = waiting->constFind(article->syncKey());

            if (mark != waiting->constEnd()) {
                const bool applying = m_applying;

                m_applying = true;
                article->setRead(mark->read);
                m_applying = applying;
                waiting->erase(mark);
                m_treeDirty = true; // the article has to be saved as read
                m_stateTimer.start();
            }
        }
        connect(article, &FeedArticle::readChanged, this, &SyncService::onReadChanged, Qt::UniqueConnection);
    }
}

void SyncService::onReadChanged()
{
    const auto *article = qobject_cast<FeedArticle *>(sender());
    const auto *feed = article ? qobject_cast<Feed *>(article->parent()) : nullptr;

    if (m_applying || !feed || !isConfigured())
        return;

    // without a number yet, all its read articles are sent once it has one
    const quint32 number = m_subscriptions.value(feed->uuid()).number;
    const QString key = article->syncKey();

    if (number && !key.isEmpty()) {
        m_fresh[number].insert(key, {article->isRead(), QDateTime::currentMSecsSinceEpoch()});
        m_marksTimer.start();
        schedule();
    }
}

void SyncService::flushMarks()
{
    for (auto feed = m_fresh.cbegin(); feed != m_fresh.cend(); ++feed) {
        std::vector<std::string> keys[2];
        qint64 at[2] = {0, 0};

        for (auto mark = feed->cbegin(); mark != feed->cend(); ++mark) {
            keys[mark->read].push_back(mark.key().toStdString());
            at[mark->read] = std::max(at[mark->read], mark->at);
        }
        for (int read = 0; read < 2; ++read) {
            if (!keys[read].empty())
                m_queue.push(Change::mark(read, feed.key(), keys[read], at[read]));
        }
    }
    if (!m_fresh.isEmpty()) {
        m_fresh.clear();
        m_stateTimer.start();
    }
}

SyncService::Tree SyncService::readTree() const
{
    Tree tree;
    QList<QPair<const FeedFolder *, QStringList>> pending{{m_root, {}}};

    while (!pending.isEmpty()) {
        const auto [folder, path] = pending.takeFirst();
        QStringList order;

        for (int i = 0; i < folder->childCount(); ++i) {
            MenuItem *item = folder->childAt(i);

            if (auto *child = qobject_cast<FeedFolder *>(item)) {
                const QStringList childPath = path + QStringList{child->name()};

                if (child->name().isEmpty())
                    continue;
                order << QStringLiteral("/") + child->name();
                if (!tree.folders.contains(childPath))
                    tree.folders << childPath;
                pending << qMakePair(static_cast<const FeedFolder *>(child), childPath);
            } else if (auto *feed = qobject_cast<Feed *>(item); feed && isSynchronized(feed)) {
                tree.feeds.insert(feed->uuid(), feed);

                const quint32 number = m_subscriptions.value(feed->uuid()).number;

                if (number)
                    order << QString::number(number);
            }
        }
        tree.orders.insert(folderKey(path), order);
    }
    return tree;
}

static QStringList folderOf(const MenuItem *item)
{
    QStringList path;

    for (const MenuItem *parent = item->parentItem(); parent && parent->parentItem(); parent = parent->parentItem())
        path.prepend(parent->name());
    return path;
}

// Queues what changed in the tree since the last time
void SyncService::collectChanges(bool initial)
{
    const Tree tree = readTree();
    const size_t before = m_queue.size();

    for (const QStringList &folder : tree.folders) {
        if (!m_folders.contains(folder))
            m_queue.push(Change::add_folder(toPath(folder)));
    }

    for (auto it = tree.feeds.cbegin(); it != tree.feeds.cend(); ++it) {
        const Feed *feed = it.value();
        const QString address = feedAddress(feed);
        const QStringList folder = folderOf(feed);
        const auto known = m_subscriptions.constFind(it.key());

        if (feed->property("space").toBool()) {
            // spaces are not subscribed to: the server says which ones the account has
            if (known == m_subscriptions.cend() || !known->number)
                continue;
        }
        if (known == m_subscriptions.cend() || known->url != address) {
            if (known != m_subscriptions.cend() && known->number) {
                m_queue.push(Change::unsubscribe(known->number));
            } else if (known != m_subscriptions.cend()) { // to be unsubscribed once it has a number
                const Subscription former = *known;

                m_subscriptions.insert(it.key() + QLatin1Char('#') + former.url, former);
            }
            m_queue.push(Change::subscribe(address.toStdString(), toPath(folder)));
            m_subscriptions.insert(it.key(), {0, address, folder, false});
        } else if (known->number && known->folder != folder) {
            m_queue.push(Change::move_feed(known->number, toPath(folder)));
            m_subscriptions[it.key()].folder = folder;
        }
    }

    for (auto it = m_subscriptions.begin(); it != m_subscriptions.end();) {
        if (tree.feeds.contains(it.key()) || !it->number) {
            ++it; // without a number, it is unsubscribed once the server gave one
            continue;
        }

        const quint32 number = it->number;

        it = m_subscriptions.erase(it);
        const bool stillThere = std::any_of(m_subscriptions.cbegin(), m_subscriptions.cend(), [number](const Subscription &other) {
            return other.number == number;
        });

        if (!stillThere) {
            m_queue.push(Change::unsubscribe(number));
            if (m_spaces.remove(number))
                Q_EMIT spacesChanged();
            m_waiting.remove(number);
            m_comments.remove(number);
        }
    }

    // only the highest of the removed folders: it takes its content along
    for (const QStringList &folder : std::as_const(m_folders)) {
        if (!tree.folders.contains(folder) && (folder.size() == 1 || tree.folders.contains(folder.mid(0, folder.size() - 1))))
            m_queue.push(Change::remove_folder(toPath(folder)));
    }
    m_folders = tree.folders;

    if (!initial) {
        for (auto it = tree.orders.cbegin(); it != tree.orders.cend(); ++it) {
            if (m_orders.value(it.key()) == it.value() || it->isEmpty())
                continue;

            std::vector<Protocol::OrderItem> items;

            for (const QString &item : it.value()) {
                if (item.startsWith(QLatin1Char('/')))
                    items.push_back({0, item.mid(1).toStdString()});
                else
                    items.push_back({item.toUInt(), {}});
            }
            m_queue.push(Change::order(toPath(it.key().isEmpty() ? QStringList() : it.key().split(QChar(0x1f))), items));
        }
    }
    m_orders = tree.orders;
    if (m_queue.size() > before)
        m_treeDirty = true;
}

// The tree now matches what the server knows: nothing of it has to be sent back
void SyncService::absorbTree()
{
    const Tree tree = readTree();

    for (auto it = m_subscriptions.begin(); it != m_subscriptions.end();) {
        Feed *feed = tree.feeds.value(it.key());

        if (feed && it->number) {
            it->folder = folderOf(feed);
            it->url = feedAddress(feed);
        }
        if (!feed && it->number)
            it = m_subscriptions.erase(it);
        else
            ++it;
    }
    m_folders = tree.folders;

    m_orders = tree.orders;
    for (const QString &folder : std::as_const(m_staleOrders))
        m_orders.remove(folder);
    m_staleOrders.clear();
}

void SyncService::syncNow()
{
    if (!m_started || !isConfigured() || m_reply)
        return;
    m_delayed.stop();
    watch(m_root);
    flushMarks();

    const bool initial = m_cursor == 0;

    collectChanges(initial);
    saveState();

    Protocol::SyncRequest body;
    QNetworkRequest request(endpoint(Protocol::sync_path));

    body.cursor = m_cursor;
    body.changes = m_queue.take();
    request.setRawHeader(Protocol::token_header, m_token);
    request.setRawHeader("Accept", "application/json");
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    request.setTransferTimeout(30000);
    m_reply = m_network.post(request, QByteArray::fromStdString(body.to_json()));
    connect(m_reply, &QNetworkReply::finished, this, [this, reply = m_reply, generation = m_generation, initial]() {
        onFinished(reply, generation, initial);
    });
    Q_EMIT statusChanged();
}

void SyncService::onFinished(QNetworkReply *reply, int generation, bool initial)
{
    reply->deleteLater();
    if (generation != m_generation)
        return;
    m_reply = nullptr;

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    const auto response = status == 200 ? Protocol::SyncResponse::from_json({body.constData(), static_cast<size_t>(body.size())}) : std::nullopt;

    if (!response) {
        m_queue.release();
        if (status == 401)
            setError(i18n("The server refused the token"));
        else if (status == 404)
            setError(i18n("No synchronization service at this address"));
        else if (status == 200)
            setError(i18n("The server's answer could not be read"));
        else
            setError(reply->errorString());
        return;
    }

    if (!initial && isUnknownAccount(*response)) {
        qWarning() << "SyncService: the server does not know this account's feeds, merging as the first time";
        removeSpaceFeeds();
        forgetProgress();
        Q_EMIT saveRequested();
        QTimer::singleShot(100, this, &SyncService::syncNow);
        return;
    }

    // what changed here while the request was on its way
    flushMarks();
    collectChanges(initial);
    m_queue.acknowledge();

    const size_t queued = m_queue.size();
    const bool changesTree = std::any_of(response->changes.begin(), response->changes.end(), [](const Change &change) {
        return change.type != Change::Read && change.type != Change::Unread && change.type != Change::Comments;
    });

    m_applying = true;
    if (changesTree || response->reset)
        m_root->beginTreeChange();
    if (response->reset) {
        // what has a number and is not listed anymore was removed elsewhere
        QSet<quint32> listed;

        for (const Change &change : response->changes) {
            if (change.type == Change::Subscribe || change.type == Change::Space)
                listed.insert(change.feed);
        }
        const QList<Subscription> subscriptions = m_subscriptions.values();

        for (const Subscription &subscription : subscriptions) {
            if (subscription.number && !listed.contains(subscription.number)) {
                for (Feed *feed : feedsNumbered(subscription.number))
                    feed->remove();
                m_waiting.remove(subscription.number);
                if (m_spaces.remove(subscription.number))
                    Q_EMIT spacesChanged();
            }
        }
    }
    for (const Change &change : response->changes)
        apply(change, initial);
    // the changes still waiting are newer than the answer
    const std::vector<Change> pending = m_queue.pending();

    for (const Change &change : pending) {
        if (change.type != Change::Subscribe)
            apply(change, initial);
    }
    if (changesTree || response->reset)
        m_root->endTreeChange();
    m_cursor = response->cursor;
    absorbTree();
    watch(m_root);
    m_applying = false;

    m_lastSync = QDateTime::currentDateTime();
    if (!response->changes.empty())
        m_treeDirty = true;
    if (std::none_of(response->changes.begin(), response->changes.end(), [](const Change &change) {
            return change.type == Change::Rejected;
        }))
        m_error.clear();
    saveState();
    Q_EMIT statusChanged();

    // a next round for what is left, or appeared while applying the answer
    if (response->more || queued > 0 || m_queue.size() > 0)
        QTimer::singleShot(100, this, &SyncService::syncNow);
}

void SyncService::apply(const Change &change, bool initial)
{
    switch (change.type) {
    case Change::Subscribe:
    case Change::Space:
        applySubscription(change, initial);
        break;
    case Change::Unsubscribe:
        for (Feed *feed : feedsNumbered(change.feed))
            feed->remove();
        if (m_spaces.remove(change.feed))
            Q_EMIT spacesChanged();
        m_waiting.remove(change.feed);
        m_comments.remove(change.feed);
        break;
    case Change::MoveFeed:
        if (FeedFolder *folder = folderAt(toList(change.folder), true)) {
            for (Feed *feed : feedsNumbered(change.feed))
                folder->addItem(feed);
        }
        break;
    case Change::Rename:
        for (Feed *feed : feedsNumbered(change.feed))
            feed->setName(QString::fromStdString(change.title));
        break;
    case Change::AddFolder:
        folderAt(toList(change.folder), true);
        break;
    case Change::RemoveFolder:
        if (FeedFolder *folder = folderAt(toList(change.folder), false))
            folder->remove();
        break;
    case Change::MoveFolder: {
        FeedFolder *source = folderAt(toList(change.folder), false);
        const QStringList to = toList(change.to);
        FeedFolder *parent = source ? folderAt(to.mid(0, to.size() - 1), true) : nullptr;

        if (!parent)
            break;

        FeedFolder *existing = folderAt(to, false);

        if (existing && existing != source) {
            while (source->childCount() > 0)
                existing->addItem(source->childAt(0));
            source->remove();
        } else if (!source->isAncestorOf(parent)) {
            source->setName(to.last());
            parent->addItem(source);
        }
        break;
    }
    case Change::Order:
        if (FeedFolder *folder = folderAt(toList(change.folder), false)) {
            QList<MenuItem *> order;

            for (const Protocol::OrderItem &item : change.items) {
                for (int i = 0; i < folder->childCount(); ++i) {
                    MenuItem *child = folder->childAt(i);
                    const auto *feed = qobject_cast<Feed *>(child);
                    const bool matches = item.feed ? feed && m_subscriptions.value(feed->uuid()).number == item.feed
                                                   : !feed && child->name() == QString::fromStdString(item.folder);

                    if (matches && !order.contains(child))
                        order << child;
                }
            }
            folder->setItemOrder(order);
        }
        break;
    case Change::Read:
    case Change::Unread:
        applyMarks(change);
        break;
    case Change::Comments:
        m_comments[change.feed].insert(QString::fromStdString(change.key), change.count);
        ++m_commentRevision;
        Q_EMIT commentsChanged();
        break;
    case Change::Rejected:
        for (Subscription &subscription : m_subscriptions) {
            if (!subscription.number && subscription.url == QString::fromStdString(change.url))
                subscription.rejected = true;
        }
        setError(i18n("The server could not subscribe to %1: %2", QString::fromStdString(change.url), QString::fromStdString(change.error)));
        break;
    }
}

void SyncService::applySubscription(const Change &change, bool initial)
{
    const bool space = change.type == Change::Space;
    const QString url = QString::fromStdString(change.url);
    const QString requested = change.requested.empty() ? url : QString::fromStdString(change.requested);
    const QString title = QString::fromStdString(change.title);
    const Tree tree = readTree();
    QList<Feed *> matches = feedsNumbered(change.feed);
    QString gone; // unsubscribed here before the server gave its number

    if (space && m_spaces.value(change.feed) != title) {
        m_spaces.insert(change.feed, title);
        Q_EMIT spacesChanged();
    }
    if (matches.isEmpty()) {
        for (auto it = m_subscriptions.cbegin(); it != m_subscriptions.cend(); ++it) {
            if (it->number || (it->url != requested && it->url != url))
                continue;
            if (Feed *feed = tree.feeds.value(it.key()))
                matches << feed;
            else
                gone = it.key();
        }
        if (matches.isEmpty() && gone.isEmpty()) {
            for (Feed *feed : tree.feeds) {
                if (!m_subscriptions.value(feed->uuid()).number && (feedAddress(feed) == requested || feedAddress(feed) == url))
                    matches << feed;
            }
        }
    }
    if (!gone.isEmpty()) {
        m_subscriptions.remove(gone);
        if (matches.isEmpty()) {
            m_queue.push(Change::unsubscribe(change.feed));
            return;
        }
    }

    FeedFolder *folder = folderAt(toList(change.folder), true);

    if (matches.isEmpty()) {
        auto *feed = new Feed;

        feed->setProperty("xmlUrl", QUrl(url));
        feed->setProperty("space", space);
        feed->setName(title.isEmpty() ? url : title);
        folder->addItem(feed);
        m_subscriptions.insert(feed->uuid(), {change.feed, feedAddress(feed), toList(change.folder), false});
        feed->fetch();
        return;
    }
    for (Feed *feed : std::as_const(matches)) {
        if (space)
            feed->setProperty("space", true);
        // the server's place for it wins over ours
        if (feed->parentItem() != folder)
            folder->addItem(feed);
        if (m_subscriptions.value(feed->uuid()).number != change.feed)
            numbered(feed->uuid(), change.feed, initial);
    }
}

// A feed of this device got its number: what could not be told about it before can be now
void SyncService::numbered(const QString &uuid, quint32 number, bool initial)
{
    const Tree tree = readTree();
    Feed *feed = tree.feeds.value(uuid);

    if (!feed)
        return;
    m_subscriptions.insert(uuid, {number, feedAddress(feed), folderOf(feed), false});

    std::vector<std::string> keys;

    for (const FeedArticle *article : feed->articles()) {
        const QString key = article->syncKey();

        if (article->isRead() && !key.isEmpty())
            keys.push_back(key.toStdString());
    }
    for (size_t i = 0; i < keys.size(); i += Protocol::max_keys) {
        const auto end = keys.begin() + std::min(keys.size(), i + Protocol::max_keys);

        m_queue.push(Change::mark(true, number, {keys.begin() + i, end}, QDateTime::currentMSecsSinceEpoch()));
    }
    // the server put it at the end of its folder: say where it really is
    if (!initial)
        m_staleOrders.insert(folderKey(folderOf(feed)));
}

void SyncService::applyMarks(const Change &change)
{
    const bool read = change.type == Change::Read;
    QHash<QString, FeedArticle *> articles;

    for (Feed *feed : feedsNumbered(change.feed)) {
        for (FeedArticle *article : feed->articles())
            articles.insert(article->syncKey(), article);
    }
    for (const std::string &name : change.keys) {
        const QString key = QString::fromStdString(name);

        if (FeedArticle *article = articles.value(key)) {
            article->setRead(read);
            m_waiting[change.feed].remove(key);
            continue;
        }

        auto &waiting = m_waiting[change.feed];

        if (waiting.size() >= maxWaitingMarks) {
            const auto oldest = std::min_element(waiting.begin(), waiting.end(), [](const Mark &a, const Mark &b) {
                return a.at < b.at;
            });

            waiting.erase(oldest);
        }
        waiting.insert(key, {read, change.at});
    }
}

FeedFolder *SyncService::folderAt(const QStringList &path, bool create) const
{
    FeedFolder *folder = m_root;

    for (const QString &name : path) {
        FeedFolder *next = nullptr;

        for (int i = 0; i < folder->childCount() && !next; ++i) {
            auto *child = qobject_cast<FeedFolder *>(folder->childAt(i));

            if (child && child->name() == name)
                next = child;
        }
        if (!next) {
            if (!create)
                return nullptr;
            next = new FeedFolder;
            next->setName(name);
            folder->addItem(next);
        }
        folder = next;
    }
    return folder;
}

QList<Feed *> SyncService::feedsNumbered(quint32 number) const
{
    const Tree tree = readTree();
    QList<Feed *> feeds;

    for (auto it = tree.feeds.cbegin(); it != tree.feeds.cend(); ++it) {
        if (m_subscriptions.value(it.key()).number == number)
            feeds << it.value();
    }
    return feeds;
}

QList<SyncService::Space> SyncService::spaces() const
{
    QList<Space> spaces;

    for (auto it = m_spaces.cbegin(); it != m_spaces.cend(); ++it)
        spaces.append({it.key(), it.value()});
    std::sort(spaces.begin(), spaces.end(), [](const Space &a, const Space &b) {
        return a.title.localeAwareCompare(b.title) < 0;
    });
    return spaces;
}

int SyncService::commentCount(FeedArticle *article) const
{
    const auto *feed = article ? qobject_cast<Feed *>(article->parent()) : nullptr;

    return feed ? m_comments.value(m_subscriptions.value(feed->uuid()).number).value(article->syncKey()) : 0;
}

void SyncService::setError(const QString &error)
{
    m_error = error;
    qWarning() << "SyncService:" << error;
    Q_EMIT statusChanged();
}

static QJsonArray toJson(const QList<QStringList> &lists)
{
    QJsonArray array;

    for (const QStringList &list : lists)
        array << QJsonArray::fromStringList(list);
    return array;
}

static QStringList toStrings(const QJsonValue &value)
{
    QStringList list;

    for (const QJsonValue &entry : value.toArray())
        list << entry.toString();
    return list;
}

void SyncService::saveState()
{
    QJsonObject root, subscriptions, orders, spaces, comments, waiting;

    m_stateTimer.stop();
    if (m_treeDirty) {
        m_treeDirty = false;
        Q_EMIT saveRequested();
    }
    for (auto it = m_subscriptions.cbegin(); it != m_subscriptions.cend(); ++it) {
        subscriptions.insert(it.key(),
                             QJsonObject{{QStringLiteral("number"), qint64(it->number)},
                                         {QStringLiteral("url"), it->url},
                                         {QStringLiteral("folder"), QJsonArray::fromStringList(it->folder)},
                                         {QStringLiteral("rejected"), it->rejected}});
    }
    for (auto it = m_orders.cbegin(); it != m_orders.cend(); ++it)
        orders.insert(it.key(), QJsonArray::fromStringList(it.value()));
    for (auto it = m_spaces.cbegin(); it != m_spaces.cend(); ++it)
        spaces.insert(QString::number(it.key()), it.value());
    for (auto feed = m_comments.cbegin(); feed != m_comments.cend(); ++feed) {
        QJsonObject counts;

        for (auto it = feed->cbegin(); it != feed->cend(); ++it)
            counts.insert(it.key(), it.value());
        comments.insert(QString::number(feed.key()), counts);
    }
    for (auto feed = m_waiting.cbegin(); feed != m_waiting.cend(); ++feed) {
        QJsonObject marks;

        for (auto it = feed->cbegin(); it != feed->cend(); ++it)
            marks.insert(it.key(), QJsonArray{it->read, it->at});
        if (!marks.isEmpty())
            waiting.insert(QString::number(feed.key()), marks);
    }
    root.insert(QStringLiteral("cursor"), qint64(m_cursor));
    root.insert(QStringLiteral("queue"), QString::fromStdString(m_queue.to_json()));
    root.insert(QStringLiteral("subscriptions"), subscriptions);
    root.insert(QStringLiteral("folders"), toJson(m_folders));
    root.insert(QStringLiteral("orders"), orders);
    root.insert(QStringLiteral("spaces"), spaces);
    root.insert(QStringLiteral("comments"), comments);
    root.insert(QStringLiteral("waiting"), waiting);
    root.insert(QStringLiteral("lastSync"), m_lastSync.toString(Qt::ISODate));

    QSaveFile file(m_directory + QStringLiteral("/state.json"));

    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        if (!file.commit())
            qWarning() << "SyncService: cannot write" << file.fileName() << file.errorString();
    }
}

void SyncService::loadState()
{
    QFile file(m_directory + QStringLiteral("/state.json"));

    if (!file.open(QIODevice::ReadOnly))
        return;

    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    const QByteArray queue = root.value(QStringLiteral("queue")).toString().toUtf8();
    const QJsonObject subscriptions = root.value(QStringLiteral("subscriptions")).toObject();
    const QJsonObject orders = root.value(QStringLiteral("orders")).toObject();
    const QJsonObject spaces = root.value(QStringLiteral("spaces")).toObject();
    const QJsonObject comments = root.value(QStringLiteral("comments")).toObject();
    const QJsonObject waiting = root.value(QStringLiteral("waiting")).toObject();

    if (!m_queue.from_json({queue.constData(), static_cast<size_t>(queue.size())}))
        return; // damaged: merge again, as the first time
    m_cursor = root.value(QStringLiteral("cursor")).toInteger();
    m_lastSync = QDateTime::fromString(root.value(QStringLiteral("lastSync")).toString(), Qt::ISODate);
    for (auto it = subscriptions.begin(); it != subscriptions.end(); ++it) {
        const QJsonObject entry = it.value().toObject();

        m_subscriptions.insert(it.key(),
                               {static_cast<quint32>(entry.value(QStringLiteral("number")).toInteger()),
                                entry.value(QStringLiteral("url")).toString(),
                                toStrings(entry.value(QStringLiteral("folder"))),
                                entry.value(QStringLiteral("rejected")).toBool()});
    }
    for (const QJsonValue &folder : root.value(QStringLiteral("folders")).toArray())
        m_folders << toStrings(folder);
    for (auto it = orders.begin(); it != orders.end(); ++it)
        m_orders.insert(it.key(), toStrings(it.value()));
    for (auto it = spaces.begin(); it != spaces.end(); ++it)
        m_spaces.insert(it.key().toUInt(), it.value().toString());
    for (auto it = comments.begin(); it != comments.end(); ++it) {
        const QJsonObject counts = it.value().toObject();

        for (auto count = counts.begin(); count != counts.end(); ++count)
            m_comments[it.key().toUInt()].insert(count.key(), count.value().toInt());
    }
    for (auto it = waiting.begin(); it != waiting.end(); ++it) {
        const QJsonObject marks = it.value().toObject();

        for (auto mark = marks.begin(); mark != marks.end(); ++mark) {
            const QJsonArray value = mark.value().toArray();

            m_waiting[it.key().toUInt()].insert(mark.key(), {value.at(0).toBool(), value.at(1).toInteger()});
        }
    }
}

#include "moc_syncservice.cpp"
