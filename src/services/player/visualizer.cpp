#include "services/player/visualizer.h"

#include "services/player/mpv_handle.h"
#include "services/player/mpv_library.h"
#include "services/player/player_logging.h"

#include <algorithm>

using namespace Qt::StringLiterals;

namespace radiobird::services {

namespace {

constexpr int kStride = Visualizer::kColumns * 4;
// mpv wants the surface and its lines on 64-byte boundaries.
constexpr size_t kAlign = 64;

/// A pixel counts as drawn when any colour is clearly on.
bool lit(uint32_t pixel)
{
    constexpr uint32_t kThreshold = 0x40;
    return (pixel & 0xFFU) > kThreshold || ((pixel >> 8U) & 0xFFU) > kThreshold ||
           ((pixel >> 16U) & 0xFFU) > kThreshold;
}

} // namespace

Visualizer::Visualizer(MpvHandle* mpv, QObject* parent)
    : QObject(parent)
    , m_mpv(mpv)
    , m_levels(kColumns, 0.0F)
{
    // Room to start the surface on an aligned address.
    m_pixels.resize(size_t(kColumns) * kRows + kAlign / sizeof(uint32_t));
}

Visualizer::~Visualizer()
{
    freeContext();
}

bool Visualizer::isAvailable() const
{
    return m_mpv != nullptr && m_mpv->isValid() && m_mpv->library()->api().hasRender();
}

QString Visualizer::graph(Mode mode, int fps)
{
    const QString size = QString::number(kColumns) + u'x' + QString::number(kRows);
    const QString rate = QString::number(fps);
    switch (mode) {
    case Mode::Bars:
        return u"[aid1]asplit[ao][rbv];[rbv]showfreqs=s="_s + size +
               // minamp is left at FFmpeg's default (1e-6, also its largest allowed value): a
               // larger one makes FFmpeg refuse the whole graph and no picture comes.
               u":mode=bar:ascale=log:fscale=log:cmode=combined:win_size=2048:averaging=2:"
               "colors=white,fps="_s +
               rate + u"[vo]"_s;
    case Mode::Wave:
        return u"[aid1]asplit[ao][rbv];[rbv]aformat=channel_layouts=mono,showwaves=s="_s + size +
               u":mode=line:colors=white:rate="_s + rate + u"[vo]"_s;
    case Mode::Off:
        break;
    }
    return {};
}

void Visualizer::setFrameRate(int fps)
{
    fps = std::clamp(fps, 1, 60);
    if (fps == m_fps) {
        return;
    }
    m_fps = fps;
    if (m_mode != Mode::Off && m_mpv != nullptr) {
        m_mpv->setProperty("lavfi-complex", graph(m_mode, m_fps));
    }
}

void Visualizer::setMode(Mode mode)
{
    if (mode == m_mode) {
        return;
    }
    if (mode != Mode::Off && !ensureContext()) {
        Q_EMIT failed(u"the player library cannot hand over pictures"_s);
        return;
    }
    m_mode = mode;
    qCDebug(lcVisualizer) << "mode" << mode;
    if (m_mpv != nullptr) {
        m_mpv->setProperty("lavfi-complex", graph(mode, m_fps));
    }
    if (mode == Mode::Off) {
        std::ranges::fill(m_levels, 0.0F);
        Q_EMIT levelsChanged(m_levels);
    }
    Q_EMIT modeChanged(mode);
}

bool Visualizer::ensureContext()
{
    if (m_context != nullptr) {
        return true;
    }
    if (!isAvailable()) {
        return false;
    }
    const MpvLibrary::Api& api = m_mpv->library()->api();
    char swApi[] = MPV_RENDER_API_TYPE_SW;
    std::array<mpv_render_param, 2> params{{
        {MPV_RENDER_PARAM_API_TYPE, static_cast<void*>(swApi)},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    }};
    const int result = api.renderCreate(&m_context, m_mpv->raw(), params.data());
    if (result < 0) {
        qCWarning(lcVisualizer) << "no software render context:" << m_mpv->errorString(result);
        m_context = nullptr;
        return false;
    }
    api.renderSetUpdateCallback(m_context, &Visualizer::renderWakeup, this);
    // mpv takes any graph and reports one FFmpeg refuses only in its log, then plays on
    // without it: no picture would ever come.
    connect(m_mpv, &MpvHandle::logMessage, this,
            [this](const QString& level, const QString& prefix, const QString& text) {
                if (m_mode != Mode::Off && prefix == u"lavfi" && (level == u"error" || level == u"fatal")) {
                    qCWarning(lcVisualizer) << "the player refused the graph:" << text;
                    m_mode = Mode::Off;
                    m_mpv->setProperty("lavfi-complex", QString());
                    Q_EMIT modeChanged(m_mode);
                    Q_EMIT failed(u"the player refused the visualizer: "_s + text);
                }
            });
    return true;
}

void Visualizer::freeContext()
{
    if (m_context == nullptr) {
        return;
    }
    if (m_mpv != nullptr) {
        m_mpv->setProperty("lavfi-complex", QString());
        const MpvLibrary::Api& api = m_mpv->library()->api();
        api.renderSetUpdateCallback(m_context, nullptr, nullptr);
        api.renderFree(m_context);
    }
    m_context = nullptr;
}

void Visualizer::renderWakeup(void* data)
{
    auto* self = static_cast<Visualizer*>(data);
    if (!self->m_wakePending.exchange(true)) {
        QMetaObject::invokeMethod(self, &Visualizer::renderFrame, Qt::QueuedConnection);
    }
}

void Visualizer::renderFrame()
{
    m_wakePending = false;
    if (m_context == nullptr || m_mpv == nullptr) {
        return;
    }
    const MpvLibrary::Api& api = m_mpv->library()->api();
    if ((api.renderUpdate(m_context) & MPV_RENDER_UPDATE_FRAME) == 0 || m_mode == Mode::Off) {
        return;
    }
    std::array<int, 2> size{kColumns, kRows};
    char format[] = "rgb0";
    size_t stride = kStride;
    int noBlock = 0;
    const auto address = reinterpret_cast<uintptr_t>(m_pixels.data());
    void* surface = reinterpret_cast<void*>((address + kAlign - 1) & ~(uintptr_t(kAlign) - 1));
    std::array<mpv_render_param, 6> params{{
        {MPV_RENDER_PARAM_SW_SIZE, size.data()},
        {MPV_RENDER_PARAM_SW_FORMAT, static_cast<void*>(format)},
        {MPV_RENDER_PARAM_SW_STRIDE, &stride},
        {MPV_RENDER_PARAM_SW_POINTER, surface},
        {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &noBlock},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    }};
    if (api.renderRender(m_context, params.data()) < 0) {
        return;
    }
    if (m_mode == Mode::Bars) {
        readBars();
    } else {
        readWave();
    }
    Q_EMIT levelsChanged(m_levels);
}

void Visualizer::readBars()
{
    const auto address = reinterpret_cast<uintptr_t>(m_pixels.data());
    const auto* surface = reinterpret_cast<const uint32_t*>((address + kAlign - 1) & ~(uintptr_t(kAlign) - 1));
    for (int x = 0; x < kColumns; ++x) {
        int top = kRows;
        for (int y = 0; y < kRows; ++y) {
            if (lit(surface[(y * kColumns) + x])) {
                top = y;
                break;
            }
        }
        m_levels[x] = float(kRows - top) / float(kRows);
    }
}

void Visualizer::readWave()
{
    const auto address = reinterpret_cast<uintptr_t>(m_pixels.data());
    const auto* surface = reinterpret_cast<const uint32_t*>((address + kAlign - 1) & ~(uintptr_t(kAlign) - 1));
    for (int x = 0; x < kColumns; ++x) {
        int sum = 0;
        int count = 0;
        for (int y = 0; y < kRows; ++y) {
            if (lit(surface[(y * kColumns) + x])) {
                sum += y;
                ++count;
            }
        }
        m_levels[x] = count == 0 ? 0.5F : 1.0F - (float(sum) / float(count)) / float(kRows - 1);
    }
}

} // namespace radiobird::services
