#pragma once

#include <QWidget>

class QAbstractButton;

namespace radiobox::ui {

/// Settings, Appearance: the accent colours as round swatches in a row, the chosen one ringed and
/// ticked. Each names its colour in a tooltip and to a screen reader; the arrow keys move between
/// them and choose, as among radio buttons.
class AccentSwatches : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(AccentSwatches)

public:
    explicit AccentSwatches(QWidget* parent = nullptr);
    ~AccentSwatches() override;

    [[nodiscard]] QList<QAbstractButton*> swatches() const { return m_swatches; }
    /// Shows `key` as chosen, without telling.
    void setCurrent(const QString& key);

Q_SIGNALS:
    /// A swatch was chosen: the accent's key ("blue").
    void chosen(const QString& key);

private:
    QList<QAbstractButton*> m_swatches;
};

} // namespace radiobox::ui
