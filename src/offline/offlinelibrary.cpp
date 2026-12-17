#include "offlinelibrary.h"
#include "../feed.h"
#include "../feedarticle.h"
#include "../feedarticleenclosure.h"
#include "../feedarticlemedia.h"
#include "../feedfolder.h"
#include "htmltools.h"
#include "sitedownloader.h"
#ifdef FLUXKAP_YOUTUBE
#include "youtubedownloader.h"
#endif
#ifdef FLUXKAP_SITE_DOWNLOADERS
#include "webtoondownloader.h"
#endif
#include "readerextractor.h"

#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QMimeDatabase>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QUuid>
#include <algorithm>

static QString imageSuffix(const QString &contentType)
{
    const QString type = contentType.section(QLatin1Char(';'), 0, 0).trimmed().toLower();

    if (type == QStringLiteral("image/jpeg"))
        return QStringLiteral("jpg");
    if (type == QStringLiteral("image/png"))
        return QStringLiteral("png");
    if (type == QStringLiteral("image/gif"))
        return QStringLiteral("gif");
    if (type == QStringLiteral("image/webp"))
        return QStringLiteral("webp");
    if (type == QStringLiteral("image/avif"))
        return QStringLiteral("avif");
    if (type == QStringLiteral("image/svg+xml"))
        return QStringLiteral("svg");
    return QString();
}

// Reader mode makes no sense on pages that are mostly a player
static bool isPlayerPage(const QUrl &url)
{
    const QString host = url.host().toLower();

    return host == QStringLiteral("youtu.be") || host == QStringLiteral("youtube.com") || host.endsWith(QStringLiteral(".youtube.com"));
}

// keeps only what is harmless in a file name
static QString fileSuffix(const QUrl &url, const QString &contentType)
{
    static const QRegularExpression plain(QStringLiteral("^[a-z0-9]{1,5}$"));
    QString suffix = QFileInfo(url.path()).suffix().toLower();

    // "download.php?id=4" says nothing about the file
    if (!plain.match(suffix).hasMatch() || suffix == QStringLiteral("php") || suffix == QStringLiteral("aspx"))
        suffix = QMimeDatabase().mimeTypeForName(contentType).preferredSuffix();
    return plain.match(suffix).hasMatch() ? suffix : QStringLiteral("bin");
}

static QString attachmentKind(const QString &mimeType, const QUrl &url)
{
    QString type = mimeType;

    if (type.isEmpty() && !url.fileName().isEmpty())
        type = QMimeDatabase().mimeTypeForFile(url.fileName(), QMimeDatabase::MatchExtension).name();

    const QString kind = type.section(QLatin1Char('/'), 0, 0).toLower();

    if (kind == QStringLiteral("image") || kind == QStringLiteral("audio") || kind == QStringLiteral("video"))
        return kind;
    return QStringLiteral("file");
}

OfflineLibrary::OfflineLibrary(const QString &directory, QObject *parent)
    : QAbstractListModel(parent)
    , m_directory(directory)
{
#ifdef FLUXKAP_YOUTUBE
    addSite(new YoutubeDownloader(this));
#endif
#ifdef FLUXKAP_SITE_DOWNLOADERS
    addSite(new WebtoonDownloader(this));
#endif
    m_extractors.setMaxThreadCount(1); // extraction is memory hungry
}

OfflineLibrary::~OfflineLibrary()
{
    m_extractors.clear();
    m_extractors.waitForDone();
}

// The article in the feeds under item that saved was made from
static FeedArticle *findSource(const MenuItem *item, const SavedArticle *saved)
{
    if (const auto *feed = qobject_cast<const Feed *>(item)) {
        if (feed->xmlUrl() != saved->feedUrl)
            return nullptr;
        if (FeedArticle *found = feed->findArticleByGuid(saved->guid))
            return found;
        return saved->link.isEmpty() ? nullptr : feed->findArticleByLink(saved->link);
    }
    for (int i = 0; i < item->childCount(); ++i) {
        if (FeedArticle *found = findSource(item->childAt(i), saved))
            return found;
    }
    return nullptr;
}

void OfflineLibrary::setFeeds(FeedFolder *root)
{
    m_feeds = root;
}

void OfflineLibrary::link(SavedArticle *article) const
{
    if (article)
        article->setSource(m_feeds ? findSource(m_feeds, article) : nullptr);
}

void OfflineLibrary::linkAll() const
{
    for (SavedArticle *article : m_articles)
        link(article);
}

