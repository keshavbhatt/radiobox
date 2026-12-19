#pragma once

#include "tk/ui/overlays.h"
#include "ui/model/sources.h"

class QCheckBox;
class QComboBox;
class QRadioButton;

namespace tk::ui {
class SegmentBox;
} // namespace tk::ui

namespace radiobird::ui {

/// Import stations, first step: from another radio app found on this computer, or a file.
class ImportSheet : public tk::ui::Sheet
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(ImportSheet)

public:
    explicit ImportSheet(model::Library& library, QWidget* parent = nullptr);
    ~ImportSheet() override;

    /// The radio apps the list offers, found or not.
    [[nodiscard]] static QStringList apps();

Q_SIGNALS:
    /// An app's list or a file was chosen: `app` is empty for a file.
    void chosen(const QString& path, const QString& app);
};

/// Import stations, second step: what was read, where it goes, and the import itself.
class ImportReadSheet : public tk::ui::Sheet
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(ImportReadSheet)

public:
    ImportReadSheet(model::Library& library, const model::ImportRead& read, QWidget* parent = nullptr);
    ~ImportReadSheet() override;

    [[nodiscard]] QComboBox* destination() const { return m_where; }
    [[nodiscard]] QCheckBox* checkEach() const { return m_check; }

Q_SIGNALS:
    /// The stations came in: `folderName` is where (empty for none).
    void imported(const radiobird::ui::model::TransferResult& result, const QString& folderName);

private:
    model::Library& m_library;
    model::ImportRead m_read;
    QComboBox* m_where = nullptr;
    QCheckBox* m_check = nullptr;
};

/// Export or back up: the favourites as a list for other apps, or everything in one file for
/// another computer.
class ExportSheet : public tk::ui::Sheet
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(ExportSheet)

public:
    explicit ExportSheet(model::Library& library, QWidget* parent = nullptr);
    ~ExportSheet() override;

    [[nodiscard]] QRadioButton* favouritesChoice() const { return m_favourites; }
    [[nodiscard]] QRadioButton* backupChoice() const { return m_backup; }
    /// Saves to `path` without asking where: for the window's own file dialog, and for tests.
    model::TransferResult saveTo(const QString& path);
    /// The file name offered: radiobird-favourites.opml, radiobird-backup.json, ...
    [[nodiscard]] QString suggestedName() const;

Q_SIGNALS:
    void saved(const radiobird::ui::model::TransferResult& result, const QString& path, bool backup);

private:
    void refresh();
    void save();

    model::Library& m_library;
    QRadioButton* m_favourites;
    QRadioButton* m_backup;
    QWidget* m_details;
    QComboBox* m_which;
    tk::ui::SegmentBox* m_format;
};

} // namespace radiobird::ui
