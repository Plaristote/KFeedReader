#ifndef MEDIALISTUPDATER_H
#define MEDIALISTUPDATER_H

#include "feedarticle.h"
#include <functional>

template<typename MEDIA_TYPE, typename PARAM_TYPE>
class MediaListUpdater
{
    typedef std::function<void(MEDIA_TYPE &, const PARAM_TYPE &)> Callback;
    FeedArticle &article;
    QList<QObject *> &list;
    int index = 0;
    int initialSize;
    bool listChanged = false;
    Callback callback;

public:
    MediaListUpdater(FeedArticle &article, QList<QObject *> &medias, Callback callback)
        : article(article)
        , list(medias)
        , initialSize(medias.size())
        , callback(callback)
    {
    }

    ~MediaListUpdater()
    {
        // drop the attachments which are no longer part of the article
        while (list.size() > index) {
            list.takeLast()->deleteLater();
            listChanged = true;
        }
        if (listChanged) {
            Q_EMIT article.mediasChanged();
        }
    }

    void append(const PARAM_TYPE &element)
    {
        callback(*next<MEDIA_TYPE>(), element);
    }

    // The attachment for the next position, for the caller to fill in
    template<typename TYPE>
    TYPE *next()
    {
        TYPE *media;

        if (index < initialSize) {
            media = qobject_cast<TYPE *>(list.at(index));
            if (!media) { // the attachment was of another kind
                media = new TYPE(&article);
                list.at(index)->deleteLater();
                list.replace(index, media);
                listChanged = true;
            }
        } else {
            media = new TYPE(&article);
            list << media;
            listChanged = true;
        }
        ++index;
        return media;
    }
};

template<typename MEDIA_TYPE>
class XmlMediaListUpdater : public MediaListUpdater<MEDIA_TYPE, QDomElement>
{
public:
    XmlMediaListUpdater(FeedArticle &article, QList<QObject *> &medias)
        : MediaListUpdater<MEDIA_TYPE, QDomElement>(article, medias, std::bind(&MEDIA_TYPE::loadFromXml, std::placeholders::_1, std::placeholders::_2))
    {
    }
};

#endif
