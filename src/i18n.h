#pragma once

#include <QString>
#include <atomic>

namespace i18n
{
// Media probing and preview errors can also request text from worker threads.
inline std::atomic_bool english{false};
inline bool isEnglish()
{
    return english.load(std::memory_order_relaxed);
}
inline void setEnglish(bool enabled)
{
    english.store(enabled, std::memory_order_relaxed);
}

inline QString text(const char *zh, const char *en)
{
    return QString::fromUtf8(isEnglish() ? en : zh);
}
} // namespace i18n
