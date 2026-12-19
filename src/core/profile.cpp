#include "core/profile.h"

#include <QRegularExpression>

using namespace Qt::StringLiterals;

namespace radiobox::core {

bool isValidProfileName(const QString& name)
{
    static const QRegularExpression kName(u"^[A-Za-z0-9][A-Za-z0-9_-]{0,63}$"_s);
    return kName.match(name).hasMatch();
}

QString applicationNameFor(const QString& base, const QString& profile)
{
    return profile.isEmpty() ? base : base + u'-' + profile;
}

} // namespace radiobox::core
