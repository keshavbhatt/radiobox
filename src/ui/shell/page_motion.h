#pragma once

#include <QPixmap>
#include <QWidget>

class QVariantAnimation;

namespace radiobox::ui {

/// The movement when the page changes (owner, 2026-12-20: "add navigation animations, like
/// player expand, minimize"). Drawn over the pages for a moment from a picture of the page that
/// went, while the page that came is already there to use: it takes no click and changes
/// nothing, and goes when it is done or when the desktop has animations turned off.
///
/// - Fade: another place. The page that went fades out over the one that came.
/// - Rise: Now playing opens. It rises from the playing bar over the page that was.
/// - Sink: Now playing closes. It sinks back to the bar, uncovering the page under it.
class PageMotion : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PageMotion)

public:
    enum class Kind : quint8 { Fade, Rise, Sink };

    /// Length of each, in ms, before the desktop's setting.
    static constexpr int kFadeMs = 160;
    static constexpr int kRiseMs = 280;
    static constexpr int kSinkMs = 220;

    /// Whether a movement would be drawn now; when not, no picture need be taken.
    [[nodiscard]] static bool wanted(Kind kind);
    /// A picture of the pages as they look, with the window's ground behind them.
    [[nodiscard]] static QPixmap picture(QWidget* pages);
    /// Plays over `pages`: `before` is picture() taken before the page changed.
    static void play(QWidget* pages, const QPixmap& before, Kind kind);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    PageMotion(QWidget* pages, QPixmap before, QPixmap after, Kind kind);

    QPixmap m_before;
    QPixmap m_after;
    Kind m_kind;
    qreal m_done = 0;
    QVariantAnimation* m_run;
};

} // namespace radiobox::ui
