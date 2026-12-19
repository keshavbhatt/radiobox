#pragma once

#include <QList>
#include <QString>

namespace radiobox::ui::model {

/// The orders search results come in.
enum class Sort
{
    Popular,
    Votes,
    Name,
    /// Played most lately, as Home's Trending worldwide.
    Trending,
};

/// A way into the station list, as the filters of the results offer it.
enum class ChoiceKind
{
    Country,
    Language,
    Style,
    Format,
};

/// One choice of a filter, with how many stations it holds.
struct Choice
{
    /// What a SearchQuery takes: a country's two-letter code, a language, a style or a format.
    QString key;
    /// As shown: "India", "Hindi", "Jazz", "AAC".
    QString label;
    int count = 0;
};

/// What the results show: the typed words and the filters. Empty parts mean any.
struct SearchQuery
{
    QString text;
    QString country; ///< a Choice key of ChoiceKind::Country
    QString language;
    QString style;
    QString format;
    /// kbps; 0 for any quality.
    int minBitrate = 0;
    Sort sort = Sort::Popular;

    [[nodiscard]] bool isEmpty() const
    {
        return text.trimmed().isEmpty() && country.isEmpty() && language.isEmpty() && style.isEmpty() &&
               format.isEmpty() && minBitrate == 0;
    }
    friend bool operator==(const SearchQuery&, const SearchQuery&) = default;
};

} // namespace radiobox::ui::model
