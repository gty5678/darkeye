#pragma once

#include <QNetworkReply>
#include <QPointer>
#include <QTimer>

namespace darkeye {

struct PendingReply
{
    QPointer<QNetworkReply> reply;
    QPointer<QTimer> timer;
    QByteArray response;
    bool tooLarge = false;
    bool timedOut = false;
    bool cancelled = false;

    void readAvailable(qsizetype limit)
    {
        if (reply) {
            response += reply->readAll();
            tooLarge = tooLarge || response.size() > limit;
        }
    }

    void cancel()
    {
        cancelled = true;
        if (reply)
            reply->abort();
    }
};

// Look up by ID on every signal. abort() can synchronously finish and remove a request.
template<class Requests, class Finished>
void watchReply(QObject *context, Requests &requests, quint64 id, QNetworkReply *reply,
                qsizetype limit, int timeout, Finished finished)
{
    auto *timer = new QTimer(reply);
    timer->setSingleShot(true);
    requests[id].reply = reply;
    requests[id].timer = timer;
    QObject::connect(reply, &QIODevice::readyRead, context, [&requests, id, limit] {
        auto it = requests.find(id);
        if (it == requests.end())
            return;
        it->readAvailable(limit);
        if (it->tooLarge && it->reply)
            it->reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, context, finished);
    QObject::connect(timer, &QTimer::timeout, context, [&requests, id] {
        auto it = requests.find(id);
        if (it == requests.end())
            return;
        it->timedOut = true;
        if (it->reply)
            it->reply->abort();
    });
    timer->start(timeout);
}

} // namespace darkeye
