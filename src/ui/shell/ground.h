#pragma once

#include <QWidget>

namespace radiobird::ui {

/// The window's main side, right of the rail: the page colour with the wash at its top, behind
/// the top bar and the page.
class Ground : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Ground)

public:
    explicit Ground(QWidget* parent = nullptr);
    ~Ground() override;

protected:
    void paintEvent(QPaintEvent* event) override;
};

} // namespace radiobird::ui
