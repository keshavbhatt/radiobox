#pragma once

#include "tk/ui/style.h"
#include "tk/ui/text.h"

#include <QFont>

namespace radiobird::ui {

/// Line heights of the mocks, as a share of the font's size.
namespace leading {
inline constexpr qreal kBody = 1.45;
inline constexpr qreal kHeading = 1.3;
inline constexpr qreal kTitle = 1.2;
/// Two stacked lines in the playing bar and the small player.
inline constexpr qreal kBar = 1.3;
} // namespace leading

/// The height of one line of `font` at `ratio` of its size: what the mocks give a line of text.
[[nodiscard]] int lineBox(const QFont& font, qreal ratio = leading::kBody);
/// The pixel size of `font`, not rounded.
[[nodiscard]] qreal pixelSize(const QFont& font);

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

private:
    qreal m_ratio;
};

} // namespace radiobird::ui
