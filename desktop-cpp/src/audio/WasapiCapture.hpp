#pragma once

#include <QThread>

namespace arris {

// All endpoint and packet operations, including COM teardown, run on one thread.
class WasapiCapture final : public QThread {
    Q_OBJECT
public:
    WasapiCapture(bool loopback, int seconds);
    ~WasapiCapture() override;

signals:
    void pcmReady(const QByteArray& pcm);
    void failed(const QString& message);
    void completed();

private:
    void run() override;
    long record();

    const bool m_loopback;
    const int m_seconds;
};

} // namespace arris
