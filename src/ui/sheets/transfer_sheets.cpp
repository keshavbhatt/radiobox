#include "ui/sheets/transfer_sheets.h"

#include "tk/ui/buttons.h"
#include "tk/ui/choices.h"
#include "tk/ui/fields.h"
#include "tk/ui/lists.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QStandardPaths>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui {

namespace {

constexpr int kImportWidth = 500;
constexpr int kExportWidth = 480;
/// The favourites' details sit under the words of their choice, past its mark.
constexpr int kIndent = 28;

QString stationsText(int count)
{
    return count == 1 ? ImportSheet::tr("1 station") : ImportSheet::tr("%1 stations").arg(count);
}

} // namespace

// ---- Import: where from ----

ImportSheet::ImportSheet(model::Library& library, QWidget* parent)
    : Sheet(tr("Import stations"), parent)
{
    setObjectName(u"importSheet"_s);
    setWidthPx(kImportWidth);
    auto* intro = new Paragraph(tr("Bring your stations from another app or a file."), this);
    setTone(intro, Tone::Muted);
    body()->addWidget(intro);
    auto* list = new QWidget(this);
    QVBoxLayout* rows = listColumn(list);
    const QList<model::ImportSource> found = library.importSources();
    for (const QString& app : apps()) {
        auto* row = new ListRow(app, list);
        row->setTile(u"radio"_s);
        const auto source = std::find_if(found.cbegin(), found.cend(),
                                         [&app](const model::ImportSource& s) { return s.app == app; });
        if (source == found.cend()) {
            row->setNote(tr("Not found on this computer"));
            row->setEnabled(false);
        } else {
            row->setNote(source->stations == 1 ? tr("1 station found on this computer")
                                               : tr("%1 stations found on this computer").arg(source->stations));
            QPushButton* import = button(tr("Import"), tk::ui::Kind::Default, Size::Small, {}, row);
            row->addAction(import);
            connect(import, &QPushButton::clicked, this,
                    [this, path = source->path, app] { Q_EMIT chosen(path, app); });
        }
        rows->addWidget(row);
    }
    auto* file = new ListRow(tr("A file"), list);
    file->setTile(u"file"_s);
    file->setNote(tr("M3U, PLS, OPML, JSON or a Radiobird full backup"), State::Note, true);
    QPushButton* choose = button(tr("Choose file..."), tk::ui::Kind::Default, Size::Small, {}, file);
    file->addAction(choose);
    connect(choose, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, tr("Import stations"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
            tr("Station lists (*.m3u *.m3u8 *.pls *.opml *.xml *.json)"));
        if (!path.isEmpty()) {
            Q_EMIT chosen(path, {});
        }
    });
    rows->addWidget(file);
    body()->addWidget(list);
    setCloseFoot();
}

ImportSheet::~ImportSheet() = default;

QStringList ImportSheet::apps()
{
    return {u"Shortwave"_s, u"Tuner"_s, u"Olivia"_s};
}

// ---- Import: what was read ----

ImportReadSheet::ImportReadSheet(model::Library& library, const model::ImportRead& read, QWidget* parent)
    : Sheet(tr("Import stations"), parent)
    , m_library(library)
    , m_read(read)
{
    setObjectName(u"importReadSheet"_s);
    setWidthPx(kImportWidth);
    auto* path = new PathLine(read.path, this);
    path->setCopyOnly(true);
    body()->addWidget(path);
    const int coming = read.stations - read.alreadyThere;
    if (!read.error.isEmpty()) {
        body()->addWidget(new StatusLine(State::Error, read.error, {}, this));
        setCloseFoot();
        return;
    }
    if (read.backup) {
        body()->addWidget(new StatusLine(State::Success, tr("A Radiobird full backup."), {}, this));
        body()->addWidget(new StatusLine(
            State::Warning, tr("Its favourites, folders, history and settings take the place of the ones here."), {},
            this));
    } else {
        body()->addWidget(new StatusLine(
            State::Success,
            read.stations == 1 ? tr("1 station found.") : tr("%1 stations found.").arg(read.stations), {}, this));
        if (read.alreadyThere > 0) {
            body()->addWidget(new StatusLine(State::Note,
                                             read.alreadyThere == 1
                                                 ? tr("1 is already in your favourites and is left out.")
                                                 : tr("%1 are already in your favourites and are left out.")
                                                       .arg(read.alreadyThere),
                                             {}, this));
        }
        if (read.skipped > 0) {
            body()->addWidget(new StatusLine(State::Note,
                                             read.skipped == 1
                                                 ? tr("1 has no address a radio can play and is left out.")
                                                 : tr("%1 have no address a radio can play and are left out.")
                                                       .arg(read.skipped),
                                             {}, this));
        }
        QStringList names;
        QStringList keys;
        if (!read.sourceFolders.isEmpty()) {
            names << (read.sourceFolders.size() == 1
                          ? tr("Its folder in the file: %1").arg(read.sourceFolders.first())
                          : tr("Their %1 folders in the file").arg(read.sourceFolders.size()));
            keys << model::kSourceFolders.toString();
        }
        if (!read.folderName.isEmpty()) {
            names << tr("A new folder: %1").arg(read.folderName);
            keys << u"new"_s;
        }
        names << tr("No folder");
        keys << QString();
        for (const model::Folder& f : library.folders()) {
            names << f.name;
            keys << f.id;
        }
        auto* where = Field::combo(tr("Put them in"), names, this);
        m_where = where->comboBox();
        for (int i = 0; i < keys.size(); ++i) {
            m_where->setItemData(i, keys.at(i));
        }
        body()->addWidget(where);
        m_check = new QCheckBox(tr("Check each station plays, and mark those that do not"), this);
        m_check->setChecked(true);
        body()->addWidget(m_check);
    }
    const FootButtons foot = setFoot(read.backup ? tr("Restore backup")
                                     : coming == 1 ? tr("Import 1 station")
                                                   : tr("Import %1 stations").arg(coming));
    foot.primary->setEnabled(read.backup || coming > 0);
    connect(foot.primary, &QPushButton::clicked, this, [this] {
        const QString key = m_where != nullptr ? m_where->currentData().toString() : QString();
        const bool fresh = key == u"new";
        const model::TransferResult result =
            m_library.importRead(fresh ? QString() : key, fresh ? m_read.folderName : QString(),
                                 m_check != nullptr && m_check->isChecked());
        QString folderName;
        if (fresh) {
            folderName = m_read.folderName;
        } else if (m_where != nullptr && !key.isEmpty()) {
            folderName = m_where->currentText();
        }
        finish(result.ok());
        Q_EMIT imported(result, folderName);
    });
}

