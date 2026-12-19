#pragma once

#include "ui/model/sources.h"

#include <QJsonObject>

#include <optional>

namespace radiobird::core {
class Settings;
}
namespace radiobird::services {
class RecordingsIndex;
struct RecordingInfo;
} // namespace radiobird::services

namespace radiobird::app {

/// The recordings made, over the recorder's index of the files it wrote. A file deleted here
/// goes to the desktop's bin, so it can come back.
class RecordingsAdapter : public ui::model::Recordings
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(RecordingsAdapter)

public:
    RecordingsAdapter(services::RecordingsIndex& index, const core::Settings& settings, QObject* parent = nullptr);
    ~RecordingsAdapter() override;

    [[nodiscard]] QList<ui::model::Recording> recordings() const override;
    [[nodiscard]] qint64 totalBytes() const override;
    [[nodiscard]] QString folder() const override;
    bool remove(const QString& path) override;
    bool undoRemove() override;

    [[nodiscard]] static ui::model::Recording toModel(const services::RecordingInfo& info);

private:
    services::RecordingsIndex& m_index;
    const core::Settings& m_settings;
    /// What remove() took last, and where the bin keeps it.
    struct Removed
    {
        QString inBin;
        QJsonObject info;
    };
    QList<Removed> m_removed;
    /// The recordings newest first, made again after each change to the index.
    mutable std::optional<QList<ui::model::Recording>> m_sorted;
};

} // namespace radiobird::app
