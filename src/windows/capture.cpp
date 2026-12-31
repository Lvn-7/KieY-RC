#include "capture.h"
#include "i18n.h"
#include "recorder.h"
#include <QDateTime>
#include <QTimer>
#include <audioclient.h>
#include <climits>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <wrl/client.h>
// Define the property keys here because some MinGW uuid libraries omit them.
#include <initguid.h>

#include <functiondiscoverykeys_devpkey.h>

using Microsoft::WRL::ComPtr;
namespace
{
struct Apartment {
    const HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~Apartment()
    {
        if (SUCCEEDED(result))
            CoUninitialize();
    }
};

ComPtr<IMMDeviceEnumerator> enumerator()
{
    ComPtr<IMMDeviceEnumerator> devices;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices));
    return devices;
}

QString endpointId(IMMDevice *device)
{
    LPWSTR id = nullptr;
    if (!device || FAILED(device->GetId(&id)))
        return {};
    const QString result = QString::fromWCharArray(id);
    CoTaskMemFree(id);
    return result;
}

qint64 clock100ns()
{
    LARGE_INTEGER ticks, frequency;
    QueryPerformanceCounter(&ticks);
    QueryPerformanceFrequency(&frequency);
    return qRound64(double(ticks.QuadPart) * 1e7 / frequency.QuadPart);
}

CaptureFormat pcmFormat(WAVEFORMATEX *wave)
{
    if (!wave->nChannels || !wave->nSamplesPerSec || wave->nSamplesPerSec > INT_MAX ||
        wave->nBlockAlign != wave->nChannels * (wave->wBitsPerSample / 8))
        return {};
    WORD tag = wave->wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE && wave->cbSize >= 22)
        tag = WORD(reinterpret_cast<WAVEFORMATEXTENSIBLE *>(wave)->SubFormat.Data1);
    QString type;
    if (tag == WAVE_FORMAT_IEEE_FLOAT && wave->wBitsPerSample == 32)
        type = "f32le";
    else if (tag == WAVE_FORMAT_PCM &&
             (wave->wBitsPerSample == 16 || wave->wBitsPerSample == 24 || wave->wBitsPerSample == 32))
        type = QString("s%1le").arg(wave->wBitsPerSample);
    return {type, int(wave->nSamplesPerSec), wave->nChannels, wave->nBlockAlign};
}
} // namespace

QVector<AudioSource> Recorder::sources()
{
    Apartment apartment;
    auto devices = enumerator();
    QVector<AudioSource> sources;
    if (!devices)
        return sources;
    for (auto flow : {eRender, eCapture}) {
        ComPtr<IMMDevice> preferred;
        devices->GetDefaultAudioEndpoint(flow, eConsole, &preferred);
        const QString primary = endpointId(preferred.Get());
        ComPtr<IMMDeviceCollection> list;
        if (FAILED(devices->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &list)))
            continue;
        UINT count = 0;
        list->GetCount(&count);
        for (UINT i = 0; i < count; ++i) {
            ComPtr<IMMDevice> device;
            ComPtr<IPropertyStore> properties;
            if (FAILED(list->Item(i, &device)) || FAILED(device->OpenPropertyStore(STGM_READ, &properties)))
                continue;
            const QString id = endpointId(device.Get());
            PROPVARIANT value{};
            properties->GetValue(PKEY_Device_FriendlyName, &value);
            const QString name = value.vt == VT_LPWSTR ? QString::fromWCharArray(value.pwszVal) : id;
            PropVariantClear(&value);
            if (!id.isEmpty())
                sources.append({id, name, flow == eRender, id == primary});
        }
    }
    return sources;
}

void CaptureTrack::begin(qint64 timestamp)
{
    origin = timestamp;
    startGate.release();
}

void CaptureTrack::cancel()
{
    requestInterruption();
    // A timeout or invalid window can abort setup while the worker waits at the gate.
    startGate.release();
}