Feed *OfflineLibrary::sourceFeed(SavedArticle *article) const
{
    return article && article->source() ? qobject_cast<Feed *>(article->source()->parent()) : nullptr;
}

void OfflineLibrary::load()
{
    const QDir directory(m_directory);
    const QStringList entries = directory.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    QList<SavedArticle *> articles;

    for (const QString &id : entries) {
        SavedArticle *article = new SavedArticle(id, directory.filePath(id), this);

        if (!article->load() || byId(id)) {
            delete article; // unreadable entries are left on disk untouched
            continue;
        }
        updateSiteItems(article);
        articles.append(article);
    }
    std::sort(articles.begin(), articles.end(), [](const SavedArticle *a, const SavedArticle *b) {
        return a->savedAt > b->savedAt;
    });

    beginResetModel();
    for (SavedArticle *article : std::as_const(articles)) {
        watch(article);
        m_articles.append(article);
    }
    endResetModel();
    Q_EMIT countChanged();

    for (SavedArticle *article : std::as_const(articles)) {
        if (article->state() == SavedArticle::Queued || article->state() == SavedArticle::Downloading)
            process(article);
    }
    Q_EMIT pendingCountChanged();
}

int OfflineLibrary::pendingCount() const
{
    return std::count_if(m_articles.begin(), m_articles.end(), [](const SavedArticle *article) {
        return article->state() == SavedArticle::Queued || article->state() == SavedArticle::Downloading;
    });
}

int OfflineLibrary::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_articles.size();
}

QVariant OfflineLibrary::data(const QModelIndex &index, int role) const
{
    if (role == ArticleRole && index.isValid() && index.row() < m_articles.size())
        return QVariant::fromValue(static_cast<QObject *>(m_articles.at(index.row())));
    return {};
}

QHash<int, QByteArray> OfflineLibrary::roleNames() const
{
    return {{ArticleRole, "savedArticle"}};
}

void OfflineLibrary::watch(SavedArticle *article)
{
    connect(article, &SavedArticle::changed, this, &OfflineLibrary::pendingCountChanged);
}

SavedArticle *OfflineLibrary::byId(const QString &id) const
{
    for (SavedArticle *article : m_articles) {
        if (article->id() == id)
            return article;
    }
    return nullptr;
}

SavedArticle *OfflineLibrary::find(FeedArticle *source) const
{
    if (!source)
        return nullptr;

    const Feed *feed = qobject_cast<Feed *>(source->parent());
    const QUrl feedUrl = feed ? feed->xmlUrl() : QUrl();

    for (SavedArticle *article : m_articles) {
        if (!source->link().isEmpty() && article->link == source->link())
            return article;
        if (!source->guid().isEmpty() && article->guid == source->guid() && article->feedUrl == feedUrl)
            return article;
    }
    return nullptr;
}

SavedArticle *OfflineLibrary::findNextArticle(SavedArticle *article) const
{
    const int row = m_articles.indexOf(article);

    return row > 0 ? m_articles.at(row - 1) : nullptr;
}

SavedArticle *OfflineLibrary::findPreviousArticle(SavedArticle *article) const
{
    const int row = m_articles.indexOf(article);

    return row >= 0 && row + 1 < m_articles.size() ? m_articles.at(row + 1) : nullptr;
}

