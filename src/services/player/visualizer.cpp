#include "services/player/visualizer.h"

#include "services/player/mpv_handle.h"
#include "services/player/mpv_library.h"
#include "services/player/player_logging.h"

#include <algorithm>

using namespace Qt::StringLiterals;

namespace radiobird::services {

namespace {

/// Both halves side by side.
constexpr int kWide = Visualizer::kColumns * 2;
constexpr int kStride = kWide * 4;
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
    m_pixels.resize(size_t(kWide) * kRows + kAlign / sizeof(uint32_t));
}

Visualizer::~Visualizer()
{
    freeContext();
}

bool Visualizer::isAvailable() const
{
    return m_mpv != nullptr && m_mpv->isValid() && m_mpv->library()->api().hasRender();
}

QString Visualizer::graph()
{
    const QString size = QString::number(kColumns) + u'x' + QString::number(kRows);
    // Each look is drawn by its own filter and the two are laid side by side. The spectrum is
    // the main input of the overlay: its frames start with the sound, so mpv, which starts the
    // sound with the first picture, cuts none of it (with the wave as main it cut 66 ms). No
    // fps filter: it keeps making pictures after the sound ends, and then a stream that ends
    // is never seen to end. eof_action=endall ends the pictures with the sound.
    // overlap=0.25 moves the window 1536 samples a picture: about 29 a second at 44.1 kHz and
    // 31 at 48 kHz (14 at the rare 22 kHz), never more than the stream's packets.
    // minamp is left at FFmpeg's default (1e-6, also its largest allowed value): a larger one
    // makes FFmpeg refuse the whole graph and no picture comes.
    // What keeps it cheap while nobody looks (it runs all the time): both looks are drawn from
    // one mono mix (the spectrum of two channels cost four times as much), the wave from that
    // mix at 8 kHz (showwaves draws every sample it gets, and 64 columns show no more), and the
    // pictures stay in FFmpeg's own RGBA until the one conversion at the end.
    return u"[aid1]asplit[ao][rbv];[rbv]aformat=channel_layouts=mono,asplit[rbf][rbw];"
           "[rbf]showfreqs=s="_s +
           size +
           u":mode=bar:ascale=log:fscale=log:win_size=2048:overlap=0.25:averaging=2:colors=white,"
           "pad="_s +
           QString::number(kWide) + u':' + QString::number(kRows) +
           u"[rbfv];[rbw]aformat=sample_rates=8000,showwaves=s="_s + size +
           u":mode=line:colors=white:rate="_s + QString::number(kWaveRate) +
           u"[rbwv];[rbfv][rbwv]overlay=x="_s + QString::number(kColumns) +
           u":y=0:format=auto:eof_action=endall,format=rgb0[vo]"_s;
}

void Visualizer::setMode(Mode mode)
{
    if (mode == m_mode) {
        return;
    }
    m_mode = mode;
    qCDebug(lcVisualizer) << "mode" << mode;
    if (mode == Mode::Off) {
        std::ranges::fill(m_levels, 0.0F);
        Q_EMIT levelsChanged(m_levels);
    }
    Q_EMIT modeChanged(mode);
}

bool Visualizer::prepare()
{
    return !m_refused && ensureContext();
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
                if (!m_refused && prefix == u"lavfi" && (level == u"error" || level == u"fatal")) {
                    // Not taken out now: that would stop the sound. The next load goes
                    // without it.
                    qCWarning(lcVisualizer) << "the player refused the graph:" << text;
                    m_refused = true;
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
    if ((api.renderUpdate(m_context) & MPV_RENDER_UPDATE_FRAME) == 0) {
        return;
    }
    std::array<int, 2> size{kWide, kRows};
    char format[] = "rgb0";
    size_t stride = kStride;
    int noBlock = 0;
    // Every frame is taken, drawn or not: mpv holds its video thread up to 200 ms on a frame
    // nobody takes, which delays the first sound of every station by that much.
    int skip = m_mode == Mode::Off ? 1 : 0;
    void* target = const_cast<uint32_t*>(surface());
    std::array<mpv_render_param, 7> params{{
        {MPV_RENDER_PARAM_SW_SIZE, size.data()},
        {MPV_RENDER_PARAM_SW_FORMAT, static_cast<void*>(format)},
        {MPV_RENDER_PARAM_SW_STRIDE, &stride},
        {MPV_RENDER_PARAM_SW_POINTER, target},
        {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &noBlock},
        {MPV_RENDER_PARAM_SKIP_RENDERING, &skip},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    }};
    if (api.renderRender(m_context, params.data()) < 0 || skip != 0) {
        return;
    }
    if (m_mode == Mode::Bars) {
        readBars();
    } else {
        readWave();
    }
    Q_EMIT levelsChanged(m_levels);
}

const uint32_t* Visualizer::surface() const
{
    const auto address = reinterpret_cast<uintptr_t>(m_pixels.data());
    return reinterpret_cast<const uint32_t*>((address + kAlign - 1) & ~(uintptr_t(kAlign) - 1));
}

void Visualizer::readBars()
{
    const uint32_t* pixels = surface();
    for (int x = 0; x < kColumns; ++x) {
        int top = kRows;
        for (int y = 0; y < kRows; ++y) {
            if (lit(pixels[(y * kWide) + x])) {
                top = y;
                break;
            }
        }
        m_levels[x] = float(kRows - top) / float(kRows);
    }
}

void Visualizer::readWave()
{
    const uint32_t* pixels = surface();
    for (int x = 0; x < kColumns; ++x) {
        int sum = 0;
        int count = 0;
        for (int y = 0; y < kRows; ++y) {
            if (lit(pixels[(y * kWide) + kColumns + x])) {
                sum += y;
                ++count;
            }
        }
        m_levels[x] = count == 0 ? 0.5F : 1.0F - (float(sum) / float(count)) / float(kRows - 1);
    }
}

} // namespace radiobird::services
