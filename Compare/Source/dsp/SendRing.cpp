#include "SendRing.h"
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace compare {
uint64_t SendRing::nowMs() noexcept {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
bool SendRing::open() {
    if (sh) return true;
    fd = ::shm_open(kName, O_RDWR | O_CREAT, 0600);
    if (fd < 0) return false;
    struct stat st {}; ::fstat(fd, &st);
    if (st.st_size < off_t(sizeof(Shared)) && ::ftruncate(fd, off_t(sizeof(Shared))) != 0) { ::close(fd); fd = -1; return false; }
    void* p = ::mmap(nullptr, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) { ::close(fd); fd = -1; return false; }
    sh = static_cast<Shared*>(p);
    if (sh->magic.load() != 0x50444C4Eu) { sh->endPos = 0; sh->heartbeatMs = 0; sh->magic = 0x50444C4Eu; }
    return true;
}
void SendRing::close() {
    if (sh) { ::munmap(sh, sizeof(Shared)); sh = nullptr; }
    if (fd >= 0) { ::close(fd); fd = -1; }
}
void SendRing::write(const float* L, const float* R, int n, int64_t pos) noexcept {
    if (!sh) return;
    for (int i = 0; i < n; ++i) { const size_t k = size_t((pos + i) & (kSize - 1)); sh->L[k] = L[i]; sh->R[k] = R ? R[i] : L[i]; }
    sh->endPos.store(pos + n, std::memory_order_release);
    sh->heartbeatMs.store(nowMs(), std::memory_order_release);
}
bool SendRing::connected() const noexcept { return sh && nowMs() - sh->heartbeatMs.load(std::memory_order_acquire) < 500; }
bool SendRing::read(float* L, float* R, int n, int64_t pos) const noexcept {
    if (!connected()) return false;
    const int64_t end = sh->endPos.load(std::memory_order_acquire);
    if (pos + n > end || pos < end - kSize + n) return false;   // not written yet / overwritten
    for (int i = 0; i < n; ++i) { const size_t k = size_t((pos + i) & (kSize - 1)); L[i] = sh->L[k]; R[i] = sh->R[k]; }
    return true;
}
}
