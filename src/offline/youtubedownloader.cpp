#include "youtubedownloader.h"

#include <KLocalizedString>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrlQuery>

#ifdef Q_OS_UNIX
#include <signal.h>
#include <unistd.h>
#endif

YoutubeDownloader::~YoutubeDownloader()
{
    stop();
}

QString YoutubeDownloader::id() const
{
    return QStringLiteral("youtube");
}

QString YoutubeDownloader::name() const
{
    return QStringLiteral("YouTube");
}

QList<SiteDownloader::Setting> YoutubeDownloader::settings() const
{
    return {{QStringLiteral("quality"),
             i18n("Video quality"),
             {{QStringLiteral("best"), i18n("Best available")},
              {QStringLiteral("2160"), i18n("Up to 2160p (4K)")},
              {QStringLiteral("1440"), i18n("Up to 1440p")},
              {QStringLiteral("1080"), i18n("Up to 1080p")},
              {QStringLiteral("720"), i18n("Up to 720p")},
              {QStringLiteral("480"), i18n("Up to 480p")}},
             QStringLiteral("1080")},
            {QStringLiteral("format"),
             i18n("Preferred format"),
             {{QStringLiteral("h264"), i18n("H.264: plays nearly everywhere")},
              {QStringLiteral("vp9"), i18n("VP9: smaller files")},
              {QStringLiteral("av01"), i18n("AV1: smallest, not playable everywhere")}},
             QStringLiteral("h264")}};
}

QUrl YoutubeDownloader::canonical(const QUrl &url) const
{
    static const QRegularExpression videoId(QStringLiteral("^[A-Za-z0-9_-]{11}$"));
    QString host = url.host().toLower();
    const QStringList path = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString id;

    if (host.startsWith(QStringLiteral("www.")) || host.startsWith(QStringLiteral("m.")))
        host = host.section(QLatin1Char('.'), 1);
    if (host == QStringLiteral("youtu.be")) {
        id = path.value(0);
    } else if (host == QStringLiteral("youtube.com") || host == QStringLiteral("youtube-nocookie.com")) {
        const QString first = path.value(0);

        if (first == QStringLiteral("watch"))
            id = QUrlQuery(url).queryItemValue(QStringLiteral("v"));
        else if (first == QStringLiteral("embed") || first == QStringLiteral("v") || first == QStringLiteral("shorts") || first == QStringLiteral("live"))
            id = path.value(1);
    }
    // playlists and channel players have no video of their own
    if (!videoId.match(id).hasMatch() || id == QStringLiteral("videoseries"))
        return {};
    return QUrl(QStringLiteral("https://www.youtube.com/watch?v=") + id);
}

// desktop sessions often lack the folders which installers add to the shell's PATH
static QString findTool(const QString &name)
{
    const QString found = QStandardPaths::findExecutable(name);

    if (!found.isEmpty())
        return found;
    return QStandardPaths::findExecutable(name, {QDir::homePath() + QStringLiteral("/.local/bin"), QDir::homePath() + QStringLiteral("/.deno/bin")});
}

static QString output(const QString &program, const QStringList &arguments)
{
    QProcess process;

    process.start(program, arguments);
    if (!process.waitForFinished(5000))
        return {};
    return QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
}

static bool atLeast(const QString &text, int major, int minor)
{
    static const QRegularExpression version(QStringLiteral("(\\d+)\\.(\\d+)"));
    const QRegularExpressionMatch match = version.match(text);
    const int found = match.captured(1).toInt();

    return match.hasMatch() && (found > major || (found == major && match.captured(2).toInt() >= minor));
}

