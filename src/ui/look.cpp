#include "ui/look.h"

#include <QCoreApplication>

using namespace Qt::StringLiterals;

namespace radiobox::ui {

namespace {

QString s_current = u"robin"_s;

tk::ui::Brand brandOf(const Accent& accent)
{
    tk::ui::Brand brand;
    brand.brand = QColor::fromRgb(accent.colour);
    brand.brandOnDark = QColor::fromRgb(accent.onDark);
    // Errors stay red in every colour, Robin's orange and Pink included: the mocks draw them so.
    brand.redBrand = false;
    return brand;
}

} // namespace

const QList<Accent>& accents()
{
    // Robin, the robin's breast, is the app's own; each has a lighter form on dark grounds.
    static const QList<Accent> list{
        {u"robin"_s, QT_TRANSLATE_NOOP("radiobox::ui", "Robin"), 0xE8502A, 0xFF7A52},
        {u"amber"_s, QT_TRANSLATE_NOOP("radiobox::ui", "Amber"), 0xB87A00, 0xF5C211},
        {u"green"_s, QT_TRANSLATE_NOOP("radiobox::ui", "Green"), 0x2A8C4E, 0x57E389},
        {u"teal"_s, QT_TRANSLATE_NOOP("radiobox::ui", "Teal"), 0x13807C, 0x4FD1C5},
        {u"blue"_s, QT_TRANSLATE_NOOP("radiobox::ui", "Blue"), 0x1C71D8, 0x62A0EA},
        {u"purple"_s, QT_TRANSLATE_NOOP("radiobox::ui", "Purple"), 0x8045C4, 0xC08CF0},
        {u"pink"_s, QT_TRANSLATE_NOOP("radiobox::ui", "Pink"), 0xC0336F, 0xF37FB4},
        {u"slate"_s, QT_TRANSLATE_NOOP("radiobox::ui", "Slate"), 0x566479, 0x9AA8C0},
    };
    return list;
}

int accentIndex(const QString& key)
{
    const QList<Accent>& list = accents();
    for (qsizetype i = 0; i < list.size(); ++i) {
        if (list.at(i).key == key) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

QColor swatchColour(const Accent& accent, bool dark)
{
    return QColor::fromRgb(dark ? accent.onDark : accent.colour);
}

QString accentName(const Accent& accent)
{
    return QCoreApplication::translate("radiobox::ui", accent.name);
}

tk::ui::Config lookConfig(const QString& accent)
{
    const Accent& chosen = accents().at(accentIndex(accent));
    s_current = chosen.key;
    tk::ui::Config config;
    config.brand = brandOf(chosen);
    config.mood = tk::ui::Mood::Stage;
    config.appName = u"Radiobox"_s;
    return config;
}

void setAccent(const QString& key)
{
    const Accent& chosen = accents().at(accentIndex(key));
    if (chosen.key == s_current) {
        return;
    }
    s_current = chosen.key;
    // The app's other choices (where the theme is stored) stay as they are.
    tk::ui::Config config = tk::ui::config();
    config.brand = brandOf(chosen);
    tk::ui::setConfig(config);
}

QString currentAccent()
{
    return s_current;
}

} // namespace radiobox::ui
