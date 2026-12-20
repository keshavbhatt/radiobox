#include "ui/model/station.h"

#include <algorithm>

#include <QStringList>

using namespace Qt::StringLiterals;

namespace radiobox::ui::model {

namespace {

QString joined(const QStringList& parts, const QString& with)
{
    QStringList known;
    for (const QString& part : parts) {
        if (!part.isEmpty()) {
            known << part;
        }
    }
    return known.join(with);
}

} // namespace

QString Station::placeAndStyle() const
{
    return joined({country, styles}, u" \u00b7 "_s);
}

QString Station::format() const
{
    return joined({codec, bitrate > 0 ? QString::number(bitrate) + u" kbps"_s : QString()}, u" \u00b7 "_s);
}

QString Song::line() const
{
    return joined({artist, title}, u" - "_s);
}

qsizetype favouriteStep(const Stations& favourites, const QString& playingId, int by)
{
    const qsizetype size = favourites.size();
    if (size == 0) {
        return -1;
    }
    const auto at = std::find_if(favourites.cbegin(), favourites.cend(),
                                 [&playingId](const Station& s) { return s.id == playingId; });
    const qsizetype from = at == favourites.cend() ? (by > 0 ? size - 1 : 0) : at - favourites.cbegin();
    return ((from + by) % size + size) % size;
}

QString favouriteStepName(const Stations& favourites, const QString& playingId, int by)
{
    const qsizetype at = favouriteStep(favourites, playingId, by);
    return at < 0 || favourites.at(at).id == playingId ? QString() : favourites.at(at).name;
}

} // namespace radiobox::ui::model
