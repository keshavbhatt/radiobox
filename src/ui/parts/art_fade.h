#pragma once

#include <QObject>
#include <QPixmap>
#include <QVariantAnimation>

class QPainter;
class QWidget;

namespace radiobox::ui {

/// Fades a picture into the next one in place: the cover that is found over the station's
/// picture, the next station's picture over the last. Nothing jumps from one to the other.
class ArtFade : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(ArtFade)

public:
    /// The time a picture takes to fade in, before the style's own pace (none with no movement).
    static constexpr int kFadeMs = 250;

    explicit ArtFade(QWidget* host);
    ~ArtFade() override;

    /// Keeps what `host` shows now, to fade from, just before what it shows changes. Nothing is
    /// kept for a part that is not on the screen, or while the style asks for no movement.
    void from();
    /// For the host's paintEvent: paints what it showed before, while the fade runs, and gives the
    /// opacity to paint what it shows now with.
    [[nodiscard]] qreal paintBefore(QPainter* painter) const;
    [[nodiscard]] bool isRunning() const;

private:
    QWidget* m_host;
    QPixmap m_before;
    QVariantAnimation m_fade;
};

} // namespace radiobox::ui
