#include "core/db/search_text.h"

#include <algorithm>
#include <cstdlib>
#include <numeric>
#include <vector>

using namespace Qt::StringLiterals;

namespace radiobird::core::db::text {

namespace {

bool isWordChar(QChar c)
{
    return c.isLetterOrNumber() || c.category() == QChar::Mark_NonSpacing ||
           c.category() == QChar::Mark_SpacingCombining;
}

// Appends the folded form of one character: decomposed to the end, marks dropped, case folded.
void appendFolded(char32_t c, QString& out)
{
    const QString decomposed = QChar::decomposition(c);
    if (!decomposed.isEmpty()) {
        const auto ucs4 = decomposed.toUcs4();
        for (const char32_t part : ucs4) {
            appendFolded(part, out);
        }
        return;
    }
    const auto category = QChar::category(c);
    if (category == QChar::Mark_NonSpacing || category == QChar::Mark_SpacingCombining ||
        category == QChar::Mark_Enclosing) {
        return;
    }
    const char32_t folded = QChar::toCaseFolded(c);
    if (QChar::requiresSurrogates(folded)) {
        out.append(QChar(QChar::highSurrogate(folded)));
        out.append(QChar(QChar::lowSurrogate(folded)));
    } else {
        out.append(QChar(static_cast<char16_t>(folded)));
    }
}

// The folded text with, for each folded position, the position in the source it came from.
struct Folded
{
    QString text;
    std::vector<qsizetype> source;
};

Folded foldWithMap(QStringView text)
{
    Folded result;
    result.text.reserve(text.size());
    result.source.reserve(static_cast<std::size_t>(text.size()));
    for (qsizetype i = 0; i < text.size(); ++i) {
        char32_t c = text[i].unicode();
        const qsizetype start = i;
        if (text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate()) {
            c = QChar::surrogateToUcs4(text[i], text[i + 1]);
            ++i;
        }
        const qsizetype before = result.text.size();
        appendFolded(c, result.text);
        for (qsizetype k = before; k < result.text.size(); ++k) {
            result.source.push_back(start);
        }
    }
    return result;
}

} // namespace

QString fold(QStringView text)
{
    bool plain = true;
    for (const QChar c : text) {
        if (c.unicode() >= 0x80 || (c >= u'A' && c <= u'Z')) {
            plain = false;
            break;
        }
    }
    if (plain) {
        return text.toString();
    }
    return foldWithMap(text).text;
}

QStringList words(QStringView text)
{
    const QString folded = fold(text);
    QStringList result;
    qsizetype start = -1;
    for (qsizetype i = 0; i <= folded.size(); ++i) {
        const bool word = i < folded.size() && isWordChar(folded[i]);
        if (word && start < 0) {
            start = i;
        } else if (!word && start >= 0) {
            result.append(folded.mid(start, i - start));
            start = -1;
        }
    }
    return result;
}

QString key(QStringView text)
{
    return words(text).join(u' ');
}

QList<Range> matches(QStringView text, QStringView query)
{
    const QStringList wanted = words(query);
    if (wanted.isEmpty() || text.isEmpty()) {
        return {};
    }
    const Folded folded = foldWithMap(text);
    const QString& f = folded.text;
    QList<Range> found;
    for (qsizetype i = 0; i < f.size(); ++i) {
        const bool wordStart = isWordChar(f[i]) && (i == 0 || !isWordChar(f[i - 1]));
        if (!wordStart) {
            continue;
        }
        qsizetype best = 0;
        for (const QString& w : wanted) {
            if (QStringView(f).mid(i).startsWith(w)) {
                best = std::max(best, w.size());
            }
        }
        if (best == 0) {
            continue;
        }
        const qsizetype from = folded.source[static_cast<std::size_t>(i)];
        const qsizetype lastFolded = i + best - 1;
        qsizetype to = folded.source[static_cast<std::size_t>(lastFolded)] + 1;
        // Take in the rest of a character whose folded form was only partly matched, and the
        // combining marks that follow it.
        while (to < text.size() &&
               (text[to].isLowSurrogate() || text[to].category() == QChar::Mark_NonSpacing)) {
            ++to;
        }
        if (!found.isEmpty() && found.last().start + found.last().length >= from) {
            found.last().length = std::max(found.last().length, to - found.last().start);
        } else {
            found.append(Range{.start = from, .length = to - from});
        }
    }
    return found;
}

int editDistance(QStringView a, QStringView b, int limit)
{
    const qsizetype n = a.size();
    const qsizetype m = b.size();
    if (std::abs(n - m) > limit) {
        return limit + 1;
    }
    // Three rows: a swap of neighbours looks two rows back (optimal string alignment).
    std::vector<int> before(static_cast<std::size_t>(m) + 1);
    std::vector<int> previous(static_cast<std::size_t>(m) + 1);
    std::vector<int> current(static_cast<std::size_t>(m) + 1);
    std::iota(previous.begin(), previous.end(), 0);
    for (qsizetype i = 1; i <= n; ++i) {
        current[0] = static_cast<int>(i);
        int rowBest = current[0];
        for (qsizetype j = 1; j <= m; ++j) {
            const auto uj = static_cast<std::size_t>(j);
            const int cost = a[i - 1] == b[j - 1] ? 0 : 1;
            current[uj] = std::min({previous[uj] + 1, current[uj - 1] + 1, previous[uj - 1] + cost});
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                current[uj] = std::min(current[uj], before[uj - 2] + 1);
            }
            rowBest = std::min(rowBest, current[uj]);
        }
        // A swap can still bring the next row one lower than this row's best: allow for it.
        if (rowBest > limit + 1) {
            return limit + 1;
        }
        std::swap(before, previous);
        std::swap(previous, current);
    }
    const int distance = previous[static_cast<std::size_t>(m)];
    return distance > limit ? limit + 1 : distance;
}

QStringList gluedParts(const QString& word)
{
    QStringList parts;
    qsizetype start = 0;
    for (qsizetype i = 1; i < word.size(); ++i) {
        if (word[i].isDigit() != word[i - 1].isDigit()) {
            parts << word.mid(start, i - start);
            start = i;
        }
    }
    parts << word.mid(start);
    return parts;
}

} // namespace radiobird::core::db::text
