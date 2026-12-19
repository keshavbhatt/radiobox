#pragma once

#include <QList>
#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;

namespace tk::ui {
class Switch;
} // namespace tk::ui

namespace radiobird::ui::model {
class PlayerTools;
} // namespace radiobird::ui::model

namespace radiobird::ui::player {

class BandSlider;

/// The equalizer, over the playing bar: ready-made sounds, the switch, ten bands, and the switch
/// that makes every station equally loud. Every change acts at once; Close, Esc or a click
/// beside it closes it.
class EqualizerPanel : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(EqualizerPanel)

public:
    explicit EqualizerPanel(model::PlayerTools& tools, QWidget* parent = nullptr);
    ~EqualizerPanel() override;

    /// Opens over the window's foot, its right edge `right` px in from the window's.
    void popUp(QWidget* window, int right);

    [[nodiscard]] QComboBox* presets() const { return m_presets; }
    [[nodiscard]] tk::ui::Switch* onSwitch() const { return m_on; }
    [[nodiscard]] tk::ui::Switch* loudnessSwitch() const { return m_loudness; }
    [[nodiscard]] BandSlider* band(int index) const { return m_bands.value(index); }
    [[nodiscard]] QPushButton* resetButton() const { return m_reset; }
    [[nodiscard]] QPushButton* closeButton() const { return m_close; }

Q_SIGNALS:
    void closed();

protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void refresh();
    void fitMargins();

    model::PlayerTools& m_tools;
    QComboBox* m_presets;
    tk::ui::Switch* m_on;
    tk::ui::Switch* m_loudness;
    QList<BandSlider*> m_bands;
    QList<QLabel*> m_gains;
    QPushButton* m_reset;
    QPushButton* m_close;
};

} // namespace radiobird::ui::player
