#include "feed.h"
#include "feedarticle.h"
#include "feedfavicon.h"
#include "feedfetch.h"
#include "reader-atom.h"
#include "reader-json.h"
#include "reader-rss.h"
#include "youtube/favicon.h"
#include <QDomDocument>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

FeedArticle *findPreviousArticle(const QList<FeedArticle *> &articles, const FeedArticle *article);
FeedArticle *findNextArticle(const QList<FeedArticle *> &articles, const FeedArticle *article);

Feed::Feed(QObject *parent)
    : MenuItem(parent)
    , m_feedUpdater(*this)
{
    m_uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_network = new QNetworkAccessManager();
    m_network->setRedirectPolicy(QNetworkRequest::SameOriginRedirectPolicy);
    connect(this, &Feed::textInputDescriptionChanged, this, &Feed::textInputChanged);
    connect(this, &Feed::textInputTitleChanged, this, &Feed::textInputChanged);
    connect(this, &Feed::textInputNameChanged, this, &Feed::textInputChanged);
    connect(this, &Feed::textInputLinkChanged, this, &Feed::textInputChanged);
    connect(this, &Feed::articlesChanged, this, &Feed::unreadCountChanged);
    connect(this, &Feed::requestFaviconUpdate, this, &Feed::loadFaviconFrom, Qt::QueuedConnection);
}

Feed::~Feed()
{
    m_network->deleteLater();
}

QString Feed::storagePrefix() const
{
    QString folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    return folder + QStringLiteral("/") + m_uuid;
}

QString Feed::storagePath() const
{
    return storagePrefix() + QStringLiteral(".json");
}

void Feed::remove()
{
    QFile::remove(storagePath());
    QFile::remove(FeedFavicon(*this).storagePath());
    MenuItem::remove();
}

QStringList Feed::persistentProperties() const
{
    return {QStringLiteral("xmlUrl"),
            QStringLiteral("space"),
            QStringLiteral("lastUpdate"),
            QStringLiteral("ttl"),
            QStringLiteral("faviconUrl"),
            QStringLiteral("logoUrl"),
            QStringLiteral("link"),
            QStringLiteral("lastBuildDate"),
            QStringLiteral("publicationDate"),
            QStringLiteral("category"),
            QStringLiteral("webmaster")};
}

static const QString uuidKey = QStringLiteral("uuid");

void Feed::loadFromJson(const QJsonObject &root)
{
    m_uuid = root.value(uuidKey).toString();
    MenuItem::loadFromJson(root);
    for (const auto &key : persistentProperties()) {
        const QJsonValue value = root.value(key);

        if (!value.isUndefined() && !value.isNull())
            setProperty(key.toUtf8().constData(), value.toVariant());
    }
    loadArticleFile();
    m_feedUpdater.restartUpdateTimer();
}

void Feed::loadArticleFile()
{
    QFile file(storagePath());

    if (file.open(QIODevice::ReadOnly)) {
        QJsonArray articlesJson = QJsonDocument::fromJson(file.readAll()).array();

        for (auto *article : m_articles)
            article->deleteLater();
        m_articles.clear();
        for (QJsonValue articleJson : articlesJson) {
            FeedArticle *article = newArticle();
            QJsonObject articleJsonObject = articleJson.toObject();

            article->loadFromJson(articleJsonObject);
            if (!findArticleByGuid(article->guid()))
                m_articles << article;
            else
                delete article;
        }
        Q_EMIT articlesChanged();
    } else
        qDebug() << "Failed to load JSON article file" << storagePath();
}

// Turns this feed into a preview of source, to be edited: it keeps its own uuid,
// so that nothing done to it can touch the files of the source
void Feed::copy(const Feed *source)
{
    if (!source)
        return;

    QJsonObject json;

    source->MenuItem::saveToJson(json);
    MenuItem::loadFromJson(json);
    for (const auto &key : persistentProperties()) {
        if (key != QStringLiteral("lastUpdate"))
            setProperty(key.toUtf8().constData(), source->property(key.toUtf8().constData()));
    }
    if (QFile::copy(FeedFavicon(*const_cast<Feed *>(source)).storagePath(), FeedFavicon(*this).storagePath()))
        Q_EMIT faviconUrlChanged();
}

