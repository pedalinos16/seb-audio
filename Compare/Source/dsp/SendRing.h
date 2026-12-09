#pragma once
#include <atomic>
#include <cstdint>

namespace compare {
// Cross-plugin (and cross-process) audio hand-over for the send companion: a named shared-memory ring (POSIX shm; on Windows a named file mapping) indexed by the
// host timeline position. The send plugin writes the audio at its position; Compare (later in the chain, same render
// cycle) reads the same positions. Stale (no write for 500 ms) = not connected. One send at a time.
class SendRing {
public:
    static constexpr int kSize = 1 << 18;           // ~5.5 s at 48 kHz
    static constexpr const char* kName = "/sbau_cmp_send1";
    ~SendRing() { close(); }
    bool open();                                    // creates the segment when it does not exist
    void close();
    bool isOpen() const noexcept { return sh != nullptr; }
    void write(const float* L, const float* R, int n, int64_t hostPos) noexcept;
    bool read(float* L, float* R, int n, int64_t hostPos) const noexcept;   // false = no (fresh) send for these positions
    bool connected() const noexcept;
    static uint64_t nowMs() noexcept;
private:
    struct Shared {
        std::atomic<uint32_t> magic; std::atomic<int64_t> endPos; std::atomic<uint64_t> heartbeatMs;
        float L[kSize], R[kSize];
    };
    Shared* sh = nullptr; int fd = -1;
    void* handle = nullptr;   // Windows: mapping handle, kept open while mapped (the name lives only as long as a handle)
};
}
