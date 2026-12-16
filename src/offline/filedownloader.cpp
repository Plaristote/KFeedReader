#include "filedownloader.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <algorithm>

static QString partPath(const QString &target)
{
    return target + QStringLiteral(".part");
}

static QString validatorPath(const QString &target)
{
    return target + QStringLiteral(".part.validator");
}

FileDownloader::FileDownloader(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

FileDownloader::~FileDownloader()
{
    // partial files stay on disk so the download can resume later
    for (Job *job : std::as_const(m_running))
        release(job);
    qDeleteAll(m_running);
    qDeleteAll(m_waiting);
}

void FileDownloader::enqueue(const Request &request, const Callback &callback)
{
    Job *job = new Job;

    job->request = request;
    job->callback = callback;
    m_waiting.append(job);
    QMetaObject::invokeMethod(this, &FileDownloader::startNext, Qt::QueuedConnection);
}

void FileDownloader::cancel(const QString &owner, const QUrl &url)
{
    auto matches = [&](const Job *job) {
        return job->request.owner == owner && (url.isEmpty() || job->request.url == url);
    };

    for (auto it = m_waiting.begin(); it != m_waiting.end();) {
        if (matches(*it)) {
            delete *it;
            it = m_waiting.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = m_running.begin(); it != m_running.end();) {
        if (matches(*it)) {
            release(*it);
            delete *it;
            it = m_running.erase(it);
        } else {
            ++it;
        }
    }
    QMetaObject::invokeMethod(this, &FileDownloader::startNext, Qt::QueuedConnection);
}

void FileDownloader::startNext()
{
    while (m_running.size() < m_concurrency) {
        const int large = std::count_if(m_running.begin(), m_running.end(), [](const Job *job) {
            return job->request.large;
        });
        const auto next = std::find_if(m_waiting.begin(), m_waiting.end(), [this, large](const Job *job) {
            return !job->request.large || large < m_concurrency - 1;
        });

        if (next == m_waiting.end())
            return;

        Job *job = *next;

        m_waiting.erase(next);
        m_running.append(job);
        start(job);
    }
}

void FileDownloader::start(Job *job)
{
    QNetworkRequest request(job->request.url);
    const QString part = partPath(job->request.target);
    QFile validator(validatorPath(job->request.target));

    job->error.clear();
    request.setTransferTimeout(30000);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (compatible; FluxKap)"));
    if (!job->request.referer.isEmpty())
        request.setRawHeader("Referer", job->request.referer.toEncoded(QUrl::RemoveUserInfo | QUrl::RemoveFragment));
    // Ranges refer to the encoded body, so ask for the file as it is
    request.setRawHeader("Accept-Encoding", "identity");

    QDir().mkpath(QFileInfo(part).absolutePath());
    job->file = new QFile(part);
    if (job->file->size() > 0 && validator.open(QIODevice::ReadOnly)) {
        request.setRawHeader("Range", "bytes=" + QByteArray::number(job->file->size()) + "-");
        request.setRawHeader("If-Range", validator.readAll());
    }

    job->reply = m_network->get(request);
    connect(job->reply, &QNetworkReply::readyRead, this, [this, job]() {
        receive(job);
    });
    connect(job->reply, &QNetworkReply::finished, this, [this, job]() {
        finish(job);
    });
}

void FileDownloader::receive(Job *job)
{
    const int status = job->reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

    if (status >= 300 || !job->error.isEmpty())
        return;
    if (!job->file->isOpen()) {
        const bool resumed = status == 206;
        QByteArray validator = job->reply->rawHeader("ETag");

        if (validator.isEmpty() || validator.startsWith("W/"))
            validator = job->reply->rawHeader("Last-Modified");
        QFile::remove(validatorPath(job->request.target));
        if (!job->file->open(resumed ? QIODevice::Append : QIODevice::WriteOnly)) {
            job->error = job->file->errorString();
            job->reply->abort();
            return;
        }
        if (!validator.isEmpty()) {
            QFile file(validatorPath(job->request.target));

            if (file.open(QIODevice::WriteOnly))
                file.write(validator);
        }
    }

    const QByteArray data = job->reply->readAll();

    if (job->file->size() + data.size() > job->request.maximumSize) {
        job->error = QStringLiteral("file too large");
        job->reply->abort();
    } else if (job->file->write(data) != data.size()) {
        job->error = job->file->errorString(); // typically a full disk
        job->reply->abort();
    } else if (job->request.progress && (!job->reported.isValid() || job->reported.elapsed() > 300)) {
        const qint64 remaining = job->reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        const qint64 offset = status == 206 ? job->reply->rawHeader("Content-Range").mid(6).split('-').value(0).toLongLong() : 0;

        job->reported.start();
        job->request.progress(job->file->size(), remaining > 0 ? offset + remaining : 0);
    }
}

void FileDownloader::finish(Job *job)
{
    QNetworkReply *reply = job->reply;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString part = partPath(job->request.target);
    Result result;

    if (reply->error() == QNetworkReply::NoError && job->error.isEmpty())
        receive(job);

    result.contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();
    result.finalUrl = reply->url();
    if (job->file->isOpen())
        job->file->close();

    if (status == 416) {
        // what we have does not match the file anymore: start over
        QFile::remove(part);
        QFile::remove(validatorPath(job->request.target));
        reply->disconnect(this);
        reply->deleteLater();
        delete job->file;
        start(job);
        return;
    }

    if (!job->error.isEmpty()) {
        result.error = job->error;
        QFile::remove(part);
        QFile::remove(validatorPath(job->request.target));
    } else if (reply->error() != QNetworkReply::NoError) {
        result.error = reply->errorString();
    } else if (!QFile::exists(part) || QFileInfo(part).size() == 0) {
        result.error = QStringLiteral("empty response");
    } else {
        QFile::remove(job->request.target);
        QFile::remove(validatorPath(job->request.target));
        result.ok = QFile::rename(part, job->request.target);
        if (!result.ok)
            result.error = QStringLiteral("could not write the file");
    }

    const Callback callback = job->callback;

    m_running.removeOne(job);
    reply->disconnect(this);
    reply->deleteLater();
    delete job->file;
    delete job;
    startNext();
    callback(result);
}

void FileDownloader::release(Job *job)
{
    if (job->reply) {
        job->reply->disconnect(this);
        job->reply->abort();
        job->reply->deleteLater();
        job->reply = nullptr;
    }
    delete job->file;
    job->file = nullptr;
}
