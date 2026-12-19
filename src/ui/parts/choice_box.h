#pragma once

#include <QComboBox>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPointer>

namespace radiobird::ui {

/// A drop-down list as wide as the choice it shows, as the filters of the results draw it. Its
/// list opens as a menu under it, their left edges in line, no wider than a menu, inside the
/// window, and above it when there is more room there; a long list has a field on top that
/// narrows it as one types. With `asMenu` its choices are a menu under it, their right edges in
/// line (the order of the results), with the current choice ticked.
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
    /// What the field over a long list says it narrows ("Find a style").
    void setFindText(const QString& text);
    /// The menu while it is open, else null.
    [[nodiscard]] QMenu* openMenu() const { return m_menu; }
    /// The list in the open menu, and the field over it (null for a short list).
    [[nodiscard]] QListView* openList() const { return m_list; }
    [[nodiscard]] QLineEdit* findField() const { return m_find; }

    void showPopup() override;
    void hidePopup() override;
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

Q_SIGNALS:
    /// The user chose another choice.
    void chosen();

private:
    void showAsMenu();
    void showList();
    void choose(int index);

    bool m_asMenu;
    QString m_findText;
    QPointer<QMenu> m_menu;
    QPointer<QListView> m_list;
    QPointer<QLineEdit> m_find;
};

} // namespace radiobird::ui