ImportReadSheet::~ImportReadSheet() = default;

// ---- Export or back up ----

ExportSheet::ExportSheet(model::Library& library, QWidget* parent)
    : Sheet(tr("Export or back up"), parent)
    , m_library(library)
    , m_favourites(new QRadioButton(tr("Favourites (OPML, M3U, JSON)"), this))
    , m_backup(new QRadioButton(tr("Full backup"), this))
    , m_details(new QWidget(this))
    , m_which(nullptr)
    , m_format(new SegmentBox({u"OPML"_s, u"M3U"_s, u"JSON"_s}, 0, nullptr, m_details))
{
    setObjectName(u"exportSheet"_s);
    setWidthPx(kExportWidth);
    auto* group = new QButtonGroup(this);
    group->addButton(m_favourites);
    group->addButton(m_backup);
    m_favourites->setChecked(true);
    body()->addWidget(withNote(m_favourites, tr("The stations, for other radio apps and players."), this));

    auto* details = new QVBoxLayout(m_details);
    details->setContentsMargins(scaled(kIndent), 0, 0, 0);
    details->setSpacing(gap::groups());
    QStringList names{tr("All favourites (%1)").arg(stationsText(library.favouriteCount({})))};
    QStringList keys{QString()};
    for (const model::Folder& f : library.folders()) {
        names << tr("%1 (%2)").arg(f.name, stationsText(f.count));
        keys << f.id;
    }
    auto* which = Field::combo(tr("Which"), names, m_details);
    m_which = which->comboBox();
    for (int i = 0; i < keys.size(); ++i) {
        m_which->setItemData(i, keys.at(i));
    }
    details->addWidget(which);
    auto* as = new QWidget(m_details);
    auto* asColumn = new QVBoxLayout(as);
    asColumn->setContentsMargins(0, 0, 0, 0);
    asColumn->setSpacing(gap::small());
    asColumn->addWidget(label(tr("As"), Role::Small, Tone::Muted, as));
    asColumn->addWidget(m_format, 0, Qt::AlignLeft);
    m_format->setAccessibleName(tr("As"));
    details->addWidget(as);
    body()->addWidget(m_details);
    body()->addWidget(withNote(m_backup,
                               tr("Favourites, folders, song history, settings and equalizer presets. For another "
                                  "computer, or after a new install."),
                               this));
    connect(group, &QButtonGroup::buttonToggled, this, [this] { refresh(); });
    setFoot(tr("Export..."));
    connect(primaryButton(), &QPushButton::clicked, this, &ExportSheet::save);
    refresh();
}

ExportSheet::~ExportSheet() = default;

void ExportSheet::refresh()
{
    const bool backup = m_backup->isChecked();
    m_details->setVisible(!backup);
    primaryButton()->setText(backup ? tr("Back up...") : tr("Export..."));
    setButtonIcon(primaryButton(), backup ? u"save"_s : u"upload"_s);
}

QString ExportSheet::suggestedName() const
{
    if (m_backup->isChecked()) {
        return u"radiobird-backup.json"_s;
    }
    static const QStringList kEndings{u"opml"_s, u"m3u"_s, u"json"_s};
    return u"radiobird-favourites."_s + kEndings.value(m_format->current());
}

model::TransferResult ExportSheet::saveTo(const QString& path)
{
    const bool backup = m_backup->isChecked();
    const model::TransferResult result =
        backup ? m_library.backUp(path)
               : m_library.exportFavourites(m_which->currentData().toString(),
                                            static_cast<model::ExportFormat>(m_format->current()), path);
    if (result.ok()) {
        finish(true);
        Q_EMIT saved(result, path, backup);
    } else {
        setFootLine(State::Error, tr("Could not save the file: %1").arg(result.error));
    }
    return result;
}

void ExportSheet::save()
{
    const QString start =
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(suggestedName());
    const QString path = QFileDialog::getSaveFileName(this, primaryButton()->text().chopped(3), start);
    if (!path.isEmpty()) {
        saveTo(path);
    }
}

} // namespace radiobird::ui