SavedArticle *OfflineLibrary::save(FeedArticle *source)
{
    if (!source)
        return nullptr;
    if (SavedArticle *existing = find(source))
        return existing;

    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString directory = m_directory + QLatin1Char('/') + id;

    if (!QDir().mkpath(directory + QStringLiteral("/assets"))) {
        qWarning() << "OfflineLibrary: cannot create" << directory;
        return nullptr;
    }

    SavedArticle *article = new SavedArticle(id, directory, this);
    const Feed *feed = qobject_cast<Feed *>(source->parent());

    article->title = source->title();
    article->author = source->author();
    article->link = source->link();
    article->guid = source->guid();
    article->publicationDate = source->publicationDate();
    article->savedAt = QDateTime::currentDateTimeUtc();
    if (feed) {
        article->feedName = feed->name();
        article->feedUrl = feed->xmlUrl();
    }

    const QUrl base = article->link.isValid() ? article->link : article->feedUrl;
    const QString content = HtmlTools::sanitize(source->description(), base).html;

    writeFile(directory + QStringLiteral("/content.html"), content);

    addSiteVideo(article, article->link, article->title);

    // Pictures attached to the article are downloaded, the rest waits for the user's choice
    for (QObject *media : source->medias()) {
        if (auto *enclosure = qobject_cast<FeedArticleEnclosure *>(media)) {
            const QUrl url = base.resolved(enclosure->url());
            const QString kind = isPlayerPage(url) ? QStringLiteral("embed") : attachmentKind(enclosure->type(), url);

            if (!addSiteVideo(article, url, enclosure->title()))
                article->addItem(kind, url, enclosure->title(), enclosure->size(), kind == QStringLiteral("image"));
        } else if (auto *attached = qobject_cast<FeedArticleMedia *>(media)) {
            const QUrl url = attached->contentUrl().isEmpty() ? QUrl() : base.resolved(attached->contentUrl());

            if (url.isEmpty()) {
                if (!attached->embedUrl().isEmpty() && !addSiteVideo(article, base.resolved(attached->embedUrl()), attached->title()))
                    article->addItem(QStringLiteral("embed"), base.resolved(attached->embedUrl()), attached->title(), 0, false);
            } else {
                const QString kind = isPlayerPage(url) ? QStringLiteral("embed") : attachmentKind(attached->contentType(), url);

                if (!addSiteVideo(article, url, attached->title()))
                    article->addItem(kind, url, attached->title(), 0, kind == QStringLiteral("image"));
            }
            if (!attached->thumbnailUrl().isEmpty())
                article->addItem(QStringLiteral("image"), base.resolved(attached->thumbnailUrl()), attached->title(), 0, true);
        }
    }
    addMedia(article, HtmlTools::sanitize(source->description(), base).media);

    watch(article);
    article->setSource(source);
    beginInsertRows({}, 0, 0);
    m_articles.prepend(article);
    endInsertRows();
    addImages(article, content);
    render(article); // readable right away, pictures follow
    article->setState(SavedArticle::Queued);
    Q_EMIT countChanged();
    process(article);
    return article;
}

void OfflineLibrary::retry(SavedArticle *article)
{
    if (!article || article->state() == SavedArticle::Queued || article->state() == SavedArticle::Downloading)
        return;
    for (SavedArticle::Item &item : article->items)
        item.error.clear();
    if (!article->fromPage)
        article->pageChecked = false;
    article->setState(SavedArticle::Queued);
    process(article);
}

void OfflineLibrary::remove(SavedArticle *article)
{
    const int row = m_articles.indexOf(article);

    if (row < 0)
        return;
    m_downloader.cancel(article->id());
    for (SiteDownloader *site : std::as_const(m_sites)) {
        if (auto *media = dynamic_cast<MediaDownloader *>(site))
            media->cancel(article->id());
    }
    m_inFlight.remove(article->id());
    m_fetching.remove(article->id());
    m_pageErrors.remove(article->id());
    beginRemoveRows({}, row, row);
    m_articles.removeAt(row);
    endRemoveRows();
    QDir(article->directory()).removeRecursively();
    article->disconnect(this);
    article->deleteLater();
    Q_EMIT countChanged();
    Q_EMIT pendingCountChanged();
}

void OfflineLibrary::process(SavedArticle *article)
{
    const bool webPage = article->link.scheme() == QStringLiteral("http") || article->link.scheme() == QStringLiteral("https");

    m_pageErrors.remove(article->id());
    article->setState(SavedArticle::Downloading);
    if (!article->pageChecked && webPage && (pageDownloader(article->link) || !isPlayerPage(article->link))) {
        m_fetching.insert(article->id());
        fetchPage(article);
    } else {
        article->pageChecked = true;
        downloadItems(article);
    }
}

