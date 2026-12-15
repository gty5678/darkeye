#pragma once

#include <QStringList>

namespace darkeye {
struct CoverSourceDraft {
    QStringList urls, saved, pending;
    QString priority;

    bool edited() const { return urls != saved; }
    bool dirty() const { return edited() || !pending.isEmpty(); }

    void discardPending()
    {
        pending.clear();
        priority.clear();
    }

    void load(const QStringList &values)
    {
        urls = saved = values;
        discardPending();
    }

    void stage(const QStringList &values, const QString &first)
    {
        pending.append(values);
        pending.removeDuplicates();
        if (!first.isEmpty()) priority = first;
    }

    // A background append must not restore a URL removed in the open dialog.
    void mergeCommitted(const QStringList &values, const QString &first)
    {
        for (const auto &url : values) {
            if (saved.contains(url)) continue;
            saved.append(url);
            if (!urls.contains(url)) urls.append(url);
        }
        if (first.isEmpty()) return;
        saved.removeAll(first);
        saved.prepend(first);
        if (urls.removeAll(first)) urls.prepend(first);
    }
};
} // namespace darkeye