const YoutubeDownloader::Tools &YoutubeDownloader::tools()
{
    if (m_complete)
        return m_tools;
    m_tools = Tools();

    // Older releases cannot run YouTube's scripts and fail or get poor formats
    const QString required = QStringLiteral("2025.11.12");

    m_tools.ytdlp = findTool(QStringLiteral("yt-dlp"));
    if (m_tools.ytdlp.isEmpty()) {
        m_tools.missing << QStringLiteral("yt-dlp");
    } else {
        const QString version = output(m_tools.ytdlp, {QStringLiteral("--version")});

        if (version < required)
            m_tools.missing << QStringLiteral("a newer yt-dlp: %1 or later (installed: %2)").arg(required, version.left(20));
    }

    // deno --version: "deno 2.3.1 (...)", node --version: "v22.1.0"
    if (const QString deno = findTool(QStringLiteral("deno")); !deno.isEmpty() && atLeast(output(deno, {QStringLiteral("--version")}), 2, 3))
        m_tools.runtime = QStringLiteral("deno:") + deno;
    if (m_tools.runtime.isEmpty()) {
        if (const QString node = findTool(QStringLiteral("node")); !node.isEmpty() && atLeast(output(node, {QStringLiteral("--version")}), 22, 0))
            m_tools.runtime = QStringLiteral("node:") + node;
    }
    if (m_tools.runtime.isEmpty()) {
        if (const QString qjs = findTool(QStringLiteral("qjs")); !qjs.isEmpty())
            m_tools.runtime = QStringLiteral("quickjs:") + qjs;
    }
    if (m_tools.runtime.isEmpty())
        m_tools.missing << QStringLiteral("a JavaScript runtime: Deno 2.3+ (recommended), Node.js 22+ or QuickJS");

    m_tools.ffmpeg = !findTool(QStringLiteral("ffmpeg")).isEmpty();
    m_complete = m_tools.missing.isEmpty() && m_tools.ffmpeg;
    return m_tools;
}

QStringList YoutubeDownloader::missing()
{
    return tools().missing;
}

QStringList YoutubeDownloader::notes()
{
    if (tools().ffmpeg)
        return {};
    return {QStringLiteral("ffmpeg is not installed: YouTube videos will be of low quality")};
}

void YoutubeDownloader::enqueue(const QString &owner, const QUrl &url, const QString &target, const Progress &progress, const Callback &done)
{
    m_waiting.append({owner, url, target, progress, done});
    startNext();
}

void YoutubeDownloader::cancel(const QString &owner, const QUrl &url)
{
    auto matches = [&](const Job &job) {
        return job.owner == owner && (url.isEmpty() || job.url == url);
    };

    m_waiting.removeIf(matches);
    if (m_process && matches(m_current)) {
        stop();
        startNext();
    }
}

void YoutubeDownloader::stop()
{
    if (!m_process)
        return;

    QProcess *process = m_process;

    m_process = nullptr;
    process->disconnect(this);
#ifdef Q_OS_UNIX
    // the whole group: yt-dlp leaves its ffmpeg running otherwise
    if (process->processId() > 0)
        ::kill(-static_cast<pid_t>(process->processId()), SIGKILL);
#endif
    process->kill();
    process->waitForFinished(2000);
    process->deleteLater();
}