void OfflineLibrary::fetchPage(SavedArticle *article)
{
    const QString id = article->id();
    const QString target = article->directory() + QStringLiteral("/page.tmp");
    FileDownloader::Request request;

    const PageDownloader *pages = pageDownloader(article->link);

    request.owner = id;
    request.url = pages ? pages->canonical(article->link) : article->link;
    request.target = target;
    request.maximumSize = 5 * 1024 * 1024;
    m_downloader.enqueue(request, [this, id, target, pages](const FileDownloader::Result &result) {
        const QString type = result.contentType.section(QLatin1Char(';'), 0, 0).trimmed().toLower();
        QString error = result.ok ? QString() : result.error;
        QByteArray body;

        if (result.ok) {
            QFile file(target);

            if (!type.isEmpty() && type != QStringLiteral("text/html") && type != QStringLiteral("application/xhtml+xml"))
                error = QStringLiteral("the link is not a web page");
            else if (file.open(QIODevice::ReadOnly))
                body = file.readAll();
        }
        QFile::remove(target);
        if (!error.isEmpty()) {
            pageExtracted(id, QString(), result.finalUrl, error);
            return;
        }

        const QUrl pageUrl = result.finalUrl;
        const QString contentType = result.contentType;

        if (pages) {
            const PageDownloader::Page page = pages->read(HtmlTools::decode(body, contentType), pageUrl);

            if (page.error.isEmpty())
                picturesListed(id, page.pictures);
            else
                pageExtracted(id, QString(), pageUrl, page.error);
            return;
        }

        m_extractors.start([this, id, body, contentType, pageUrl]() {
            const ReaderExtractor::Result extracted = ReaderExtractor::extract(HtmlTools::decode(body, contentType), pageUrl);

            if (!extracted.ok)
                qWarning() << "OfflineLibrary: keeping the feed text for" << pageUrl << "-" << extracted.error;

            QMetaObject::invokeMethod(
                this,
                [this, id, pageUrl, extracted]() {
                    // a page without an article is not an error: the feed text stays
                    pageExtracted(id, extracted.content, extracted.ok ? extracted.baseUrl : pageUrl, QString());
                },
                Qt::QueuedConnection);
        });
    });
}

void OfflineLibrary::pageExtracted(const QString &id, const QString &pageContent, const QUrl &pageUrl, const QString &error)
{
    SavedArticle *article = byId(id);

    if (!article)
        return; // removed in the meantime

    m_fetching.remove(id);
    if (!error.isEmpty()) {
        m_pageErrors.insert(id, error);
    } else {
        article->pageChecked = true;
        if (!pageContent.isEmpty()) {
            const HtmlTools::Cleaned fromPage = HtmlTools::sanitize(pageContent, pageUrl);
            addMedia(article, fromPage.media);

            const HtmlTools::Cleaned fromFeed = HtmlTools::sanitize(readContent(article), article->link);

            // prefer the publisher's own text unless the page clearly has more
            if (fromPage.textLength > fromFeed.textLength * 13 / 10) {
                writeFile(article->directory() + QStringLiteral("/content.html"), fromPage.html);
                article->fromPage = true;
                // pictures that only the replaced text used are not needed anymore
                for (const QUrl &url : fromFeed.images) {
                    if (fromPage.images.contains(url))
                        continue;
                    for (int i = article->items.size() - 1; i >= 0; --i) {
                        const SavedArticle::Item &item = article->items.at(i);

                        if (item.url == url && item.fromText) {
                            if (item.done)
                                QFile::remove(article->directory() + QStringLiteral("/assets/") + item.fileName);
                            article->items.removeAt(i);
                        }
                    }
                }
                addImages(article, fromPage.html);
                render(article);
            }
        }
    }
    downloadItems(article);
}

void OfflineLibrary::addImages(SavedArticle *article, const QString &content)
{
    const QList<QUrl> images = HtmlTools::sanitize(content, article->link).images;

    for (const QUrl &url : images) {
        if (article->addItem(QStringLiteral("image"), url, QString(), 0, true))
            article->items.last().fromText = true;
    }
}

void OfflineLibrary::addMedia(SavedArticle *article, const QList<HtmlTools::Media> &media)
{
    for (const HtmlTools::Media &found : media) {
        if (!addSiteVideo(article, found.url, found.label))
            article->addItem(isPlayerPage(found.url) ? QStringLiteral("embed") : found.kind, found.url, found.label, 0, false);
    }
}

void OfflineLibrary::addSite(SiteDownloader *site)
{
    site->setStorage(m_directory + QStringLiteral("/settings.ini"));
    m_sites.append(site);
}

MediaDownloader *OfflineLibrary::mediaDownloader(const QUrl &url) const
{
    for (SiteDownloader *site : m_sites) {
        auto *media = dynamic_cast<MediaDownloader *>(site);

        if (media && !media->canonical(url).isEmpty())
            return media;
    }
    return nullptr;
}

PageDownloader *OfflineLibrary::pageDownloader(const QUrl &url) const
{
    for (SiteDownloader *site : m_sites) {
        auto *pages = dynamic_cast<PageDownloader *>(site);

        if (pages && !pages->canonical(url).isEmpty())
            return pages;
    }
    return nullptr;
}

