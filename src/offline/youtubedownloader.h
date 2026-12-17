#pragma once

#include "sitedownloader.h"
#include <QList>
#include <QProcess>

// Runs the yt-dlp installed on the system, one video at a time
class YoutubeDownloader : public MediaDownloader
{
public:
    using MediaDownloader::MediaDownloader;
    ~YoutubeDownloader() override;

    QString id() const override;
    QString name() const override;
    QList<Setting> settings() const override;
    QUrl canonical(const QUrl &url) const override;
    QStringList missing() override;
    QStringList notes() override;
    void enqueue(const QString &owner, const QUrl &url, const QString &target, const Progress &progress, const Callback &done) override;
    void cancel(const QString &owner, const QUrl &url = {}) override;

private:
    struct Job {
        QString owner;
        QUrl url;
        QString target;
        Progress progress;
        Callback done;
    };
    struct Tools {
        QString ytdlp;
        QString runtime; // as yt-dlp wants it: name:path
        bool ffmpeg = false;
        QStringList missing;
    };

    const Tools &tools();
    void startNext();
    void readOutput();
    void finish(const Result &result);
    void stop();

    Tools m_tools;
    bool m_complete = false; // nothing was missing: no need to look again
    QList<Job> m_waiting;
    Job m_current;
    QProcess *m_process = nullptr;
    QByteArray m_output;
    QString m_file;
    qint64 m_before = 0; // bytes of the streams already finished (video, then audio)
    qint64 m_stream = 0;
};