void YoutubeDownloader::startNext()
{
    if (m_process || m_waiting.isEmpty())
        return;

    m_current = m_waiting.takeFirst();
    m_output.clear();
    m_file.clear();
    m_before = 0;
    m_stream = 0;

    const Tools &found = tools();

    if (!found.missing.isEmpty()) {
        const Callback done = m_current.done;

        done({false, QString(), QStringLiteral("needs ") + found.missing.join(QStringLiteral(" and "))});
        startNext();
        return;
    }

    const QString quality = value(QStringLiteral("quality"));
    const QString codec = value(QStringLiteral("format"));
    const QString limit = quality == QStringLiteral("best") ? QString() : QStringLiteral("[height<=%1]").arg(quality);
    // without ffmpeg separate video and audio could not be joined
    const QString format = found.ffmpeg ? QStringLiteral("bv*%1+ba/b%1/bv*+ba/b").arg(limit) : QStringLiteral("b%1/b").arg(limit);
    const QString audio = codec == QStringLiteral("h264") ? QStringLiteral("aac") : QStringLiteral("opus");
    QString pattern = m_current.target;

    pattern.replace(QLatin1Char('%'), QStringLiteral("%%"));
    pattern += QStringLiteral(".%(ext)s");

    const QStringList arguments{QStringLiteral("--no-playlist"),
                                QStringLiteral("--no-mtime"),
                                QStringLiteral("--js-runtimes"),
                                found.runtime,
                                QStringLiteral("-f"),
                                format,
                                // the preferred codecs decide between formats of equal resolution
                                QStringLiteral("-S"),
                                QStringLiteral("res,vcodec:%1,acodec:%2").arg(codec, audio),
                                QStringLiteral("-o"),
                                pattern,
                                QStringLiteral("--newline"),
                                QStringLiteral("--progress"),
                                QStringLiteral("--no-simulate"),
                                QStringLiteral("--progress-template"),
                                QStringLiteral("download:FKP %(progress.downloaded_bytes)s %(progress.total_bytes)s %(progress.total_bytes_estimate)s"),
                                QStringLiteral("--print"),
                                QStringLiteral("after_move:FKF %(filepath)s"),
                                QStringLiteral("--"),
                                m_current.url.toString(QUrl::FullyEncoded)};

    m_process = new QProcess(this);
#ifdef Q_OS_UNIX
    m_process->setChildProcessModifier([]() {
        ::setpgid(0, 0);
    });
#endif
    connect(m_process, &QProcess::readyReadStandardOutput, this, [this]() {
        readOutput();
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) // no finished() follows
            finish({false, QString(), QStringLiteral("yt-dlp could not be started")});
    });
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        readOutput();

        if (status == QProcess::NormalExit && code == 0 && QFileInfo::exists(m_file)) {
            finish({true, m_file, QString()});
            return;
        }

        const QString log = QString::fromUtf8(m_process->readAllStandardError());
        QString error = QStringLiteral("yt-dlp failed");

        for (const QString &line : log.split(QLatin1Char('\n'))) {
            if (line.startsWith(QStringLiteral("ERROR: ")))
                error = line.mid(7).left(200);
        }
        // some packages of yt-dlp leave its solver scripts out
        if (log.contains(QStringLiteral("challenge solving failed")) || log.contains(QStringLiteral("yt-dlp-ejs")))
            error += QStringLiteral(" (yt-dlp's solver scripts, yt-dlp-ejs, may be missing)");
        finish({false, QString(), error});
    });
    m_process->start(found.ytdlp, arguments);
}

void YoutubeDownloader::readOutput()
{
    m_output += m_process->readAllStandardOutput();

    for (int end = m_output.indexOf('\n'); end >= 0; end = m_output.indexOf('\n')) {
        const QString line = QString::fromUtf8(m_output.left(end)).trimmed();

        m_output.remove(0, end + 1);
        if (line.startsWith(QStringLiteral("FKF "))) {
            m_file = line.mid(4);
        } else if (line.startsWith(QStringLiteral("FKP "))) {
            const QStringList fields = line.split(QLatin1Char(' '));
            const qint64 received = fields.value(1).toDouble(); // "NA" gives 0
            qint64 total = fields.value(2).toDouble();

            if (total <= 0)
                total = fields.value(3).toDouble();
            if (received < m_stream) // the next stream began
                m_before += m_stream;
            m_stream = received;
            if (m_current.progress)
                m_current.progress(m_before + received, total > 0 ? m_before + total : 0);
        }
    }
}

void YoutubeDownloader::finish(const Result &result)
{
    const Callback done = m_current.done;

    if (m_process) {
        m_process->disconnect(this);
        m_process->deleteLater();
        m_process = nullptr;
    }
    done(result);
    startNext();
}