bool OfflineLibrary::isSiteVideo(const QUrl &url) const
{
    const MediaDownloader *media = mediaDownloader(url);

    return media && media->canonical(url) == url;
}

// Lists the video behind a page or player address of a supported site
bool OfflineLibrary::addSiteVideo(SavedArticle *article, const QUrl &url, const QString &label)
{
    const MediaDownloader *media = mediaDownloader(url);

    if (!media)
        return false;
    article->addItem(QStringLiteral("video"), media->canonical(url), label.isEmpty() ? media->name() + QStringLiteral(" video") : label, 0, false);
    return true;
}

// Entries written by another version or another build may list videos differently
void OfflineLibrary::updateSiteItems(SavedArticle *article)
{
    QSet<QUrl> seen;

    for (int i = 0; i < article->items.size(); ++i) {
        SavedArticle::Item &item = article->items[i];

        if (!item.done && item.kind != QStringLiteral("image") && isPlayerPage(item.url)) {
            const MediaDownloader *media = mediaDownloader(item.url);
            const QUrl video = media ? media->canonical(item.url) : QUrl();

            if (video.isEmpty()) {
                item.kind = QStringLiteral("embed");
                item.chosen = false;
                item.error.clear();
            } else {
                item.kind = QStringLiteral("video");
                item.url = video;
                if (item.label.isEmpty())
                    item.label = article->title;
            }
        }
        if (seen.contains(item.url) && !item.done) {
            article->items.removeAt(i--);
            continue;
        }
        seen.insert(item.url);
    }
    addSiteVideo(article, article->link, article->title);
}

QStringList OfflineLibrary::missingFor(const QUrl &url)
{
    return isSiteVideo(url) ? mediaDownloader(url)->missing() : QStringList();
}

QStringList OfflineLibrary::notesFor(const QUrl &url)
{
    return isSiteVideo(url) ? mediaDownloader(url)->notes() : QStringList();
}

QVariantMap OfflineLibrary::storageUse() const
{
    QHash<QString, qint64> attachments{{QStringLiteral("video"), 0}, {QStringLiteral("audio"), 0}, {QStringLiteral("file"), 0}};
    qint64 total = 0;
    // the volume of a folder which does not exist yet cannot be told
    QDir().mkpath(m_directory);

    QDirIterator files(m_directory, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);

    while (files.hasNext()) {
        files.next();
        total += files.fileInfo().size();
    }

    qint64 rest = total;

    for (const SavedArticle *article : m_articles) {
        for (const SavedArticle::Item &item : article->items) {
            if (!item.done || !attachments.contains(item.kind))
                continue;

            const qint64 size = QFileInfo(article->directory() + QStringLiteral("/assets/") + item.fileName).size();

            attachments[item.kind] += size;
            rest -= size;
        }
    }
    return {{QStringLiteral("total"), total},
            {QStringLiteral("text"), rest},
            {QStringLiteral("video"), attachments.value(QStringLiteral("video"))},
            {QStringLiteral("audio"), attachments.value(QStringLiteral("audio"))},
            {QStringLiteral("file"), attachments.value(QStringLiteral("file"))},
            {QStringLiteral("free"), QStorageInfo(m_directory).bytesAvailable()}};
}

QVariantList OfflineLibrary::siteSettings() const
{
    QVariantList result;

    for (const SiteDownloader *site : m_sites) {
        QVariantList settings;
        const QList<SiteDownloader::Setting> all = site->settings();

        for (const SiteDownloader::Setting &setting : all) {
            QVariantList options;

            for (const SiteDownloader::Option &option : setting.options)
                options.append(QVariantMap{{QStringLiteral("value"), option.value}, {QStringLiteral("label"), option.label}});
            settings.append(QVariantMap{{QStringLiteral("key"), setting.key},
                                        {QStringLiteral("label"), setting.label},
                                        {QStringLiteral("value"), site->value(setting.key)},
                                        {QStringLiteral("options"), options}});
        }
        result.append(QVariantMap{{QStringLiteral("id"), site->id()}, {QStringLiteral("name"), site->name()}, {QStringLiteral("settings"), settings}});
    }
    return result;
}

void OfflineLibrary::setSiteSetting(const QString &id, const QString &key, const QString &value)
{
    for (SiteDownloader *site : std::as_const(m_sites)) {
        if (site->id() == id)
            site->setValue(key, value);
    }
}

