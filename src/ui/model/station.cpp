#include "ui/model/station.h"

#include <QStringList>

using namespace Qt::StringLiterals;

namespace radiobird::ui::model {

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

} // namespace radiobird::ui::model
