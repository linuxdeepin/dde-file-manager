// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "emblemeventsequence.h"

#include <dfm-framework/event/event.h>

#include <QUrl>

#include <atomic>

Q_DECLARE_METATYPE(QList<QIcon> *)

DPF_USE_NAMESPACE
DPEMBLEM_USE_NAMESPACE

namespace {
// Both hooks are called for every visible item on every repaint. Resolving the
// event type from (space, topic) strings splits, lowercases and concatenates
// strings and takes a lock each time, so cache the id once it is registered.
// An invalid id is not cached, in case the lookup runs before registration.
EventType cachedHookType(std::atomic<EventType> &cache, const QString &topic)
{
    EventType type = cache.load(std::memory_order_relaxed);
    if (Q_UNLIKELY(type == EventTypeScope::kInValid)) {
        type = EventConverter::convert(QStringLiteral(DPF_MACRO_TO_STR(DPEMBLEM_NAMESPACE)), topic);
        if (type != EventTypeScope::kInValid)
            cache.store(type, std::memory_order_relaxed);
    }
    return type;
}
}   // namespace

EmblemEventSequence *EmblemEventSequence::instance()
{
    static EmblemEventSequence ins;
    return &ins;
}
/*!
 * \brief EmblemEventSequence::doFetchExtendEmblems
 * \param url
 * \param emblems empty list, put extend emblems in this list
 * \return true: Except for system emblems, other emblems will not be added
 *
 * Extend emblem base on system emblem.
 *
 */
bool EmblemEventSequence::doFetchExtendEmblems(const QUrl &url, QList<QIcon> *emblems)
{
    static std::atomic<EventType> type { EventTypeScope::kInValid };
    return dpfHookSequence->run(cachedHookType(type, QStringLiteral("hook_ExtendEmblems_Fetch")), url, emblems);
}

/*!
 * \brief EmblemEventSequence::doFetchCustomEmblems
 * \param url
 * \param emblems all emblems, include system emblems, extend emblems and gio emblems
 * \return
 */
bool EmblemEventSequence::doFetchCustomEmblems(const QUrl &url, QList<QIcon> *emblems)
{
    static std::atomic<EventType> type { EventTypeScope::kInValid };
    return dpfHookSequence->run(cachedHookType(type, QStringLiteral("hook_CustomEmblems_Fetch")), url, emblems);
}

EmblemEventSequence::EmblemEventSequence(QObject *parent)
    : QObject(parent)
{
}
