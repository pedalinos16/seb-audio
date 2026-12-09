#include "SharedBus.h"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <new>
#include <random>
#include <thread>
#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#else
 #include <fcntl.h>
 #include <signal.h>
 #include <sys/mman.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

namespace maskcore::bus {

static_assert(std::atomic<uint64_t>::is_always_lock_free && std::atomic<uint32_t>::is_always_lock_free
              && std::atomic<int64_t>::is_always_lock_free, "shared-memory atomics must be lock-free");

Priority autoPriority(const std::string& name) noexcept {
    std::string n; n.reserve(name.size() + 2); n += ' ';
    for (char c : name) n += char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : (c == '_' || c == '-' || c == '.') ? ' ' : c);
    n += ' ';
    auto has = [&](const char* w) { return n.find(w) != std::string::npos; };
    // backing / doubled vocals and ambience first (their names often contain "vox" or "vocal" too)
    for (const char* w : { "backing", "bvox", " bv ", "bgv", "bvs", "choir", "harmon", "double", "dbl", "ooh", "aah", " pad", "pads ",
                           "ambi", "atmo", "drone", "texture", "room", "verb", " fx", "sfx", "noise", "riser", "sweep" })
        if (has(w)) return Priority::Background;
    for (const char* w : { "lead", "vox", "vocal", "voc ", " vo ", "voice", "sing", "rap ", "lyric", "solo" })
        if (has(w)) return Priority::Lead;
    return Priority::Normal;
}

#ifdef _WIN32
int64_t monotonicNs() noexcept {   // QueryPerformanceCounter: system-wide, the same in every process
    static const int64_t freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return int64_t(f.QuadPart); }();
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    const int64_t t = int64_t(c.QuadPart);
    return (t / freq) * 1000000000LL + (t % freq) * 1000000000LL / freq;
}

bool processAlive(int pid) noexcept {
    if (pid <= 0) return false;
    HANDLE h = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (!h) return ::GetLastError() == ERROR_ACCESS_DENIED;   // exists, but belongs to someone we may not inspect
    DWORD code = 0;
    const bool alive = ::GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    ::CloseHandle(h);
    return alive;
}

int currentPid() noexcept { return int(::GetCurrentProcessId()); }

static std::string tempDir() {
    char b[MAX_PATH + 1] {}; const DWORD n = ::GetTempPathA(MAX_PATH + 1, b);
    std::string path = n > 0 && n <= MAX_PATH ? std::string(b, n) : std::string(".\\");
    if (path.back() != '\\' && path.back() != '/') path += '\\';
    return path;
}
#else
int64_t monotonicNs() noexcept {
    timespec ts {}; clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

bool processAlive(int pid) noexcept {
    if (pid <= 0) return false;
    return ::kill(pid, 0) == 0 || errno == EPERM;
}

int currentPid() noexcept { return int(::getpid()); }

static std::string tempDir() {
    const char* tmp = std::getenv("TMPDIR");
    std::string path = std::string(tmp && *tmp ? tmp : "/tmp");
    if (path.back() != '/') path += '/';
    return path;
}
#endif

static std::string fallbackPath(const std::string& regionName) { return tempDir() + "reveal_bus_" + regionName.substr(1) + ".map"; }

std::string SharedBus::regionName(const std::string& group) {
    uint32_t h = 2166136261u;                       // FNV-1a
    for (unsigned char c : group) { h ^= c; h *= 16777619u; }
    char b[32]; std::snprintf(b, sizeof b, "/rvb%u_%08x", kVersion, h);
    return b;
}

#ifdef _WIN32
// Named file mapping in the session namespace ("Local\\"): zero-filled when created, lives as long as one process has it
// mapped. Fallback: a mapping of a file in the temp directory.
bool SharedBus::open(const std::string& group, bool forceFile) {
    close();
    const std::string nm = regionName(group);
    const DWORD bytes = DWORD(sizeof(Region));
    HANDLE map = nullptr;
    if (!forceFile) {
        map = ::CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, bytes, ("Local\\" + nm.substr(1)).c_str());
        if (map) { be = Backend::Shm; where = "shm:Local\\" + nm.substr(1); }
    }
    if (!map) {   // memory-mapped file fallback
        const std::string path = fallbackPath(nm);
        HANDLE f = ::CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) { be = Backend::None; return false; }
        map = ::CreateFileMappingA(f, nullptr, PAGE_READWRITE, 0, bytes, nullptr);   // grows the file (zero-filled)
        ::CloseHandle(f);
        if (!map) { be = Backend::None; return false; }
        be = Backend::File; where = "file:" + path;
    }
    void* p = ::MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, bytes);
    // keep the handle while mapped: a named mapping leaves the namespace when its last handle closes (even with views
    // still mapped), and then the next instance would create a separate region instead of joining this one
    const bool ok = p && adopt(p);
    if (!ok) { ::CloseHandle(map); be = Backend::None; reg = nullptr; return false; }
    osHandle = map;
    return true;
}

