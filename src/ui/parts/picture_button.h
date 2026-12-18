#pragma once

#include <QAbstractButton>

namespace radiobird::ui {

/// A small round button that sits on a picture: a dark disc with a white glyph, the same in light
/// and dark. Its tooltip names it, as on every icon-only button.
class PictureButton : public QAbstractButton
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PictureButton)

public:
    /// `side` in px at the base text size.
    PictureButton(const QString& glyph, const QString& tooltip, int side, QWidget* parent = nullptr);
    ~PictureButton() override;

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override;
    bool event(QEvent* event) override;

private:
    QString m_glyph;
    int m_side;
};

} // namespace radiobird::ui
