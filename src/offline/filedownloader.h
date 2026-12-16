#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <functional>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;

// A small download queue of its own, so that offline downloads never block feed updates.
// Data goes to "<target>.part" and is renamed once complete. An interrupted download
// resumes when the server gave a validator for it.
class FileDownloader : public QObject
{
    Q_OBJECT
public:
    struct Request {
        QString owner; // id used to cancel a group of downloads
        QUrl url;
        QUrl referer;
        QString target;
        qint64 maximumSize = 25 * 1024 * 1024;
        bool large = false; // long downloads must leave room for the small ones
        std::function<void(qint64 received, qint64 total)> progress; // total is 0 when unknown
    };

    struct Result {
        bool ok = false;
        QString contentType;
        QUrl finalUrl;
        QString error;
    };

    using Callback = std::function<void(const Result &)>;

    explicit FileDownloader(QObject *parent = nullptr);
    ~FileDownloader() override;

    void enqueue(const Request &request, const Callback &callback);
    void cancel(const QString &owner, const QUrl &url = {}); // every download of the owner without url

private:
    struct Job {
        Request request;
        Callback callback;
        QNetworkReply *reply = nullptr;
        QFile *file = nullptr;
        QString error;
        QElapsedTimer reported;
    };

    void startNext();
    void start(Job *job);
    void receive(Job *job);
    void finish(Job *job);
    void release(Job *job);

    QNetworkAccessManager *m_network;
    QList<Job *> m_waiting;
    QList<Job *> m_running;
    int m_concurrency = 3;
};
