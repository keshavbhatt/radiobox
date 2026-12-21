#pragma once

#include <QImage>
#include <QPointer>
#include <QVariantAnimation>
#include <QWidget>

namespace radiobox::ui {

namespace player {
class NowBackdrop;
} // namespace player

/// The window's main side, right of the rail: the page colour with the wash at its top, behind
/// the top bar and the page; while Now playing is open, its backdrop instead.
class Ground : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Ground)

public:
    explicit Ground(QWidget* parent = nullptr);
    ~Ground() override;

    /// Painted in place of the page colour while it is shown.
    void setBackdrop(player::NowBackdrop* backdrop);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QPointer<player::NowBackdrop> m_backdrop;
    /// The backdrop painted last, and the one a new one fades in over.
    QImage m_last;
    QImage m_before;
    QVariantAnimation m_fade;
};

} // namespace radiobox::ui
