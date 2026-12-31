#pragma once
#include <QString>
#include <memory>

class WindowsPlayback
{
  public:
    WindowsPlayback();
    ~WindowsPlayback();
    QString open();
    void start();
    qint64 elapsed(qint64 wallMs) const;
    bool finished() const;

  private:
    struct Output;
    std::unique_ptr<Output> output;
};
