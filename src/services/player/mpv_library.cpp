#include "services/player/mpv_library.h"

#include "services/player/player_logging.h"

#include <QRegularExpression>

#include <clocale>
#include <memory>
#include <type_traits>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <objbase.h>
#undef small
#endif

using namespace Qt::StringLiterals;

namespace radiobox::services {

namespace {

/// libmpv.so.2: the soname of client API 2.x.
constexpr int kSoVersion = 2;
constexpr unsigned long kApiMajor = MPV_CLIENT_API_VERSION >> 16U;

QString& loadError()
{
    static QString error;
    return error;
}

QString apiText(unsigned long version)
{
    return QString::number(version >> 16U) + u'.' + QString::number(version & 0xFFFFU);
}

} // namespace

const MpvLibrary* MpvLibrary::instance()
{
    static const std::unique_ptr<MpvLibrary> kLibrary = [] {
        std::unique_ptr<MpvLibrary> library(new MpvLibrary);
        const QString error = library->open();
        if (error.isEmpty()) {
#ifdef Q_OS_WIN
            // mpv's Windows sound output keeps its device watcher in the multithreaded COM
            // apartment, set up by mpv's own thread. The last player is torn down on a pool
            // thread after that thread has gone, and with nobody else in the apartment it was
            // closed by then: the teardown called into a freed object and the app crashed.
            // Held for the rest of the run, the apartment outlives every player.
            CO_MTA_USAGE_COOKIE apartment = nullptr;
            if (FAILED(CoIncrementMTAUsage(&apartment))) {
                qCWarning(lcPlayer) << "could not keep the COM apartment open for the player";
            }
#endif
            qCInfo(lcPlayer) << "player library" << library->fileName();
            return library;
        }
        qCWarning(lcPlayer) << "no player library:" << error;
        loadError() = error;
        return std::unique_ptr<MpvLibrary>();
    }();
    return kLibrary.get();
}

QString MpvLibrary::lastError()
{
    return instance() == nullptr ? loadError() : QString();
}

QString MpvLibrary::open()
{
    const QString own = qEnvironmentVariable("RADIOBOX_LIBMPV");
    if (!own.isEmpty()) {
        m_library.setFileName(own);
        m_library.load();
    } else {
#ifdef Q_OS_WIN
        for (const QString& name : {u"libmpv-2"_s, u"mpv-2"_s}) {
            m_library.setFileName(name);
            if (m_library.load()) {
                break;
            }
        }
#else
        m_library.setFileNameAndVersion(u"mpv"_s, kSoVersion);
        m_library.load();
#endif
    }
    if (!m_library.isLoaded()) {
        return m_library.errorString();
    }

    QStringList missing;
    const auto resolve = [this, &missing](auto& function, const char* name) {
        function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(m_library.resolve(name));
        if (function == nullptr) {
            missing.append(QString::fromLatin1(name));
        }
    };
    resolve(m_api.clientApiVersion, "mpv_client_api_version");
    resolve(m_api.errorString, "mpv_error_string");
    resolve(m_api.free, "mpv_free");
    resolve(m_api.create, "mpv_create");
    resolve(m_api.initialize, "mpv_initialize");
    resolve(m_api.terminateDestroy, "mpv_terminate_destroy");
    resolve(m_api.setOptionString, "mpv_set_option_string");
    resolve(m_api.getPropertyString, "mpv_get_property_string");
    resolve(m_api.setPropertyAsync, "mpv_set_property_async");
    resolve(m_api.getPropertyAsync, "mpv_get_property_async");
    resolve(m_api.observeProperty, "mpv_observe_property");
    resolve(m_api.commandNodeAsync, "mpv_command_node_async");
    resolve(m_api.abortAsyncCommand, "mpv_abort_async_command");
    resolve(m_api.waitEvent, "mpv_wait_event");
    resolve(m_api.setWakeupCallback, "mpv_set_wakeup_callback");
    resolve(m_api.requestLogMessages, "mpv_request_log_messages");
    resolve(m_api.freeNodeContents, "mpv_free_node_contents");
    if (!missing.isEmpty()) {
        return m_library.fileName() + u" lacks "_s + missing.join(u", "_s);
    }

    // The render API is optional: without it everything but the visualizer works.
    QStringList noRender;
    const auto resolveOptional = [this, &noRender](auto& function, const char* name) {
        function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(m_library.resolve(name));
        if (function == nullptr) {
            noRender.append(QString::fromLatin1(name));
        }
    };
    resolveOptional(m_api.renderCreate, "mpv_render_context_create");
    resolveOptional(m_api.renderFree, "mpv_render_context_free");
    resolveOptional(m_api.renderRender, "mpv_render_context_render");
    resolveOptional(m_api.renderSetUpdateCallback, "mpv_render_context_set_update_callback");
    resolveOptional(m_api.renderUpdate, "mpv_render_context_update");
    if (!noRender.isEmpty()) {
        qCWarning(lcVisualizer) << "no render API, the visualizer is off:" << noRender.join(u", "_s);
    }

    const unsigned long found = m_api.clientApiVersion();
    if (found >> 16U != kApiMajor) {
        return m_library.fileName() + u" has client API "_s + apiText(found) + u", the app needs "_s +
               apiText(MPV_CLIENT_API_VERSION);
    }
    return {};
}

mpv_handle* MpvLibrary::createHandle() const
{
    std::setlocale(LC_NUMERIC, "C");
    return m_api.create();
}

QString MpvLibrary::version() const
{
    mpv_handle* handle = createHandle();
    if (handle == nullptr) {
        return {};
    }
    m_api.setOptionString(handle, "config", "no");
    m_api.setOptionString(handle, "video", "no");
    QString text;
    if (m_api.initialize(handle) >= 0) {
        if (char* value = m_api.getPropertyString(handle, "mpv-version")) {
            text = QString::fromUtf8(value);
            m_api.free(value);
        }
    }
    m_api.terminateDestroy(handle);

    // "mpv v0.41.0", "mpv 0.40.0-dirty": the number alone.
    static const QRegularExpression kNumber(u"\\d+\\.\\d+(?:\\.\\d+)?"_s);
    const QRegularExpressionMatch match = kNumber.match(text);
    return match.hasMatch() ? match.captured(0) : text;
}

} // namespace radiobox::services