void CaptureTrack::run()
{
    Apartment apartment;
    auto devices = enumerator();
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    WAVEFORMATEX *wave = nullptr;
    if (devices && pipe.handle != INVALID_HANDLE_VALUE &&
        SUCCEEDED(devices->GetDevice(reinterpret_cast<LPCWSTR>(id.utf16()), &device)) &&
        SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                   reinterpret_cast<void **>(client.GetAddressOf()))) &&
        SUCCEEDED(client->GetMixFormat(&wave))) {
        if (SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, monitor ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0,
                                         1000000, 0, wave, nullptr)) &&
            SUCCEEDED(client->GetService(IID_PPV_ARGS(&capture))))
            format = pcmFormat(wave);
        CoTaskMemFree(wave);
    }
    if (format.type.isEmpty()) {
        emit failed(
            i18n::text("无法打开音频设备，请刷新设备并检查麦克风权限。",
                       "Could not open audio device. Refresh devices and check microphone permissions."));
        return;
    }
    emit initialized();
    // Both clients must be ready before choosing the segment's time origin. Opening
    // one slow endpoint must not add silent pre-roll to the other or to the video.
    startGate.acquire();
    if (isInterruptionRequested() || !origin)
        return;
    if (FAILED(client->Start())) {
        emit failed(i18n::text("无法启动音频采集，请检查所选设备和录音权限。",
                               "Could not start audio capture. Check the device and recording permissions."));
        return;
    }

    // Place each device packet on the same performance-counter timeline.
    // Loopback delivers no packets on idle speakers. Emit timed silence
    // after a short grace period so the encoder can start and keep moving.
    qint64 cursor = 0;
    QByteArray pending;
    const qint64 maxBytes = qMin<qint64>(15LL * format.rate * format.stride, 64LL * 1024 * 1024);
    auto frameAt = [&](qint64 time) { return qRound64((time - origin) * (format.rate / 1e7)); };
    auto silenceTo = [&](qint64 frame) {
        if (frame > cursor) {
            const qint64 bytes = (frame - cursor) * format.stride;
            if (bytes > maxBytes - pending.size())
                return false;
            pending.append(QByteArray(int(bytes), 0));
            cursor = frame;
        }
        return true;
    };
    bool lost = false;
    qint64 endpointLead = 0;
    bool calibrated = false;
    bool connected = false;
    while (!isInterruptionRequested()) {
        BYTE *data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        UINT64 timestamp = 0;
        const HRESULT hr = capture->GetBuffer(&data, &frames, &flags, nullptr, &timestamp);
        if (FAILED(hr)) {
            lost = true;
            break;
        }
        const qint64 ticks = clock100ns();
        const qint64 now = frameAt(ticks);
        if (hr == S_OK && frames) {
            qint64 first;
            if ((flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) || timestamp > UINT64(ticks + 10000000) ||
                timestamp + 10000000 < UINT64(ticks)) {
                // Several queued packets may be drained in one poll. A missing timestamp
                // must not place all of them at the same position.
                const bool continuous = cursor && !(flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) &&
                                        qAbs(now - cursor) < format.rate / 20;
                first = continuous ? cursor : now - frames;
            } else {
                first = frameAt(qint64(timestamp));
                // Some render drivers timestamp loopback for a future speaker
                // presentation (Bluetooth / audio enhancements). Align those
                // packets to mixer capture time once, retaining device pacing.
                if (!calibrated || (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)) {
                    endpointLead = monitor && first > now ? first - (now - frames) : 0;
                    calibrated = true;
                }
                first -= endpointLead;
            }
            // Ignore sub-millisecond timestamp jitter between contiguous packets.
            if (!(flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) &&
                qAbs(first - cursor) < format.rate / 1000)
                first = cursor;
            const int skip = int(qBound<qint64>(0, cursor - first, frames));
            const qint64 bytes = (qint64(frames) - skip) * format.stride;
            const bool room = silenceTo(first) && bytes <= maxBytes - pending.size();
            if (room && bytes) {
                if (flags & AUDCLNT_BUFFERFLAGS_SILENT)
                    pending.append(QByteArray(int(bytes), 0));
                else
                    pending.append(reinterpret_cast<const char *>(data) + skip * format.stride, int(bytes));
                cursor += frames - skip;
            }
            // Release every acquired packet, including on queue overflow or suspend.
            if (FAILED(capture->ReleaseBuffer(frames)) || !room) {
                lost = true;
                break;
            }
        } else if (!silenceTo(now - format.rate / 10)) {
            lost = true;
            break;
        }
        if (!connected)
            connected = pipe.connected();
        if (connected && !pending.isEmpty()) {
            DWORD written = 0;
            const auto size = DWORD(qMin<qsizetype>(65536, pending.size()));
            if (WriteFile(pipe.handle, pending.constData(), size, &written, nullptr)) {
                // PIPE_NOWAIT can accept only part of a byte stream, or no bytes at all.
                pending.remove(0, int(written));
            } else {
                const DWORD error = GetLastError();
                if (error == ERROR_PIPE_LISTENING)
                    connected = false;
                else {
                    // FFmpeg closes its end during normal shutdown and NVENC retries.
                    if (error != ERROR_BROKEN_PIPE && error != ERROR_NO_DATA &&
                        error != ERROR_PIPE_NOT_CONNECTED)
                        lost = true;
                    break;
                }
            }
        }
        if (hr != S_OK || !frames)
            Sleep(3);
    }
    if (lost) {
        emit failed(
            i18n::text("音频设备已断开或录制进程无响应。", "Audio device disconnected or recorder stalled."));
        if (connected)
            DisconnectNamedPipe(pipe.handle);
    }
    client->Stop();
}

