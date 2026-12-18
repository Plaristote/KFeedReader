#include "sharingservice.h"
#include "feedarticle.h"
#include "feedarticleenclosure.h"
#include "feedarticlemedia.h"
#include "sync/syncservice.h"
#include <QNetworkReply>
#include <QPointer>
#include <fluxkap/protocol/share.hpp>
#include <fluxkap/protocol/version.hpp>

namespace Protocol = FluxKap::Protocol;

static std::vector<Protocol::Attachment> toAttachments(const QList<QObject *> &medias)
{
    std::vector<Protocol::Attachment> attachments;

    for (QObject *media : medias) {
        if (auto *enclosure = qobject_cast<FeedArticleEnclosure *>(media))
            attachments.push_back({enclosure->title().toStdString(), enclosure->url().toString().toStdString(), enclosure->type().toStdString()});
        else if (auto *content = qobject_cast<FeedArticleMedia *>(media); content && !content->contentUrl().isEmpty())
            attachments.push_back({content->title().toStdString(), content->contentUrl().toString().toStdString(), "application/octet-stream"});
    }
    return attachments;
}

SharingService::SharingService(SyncService &sync, QObject *parent)
    : QObject(parent)
    , m_sync(sync)
{
    connect(&sync, &SyncService::spacesChanged, this, &SharingService::feedsChanged);
    connect(&sync, &SyncService::settingsChanged, this, &SharingService::feedsChanged);
}

bool SharingService::isEnabled() const
{
    return m_sync.isConfigured() && !m_sync.spaces().isEmpty();
}

QStringList SharingService::feedNames() const
{
    QStringList names;

    for (const SyncService::Space &space : m_sync.spaces())
        names << space.title;
    return names;
}

void SharingService::share(const QStringList &feedNames, FeedArticle *article)
{
    Protocol::Share share;

    for (const SyncService::Space &space : m_sync.spaces()) {
        if (feedNames.contains(space.title))
            share.spaces.push_back(space.feed);
    }
    if (share.spaces.empty() || !article)
        return;
    share.title = article->title().toStdString();
    share.url = article->link().toString().toStdString();
    share.content_html = article->description().toStdString();
    share.image = article->remoteFaviconUrl().toString().toStdString();
    share.author_name = article->author().toStdString();
    share.author_url = article->authorUrl().toString().toStdString();
    share.date_published = article->publicationDate().toSecsSinceEpoch();
    share.attachments = toAttachments(article->medias());

    QNetworkRequest request(m_sync.endpoint(Protocol::share_path));

    request.setRawHeader(Protocol::token_header, m_sync.authToken());
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    request.setTransferTimeout(30000);

    QNetworkReply *reply = m_network.post(request, QByteArray::fromStdString(share.to_json()));

    m_inProgress = true;
    Q_EMIT inProgressChanged();
    connect(reply, &QNetworkReply::finished, this, [this, reply, article = QPointer<FeedArticle>(article)]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

        reply->deleteLater();
        m_inProgress = false;
        Q_EMIT inProgressChanged();
        if (status == 200) {
            m_sync.syncNow(); // the article shows up in the space
            Q_EMIT shared(article);
        } else {
            Q_EMIT failedToShare(article);
        }
    });
}
