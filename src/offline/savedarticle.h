#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>

class FeedArticle;

// A self-contained copy of an article: it does not depend on the feed it came from.
// While the article is still in its feed, both share the read state.
class SavedArticle : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QString title MEMBER title CONSTANT)
    Q_PROPERTY(QString feedName MEMBER feedName CONSTANT)
    Q_PROPERTY(QString author MEMBER author CONSTANT)
    Q_PROPERTY(QUrl link MEMBER link CONSTANT)
    Q_PROPERTY(QDateTime publicationDate MEMBER publicationDate CONSTANT)
    Q_PROPERTY(State state READ state NOTIFY changed)
    Q_PROPERTY(QObject *source READ source NOTIFY sourceChanged)
    Q_PROPERTY(bool read READ isRead WRITE setRead NOTIFY readChanged)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QUrl pageUrl READ pageUrl NOTIFY changed)
    Q_PROPERTY(QVariantList attachments READ attachments NOTIFY changed)
    Q_PROPERTY(bool hasChoices READ hasChoices NOTIFY changed)
    Q_PROPERTY(QStringList fileIcons READ fileIcons NOTIFY changed)
public:
    enum State {
        Queued,
        Downloading,
        Ready,
        Incomplete,
        Failed
    };
    Q_ENUM(State)

    struct Item {
        QString kind; // "image", "audio", "video", "file" or "embed" (online only)
        QUrl url;
        QString label;
        qint64 expectedSize = 0;
        bool chosen = false;
        bool done = false;
        bool fromText = false; // a picture that only appears in the article text
        QString fileName; // inside assets/
        QString error;
        qint64 received = 0; // while downloading, not stored
        qint64 total = 0;

        // what the user decides about: pictures always come, frames never do
        bool optional() const
        {
            return kind != QLatin1String("image") && kind != QLatin1String("embed");
        }
    };

    SavedArticle(const QString &id, const QString &directory, QObject *parent = nullptr);

    QString id() const
    {
        return m_id;
    }
    QString directory() const
    {
        return m_directory;
    }
    State state() const
    {
        return m_state;
    }
    QString error() const
    {
        return m_error;
    }
    double progress() const;
    QObject *source() const; // the article in its feed, or null
    void setSource(FeedArticle *source);
    bool isRead() const; // always true without a source
    void setRead(bool read);
    QUrl pageUrl() const;
    QVariantList attachments() const; // everything but the pictures
    bool hasChoices() const;
    QStringList fileIcons() const; // one icon for each type of file on the device

    void setState(State state, const QString &error = {});
    bool addItem(const QString &kind, const QUrl &url, const QString &label, qint64 expectedSize, bool chosen);
    void notify()
    {
        Q_EMIT changed();
    }

    bool load();
    void save() const;

    QString title;
    QString feedName;
    QString author;
    QUrl link;
    QUrl feedUrl;
    QString guid;
    QDateTime publicationDate;
    QDateTime savedAt;
    bool pageChecked = false; // the web page was already compared with the feed text
    bool fromPage = false; // content.html comes from the web page rather than from the feed
    bool strip = false; // the pictures follow each other without gaps, as in a comic
    QList<Item> items;

Q_SIGNALS:
    void changed();
    void sourceChanged();
    void readChanged();

private:
    const QString m_id;
    const QString m_directory;
    State m_state = Queued;
    QString m_error;
    QPointer<FeedArticle> m_source;
};
