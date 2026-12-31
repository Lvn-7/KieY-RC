#pragma once
#include <QString>
#include <QUuid>
#include <qt_windows.h>

// A local byte pipe lets FFmpeg use an ordinary PCM input or output. Nonblocking
// I/O keeps cancellation bounded even if FFmpeg never opens the other end.
class MediaPipe
{
  public:
    const QString path =
        QStringLiteral("\\\\.\\pipe\\kiey-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const HANDLE handle;
    explicit MediaPipe(DWORD access)
        : handle(CreateNamedPipeW(
              reinterpret_cast<LPCWSTR>(path.utf16()), access | FILE_FLAG_FIRST_PIPE_INSTANCE,
              PIPE_TYPE_BYTE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 65536, 65536, 0, nullptr))
    {
    }
    ~MediaPipe()
    {
        if (handle != INVALID_HANDLE_VALUE)
            CloseHandle(handle);
    }
    MediaPipe(const MediaPipe &) = delete;
    MediaPipe &operator=(const MediaPipe &) = delete;

    bool connected() const
    {
        return ConnectNamedPipe(handle, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED;
    }
};
