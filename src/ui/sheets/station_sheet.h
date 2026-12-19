#pragma once

#include "tk/ui/overlays.h"
#include "ui/model/sources.h"

#include <QTimer>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace tk::ui {
class Field;
class IconTile;
class StatusLine;
} // namespace tk::ui

namespace radiobird::ui {

class LineSlider;
class StationArt;

/// Add a station by its address, or edit one: the address is checked as it is typed, and the
/// station is added only once it plays. Its name, folder, style, picture and, when editing, its
/// loudness against the other stations.
class StationSheet : public tk::ui::Sheet
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(StationSheet)

public:
    /// Adds a new station.
    explicit StationSheet(model::Library& library, QWidget* parent = nullptr);
    /// Edits `station`.
    StationSheet(model::Library& library, const model::Station& station, QWidget* parent = nullptr);
    ~StationSheet() override;

    enum class Check
    {
        None,
        Checking,
        Plays,
        Fails,
    };
    [[nodiscard]] Check check() const { return m_state; }
    [[nodiscard]] QLineEdit* address() const;
    [[nodiscard]] QLineEdit* name() const;
    [[nodiscard]] QLineEdit* style() const;
    [[nodiscard]] QComboBox* folder() const;
    [[nodiscard]] QPushButton* removeButton() const { return m_remove; }
    [[nodiscard]] bool isEditing() const { return m_editing; }
    /// Checks the address now, without the pause after typing.
    void checkNow();

    /// The words that tell what a checked stream is: "Plays. MP3, 128 kbps, stereo."
    [[nodiscard]] static QString playsText(const model::AddressCheck& check);

Q_SIGNALS:
    /// The station was added; the window says so and shows it.
    void added(const radiobird::ui::model::Station& station);
    void removed(const radiobird::ui::model::Station& station);

private:
    void build();
    void setState(Check state);
    void takeCheck(const model::AddressCheck& check);
    void refreshPicture();
    void save();
    [[nodiscard]] model::StationDetails details() const;

    model::Library& m_library;
    model::Station m_station;
    bool m_editing;
    Check m_state = Check::None;
    QString m_picture;
    QTimer m_pause;

    tk::ui::Field* m_address = nullptr;
    tk::ui::StatusLine* m_checkLine = nullptr;
    tk::ui::Field* m_name = nullptr;
    tk::ui::Field* m_folder = nullptr;
    tk::ui::Field* m_style = nullptr;
    LineSlider* m_loudness = nullptr;
    QLabel* m_loudnessWords = nullptr;
    StationArt* m_art = nullptr;
    tk::ui::IconTile* m_noPicture = nullptr;
    QPushButton* m_ownPicture = nullptr;
    QPushButton* m_remove = nullptr;
};

} // namespace radiobird::ui
