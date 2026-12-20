#pragma once

#include "tk/ui/style.h"

#include <QColor>
#include <QList>
#include <QRgb>
#include <QString>

namespace radiobox::ui {

/// An accent colour Settings, Appearance offers: Robin, the app's own, first.
struct Accent
{
    /// Stored in the settings file: "robin", "blue".
    QString key;
    /// Its name as shown, untranslated (QT_TRANSLATE_NOOP in the "radiobox::ui" context).
    const char* name;
    QRgb colour;
    /// The lighter form on dark grounds.
    QRgb onDark;
};

/// The eight accent colours, Robin first.
[[nodiscard]] const QList<Accent>& accents();
/// Where `key` is among accents(); 0 (Robin) for one it does not know.
[[nodiscard]] int accentIndex(const QString& key);
/// The accent as a swatch shows it: its lighter form in the dark theme.
[[nodiscard]] QColor swatchColour(const Accent& accent, bool dark);
/// The accent's name in the listener's language.
[[nodiscard]] QString accentName(const Accent& accent);

/// Radiobox's look on ktechpit-style: the Stage mood, the accent colour (the robin's orange
/// unless another is chosen), errors kept red. The app adds where the theme is stored.
[[nodiscard]] tk::ui::Config lookConfig(const QString& accent = {});
/// Recolours the app at once, in every open window. Stores nothing.
void setAccent(const QString& key);
/// The key of the accent in use.
[[nodiscard]] QString currentAccent();

} // namespace radiobox::ui
