#pragma once

#include <QApplication>
#include <QFileOpenEvent>
#include <QTimer>

#include <functional>
#include <utility>

namespace arris {

// Finder may hand us files before the main window has finished constructing.
class MacApplication final : public QApplication {
public:
    using QApplication::QApplication;
    std::function<void(const QStringList&)> open;

    void flush() {
        if (!open || pending.isEmpty()) return;
        const auto files = std::exchange(pending, QStringList{});
        open(files);
    }

protected:
    bool event(QEvent* e) override {
        if (e->type() != QEvent::FileOpen) return QApplication::event(e);
        const auto url = static_cast<QFileOpenEvent*>(e)->url();
        if (!url.isLocalFile()) return false;
        pending.append(url.toLocalFile());
        QTimer::singleShot(0, this, &MacApplication::flush);
        return true;
    }

private:
    QStringList pending;
};

} // namespace arris
