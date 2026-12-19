#pragma once

#include <QComboBox>

namespace radiobird::ui {

/// A drop-down list as wide as the choice it shows, as the filters of the results draw it. With
/// `asMenu` its list opens as a menu under it, their right edges in line (the order of the
/// results), with the current choice ticked.
class ChoiceBox : public QComboBox
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(ChoiceBox)

public:
    explicit ChoiceBox(QWidget* parent = nullptr, bool asMenu = false);
    ~ChoiceBox() override;

    /// The choices: `names` shown, `keys` handed back by currentKey(); the first is "any".
    void setChoices(const QStringList& names, const QStringList& keys);
    [[nodiscard]] QString currentKey() const;
    /// Chooses the choice with `key`, the first when none has it; no signal.
    void setCurrentKey(const QString& key);
    /// The menu while it is open (asMenu), else null.
    [[nodiscard]] QMenu* openMenu() const { return m_menu; }

    void showPopup() override;
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

Q_SIGNALS:
    /// The user chose another choice.
    void chosen();

private:
    bool m_asMenu;
    QMenu* m_menu = nullptr;
};

} // namespace radiobird::ui