// Takes what can be edited from a preview, leaving articles and fetched data alone
void Feed::applySettings(const Feed *preview)
{
    if (!preview)
        return;

    const bool urlChanged = preview->xmlUrl() != m_xmlUrl;
    QJsonObject json;

    preview->TtlSettings::saveToJson(json);
    TtlSettings::loadFromJson(json);
    setSkipPreviewSetting(preview->skipPreviewSetting());
    setXmlUrl(preview->xmlUrl());
    if (urlChanged)
        fetch();
}

void Feed::discardPreview()
{
    QFile::remove(storagePath());
    QFile::remove(FeedFavicon(*this).storagePath());
}

void Feed::saveToJson(QJsonObject &root) const
{
    MenuItem::saveToJson(root);
    root[uuidKey] = m_uuid;
    for (const auto &key : persistentProperties())
        root.insert(key, QJsonValue::fromVariant(property(key.toUtf8().constData())));
    saveArticleFile();
}

void Feed::saveArticleFile() const
{
    QSaveFile file(storagePath());

    if (file.open(QIODevice::WriteOnly)) {
        QJsonArray articlesJson;

        for (FeedArticle *article : m_articles) {
            QJsonObject articleJson;

            if (article->isRead() && articlesJson.size() > 1000) {
                continue;
            }
            article->saveToJson(articleJson);
            articlesJson << articleJson;
        }
        file.write(QJsonDocument(articlesJson).toJson());
        if (!file.commit())
            qWarning() << "Failed to write article file" << storagePath() << file.errorString();
    }
}

Feed *Feed::createFromJson(const QJsonObject &root, QObject *parent)
{
    Feed *item = new Feed(parent);

    item->loadFromJson(root);
    return item;
}

void Feed::fetch()
{
    FeedFetcher *fetcher = new FeedFetcher(*this);

    fetcher->fetch();
}

void Feed::loadFaviconFrom(const QUrl &remoteUrl)
{
    if (FeedYoutubeFavicon::isYouTubeFeed(xmlUrl())) {
        FeedYoutubeFavicon *favicon = new FeedYoutubeFavicon(*this);

        favicon->fetch();
    } else {
        FeedFavicon *favicon = new FeedFavicon(*this);

        favicon->fetchFromHtmlPage(remoteUrl == QUrl() ? m_link : remoteUrl);
    }
}

void Feed::setFaviconUrl(const QUrl &value)
{
    FeedFavicon *favicon = new FeedFavicon(*this);

    favicon->fetch(value);
}

QUrl Feed::faviconUrl() const
{
    return FeedFavicon(*const_cast<Feed *>(this)).url();
}

QUrl Feed::remoteFaviconUrl() const
{
    return m_remoteFaviconUrl;
}

void Feed::setRemoteFaviconUrl(const QUrl &value)
{
    m_remoteFaviconUrl = value;
}

void Feed::setLogoUrl(const QUrl &value)
{
    if (value != m_logoUrl) {
        m_logoUrl = value;
        Q_EMIT logoUrlChanged();
    }
}

void Feed::setXmlUrl(const QUrl &value)
{
    if (value != m_xmlUrl) {
        m_xmlUrl = value;
        Q_EMIT xmlUrlChanged();
    }
}

void Feed::setPublicationDate(const QDateTime &value)
{
    if (value != m_publicationDate) {
        m_publicationDate = value;
        Q_EMIT publicationDateChanged();
    }
}

void Feed::setManagingEditor(const QString &value)
{
    if (value != m_managingEditor) {
        m_managingEditor = value;
        Q_EMIT managingEditorChanged();
    }
}

void Feed::setLink(const QUrl &value)
{
    if (value != m_link) {
        m_link = value;
        Q_EMIT linkChanged();
    }
}

void Feed::setLanguage(const QString &value)
{
    if (value != m_language) {
        m_language = value;
        Q_EMIT languageChanged();
    }
}

