#include "services/catalogue/logo_fallback.h"

#include "core/db/search_text.h"

#include <QStringList>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace radiobird::services::catalogue {

namespace {

constexpr std::array<QStringView, 3> kCommonWords{u"radio", u"fm", u"del"};
constexpr quint32 kFnvOffset = 2166136261U;
constexpr quint32 kFnvPrime = 16777619U;
constexpr quint32 kHues = 360;

} // namespace

LogoFallback logoFallback(QStringView name)
{
    LogoFallback result;
    const QString key = core::db::text::key(name);
    quint32 hash = kFnvOffset;
    for (const QChar c : key) {
        hash = (hash ^ c.unicode()) * kFnvPrime;
    }
    result.hue = static_cast<int>(hash % kHues);

    // Initials come from the name as written, so they keep its letters (accents included).
    QStringList words;
    QStringList common;
    for (const QStringView word : name.tokenize(u' ', Qt::SkipEmptyParts)) {
        QString letters;
        for (const QChar c : word) {
            if (c.isLetterOrNumber()) {
                letters.append(c);
            }
        }
        const QString folded = core::db::text::fold(letters);
        if (letters.isEmpty()) {
            continue;
        }
        const bool isCommon =
            std::find(kCommonWords.begin(), kCommonWords.end(), folded) != kCommonWords.end();
        (isCommon ? common : words).append(letters);
    }
    if (words.isEmpty()) {
        words = common; // "Radio FM" is "RF"
    }
    for (qsizetype i = 0; i < words.size() && i < 2; ++i) {
        const QString& w = words[i];
        const qsizetype length = w.front().isHighSurrogate() && w.size() > 1 ? 2 : 1;
        result.initials += w.left(length).toUpper();
    }
    return result;
}

} // namespace radiobird::services::catalogue
