#include "stallwatch.h"

#include <QElapsedTimer>
#include <QTimer>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <execinfo.h>
#include <mutex>
#include <pthread.h>
#include <thread>
#include <cstring>
#include <unistd.h>

namespace
{
constexpr int BeatInterval = 100; // ms
// ms; LUMEN_STALL_MS lowers it to find smaller hitches.
const int StallThreshold = qEnvironmentVariableIsSet("LUMEN_STALL_MS") ? qEnvironmentVariableIntValue("LUMEN_STALL_MS") : 400;

pthread_t guiThread;
QElapsedTimer uptime;
std::atomic<qint64> lastBeat{0};
std::atomic<bool> armed{false};
std::mutex mutex;
std::condition_variable wake;
QTimer *beat = nullptr;

void writeText(const char *text)
{
    const ssize_t ignored = write(STDERR_FILENO, text, strlen(text));
    Q_UNUSED(ignored);
}

// Runs on the GUI thread, interrupted wherever it is stuck.
void dumpBacktrace(int)
{
    void *frames[64];
    const int count = backtrace(frames, 64);
    writeText("lumen: GUI thread is stuck here:\n");
    backtrace_symbols_fd(frames, count, STDERR_FILENO);
}

void watch()
{
    bool reported = false;
    for (;;) {
        {
            std::unique_lock lock(mutex);
            wake.wait(lock, [] { return armed.load(); });
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(BeatInterval));
        if (!armed)
            continue;
        const qint64 late = uptime.elapsed() - lastBeat;
        if (late > StallThreshold && !reported) {
            reported = true;
            std::fprintf(stderr, "lumen: GUI thread stalled for %lld ms\n", static_cast<long long>(late));
            pthread_kill(guiThread, SIGUSR2);
        } else if (late <= BeatInterval * 2 && reported) {
            reported = false;
            std::fprintf(stderr, "lumen: GUI thread running again\n");
        }
    }
}
} // namespace

void StallWatch::install()
{
    guiThread = pthread_self();
    uptime.start();
    void *warm[1];
    backtrace(warm, 1); // loads libgcc now; loading it inside the handler is unsafe
    struct sigaction action = {};
    action.sa_handler = dumpBacktrace;
    action.sa_flags = SA_RESTART;
    sigaction(SIGUSR2, &action, nullptr);
    beat = new QTimer;
    beat->setInterval(BeatInterval);
    QObject::connect(beat, &QTimer::timeout, [] { lastBeat = uptime.elapsed(); });
    std::thread(watch).detach();
}

void StallWatch::setArmed(bool on)
{
    if (!beat || armed == on)
        return;
    lastBeat = uptime.elapsed();
    if (on)
        beat->start();
    else
        beat->stop();
    {
        std::lock_guard lock(mutex);
        armed = on;
    }
    wake.notify_one();
}
