#pragma once

#include "tk/ui/overlays.h"

#include <QList>
#include <QStringList>

class QComboBox;
class QPushButton;

namespace tk::ui {
class NoteBox;
} // namespace tk::ui

namespace radiobird::ui {

namespace model {
class Catalogue;
class Library;
class Options;
} // namespace model

/// The welcome at the first start, over Home: where the listener is (taken from the desktop's
/// region), what they listen to, and the stations of another radio app found on this computer.
/// Not now and Start listening both close it for good; only Start listening keeps the answers.
class WelcomeSheet : public tk::ui::Sheet
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(WelcomeSheet)

public:
    WelcomeSheet(model::Options& options, model::Catalogue& catalogue, model::Library& library,
                 QWidget* parent = nullptr);
    ~WelcomeSheet() override;

    /// The styles offered, as shown; their keys are the names in lower case, "Lo-fi" as "lofi".
    [[nodiscard]] static QStringList tasteNames();
    [[nodiscard]] static QString tasteKey(const QString& name);

    [[nodiscard]] QComboBox* country() const { return m_country; }
    [[nodiscard]] const QList<QPushButton*>& tastes() const { return m_tastes; }
    [[nodiscard]] tk::ui::NoteBox* importNote() const { return m_import; }

Q_SIGNALS:
    /// Bring them in: the other app's stations, to import.
    void importRequested(const QString& path, const QString& app);

private:
    void keep();

    model::Options& m_options;
    QComboBox* m_country;
    QList<QPushButton*> m_tastes;
    tk::ui::NoteBox* m_import = nullptr;
};

} // namespace radiobird::ui
