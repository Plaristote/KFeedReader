#ifndef POINTERQUEUE_H
#define POINTERQUEUE_H

#include <QPointer>
#include <vector>

template<typename QOBJECT>
class QPointerQueue : private std::vector<QPointer<QOBJECT> *>
{
    typedef std::vector<QPointer<QOBJECT> *> Super;

public:
    typedef typename Super::value_type value_type;

    ~QPointerQueue()
    {
        for (value_type value : *this)
            delete value;
    }

    void push_back(QOBJECT *object)
    {
        Super::push_back(new QPointer<QOBJECT>(object));
    }

    void push_front(QOBJECT *object)
    {
        Super::insert(new QPointer<QOBJECT>(object));
    }

    std::size_t size() const
    {
        return Super::size();
    }

    QOBJECT *operator[](std::size_t i) const
    {
        return Super::operator[](i)->get();
    }

    QPointerQueue &operator<<(QOBJECT *object)
    {
        QPointerQueue::push_back(object);
        return *this;
    }

    QOBJECT *takeFirst()
    {
        auto it = Super::begin();

        if (it != Super::end()) {
            QPointer<QOBJECT> pointer = **it;

            delete *it;
            Super::erase(it);
            return pointer.get();
        }
        return nullptr;
    }

    QOBJECT *takeLast()
    {
        auto it = Super::rbegin();

        if (it != Super::rend()) {
            QPointer<QOBJECT> pointer = **it;

            delete *it;
            Super::erase(std::next(it).base());
            return pointer.get();
        }
        return nullptr;
    }
};

#endif
