#include "app/command_line.h"

#include "ui/model/sources.h"
#include "ui/sheets/station_sheet.h"
#include "ui/shell/desk.h"
#include "ui/shell/main_window.h"
#include "ui/shell/top_bar.h"

#include <QDir>
#include <QFileInfo>
#include <QLineEdit>
#include <QUrl>

using namespace Qt::StringLiterals;

namespace radiobird::app {

namespace {

constexpr QStringView kOpen = u"open";
constexpr QStringView kPlayStop = u"play-stop";
constexpr QStringView kNext = u"next";
constexpr QStringView kActivate = u"activate";

bool isWebAddress(const QUrl& url)
{
    return url.isValid() && (url.scheme() == u"http" || url.scheme() == u"https") && !url.host().isEmpty();
}

} // namespace

Command Command::parse(bool playStop, bool next, const QStringList& positional, const QString& workingDirectory)
{
    if (playStop) {
        return {.kind = Kind::PlayStop, .what = {}};
    }
    if (next) {
        return {.kind = Kind::Next, .what = {}};
    }
    const QString what = positional.join(u' ').trimmed();
    if (what.isEmpty()) {
        return {};
    }
    // A file, as a path or as the file:// address a file manager hands over, is named absolutely.
    const QUrl url(what);
    QString file;
    if (url.isLocalFile()) {
        file = url.toLocalFile();
    } else if (!isWebAddress(url)) {
        const QFileInfo info(QDir(workingDirectory), what);
        if (info.isFile()) {
            file = info.absoluteFilePath();
        }
    }
    return {.kind = Kind::Open, .what = file.isEmpty() ? what : file};
}

Command Command::fromJson(const QJsonObject& json)
{
    const QString command = json.value(u"command"_s).toString();
    if (command == kOpen) {
        return {.kind = Kind::Open, .what = json.value(u"what"_s).toString()};
    }
    if (command == kPlayStop) {
        return {.kind = Kind::PlayStop, .what = {}};
    }
    if (command == kNext) {
        return {.kind = Kind::Next, .what = {}};
    }
    return {};
}

QJsonObject Command::toJson() const
{
    switch (kind) {
    case Kind::Open:
        return {{u"command"_s, kOpen.toString()}, {u"what"_s, what}};
    case Kind::PlayStop:
        return {{u"command"_s, kPlayStop.toString()}};
    case Kind::Next:
        return {{u"command"_s, kNext.toString()}};
    case Kind::Activate:
        break;
    }
    return {{u"command"_s, kActivate.toString()}};
}

void runCommand(const Command& command, ui::MainWindow& window, ui::model::Player& player)
{
    switch (command.kind) {
    case Command::Kind::PlayStop:
        player.playOrStop();
        return;
    case Command::Kind::Next:
        player.playNextFavourite();
        return;
    case Command::Kind::Activate:
        window.desk()->raiseWindow();
        return;
    case Command::Kind::Open:
        break;
    }
    window.desk()->raiseWindow();
    const QString& what = command.what;
    if (QFileInfo(what).isAbsolute() && QFileInfo(what).isFile()) {
        // A playlist or a list of stations from another program: read, then chosen from.
        window.openImportRead(what, {});
        return;
    }
    if (isWebAddress(QUrl(what))) {
        // Checked as Add a station checks it: it plays, and can be kept, from there.
        ui::StationSheet* sheet = window.openAddStation();
        sheet->address()->setText(what);
        sheet->checkNow();
        return;
    }
    window.topBar()->search()->setText(what);
}

} // namespace radiobird::app