static void unmapRegion(void* p, size_t) { ::UnmapViewOfFile(p); }

void SharedBus::removeRegion(const std::string& group) { ::DeleteFileA(fallbackPath(regionName(group)).c_str()); }
#else
bool SharedBus::open(const std::string& group, bool forceFile) {
    close();
    const std::string nm = regionName(group);
    int fd = -1;
    if (!forceFile) {
        fd = ::shm_open(nm.c_str(), O_RDWR | O_CREAT | O_EXCL, 0600);
        if (fd < 0 && errno == EEXIST) fd = ::shm_open(nm.c_str(), O_RDWR, 0600);
        if (fd >= 0) { be = Backend::Shm; where = "shm:" + nm; }
    }
    if (fd < 0) {   // memory-mapped file fallback
        const std::string path = fallbackPath(nm);
        fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_EXCL, 0600);
        if (fd < 0 && errno == EEXIST) fd = ::open(path.c_str(), O_RDWR, 0600);
        if (fd < 0) { be = Backend::None; return false; }
        be = Backend::File; where = "file:" + path;
    }
    const size_t bytes = sizeof(Region);
    struct stat st {};
    void* p = MAP_FAILED;
    if (::fstat(fd, &st) == 0 && (size_t(st.st_size) >= bytes || ::ftruncate(fd, off_t(bytes)) == 0))   // new region: zero-filled
        p = ::mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    ::close(fd);
    const bool ok = p != MAP_FAILED && adopt(p);
    if (!ok) { be = Backend::None; reg = nullptr; }
    return ok;
}

static void unmapRegion(void* p, size_t bytes) { ::munmap(p, bytes); }

void SharedBus::removeRegion(const std::string& group) {
    const std::string nm = regionName(group);
    ::shm_unlink(nm.c_str());
    ::unlink(fallbackPath(nm).c_str());
}
#endif

