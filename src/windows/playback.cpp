#include "playback.h"
#include "pipe.h"
#include <array>
#include <atomic>
#include <mmsystem.h>
#include <system_error>
#include <thread>

struct WindowsPlayback::Output {
    MediaPipe pipe{PIPE_ACCESS_INBOUND};
    HWAVEOUT device = nullptr;
    std::atomic_bool stopping{false}, pictureReady{false}, done{false};
    std::thread thread;

    struct Block {
        std::array<char, 3840> samples{}; // 20 ms of stereo s16 at 48 kHz
        WAVEHDR header{};
    };
    std::array<Block, 4> blocks;

    ~Output()
    {
        stopping = true;
        if (thread.joinable())
            thread.join();
        if (device) {
            waveOutReset(device);
            for (auto &block : blocks)
                if (block.header.dwFlags & WHDR_PREPARED)
                    waveOutUnprepareHeader(device, &block.header, sizeof(WAVEHDR));
            waveOutClose(device);
        }
    }

    bool waitForBuffer(const WAVEHDR &header) const
    {
        // Even a full queue lasts only 80 ms. A stalled device must not leave
        // the decoder blocked on a full pipe indefinitely.
        const auto since = GetTickCount64();
        while (!stopping && (header.dwFlags & WHDR_INQUEUE)) {
            if (GetTickCount64() - since >= 500)
                return false;
            Sleep(2);
        }
        return !stopping;
    }

    void play()
    {
        // A very short clip can already have closed its writer between polls.
        // In that case ReadFile can still retrieve the buffered PCM.
        while (!stopping && !pipe.connected() && GetLastError() == ERROR_PIPE_LISTENING)
            Sleep(2);
        size_t index = 0;
        DWORD used = 0;
        bool eof = false;
        while (!stopping) {
            auto &block = blocks[index];
            auto &h = block.header;
            if (!waitForBuffer(h))
                break;
            DWORD received = 0;
            const bool read = ReadFile(pipe.handle, block.samples.data() + used,
                                       DWORD(block.samples.size()) - used, &received, nullptr);
            const DWORD error = read ? ERROR_SUCCESS : GetLastError();
            used += received;
            const bool closed = error != ERROR_SUCCESS && error != ERROR_NO_DATA;
            if (used == block.samples.size() || (closed && used >= 4)) {
                // Start with the picture, but keep draining if FFmpeg writes
                // enough audio to fill the pipe before its first video frame.
                if (!pictureReady) {
                    const auto since = GetTickCount64();
                    while (!stopping && !pictureReady && GetTickCount64() - since < 100)
                        Sleep(2);
                    pictureReady = true;
                }
                h.dwBufferLength = used & ~3u;
                if (stopping || waveOutWrite(device, &h, sizeof(h)) != MMSYSERR_NOERROR)
                    break;
                used = 0;
                index = (index + 1) % blocks.size();
            }
            if (closed) {
                eof = error == ERROR_BROKEN_PIPE;
                break;
            }
            if (!received)
                Sleep(2);
        }
        // A device error must also wake FFmpeg if its next write is blocked.
        DisconnectNamedPipe(pipe.handle);
        // On natural EOF allow the queued tail to play. Seeking and pausing
        // interrupt it immediately via the owner's cancellation flag.
        if (eof)
            for (const auto &block : blocks)
                if (!waitForBuffer(block.header))
                    break;
        done = true;
    }
};

WindowsPlayback::WindowsPlayback() = default;
WindowsPlayback::~WindowsPlayback() = default;

QString WindowsPlayback::open()
{
    auto next = std::make_unique<Output>();
    WAVEFORMATEX pcm{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
    if (next->pipe.handle == INVALID_HANDLE_VALUE ||
        waveOutOpen(&next->device, WAVE_MAPPER, &pcm, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
        return {};
    // Launch FFmpeg with audio only after all four buffers are usable.
    for (auto &block : next->blocks) {
        block.header.lpData = block.samples.data();
        block.header.dwBufferLength = DWORD(block.samples.size());
        if (waveOutPrepareHeader(next->device, &block.header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
            return {};
    }
    try {
        next->thread = std::thread(&Output::play, next.get());
    } catch (const std::system_error &) {
        return {};
    }
    output = std::move(next);
    return output->pipe.path;
}

void WindowsPlayback::start()
{
    if (output)
        output->pictureReady = true;
}

qint64 WindowsPlayback::elapsed(qint64 wallMs) const
{
    if (finished())
        return wallMs;
    MMTIME pos{};
    pos.wType = TIME_SAMPLES;
    if (waveOutGetPosition(output->device, &pos, sizeof(pos)) != MMSYSERR_NOERROR ||
        pos.wType != TIME_SAMPLES)
        return wallMs;
    // The decoder supplies both outputs. Limit waiting if it must write
    // additional video frames before the next batch of audio can arrive.
    return qMax(wallMs - 150, qRound64(pos.u.sample / 48.));
}

bool WindowsPlayback::finished() const
{
    return !output || output->done;
}
