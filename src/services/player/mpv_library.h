#pragma once

#include <QLibrary>
#include <QString>

#include <mpv/client.h>

namespace radiobird::services {

/// libmpv, found and opened while the app runs (dlopen on Linux), so the app starts and
/// everything but playing works without it. The file is libmpv.so.2 from the loader's search
/// path, or the one named in the environment variable RADIOBIRD_LIBMPV.
class MpvLibrary
{
public:
    /// The client functions the app calls, resolved from the library.
    struct Api
    {
        decltype(&mpv_client_api_version) clientApiVersion = nullptr;
        decltype(&mpv_error_string) errorString = nullptr;
        decltype(&mpv_free) free = nullptr;
        decltype(&mpv_create) create = nullptr;
        decltype(&mpv_initialize) initialize = nullptr;
        decltype(&mpv_terminate_destroy) terminateDestroy = nullptr;
        decltype(&mpv_set_option_string) setOptionString = nullptr;
        decltype(&mpv_get_property_string) getPropertyString = nullptr;
    };

    /// Opened on the first call; null when there is no usable library (see lastError()).
    [[nodiscard]] static const MpvLibrary* instance();
    /// Why instance() is null; empty when it is not.
    [[nodiscard]] static QString lastError();

    [[nodiscard]] const Api& api() const { return m_api; }
    [[nodiscard]] QString fileName() const { return m_library.fileName(); }
    /// A new player handle, or null. Sets LC_NUMERIC to "C" first, which libmpv refuses to
    /// work without and which QCoreApplication changes to the user's locale.
    [[nodiscard]] mpv_handle* createHandle() const;
    /// The library's own version, "0.41.0", read from a short-lived player; empty on failure.
    [[nodiscard]] QString version() const;

    MpvLibrary(const MpvLibrary&) = delete;
    MpvLibrary& operator=(const MpvLibrary&) = delete;
    MpvLibrary(MpvLibrary&&) = delete;
    MpvLibrary& operator=(MpvLibrary&&) = delete;
    ~MpvLibrary() = default;

private:
    MpvLibrary() = default;
    /// Opens the library and resolves every function of Api; the reason on failure.
    [[nodiscard]] QString open();

    QLibrary m_library;
    Api m_api;
};

} // namespace radiobird::services
