#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QStringView>

/// Text as search compares it: case and accents do not count, and words are runs of letters and
/// digits, the same rule as SQLite's unicode61 tokenizer with remove_diacritics 2.
namespace radiobird::core::db::text {

/// Lower case, accents taken off, compatibility forms folded ("Café" -> "cafe", "ﬁ" -> "fi").
[[nodiscard]] QString fold(QStringView text);

/// The folded words of a text, in order.
[[nodiscard]] QStringList words(QStringView text);

/// The folded words joined by one space: a key two spellings of one name share
/// ("Radio-Paradise " and "radio paradise" give "radio paradise").
[[nodiscard]] QString key(QStringView text);

/// A part of a text, in the text's own positions.
struct Range
{
    qsizetype start = 0;
    qsizetype length = 0;
    friend bool operator==(const Range&, const Range&) = default;
};

/// Where the words of a query match in a text as search matches them: at the start of a word,
/// ignoring case and accents. Ranges are in the original text, sorted, never overlapping. For
/// colouring the typed word in results.
[[nodiscard]] QList<Range> matches(QStringView text, QStringView query);

/// The number of single-character edits from a to b, two neighbours swapped counting as one
/// ("radoi" is one from "radio"), or limit + 1 when it is more than limit.
[[nodiscard]] int editDistance(QStringView a, QStringView b, int limit);

/// A word where letters and digits meet split there: "radio1" -> "radio", "1"; "4u" -> "4", "u".
/// A word that does not mix them comes back alone.
[[nodiscard]] QStringList gluedParts(const QString& word);

} // namespace radiobird::core::db::text