bool SharedBus::adopt(void* p) {
    const size_t bytes = sizeof(Region);
    reg = static_cast<Region*>(p);
    // initialise once: the zero-filled region is a valid "all slots free" state for the atomics; the creator (or the
    // first process to see state 0) writes the header
    uint32_t expect = 0;
    if (reg->initState.compare_exchange_strong(expect, 1)) {
        reg->magic = kMagic; reg->version = kVersion; reg->slots = kSlots; reg->ring = kRing; reg->bytes = bytes;
        reg->initState.store(2, std::memory_order_release);
    } else {
        for (int i = 0; i < 2000 && reg->initState.load(std::memory_order_acquire) != 2; ++i)
            std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    if (reg->magic != kMagic || reg->version != kVersion || reg->bytes != bytes) { unmapRegion(reg, bytes); reg = nullptr; return false; }
    return true;
}

void SharedBus::close() {
    release();
    if (reg) { unmapRegion(reg, sizeof(Region)); reg = nullptr; }
#ifdef _WIN32
    if (osHandle) { ::CloseHandle(osHandle); osHandle = nullptr; }
#endif
    be = Backend::None;
}

int SharedBus::claim(const std::string& name, Role role, uint32_t colour, double sampleRate, double hopMs, int priority) {
    if (!reg) return -1;
    release();
    std::random_device rd;
    const uint64_t t = (uint64_t(uint32_t(currentPid())) << 32) | (uint64_t(rd()) & 0xffffffffu) | 1u;
    const int64_t now = monotonicNs();
    for (int pass = 0; pass < 2; ++pass)
        for (int s = 0; s < kSlots; ++s) {
            auto& sl = reg->slot[s];
            uint64_t cur = sl.owner.load(std::memory_order_acquire);
            const bool dead = cur != 0 && (now - sl.heartbeatNs.load() > kDeadMs * 1000000LL || !processAlive(sl.pid));
            if (!(cur == 0 || (pass == 1 && dead))) continue;
            if (!sl.owner.compare_exchange_strong(cur, t)) continue;
            mine = s; tok = t;
            sl.written.store(0, std::memory_order_release);
            sl.unmaskSeq.store(0, std::memory_order_release);   // the previous owner's state is not ours
            sl.heartbeatNs.store(now, std::memory_order_release);
            sl.infoSeq.fetch_add(1, std::memory_order_acq_rel);
            sl.pid = int32_t(currentPid()); sl.sampleRate = float(sampleRate); sl.hopMs = float(hopMs);
            sl.infoSeq.fetch_add(1, std::memory_order_acq_rel);
            setInfo(name, role, colour, priority);
            return s;
        }
    return -1;
}

void SharedBus::release() {
    if (reg && mine >= 0) {
        uint64_t t = tok;
        reg->slot[mine].owner.compare_exchange_strong(t, 0);
    }
    mine = -1; tok = 0;
}

void SharedBus::heartbeat() noexcept {
    if (reg && mine >= 0 && reg->slot[mine].owner.load(std::memory_order_relaxed) == tok)
        reg->slot[mine].heartbeatNs.store(monotonicNs(), std::memory_order_release);
}

void SharedBus::setInfo(const std::string& name, Role role, uint32_t colour, int priority) noexcept {
    if (!reg || mine < 0) return;
    auto& sl = reg->slot[mine];
    sl.infoSeq.fetch_add(1, std::memory_order_acq_rel);   // odd: writing
    std::atomic_thread_fence(std::memory_order_release);
    std::memset(sl.name, 0, kNameLen);
    std::memcpy(sl.name, name.data(), std::min<size_t>(name.size(), kNameLen - 1));
    sl.role = int32_t(role); sl.colour = colour;
    sl.priority = priority >= 0 && priority <= 2 ? int32_t(priority) : int32_t(autoPriority(name));
    std::atomic_thread_fence(std::memory_order_release);
    sl.infoSeq.fetch_add(1, std::memory_order_acq_rel);   // even: done
}

void SharedBus::publish(const AnalysisFrame& f, int64_t host, bool playing, int64_t wallNs, bool scConnected, float scLevelDb) noexcept {
    if (!reg || mine < 0) return;
    auto& sl = reg->slot[mine];
    if (sl.owner.load(std::memory_order_relaxed) != tok) { mine = -1; return; }   // slot was reclaimed (we were dead)
    const uint64_t idx = sl.written.load(std::memory_order_relaxed);
    auto& e = sl.ring[idx % kRing];
    const uint32_t s0 = e.seq.load(std::memory_order_relaxed);
    e.seq.store(s0 + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    e.flags = (playing ? 1u : 0u) | (scConnected ? 2u : 0u); e.index = idx; e.host = host; e.wallNs = wallNs; e.levelDb = f.levelDb;
    e.scLevelDb = scLevelDb;
    e.nch = std::min(f.nch, kFrameChannels);
    std::memcpy(e.E, f.E, sizeof(float) * size_t(e.nch));
    std::memcpy(e.tonality, f.tonality, sizeof(float) * size_t(e.nch));
    std::atomic_thread_fence(std::memory_order_release);
    e.seq.store(s0 + 2, std::memory_order_release);
    sl.written.store(idx + 1, std::memory_order_release);
    sl.heartbeatNs.store(monotonicNs(), std::memory_order_release);
}

int SharedBus::list(InstanceInfo* out, int maxOut, bool includeSelf) const {
    if (!reg) return 0;
    int n = 0; const int64_t now = monotonicNs();
    for (int s = 0; s < kSlots && n < maxOut; ++s) {
        const auto& sl = reg->slot[s];
        const uint64_t own = sl.owner.load(std::memory_order_acquire);
        if (own == 0 || (!includeSelf && s == mine)) continue;
        InstanceInfo inf;
        for (int tries = 0; tries < 8; ++tries) {   // consistent copy of the info fields
            const uint32_t a = sl.infoSeq.load(std::memory_order_acquire);
            if (a & 1u) continue;
            inf.pid = sl.pid; inf.role = Role(sl.role); inf.colour = sl.colour; inf.priority = Priority(std::clamp(sl.priority, 0, 2)); inf.sampleRate = sl.sampleRate; inf.hopMs = sl.hopMs;
            char nm[kNameLen]; std::memcpy(nm, sl.name, kNameLen); nm[kNameLen - 1] = 0; inf.name = nm;
            std::atomic_thread_fence(std::memory_order_acquire);
            if (sl.infoSeq.load(std::memory_order_acquire) == a) break;
        }
        inf.slot = s; inf.owner = own; inf.written = sl.written.load(std::memory_order_acquire);
        inf.heartbeatAgeMs = (now - sl.heartbeatNs.load(std::memory_order_acquire)) / 1000000LL;
        inf.alive = inf.heartbeatAgeMs < kDeadMs && processAlive(inf.pid);
        out[n++] = inf;
    }
    return n;
}

int SharedBus::read(int s, uint64_t owner, uint64_t* cursor, FrameCopy* out, int maxOut) const {
    if (!reg || s < 0 || s >= kSlots) return 0;
    const auto& sl = reg->slot[s];
    if (sl.owner.load(std::memory_order_acquire) != owner) return 0;
    const uint64_t w = sl.written.load(std::memory_order_acquire);
    if (*cursor > w) *cursor = w;                       // writer restarted
    if (w - *cursor > uint64_t(kRing - 2)) *cursor = w - uint64_t(kRing - 2);   // overwritten: skip ahead
    int n = 0;
    while (*cursor < w && n < maxOut) {
        const auto& e = sl.ring[*cursor % kRing];
        bool ok = false;
        for (int tries = 0; tries < 4 && !ok; ++tries) {
            const uint32_t a = e.seq.load(std::memory_order_acquire);
            if (a & 1u) continue;
            FrameCopy& c = out[n];
            c.index = e.index; c.host = e.host; c.wallNs = e.wallNs; c.playing = (e.flags & 1u) != 0; c.levelDb = e.levelDb;
            c.scConnected = (e.flags & 2u) != 0; c.scLevelDb = e.scLevelDb;
            c.nch = std::clamp(e.nch, 0, kFrameChannels);
            std::memcpy(c.E, e.E, sizeof(float) * size_t(c.nch));
            std::memcpy(c.tonality, e.tonality, sizeof(float) * size_t(c.nch));
            std::atomic_thread_fence(std::memory_order_acquire);
            ok = e.seq.load(std::memory_order_acquire) == a && c.index == *cursor;
        }
        ++*cursor;
        if (ok) ++n;
    }
    return n;
}

bool SharedBus::sendCommand(int s, uint64_t owner, const Command& c) noexcept {
    if (!reg || s < 0 || s >= kSlots) return false;
    auto& sl = reg->slot[s];
    if (sl.owner.load(std::memory_order_acquire) != owner) return false;
    sl.cmdSeq.fetch_add(1, std::memory_order_acq_rel);   // odd: writing
    std::atomic_thread_fence(std::memory_order_release);
    const float v[8] = { c.mode, c.freqLo, c.freqHi, c.maxCut, c.amount, c.sensitivity, float(c.kind), float(c.from) };
    std::memcpy(sl.cmd, v, sizeof v);
    std::atomic_thread_fence(std::memory_order_release);
    sl.cmdSeq.fetch_add(1, std::memory_order_acq_rel);   // even: complete
    return true;
}

bool SharedBus::pollCommand(Command& c, uint32_t& lastSeq) noexcept {
    if (!reg || mine < 0) return false;
    auto& sl = reg->slot[mine];
    const uint32_t a = sl.cmdSeq.load(std::memory_order_acquire);
    if ((a & 1u) || a == lastSeq) return false;
    float v[8]; std::memcpy(v, sl.cmd, sizeof v);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (sl.cmdSeq.load(std::memory_order_acquire) != a) return false;
    const bool first = lastSeq == 0xffffffffu;   // first poll after claiming: just synchronise
    lastSeq = a;
    if (first) return false;
    c.mode = v[0]; c.freqLo = v[1]; c.freqHi = v[2]; c.maxCut = v[3]; c.amount = v[4]; c.sensitivity = v[5];
    c.kind = int(v[6]); c.from = int(v[7]);
    return true;
}

void SharedBus::publishUnmask(const UnmaskState& u) noexcept {
    if (!reg || mine < 0) return;
    auto& sl = reg->slot[mine];
    sl.unmaskSeq.fetch_add(1, std::memory_order_acq_rel);   // odd: writing
    std::atomic_thread_fence(std::memory_order_release);
    const float v[8] = { u.mode, u.freqLo, u.freqHi, u.maxCut, u.amount, u.nowDb, float(u.flags), float(u.from) };
    std::memcpy(sl.unmask, v, sizeof v);
    std::atomic_thread_fence(std::memory_order_release);
    sl.unmaskSeq.fetch_add(1, std::memory_order_acq_rel);   // even: complete
}

bool SharedBus::unmaskState(int s, uint64_t owner, UnmaskState& u) const noexcept {
    if (!reg || s < 0 || s >= kSlots) return false;
    const auto& sl = reg->slot[s];
    if (sl.owner.load(std::memory_order_acquire) != owner) return false;
    for (int tries = 0; tries < 4; ++tries) {
        const uint32_t a = sl.unmaskSeq.load(std::memory_order_acquire);
        if (a == 0) return false;
        if (a & 1u) continue;
        float v[8]; std::memcpy(v, sl.unmask, sizeof v);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (sl.unmaskSeq.load(std::memory_order_acquire) != a) continue;
        u.mode = v[0]; u.freqLo = v[1]; u.freqHi = v[2]; u.maxCut = v[3]; u.amount = v[4]; u.nowDb = v[5];
        u.flags = uint32_t(v[6]); u.from = int(v[7]);
        return true;
    }
    return false;
}

void SharedBus::setSettings(const Settings& st) noexcept {
    if (!reg) return;
    uint32_t a = reg->setSeq.load(std::memory_order_acquire);
    if (a & 1u) ++a;                                   // never leave it odd
    reg->setSeq.store(a + 1, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_release);
    const float v[5] = { st.model, st.levelMode, st.listening, st.calMonitors, st.calHeadphones };
    std::memcpy(reg->settings, v, sizeof v);
    std::atomic_thread_fence(std::memory_order_release);
    reg->setSeq.store(a + 2, std::memory_order_release);
}

bool SharedBus::settings(Settings& st, uint32_t& seq) const noexcept {
    if (!reg) return false;
    for (int tries = 0; tries < 8; ++tries) {
        const uint32_t a = reg->setSeq.load(std::memory_order_acquire);
        if (a == 0) return false;
        if (a & 1u) continue;
        float v[5]; std::memcpy(v, reg->settings, sizeof v);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (reg->setSeq.load(std::memory_order_acquire) != a) continue;
        st.model = v[0]; st.levelMode = v[1]; st.listening = v[2]; st.calMonitors = v[3]; st.calHeadphones = v[4];
        seq = a; return true;
    }
    return false;
}

void SharedBus::setEffectiveCalibration(float db) noexcept {
    if (!reg) return;
    uint32_t bits; std::memcpy(&bits, &db, 4);
    reg->effBits.store(bits, std::memory_order_release);
}
bool SharedBus::effectiveCalibration(float& db) const noexcept {
    if (!reg) return false;
    const uint32_t bits = reg->effBits.load(std::memory_order_acquire);
    if (bits == 0) return false;
    std::memcpy(&db, &bits, 4);
    return true;
}

int SharedBus::cleanup() {
    if (!reg) return 0;
    int n = 0; const int64_t now = monotonicNs();
    for (int s = 0; s < kSlots; ++s) {
        auto& sl = reg->slot[s];
        uint64_t own = sl.owner.load(std::memory_order_acquire);
        if (own == 0 || s == mine) continue;
        if (now - sl.heartbeatNs.load() > kDeadMs * 1000000LL || !processAlive(sl.pid))
            if (sl.owner.compare_exchange_strong(own, 0)) ++n;
    }
    return n;
}

// ---- FrameAligner ----------------------------------------------------------------------------------------------------
void FrameAligner::push(const FrameCopy& f, double hop) noexcept {
    if (f.playing) {
        if (lastHost != INT64_MIN && std::abs(double(f.host - lastHost) - hop) > 0.75 * hop) {
            ++discontinuities;   // transport jump or loop wrap: older frames belong to another time line
            count = 0;
        }
        lastHost = f.host;
    } else lastHost = INT64_MIN;
    hist[head] = f; head = (head + 1) % kHist; count = std::min(count + 1, kHist);
}

const FrameCopy* FrameAligner::find(int64_t host, int64_t wallNs, bool playing, double hop, double hopNs) const noexcept {
    const FrameCopy* best = nullptr; double bd = 1e300;
    for (int i = 0; i < count; ++i) {
        const auto& f = hist[(head - 1 - i + kHist) % kHist];
        double d;
        if (playing && f.playing) d = std::abs(double(f.host - host)) / hop;
        else d = std::abs(double(f.wallNs - wallNs)) / hopNs;
        if (d < bd) { bd = d; best = &f; }
    }
    return bd <= 0.5 + 1e-9 ? best : nullptr;
}

} // namespace maskcore::bus
