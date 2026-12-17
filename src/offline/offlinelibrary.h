#pragma once

#include "filedownloader.h"
#include "htmltools.h"
#include "savedarticle.h"
#include <QAbstractListModel>
#include <QPointer>
#include <QSet>
#include <QThreadPool>

class Feed;
class FeedArticle;
class FeedFolder;
class MediaDownloader;
class PageDownloader;
class SiteDownloader;

// Saved articles, one directory each. Also drives their downloads.
class OfflineLibrary : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int pendingCount READ pendingCount NOTIFY pendingCountChanged)
public:
    enum Roles {
        ArticleRole = Qt::UserRole + 1
    };

    explicit OfflineLibrary(const QString &directory, QObject *parent = nullptr);
    ~OfflineLibrary() override;

    // Where saved articles look for the article they were made from
    void setFeeds(FeedFolder *root);
    Q_INVOKABLE void link(SavedArticle *article) const;
    Q_INVOKABLE void linkAll() const;
    Q_INVOKABLE Feed *sourceFeed(SavedArticle *article) const;

    // Reads the library from disk and resumes unfinished downloads
    void load();

    int count() const
    {
        return m_articles.size();
    }
    int pendingCount() const;
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE SavedArticle *save(FeedArticle *article);
    Q_INVOKABLE SavedArticle *find(FeedArticle *article) const;
    // Neighbours in list order, named as for feeds: "next" is the entry above
    Q_INVOKABLE SavedArticle *findNextArticle(SavedArticle *article) const;
    Q_INVOKABLE SavedArticle *findPreviousArticle(SavedArticle *article) const;
    Q_INVOKABLE void retry(SavedArticle *article);
    // Downloads an attachment, or gives it up and deletes what was fetched
    Q_INVOKABLE void choose(SavedArticle *article, const QUrl &url, bool chosen);
    // Asks servers for the sizes the feed did not tell
    Q_INVOKABLE void probeSizes(SavedArticle *article);
    // What the system lacks to download this attachment at all, or to do it well
    Q_INVOKABLE QStringList missingFor(const QUrl &url);
    Q_INVOKABLE QStringList notesFor(const QUrl &url);
    Q_INVOKABLE void remove(SavedArticle *article);
    // Bytes used on disk, by sort of content, and what is left on the volume
    Q_INVOKABLE QVariantMap storageUse() const;
    // For the settings page: the supported sites with their settings and current choices
    Q_INVOKABLE QVariantList siteSettings() const;
    Q_INVOKABLE void setSiteSetting(const QString &site, const QString &key, const QString &value);

Q_SIGNALS:
    void countChanged();
    void pendingCountChanged();
    void settled(SavedArticle *article); // nothing left to download for now

private:
    void watch(SavedArticle *article);
    void process(SavedArticle *article);
    void fetchPage(SavedArticle *article);
    void pageExtracted(const QString &id, const QString &pageContent, const QUrl &pageUrl, const QString &error);
    void downloadItems(SavedArticle *article);
    void concludeIfDone(SavedArticle *article);
    void itemProgress(const QString &id, const QUrl &url, qint64 received, qint64 total);
    void addMedia(SavedArticle *article, const QList<HtmlTools::Media> &media);
    void addSite(SiteDownloader *site);
    MediaDownloader *mediaDownloader(const QUrl &url) const; // url may be any address of a video
    bool isSiteVideo(const QUrl &url) const;
    PageDownloader *pageDownloader(const QUrl &url) const;
    void picturesListed(const QString &id, const QList<QUrl> &pictures);
    bool addSiteVideo(SavedArticle *article, const QUrl &url, const QString &label);
    void updateSiteItems(SavedArticle *article);
    void siteFinished(const QString &id, const QUrl &url, const QString &file, const QString &error);
    static void removeFiles(const SavedArticle *article, const QString &stem);
    void itemFinished(const QString &id, const QUrl &url, const FileDownloader::Result &result);
    void conclude(SavedArticle *article);
    void addImages(SavedArticle *article, const QString &content);
    void render(SavedArticle *article) const;
    SavedArticle *byId(const QString &id) const;
    static QString readContent(const SavedArticle *article);
    static bool writeFile(const QString &path, const QString &text);

    QString m_directory;
    QList<SavedArticle *> m_articles; // most recently saved first
    QHash<QString, QSet<QUrl>> m_inFlight; // item downloads under way
    QSet<QString> m_fetching; // articles whose web page is still awaited
    QSet<QUrl> m_probed;
    QNetworkAccessManager *m_probes = nullptr;
    QHash<QString, QString> m_pageErrors;
    FileDownloader m_downloader;
    QList<SiteDownloader *> m_sites;
    QPointer<FeedFolder> m_feeds;
    QThreadPool m_extractors;
};