// everything an attachment may have left behind, finished or not: "3", "3.mp4", "3.f137.mp4.part"...
void OfflineLibrary::removeFiles(const SavedArticle *article, const QString &stem)
{
    QDir assets(article->directory() + QStringLiteral("/assets"));
    const QStringList files = assets.entryList(QDir::Files);

    for (const QString &file : files) {
        if (file == stem || file.startsWith(stem + QLatin1Char('.')))
            assets.remove(file);
    }
}

// The pictures of the page replace the whole text of the feed
void OfflineLibrary::picturesListed(const QString &id, const QList<QUrl> &pictures)
{
    SavedArticle *article = byId(id);

    if (!article)
        return; // removed in the meantime

    QString content;

    for (int i = 0; i < pictures.size(); ++i) {
        // the text stands in for a picture which could not be downloaded
        content += QStringLiteral("<img src=\"%1\" alt=\"(picture %2)\">").arg(pictures.at(i).toString(QUrl::FullyEncoded).toHtmlEscaped()).arg(i + 1);
    }

    m_fetching.remove(id);
    article->pageChecked = true;
    article->fromPage = true;
    article->strip = true;
    writeFile(article->directory() + QStringLiteral("/content.html"), content);
    for (int i = article->items.size() - 1; i >= 0; --i) {
        const SavedArticle::Item &item = article->items.at(i);

        if (item.kind == QStringLiteral("image") && !pictures.contains(item.url)) {
            if (item.done)
                QFile::remove(article->directory() + QStringLiteral("/assets/") + item.fileName);
            article->items.removeAt(i);
        }
    }
    addImages(article, content);
    render(article);
    downloadItems(article);
}

void OfflineLibrary::downloadItems(SavedArticle *article)
{
    const QString id = article->id();
    QSet<QUrl> &inFlight = m_inFlight[id];

    // file names must stay unique even after items were dropped from the list
    int nextFile = 0;

    for (const SavedArticle::Item &item : std::as_const(article->items)) {
        if (!item.fileName.isEmpty())
            nextFile = qMax(nextFile, item.fileName.section(QLatin1Char('.'), 0, 0).toInt() + 1);
    }

    for (SavedArticle::Item &item : article->items) {
        const QUrl url = item.url;

        if (!item.chosen || item.done || !item.error.isEmpty() || inFlight.contains(url))
            continue;
        if (item.fileName.isEmpty())
            item.fileName = QString::number(nextFile++);

        const QString target = article->directory() + QStringLiteral("/assets/") + item.fileName;

        if (isSiteVideo(url)) {
            inFlight.insert(url);
            // queued: the downloader may answer at once, while we still walk the items
            QMetaObject::invokeMethod(
                this,
                [this, id, url, target]() {
                    if (!m_inFlight.value(id).contains(url))
                        return; // given up meanwhile
                    mediaDownloader(url)->enqueue(
                        id,
                        url,
                        target,
                        [this, id, url](qint64 received, qint64 total) {
                            itemProgress(id, url, received, total);
                        },
                        [this, id, url](const MediaDownloader::Result &result) {
                            siteFinished(id, url, result.file, result.error);
                        });
                },
                Qt::QueuedConnection);
            continue;
        }

        FileDownloader::Request request;

        request.owner = id;
        request.url = url;
        request.referer = article->link;
        request.target = target;
        if (item.optional()) {
            request.large = true;
            request.maximumSize = qint64(4) * 1024 * 1024 * 1024;
            request.progress = [this, id, url](qint64 received, qint64 total) {
                itemProgress(id, url, received, total);
            };
        }
        inFlight.insert(url);
        m_downloader.enqueue(request, [this, id, url](const FileDownloader::Result &result) {
            itemFinished(id, url, result);
        });
    }
    article->save();
    article->notify();
    concludeIfDone(article);
}

void OfflineLibrary::concludeIfDone(SavedArticle *article)
{
    if (!m_fetching.contains(article->id()) && m_inFlight.value(article->id()).isEmpty())
        conclude(article);
}

void OfflineLibrary::itemProgress(const QString &id, const QUrl &url, qint64 received, qint64 total)
{
    SavedArticle *article = byId(id);

    if (!article)
        return;
    for (SavedArticle::Item &item : article->items) {
        if (item.url == url) {
            item.received = received;
            item.total = total > 0 ? total : item.expectedSize;
            article->notify();
            break;
        }
    }
}

