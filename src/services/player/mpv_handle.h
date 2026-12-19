#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QSet>
#include <QVariant>

#include <atomic>
#include <utility>

#include <mpv/client.h>

namespace radiobird::services {

class MpvLibrary;

/// One mpv player, owned by a QObject. mpv's wakeup callback posts a queued call to this
/// object's thread, which then takes every waiting event and turns it into a signal: nothing
/// polls, and every signal arrives on the thread the object lives in. Commands and property
/// writes are asynchronous, so no call here waits on the player.
class MpvHandle : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(MpvHandle)

public:
    using Options = QList<std::pair<QByteArray, QByteArray>>;

    /// How a file ended (mpv_event_end_file).
    struct EndFile
    {
        mpv_end_file_reason reason = MPV_END_FILE_REASON_EOF;
        int error = 0;
        qint64 entryId = 0;
        int insertedEntries = 0;
    };

    explicit MpvHandle(QObject* parent = nullptr);
    /// The player is shut down on a pool thread, as libmpv may take a moment to let go of a
    /// stuck network stream.
    ~MpvHandle() override;

    /// Creates and starts the player with these options. False when libmpv is missing or
    /// refuses an option (see errorText()).
    /// Sets the options, starts mpv and installs the wakeup. A name starting with '?' is
    /// optional: an mpv that does not know it is used without it.
    bool create(const Options& options);
    [[nodiscard]] bool isValid() const { return m_handle != nullptr; }
    [[nodiscard]] QString errorText() const { return m_error; }
    /// For the render API, which needs the handle itself.
    [[nodiscard]] mpv_handle* raw() const { return m_handle; }
    [[nodiscard]] const MpvLibrary* library() const { return m_library; }

    /// Writes a property; a failure is only logged.
    void setProperty(const char* name, const QVariant& value);
    /// Runs a command; the answer arrives as commandFinished() with the returned id.
    quint64 command(const QVariantList& args);
    /// Stops a running asynchronous command (a continuous dump-cache, for one).
    void abortCommand(quint64 id);
    /// Reads a property once; the value arrives as propertyRead() with the returned id.
    quint64 readProperty(const char* name);
    /// Watches a property: propertyChanged() now and on every change. With rawStrings, text
    /// in it (and in maps and lists inside it) arrives as QByteArray, undecoded.
    void observe(const char* name, bool rawStrings = false);
    /// mpv's own messages at this level and above arrive as logMessage().
    void requestLog(const char* minLevel);

    /// Text of an mpv error code.
    [[nodiscard]] QString errorString(int error) const;

Q_SIGNALS:
    void propertyChanged(const QString& name, const QVariant& value);
    void fileStarted();
    void fileLoaded();
    void playbackRestarted();
    void fileEnded(const radiobird::services::MpvHandle::EndFile& end);
    void commandFinished(quint64 id, int error, const QVariant& result);
    void propertyRead(quint64 id, int error, const QVariant& value);
    void logMessage(const QString& level, const QString& prefix, const QString& text);
    void shutdownRequested();

private:
    static void wakeup(void* data);
    void drain();
    void dispatch(const mpv_event& event);

    const MpvLibrary* m_library = nullptr;
    mpv_handle* m_handle = nullptr;
    QString m_error;
    QSet<QByteArray> m_rawProperties;
    std::atomic_bool m_wakePending{false};
    quint64 m_nextReply = 1;
};

/// mpv nodes to and from Qt values. Strings are UTF-8 unless raw is asked for.
namespace mpvnode {
[[nodiscard]] QVariant toVariant(const mpv_node& node, bool rawStrings = false);
}

} // namespace radiobird::services

Q_DECLARE_METATYPE(radiobird::services::MpvHandle::EndFile)
