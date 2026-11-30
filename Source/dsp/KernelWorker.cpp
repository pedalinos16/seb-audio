#include "KernelWorker.h"
#include <chrono>

namespace peq {
void KernelWorker::start(std::function<void()> job, int intervalMs) {
    stop();
    running = true;
    th = std::thread([this, job = std::move(job), intervalMs] {
        while (running.load()) {
            job();
            std::unique_lock<std::mutex> lk(m);
            cv.wait_for(lk, std::chrono::milliseconds(intervalMs), [this] { return !running.load(); });
        }
    });
}
void KernelWorker::stop() {
    if (!th.joinable()) return;
    { std::lock_guard<std::mutex> lk(m); running = false; }
    cv.notify_all();
    th.join();
}
} // namespace peq