void OfflineLibrary::itemFinished(const QString &id, const QUrl &url, const FileDownloader::Result &result)
{
    SavedArticle *article = byId(id);

    if (!article)
        return;
    m_inFlight[id].remove(url);
    for (SavedArticle::Item &item : article->items) {
        if (item.url != url)
            continue;

        const QString path = article->directory() + QStringLiteral("/assets/") + item.fileName;
        const QString type = result.contentType.section(QLatin1Char(';'), 0, 0).trimmed().toLower();

        item.received = 0;
        item.total = 0;
        if (!result.ok) {
            item.error = result.error;
            break;
        }

        QString suffix;

        if (item.kind == QStringLiteral("image")) {
            suffix = imageSuffix(type);
            // some servers send pictures as generic binary data
            if (suffix.isEmpty())
                suffix = imageSuffix(QMimeDatabase().mimeTypeForFile(path, QMimeDatabase::MatchContent).name());
            if (suffix.isEmpty())
                item.error = QStringLiteral("not a picture");
        } else if (type == QStringLiteral("text/html") && !url.path().endsWith(QStringLiteral(".html"), Qt::CaseInsensitive)) {
            item.error = QStringLiteral("the server sent a web page instead of the file");
        } else {
            suffix = fileSuffix(url, type);
        }
        if (!item.error.isEmpty()) {
            QFile::remove(path);
            break;
        }

        const QString name = item.fileName.section(QLatin1Char('.'), 0, 0) + QLatin1Char('.') + suffix;
        const QString renamed = article->directory() + QStringLiteral("/assets/") + name;

        QFile::remove(renamed);
        if (QFile::rename(path, renamed)) {
            item.fileName = name;
            item.done = true;
        } else {
            item.error = QStringLiteral("could not write the file");
        }
        break;
    }
    article->save();
    article->notify();
    concludeIfDone(article);
}

void OfflineLibrary::siteFinished(const QString &id, const QUrl &url, const QString &file, const QString &error)
{
    SavedArticle *article = byId(id);

    if (!article)
        return;
    m_inFlight[id].remove(url);
    for (SavedArticle::Item &item : article->items) {
        if (item.url != url)
            continue;
        item.received = 0;
        item.total = 0;
        if (error.isEmpty()) {
            item.fileName = QFileInfo(file).fileName();
            item.done = true;
        } else {
            item.error = error;
        }
        break;
    }
    article->save();
    article->notify();
    concludeIfDone(article);
}

void OfflineLibrary::choose(SavedArticle *article, const QUrl &url, bool chosen)
{
    if (!article)
        return;

    const QString id = article->id();
    const bool busy = article->state() == SavedArticle::Queued || article->state() == SavedArticle::Downloading;

    for (SavedArticle::Item &item : article->items) {
        if (item.url != url || !item.optional())
            continue;
        if (chosen) {
            if (item.chosen && (item.done || item.error.isEmpty()))
                return; // already here or on its way
            item.chosen = true;
            item.error.clear();
            if (!busy) {
                article->setState(SavedArticle::Queued);
                process(article);
            } else if (!m_fetching.contains(id)) {
                downloadItems(article);
            } else {
                article->save(); // picked up once the page is there
                article->notify();
            }
        } else {
            if (!item.chosen)
                return;
            m_downloader.cancel(id, url);
            if (MediaDownloader *media = mediaDownloader(url))
                media->cancel(id, url);
            m_inFlight[id].remove(url);
            if (!item.fileName.isEmpty())
                removeFiles(article, item.fileName.section(QLatin1Char('.'), 0, 0));
            item.fileName.clear();
            item.chosen = false;
            item.done = false;
            item.error.clear();
            item.received = 0;
            item.total = 0;
            article->save();
            article->notify();
            if (busy)
                concludeIfDone(article);
            else if (article->pageChecked)
                conclude(article); // otherwise the page is still missing: keep saying so
        }
        return;
    }
}