WindowsCapture::~WindowsCapture()
{
    for (auto &stream : streams)
        stream->cancel();
    for (auto &stream : streams) {
        if (stream->wait(250))
            continue;
        // A stalled driver can outlive the segment. The worker owns its COM objects and
        // pipe and never calls back into the recorder directly.
        auto *retired = stream.release();
        connect(retired, &QThread::finished, retired, &QObject::deleteLater);
        if (retired->isFinished())
            retired->deleteLater();
    }
}

void WindowsCapture::prepare(const Capture &c, std::function<void()> ready,
                             std::function<void(QString)> failed)
{
    for (bool monitor : {true, false}) {
        const auto id = monitor ? c.system : c.mic;
        if (id.isEmpty())
            continue;
        ++opening;
        auto *stream = streams.emplace_back(std::make_unique<CaptureTrack>(id, monitor)).get();
        connect(
            stream, &CaptureTrack::initialized, this,
            [this, ready] {
                if (--opening == 0)
                    ready();
            },
            Qt::QueuedConnection);
        connect(stream, &CaptureTrack::failed, this, failed, Qt::QueuedConnection);
        stream->start();
    }
    if (!opening) {
        ready();
        return;
    }
    QTimer::singleShot(5000, this, [this, failed] {
        if (opening)
            failed(i18n::text("音频设备启动超时，请刷新设备后重试。",
                              "Audio device startup timed out. Refresh devices and try again."));
    });
}

QString WindowsCapture::inputs(const Capture &c, QStringList &args, int &tracks, QString &filter)
{
    // Keep input options compatible with FFmpeg builds that restrict -thread_queue_size.
    args = QStringList{"-hide_banner", "-loglevel",
                       "error",        "-nostats",
                       "-progress",    "pipe:1",
                       "-copyts",      "-n",
                       "-probesize",   "32",
                       "-f",           "gdigrab",
                       "-framerate",   QString::number(c.fps),
                       "-draw_mouse",  c.cursor ? "1" : "0",
                       "-video_size",  QString("%1x%2").arg(c.rect.width()).arg(c.rect.height())};
    if (c.window)
        args << "-i" << QString("hwnd=0x%1").arg(c.window, 0, 16);
    else
        args << "-offset_x" << QString::number(c.rect.x()) << "-offset_y" << QString::number(c.rect.y())
             << "-i" << "desktop";
    for (const auto &stream : streams) {
        const auto &format = stream->format;
        args << "-probesize" << "32" << "-analyzeduration" << "1"
             << "-f" << format.type << "-ar" << QString::number(format.rate) << "-ac"
             << QString::number(format.channels) << "-i" << stream->pipe.path;
        ++tracks;
    }
    args << "-map" << "0:v";
    for (int i = 1; i <= tracks; ++i)
        args << "-map" << QString("%1:a").arg(i);

    // The window may change during the countdown or a pause. Stream-copy concatenation
    // requires the original size, and gdigrab would silently crop a larger window.
    if (c.window) {
        const auto window = reinterpret_cast<HWND>(c.window);
        RECT rect{};
        if (!IsWindowVisible(window) || IsIconic(window) || !GetClientRect(window, &rect))
            return i18n::text("目标窗口已关闭或最小化，请重新选择。",
                              "The window was closed or minimized. Select a window again.");
        if (rect.right != c.rect.width() || rect.bottom != c.rect.height())
            return i18n::text("目标窗口尺寸已改变，请重新选择。",
                              "The window size changed. Select the window again.");
    }

    const qint64 origin = clock100ns();
    const QString epoch = QString::number(QDateTime::currentMSecsSinceEpoch());
    filter = "setpts=PTS-" + epoch + "/1000/TB,pad=ceil(iw/2)*2:ceil(ih/2)*2";
    for (const auto &stream : streams)
        stream->begin(origin);
    return {};
}
