#pragma once

#include "tk/ui/style.h"
#include "tk/ui/text.h"

#include <QFont>
#include <QLocale>
#include <QTime>

namespace radiobox::ui {

/// Line heights of the mocks, as a share of the font's size.
namespace leading {
inline constexpr qreal kBody = 1.45;
inline constexpr qreal kHeading = 1.3;
inline constexpr qreal kTitle = 1.2;
/// Two stacked lines in the playing bar and the small player.
inline constexpr qreal kBar = 1.3;
} // namespace leading

/// The locale whose clock times follow: the system's, unless one was set. Tests set one, since
/// Windows takes its clock from its own settings and not from LANG.
[[nodiscard]] QLocale clockLocale();
void setClockLocale(const QLocale& locale);

/// A time of day as the desktop writes it: the system's time format (LC_TIME, which the desktop's
/// clock follows too: "9:05 pm" or "21:05"), with the window's English words for am and pm.
[[nodiscard]] QString timeOfDay(const QTime& time);
/// The same in the time format of `formatOf`, for tests.
[[nodiscard]] QString timeOfDay(const QTime& time, const QLocale& formatOf);
/// Whether the desktop's clock counts 12 hours with am and pm (its time format has them).
[[nodiscard]] bool clockIn12Hours();
/// The same for the time format of `formatOf`, for tests.
[[nodiscard]] bool clockIn12Hours(const QLocale& formatOf);

/// The height of one line of `font` at `ratio` of its size: what the mocks give a line of text.
[[nodiscard]] int lineBox(const QFont& font, qreal ratio = leading::kBody);
/// The pixel size of `font`, not rounded.
[[nodiscard]] qreal pixelSize(const QFont& font);
/// Whether `text` holds a letter of a right-to-left script (Arabic, Hebrew and the like).
[[nodiscard]] bool hasRightToLeft(QStringView text);
/// `text` set apart from the words around it, in the direction of its own first letter: an
/// Arabic name in the English window reads from the right, its cut mark at its end on the left,
/// a "88" after a Hebrew name stays where it belongs, and an English name in a right-to-left
/// window keeps its cut mark at its right.
[[nodiscard]] QString isolated(const QString& text);
/// `text` cut with "..." to `width` px in `font`, and isolated: for a menu's heading or item,
/// which would otherwise grow as wide as a long name.
[[nodiscard]] QString cut(const QString& text, const QFont& font, int width);

/// One line of text in a role and tone, as tall as the mocks' line, cut at the end with the whole
/// text in a tooltip when it does not fit.
class Line : public tk::ui::ElidedLabel
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Line)

public:
    Line(const QString& text, tk::ui::Role role, tk::ui::Tone tone, qreal ratio = leading::kBody,
         QWidget* parent = nullptr);
    ~Line() override;

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

protected:
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    qreal m_ratio;
};

} // namespace radiobox::ui