void OfflineLibrary::probeSizes(SavedArticle *article)
{
    if (!article)
        return;
    for (const SavedArticle::Item &item : std::as_const(article->items)) {
        const QUrl url = item.url;

        if (!item.optional() || item.done || item.expectedSize > 0 || m_probed.contains(url) || isSiteVideo(url))
            continue;
        m_probed.insert(url);
        if (!m_probes)
            m_probes = new QNetworkAccessManager(this);

        QNetworkRequest request(url);

        request.setTransferTimeout(15000);
        request.setRawHeader("Accept-Encoding", "identity");

        QNetworkReply *reply = m_probes->head(request);

        connect(reply, &QNetworkReply::finished, this, [this, reply, url, target = QPointer<SavedArticle>(article)]() {
            const qint64 size = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
            const bool page = reply->header(QNetworkRequest::ContentTypeHeader).toString().startsWith(QStringLiteral("text/html"));

            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError)
                m_probed.remove(url); // try again next time
            if (!target || reply->error() != QNetworkReply::NoError || size <= 0 || page)
                return;
            for (SavedArticle::Item &item : target->items) {
                if (item.url == url)
                    item.expectedSize = size;
            }
            target->save();
            target->notify();
        });
    }
}

void OfflineLibrary::conclude(SavedArticle *article)
{
    const QString id = article->id();
    const QString pageError = m_pageErrors.value(id);
    int pictures = 0;
    int others = 0;

    for (const SavedArticle::Item &item : std::as_const(article->items)) {
        if (item.chosen && !item.done)
            ++(item.kind == QStringLiteral("image") ? pictures : others);
    }

    m_inFlight.remove(id);
    render(article);
    if (!pageError.isEmpty()) {
        const bool empty = HtmlTools::sanitize(readContent(article), article->link).textLength == 0 && article->items.isEmpty();

        article->setState(empty ? SavedArticle::Failed : SavedArticle::Incomplete, pageError);
    } else if (others > 0) {
        article->setState(SavedArticle::Incomplete, QStringLiteral("%1 file(s) could not be downloaded").arg(pictures + others));
    } else if (pictures > 0) {
        article->setState(SavedArticle::Incomplete, QStringLiteral("%1 picture(s) could not be downloaded").arg(pictures));
    } else {
        article->setState(SavedArticle::Ready);
    }
    Q_EMIT settled(article);
}

void OfflineLibrary::render(SavedArticle *article) const
{
    const QString content = readContent(article);
    QHash<QUrl, QString> local;

    for (const SavedArticle::Item &item : std::as_const(article->items)) {
        if (item.done)
            local.insert(item.url, QStringLiteral("assets/") + item.fileName);
    }

    const HtmlTools::Cleaned body = HtmlTools::sanitize(content, article->link, [&local](const QUrl &url) {
        return local.value(url);
    });
    QString attached;

    for (const SavedArticle::Item &item : std::as_const(article->items)) {
        if (item.kind == QStringLiteral("image") && item.done && !body.images.contains(item.url))
            attached += QStringLiteral("<figure><img src=\"assets/%1\" alt=\"%2\"></figure>").arg(item.fileName, item.label.toHtmlEscaped());
    }

    QStringList details{article->feedName, article->author, article->publicationDate.toLocalTime().date().toString(Qt::ISODate)};

    details.removeAll(QString());

    QString page = QStringLiteral(
        "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\">"
        "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; img-src file: data:; style-src 'unsafe-inline'\">"
        "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
        "<meta name=\"color-scheme\" content=\"light dark\">"
        "<style>"
        "body{font-family:sans-serif;line-height:1.6;max-width:42em;margin:0 auto;padding:1em;overflow-wrap:break-word}"
        "img{max-width:100%;height:auto}figure{margin:1em 0}pre{overflow:auto}table{border-collapse:collapse}"
        "td,th{border:1px solid #8888;padding:.3em}blockquote{margin-left:0;padding-left:1em;border-left:3px solid #8888}"
        "header p{opacity:.7;margin-top:0}"
        "</style>");

    if (article->strip)
        page += QStringLiteral("<style>body{max-width:800px;padding:0}header{padding:0 1em}img{display:block;margin:0 auto}</style>");

    page += QStringLiteral("<title>") + article->title.toHtmlEscaped() + QStringLiteral("</title></head><body><header><h1>") + article->title.toHtmlEscaped()
        + QStringLiteral("</h1><p>") + details.join(QStringLiteral(" · ")).toHtmlEscaped() + QStringLiteral("</p></header>") + attached + body.html
        + QStringLiteral("</body></html>\n");
    writeFile(article->directory() + QStringLiteral("/article.html"), page);
}

QString OfflineLibrary::readContent(const SavedArticle *article)
{
    QFile file(article->directory() + QStringLiteral("/content.html"));

    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

bool OfflineLibrary::writeFile(const QString &path, const QString &text)
{
    QSaveFile file(path);

    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(text.toUtf8());
    return file.commit();
}
