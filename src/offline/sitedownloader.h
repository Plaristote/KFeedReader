#pragma once

#include <QList>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <functional>

// Support for one site. Each one describes its own settings, shown on the offline settings page.
class SiteDownloader : public QObject
{
public:
    struct Option {
        QString value;
        QString label;
    };
    struct Setting {
        QString key;
        QString label;
        QList<Option> options;
        QString fallback; // used until the user chooses
    };

    using QObject::QObject;

    virtual QString id() const = 0;
    virtual QString name() const = 0;
    virtual QList<Setting> settings() const = 0;

    void setStorage(const QString &iniFile);
    QString value(const QString &key) const;
    void setValue(const QString &key, const QString &value);

private:
    QString m_storage; // empty: nothing is kept, everything has its default
};

// Fetches a media file which the site does not offer as a plain one
class MediaDownloader : public SiteDownloader
{
public:
    struct Result {
        bool ok = false;
        QString file;
        QString error;
    };
    using Progress = std::function<void(qint64 received, qint64 total)>; // total is 0 when unknown
    using Callback = std::function<void(const Result &)>;

    using SiteDownloader::SiteDownloader;

    // The one address under which a video of this site is known; empty for everything else
    virtual QUrl canonical(const QUrl &url) const = 0;
    // What the system lacks to download at all, for the user to install
    virtual QStringList missing() = 0;
    // What the system lacks to do it well
    virtual QStringList notes() = 0;

    // target is the file to write, without its suffix
    virtual void enqueue(const QString &owner, const QUrl &url, const QString &target, const Progress &progress, const Callback &done) = 0;
    // Drops the downloads of the owner, or only that of url, without calling back
    virtual void cancel(const QString &owner, const QUrl &url = {}) = 0;
};

// Lists the pictures of pages made of them, such as comic episodes. The library downloads them.
class PageDownloader : public SiteDownloader
{
public:
    struct Page {
        QList<QUrl> pictures; // in reading order
        QString error;
    };

    using SiteDownloader::SiteDownloader;

    // The address of the page to read; empty for everything this site does not handle
    virtual QUrl canonical(const QUrl &url) const = 0;
    // url is where the page came from, after redirections
    virtual Page read(const QString &html, const QUrl &url) const = 0;
};