void Feed::setGenerator(const QString &value)
{
    if (value != m_generator) {
        m_generator = value;
        Q_EMIT generatorChanged();
    }
}

void Feed::setCopyright(const QString &value)
{
    if (value != m_copyright) {
        m_copyright = value;
        Q_EMIT copyrightChanged();
    }
}

void Feed::setCategory(const QString &value)
{
    if (value != m_category) {
        m_category = value;
        Q_EMIT categoryChanged();
    }
}

void Feed::setTextInputDescription(const QString &value)
{
    if (value != m_textInputDescription) {
        m_textInputDescription = value;
        Q_EMIT textInputDescriptionChanged();
    }
}

void Feed::setTextInputTitle(const QString &value)
{
    if (value != m_textInputTitle) {
        m_textInputTitle = value;
        Q_EMIT textInputTitleChanged();
    }
}

void Feed::setTextInputName(const QString &value)
{
    if (value != m_textInputName) {
        m_textInputName = value;
        Q_EMIT textInputNameChanged();
    }
}

void Feed::setTextInputLink(const QUrl &value)
{
    if (value != m_textInputLink) {
        m_textInputLink = value;
        Q_EMIT textInputLinkChanged();
    }
}

void Feed::setLastBuildDate(const QDateTime &value)
{
    if (value != m_lastBuildDate) {
        m_lastBuildDate = value;
        Q_EMIT lastBuildDateChanged();
    }
}

void Feed::setWebmaster(const QString &value)
{
    if (value != m_webmaster) {
        m_webmaster = value;
        Q_EMIT webmasterChanged();
    }
}

void Feed::setTtl(int value)
{
    if (value != m_ttl) {
        m_ttl = value;
        Q_EMIT ttlChanged();
    }
}

void Feed::setLastUpdate(const QDateTime &value)
{
    if (value != m_lastUpdate) {
        m_lastUpdate = value;
        Q_EMIT lastUpdateChanged();
    }
}

void Feed::setScheduledUpdate(const QDateTime &value)
{
    if (value != m_scheduledUpdate) {
        m_scheduledUpdate = value;
        Q_EMIT scheduledUpdateChanged();
    }
}

bool Feed::isSkippedHour(unsigned short value) const
{
    return (useCustomTtl() ? m_customSkipHours : m_skipHours).indexOf(value) >= 0;
}

bool Feed::isSkippedDay(unsigned short value) const
{
    return (useCustomTtl() ? m_customSkipDays : m_skipDays).indexOf(value) >= 0;
}

void Feed::insertArticle(FeedArticle *article)
{
    QDateTime publicationDate = article->publicationDate();

    for (auto it = m_articles.begin(); it != m_articles.end(); ++it) {
        if ((*it)->publicationDate() < publicationDate) {
            m_articles.insert(it, article);
            return;
        }
    }
    m_articles << article;
}

FeedArticle *Feed::newArticle()
{
    auto *article = new FeedArticle(this);

    connect(article, &FeedArticle::readChanged, this, &Feed::unreadCountChanged);
    return article;
}

FeedArticle *Feed::findArticleByGuid(const QString &guid) const
{
    if (!guid.isEmpty()) {
        for (FeedArticle *feed : m_articles) {
            if (feed->guid() == guid)
                return feed;
        }
    }
    return nullptr;
}

FeedArticle *Feed::findArticleByLink(const QUrl &link) const
{
    for (FeedArticle *feed : m_articles) {
        if (feed->link() == link)
            return feed;
    }
    return nullptr;
}

FeedArticle *Feed::findPreviousArticle(const FeedArticle *article)
{
    return ::findPreviousArticle(m_articles, article);
}

FeedArticle *Feed::findNextArticle(const FeedArticle *article)
{
    return ::findNextArticle(m_articles, article);
}

qint64 Feed::unreadCount() const
{
    qint64 total = 0;

    for (const FeedArticle *article : m_articles)
        total += !article->isRead() ? 1 : 0;
    return total;
}

void Feed::markAsRead()
{
    for (FeedArticle *article : m_articles)
        article->setRead(true);
}
