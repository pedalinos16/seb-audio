// Multi-instance communication: automated multi-process / multi-thread harness (spec section 7, multi-track tests)
#include "maskcore/SharedBus.h"
#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <new>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <cstdlib>
#else
 #include <fcntl.h>
 #include <signal.h>
 #include <spawn.h>
 #include <sys/mman.h>
 #include <sys/stat.h>
 #include <sys/wait.h>
 #include <unistd.h>
 #include <climits>
 #include <cstdlib>
 #if defined(__APPLE__)
  #include <mach-o/dyld.h>
 #endif
extern char** environ;
#endif

using namespace maskcore;
using namespace maskcore::bus;

namespace {
std::string testGroup(const char* what) { return std::string("reveal-test-") + what + "-" + std::to_string(currentPid()); }
void unlinkGroup(const std::string& g) { SharedBus::removeRegion(g); }
// deterministic frame content: lets readers detect torn / mixed frames
AnalysisFrame pattern(int instance, uint64_t k) {
    AnalysisFrame f; f.nch = 83; f.levelDb = float(instance);
    for (int i = 0; i < f.nch; ++i) { f.E[i] = float(instance * 1000000 + int(k % 100000) * 10 + (i % 10)); f.tonality[i] = float(instance); }
    return f;
}
bool consistent(const FrameCopy& c) {
    const int inst = int(c.levelDb);
    for (int i = 0; i < c.nch; ++i) {
        const float want = float(inst * 1000000 + int(c.index % 100000) * 10 + (i % 10));
        if (c.E[i] != want || c.tonality[i] != float(inst)) return false;
    }
    return true;
}
// writer loop used by threads and child processes: frames every hop, host time line with optional PDC offset,
// optional loop (cycle) and stopped segments
void writer(const std::string& group, int instance, int frames, int64_t pdcOffset, int64_t loopLen, bool forceFile,
            std::atomic<int>* ready = nullptr) {
    SharedBus b; if (!b.open(group, forceFile)) return;
    if (b.claim("Track " + std::to_string(instance), Role::Track, 0xff000000u + uint32_t(instance), 48000, 2.5) < 0) return;
    if (ready) ready->fetch_add(1);
    const int hop = 120;
    for (int k = 0; k < frames; ++k) {
        int64_t host = int64_t(k) * hop;
        if (loopLen > 0) host %= loopLen;
        b.publish(pattern(instance, uint64_t(k)), host - pdcOffset, true, monotonicNs());
        std::this_thread::sleep_for(std::chrono::microseconds(300));
    }
}
// lock-step harness for separate processes: the reader plays the host and moves `target` (frames to be published);
// lives in anonymous shared memory created before fork()
struct Transport { std::atomic<int64_t> target { 0 }; std::atomic<int> stop { 0 }; };
constexpr int64_t kHop = 120, kPdc = 480;
// publishes frame k (host time k * hop, corrected by the PDC offset) as soon as the host has reached it, keeps its
// heartbeat while waiting; ends when told to stop, unless untilKilled
void lockstepWriter(const std::string& group, int instance, int64_t pdcOffset, Transport* tr, bool untilKilled) {
    SharedBus b; if (!b.open(group)) return;
    if (b.claim("Track " + std::to_string(instance), Role::Track, 0xff000000u + uint32_t(instance), 48000, 2.5) < 0) return;
    for (int64_t k = 0;;) {
        if (k < tr->target.load(std::memory_order_acquire)) {
            b.publish(pattern(instance, uint64_t(k)), k * kHop - pdcOffset, true, monotonicNs());
            ++k; continue;
        }
        if (!untilKilled && tr->stop.load(std::memory_order_acquire)) break;
        b.heartbeat();
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}
// polls `done` until it holds or a generous deadline passes (only reached if a process hangs)
template <class F> bool waitUntil(F done, int seconds = 30) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (!done()) {
        if (std::chrono::steady_clock::now() > end) return false;
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    return true;
}
} // namespace

TEST_CASE("bus: region naming, both backends, registration and info", "[bus]") {
    for (bool file : { false, true }) {
        const auto g = testGroup(file ? "file" : "shm"); unlinkGroup(g);
        SharedBus a, b;
        REQUIRE(a.open(g, file)); REQUIRE(b.open(g, file));
        CHECK(a.backend() == (file ? SharedBus::Backend::File : SharedBus::Backend::Shm));
        CHECK(SharedBus::regionName(g).size() <= 31);   // macOS limit
        const int sa = a.claim("Vocal", Role::Analyzer, 0xffff8ad8, 48000, 2.5), sb = b.claim("Gtr L", Role::Track, 0xffffb44d, 48000, 2.5);
        REQUIRE(sa >= 0); REQUIRE(sb >= 0); CHECK(sa != sb);
        InstanceInfo inf[kSlots];
        const int n = a.list(inf, kSlots);
        REQUIRE(n == 1);
        CHECK(inf[0].name == "Gtr L"); CHECK(inf[0].role == Role::Track); CHECK(inf[0].alive); CHECK(inf[0].colour == 0xffffb44d);
        b.setInfo("Gtr Left", Role::Analyzer, 1);
        a.list(inf, kSlots); CHECK(inf[0].name == "Gtr Left"); CHECK(inf[0].role == Role::Analyzer);
        b.release();
        CHECK(a.list(inf, kSlots) == 0);
        std::printf("backend %s ok (%s)\n", file ? "file" : "shm", a.location().c_str());
        a.close(); b.close(); unlinkGroup(g);
    }
}

TEST_CASE("bus: 32 instances in one process (threads): no torn frames, all registered", "[bus][inprocess]") {
    const auto g = testGroup("inproc"); unlinkGroup(g);
    std::vector<std::thread> th; std::atomic<int> ready { 0 }, finished { 0 };
    for (int i = 0; i < 32; ++i) th.emplace_back([&, i] { writer(g, i + 1, 600, 0, 0, false, &ready); finished.fetch_add(1); });
    SharedBus r; REQUIRE(r.open(g));
    while (ready.load() < 32) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    InstanceInfo inf[kSlots]; uint64_t cursor[kSlots] {}; std::vector<FrameCopy> buf(64);
    int64_t got = 0, torn = 0; int maxListed = 0;
    const auto t0 = std::chrono::steady_clock::now();
    // read while the writers run (not for a fixed wall-clock time: on a slow machine 32 threads write fewer frames in a
    // given time); the deadline only ends a hang
    while (finished.load() < 32 && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(60)) {
        const int n = r.list(inf, kSlots);
        maxListed = std::max(maxListed, n);
        for (int k = 0; k < n; ++k) {
            const int m = r.read(inf[k].slot, inf[k].owner, &cursor[inf[k].slot], buf.data(), 64);
            for (int j = 0; j < m; ++j) { ++got; if (!consistent(buf[size_t(j)])) ++torn; }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    for (auto& t : th) t.join();
    std::printf("in-process: %d instances listed, %lld frames read, %lld torn\n", maxListed, (long long)got, (long long)torn);
    CHECK(maxListed == 32); CHECK(got > 5000); CHECK(torn == 0);
    CHECK(r.list(inf, kSlots) == 0);   // writers released their slots
    r.close(); unlinkGroup(g);
}

// Writer processes for the multi-process test: the test starts this executable again with the hidden test case
// "bus child writer" (parameters in an environment variable); the transport lives in named shared memory. A fresh process
// on every platform: fork() without exec in this multi-threaded test program could leave a child stuck on a lock that
// another thread held at the fork (seen on macOS as a test that hung until the ctest timeout).
namespace {
constexpr int kChildWaitSeconds = 60;   // a writer that has not ended by then is killed and the test fails
std::string childSpec(const std::string& group, int instance, int64_t pdcOffset, bool untilKilled, const std::string& map) {
    return group + "|" + std::to_string(instance) + "|" + std::to_string(pdcOffset) + "|" + (untilKilled ? "1" : "0") + "|" + map;
}
#ifdef _WIN32
struct SharedTransport {
    HANDLE map = nullptr; Transport* tr = nullptr; std::string name;
    bool create() {
        name = "Local\\reveal-test-transport-" + std::to_string(currentPid());
        map = ::CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, DWORD(sizeof(Transport)), name.c_str());
        if (!map) return false;
        void* p = ::MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Transport));
        tr = p ? new (p) Transport : nullptr;
        return tr != nullptr;
    }
    ~SharedTransport() { if (tr) ::UnmapViewOfFile(tr); if (map) ::CloseHandle(map); }
};
Transport* openTransport(const std::string& name) {
    HANDLE map = ::OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, name.c_str());
    if (!map) return nullptr;
    void* p = ::MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Transport));
    ::CloseHandle(map);   // the view keeps the mapping alive
    return static_cast<Transport*>(p);
}
void closeTransport(Transport* tr) { if (tr) ::UnmapViewOfFile(tr); }
using Child = HANDLE;
Child spawnWriter(const std::string& group, int instance, int64_t pdcOffset, const SharedTransport& t, bool untilKilled) {
    char exe[MAX_PATH] {}; ::GetModuleFileNameA(nullptr, exe, MAX_PATH);
    _putenv_s("REVEAL_BUS_CHILD", childSpec(group, instance, pdcOffset, untilKilled, t.name).c_str());   // inherited by the child
    std::string cmd = std::string("\"") + exe + "\" \"bus child writer\"";
    STARTUPINFOA si {}; si.cb = sizeof si; PROCESS_INFORMATION pi {};
    const BOOL ok = ::CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
    _putenv_s("REVEAL_BUS_CHILD", "");
    if (!ok) return nullptr;
    ::CloseHandle(pi.hThread);
    return pi.hProcess;
}
bool spawned(Child c) { return c != nullptr; }
void killChild(Child c) { ::TerminateProcess(c, 9); ::WaitForSingleObject(c, INFINITE); }   // handle stays open: pid not reused
bool waitChild(Child c) {   // false: the writer did not end in time (killed)
    const bool ended = ::WaitForSingleObject(c, DWORD(kChildWaitSeconds) * 1000) == WAIT_OBJECT_0;
    if (!ended) { ::TerminateProcess(c, 9); ::WaitForSingleObject(c, INFINITE); }
    ::CloseHandle(c);
    return ended;
}
#else
struct SharedTransport {
    Transport* tr = nullptr; std::string name;
    bool create() {
        name = "/rvtt_" + std::to_string(currentPid());
        ::shm_unlink(name.c_str());
        const int fd = ::shm_open(name.c_str(), O_RDWR | O_CREAT | O_EXCL, 0600);
        if (fd < 0) return false;
        void* mem = ::ftruncate(fd, off_t(sizeof(Transport))) == 0
            ? ::mmap(nullptr, sizeof(Transport), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
        ::close(fd);
        tr = mem != MAP_FAILED ? new (mem) Transport : nullptr;
        return tr != nullptr;
    }
    ~SharedTransport() { if (tr) ::munmap(tr, sizeof(Transport)); if (!name.empty()) ::shm_unlink(name.c_str()); }
};
Transport* openTransport(const std::string& name) {
    const int fd = ::shm_open(name.c_str(), O_RDWR, 0600);
    if (fd < 0) return nullptr;
    void* mem = ::mmap(nullptr, sizeof(Transport), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    ::close(fd);
    return mem != MAP_FAILED ? static_cast<Transport*>(mem) : nullptr;
}
void closeTransport(Transport* tr) { if (tr) ::munmap(tr, sizeof(Transport)); }
std::string executablePath() {
#if defined(__APPLE__)
    char b[PATH_MAX] {}; uint32_t n = sizeof b;
    if (_NSGetExecutablePath(b, &n) != 0) return {};
    char r[PATH_MAX] {}; return ::realpath(b, r) ? std::string(r) : std::string(b);
#else
    char b[PATH_MAX] {}; const ssize_t n = ::readlink("/proc/self/exe", b, sizeof b - 1);
    return n > 0 ? std::string(b, size_t(n)) : std::string();
#endif
}
using Child = pid_t;
Child spawnWriter(const std::string& group, int instance, int64_t pdcOffset, const SharedTransport& t, bool untilKilled) {
    const std::string exe = executablePath();
    if (exe.empty()) return -1;
    std::vector<std::string> env;
    for (char** e = environ; *e; ++e) if (std::string(*e).rfind("REVEAL_BUS_CHILD=", 0) != 0) env.emplace_back(*e);
    env.push_back("REVEAL_BUS_CHILD=" + childSpec(group, instance, pdcOffset, untilKilled, t.name));
    std::vector<char*> envp; for (auto& x : env) envp.push_back(x.data()); envp.push_back(nullptr);
    std::string a0 = exe, a1 = "bus child writer";
    char* argv[] = { a0.data(), a1.data(), nullptr };
    pid_t pid = -1;
    return ::posix_spawn(&pid, exe.c_str(), nullptr, nullptr, argv, envp.data()) == 0 ? pid : -1;
}
bool spawned(Child c) { return c > 0; }
void killChild(Child c) { ::kill(c, SIGKILL); ::waitpid(c, nullptr, 0); }
bool waitChild(Child c) {   // false: the writer did not end in time (killed)
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(kChildWaitSeconds);
    while (std::chrono::steady_clock::now() < end) {
        if (::waitpid(c, nullptr, WNOHANG) == c) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    killChild(c);
    return false;
}
#endif
} // namespace

// child side of spawnWriter (runs only when the multi-process test starts it)
TEST_CASE("bus child writer", "[.buschild]") {
    const char* spec = std::getenv("REVEAL_BUS_CHILD");
    REQUIRE((spec && *spec));
    std::vector<std::string> f; std::string cur;
    for (const char* c = spec; *c; ++c) { if (*c == '|') { f.push_back(cur); cur.clear(); } else cur += *c; }
    f.push_back(cur);
    REQUIRE(f.size() == 5);
    Transport* tr = openTransport(f[4]);
    REQUIRE(tr != nullptr);
    lockstepWriter(f[0], std::stoi(f[1]), std::stoll(f[2]), tr, f[3] == "1");
    closeTransport(tr);
}

TEST_CASE("bus: separate processes (out-of-process hosting), alignment with PDC offsets, dead-instance clean-up", "[bus][multiprocess]") {
    const auto g = testGroup("multi"); unlinkGroup(g);
    // The reader plays the host: it advances a shared transport in blocks and waits until every writer process has
    // published that block, as a DAW does when it calls all plug-ins for the same block. No wall-clock pacing, so the
    // result does not depend on how the scheduler treats the five processes.
    SharedTransport shared; REQUIRE(shared.create());
    Transport* tr = shared.tr;
    // 4 writer processes; instance 2 reports its host time with a 480-sample delay compensation offset already applied,
    // instance 4 runs until it is killed
    const int64_t pdc[4] = { 0, kPdc, 0, 0 };
    std::vector<Child> kids;
    // if a REQUIRE ends the test early: stop and kill the writers, so no child keeps running (and holding ctest's pipe)
    struct KidGuard { std::vector<Child>& k; Transport* t; bool done = false;
                      ~KidGuard() { if (done) return; t->stop.store(1); for (auto c : k) killChild(c); } } guard { kids, tr };
    for (int i = 0; i < 4; ++i) {
        const Child c = spawnWriter(g, i + 1, pdc[i], shared, i == 3);
        REQUIRE(spawned(c));
        kids.push_back(c);
    }
    SharedBus r; REQUIRE(r.open(g));
    InstanceInfo inf[kSlots];
    waitUntil([&] { return r.list(inf, kSlots) >= 4; });
    REQUIRE(r.list(inf, kSlots) == 4);
    for (int k = 0; k < 4; ++k) CHECK(inf[k].pid != currentPid());
    int instOf[kSlots] {};   // slot -> instance index 0..3
    for (int k = 0; k < 4; ++k) instOf[inf[k].slot] = std::stoi(inf[k].name.substr(6)) - 1;
    // play blocks of varying size, read all four after each block, align on the host time line
    std::vector<FrameAligner> al(kSlots); uint64_t cursor[kSlots] {}; std::vector<FrameCopy> buf(kRing);
    int64_t torn = 0, aligned = 0, checked = 0, lost = 0, synced = 0;
    int64_t target = 0;
    for (int it = 0; it < 100; ++it) {
        const int64_t block = 1 + (it * 37) % 60;   // 1..60 frames: less than the ring and the aligner history
        target += block;
        tr->target.store(target, std::memory_order_release);
        const bool all = waitUntil([&] {
            const int n = r.list(inf, kSlots);
            int done = 0; for (int k = 0; k < n; ++k) done += inf[k].written >= uint64_t(target);
            return n == 4 && done == 4;
        });
        if (!all) break;
        ++synced;
        for (int k = 0; k < 4; ++k) {
            const int s = inf[k].slot;
            const int m = r.read(s, inf[k].owner, &cursor[s], buf.data(), kRing);
            lost += block - m;   // every frame of the block is delivered: nothing overwritten, nothing skipped
            for (int j = 0; j < m; ++j) { if (!consistent(buf[size_t(j)])) ++torn; al[size_t(s)].push(buf[size_t(j)], kHop); }
        }
        // references: musical moments up to 30 frames behind the newest one every instance has delivered (instance 2
        // is 4 frames behind in its own count because of its PDC); each instance must deliver exactly the frame of
        // that moment, found by host time, not by frame number
        const int64_t newest = target - 1 - kPdc / kHop;
        for (int64_t back : { 0, 5, 10, 30 }) {
            const int64_t ref = (newest - back) * kHop;
            if (ref < 0) continue;
            for (int k = 0; k < 4; ++k) {
                ++checked;
                const int inst = instOf[inf[k].slot];
                const auto* f = al[size_t(inf[k].slot)].find(ref, 0, true, kHop, 2.5e6);
                if (f && f->host == ref && int64_t(f->index) == (ref + pdc[inst]) / kHop) ++aligned;
            }
        }
    }
    int disc = 0; for (const auto& a : al) disc += a.discontinuities;
    std::printf("multi-process: %lld/100 blocks synchronised, %lld/%lld aligned look-ups exact, %lld torn, %lld lost frames, %d discontinuities\n",
                (long long)synced, (long long)aligned, (long long)checked, (long long)torn, (long long)lost, disc);
    CHECK(synced == 100); CHECK(torn == 0); CHECK(lost == 0); CHECK(disc == 0);
    CHECK(checked > 1000); CHECK(aligned == checked);
    // writers 1-3 end normally; kill instance 4 (crash without unregistering): it must be reported dead and its slot
    // reclaimed
    tr->stop.store(1, std::memory_order_release);
    killChild(kids[3]);
    int deadSeen = 0;
    for (int t = 0; t < 300 && deadSeen == 0; ++t) {
        const int n = r.list(inf, kSlots);
        for (int k = 0; k < n; ++k) if (inf[k].name == "Track 4" && !inf[k].alive) deadSeen = 1;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(deadSeen == 1);
    CHECK(r.cleanup() >= 1);
    bool stillListed = false; const int n2 = r.list(inf, kSlots);
    for (int k = 0; k < n2; ++k) stillListed |= inf[k].name == "Track 4";
    CHECK(!stillListed);
    for (size_t i = 0; i < 3; ++i) CHECK(waitChild(kids[i]));   // writers 1-3 end on their own
    guard.done = true;
    // all writers ended normally -> their slots are free again
    CHECK(r.list(inf, kSlots) == 0);
    r.close(); unlinkGroup(g);
}

TEST_CASE("bus: transport jumps / cycle loops are detected; stopped transport aligns by wall clock; PDC offsets", "[bus][timeline]") {
    FrameAligner a;
    // loop of 0.5 s (cycle) played 3 times: 2 wraps
    const int64_t loop = 24000;
    for (int k = 0; k < 600; ++k) { FrameCopy f; f.index = uint64_t(k); f.host = (int64_t(k) * 120) % loop; f.playing = true; f.wallNs = k * 2500000LL; a.push(f, 120); }
    CHECK(a.discontinuities == 2);
    // a frame after the last wrap is found by host time, one before it is not (other time line)
    const int64_t lastHost = (599LL * 120) % loop;
    REQUIRE(a.find(lastHost, 0, true, 120, 2.5e6) != nullptr);
    CHECK(a.find(lastHost - 120 * 10, 0, true, 120, 2.5e6)->host == lastHost - 1200);
    // stopped transport: host time constant, alignment by wall clock
    FrameAligner s;
    for (int k = 0; k < 50; ++k) { FrameCopy f; f.index = uint64_t(k); f.host = 1000; f.playing = false; f.wallNs = 1000000000LL + k * 2500000LL; s.push(f, 120); }
    const auto* f = s.find(0, 1000000000LL + 20 * 2500000LL + 400000, false, 120, 2.5e6);
    REQUIRE(f != nullptr); CHECK(f->index == 20);
    // PDC: two tracks whose plug-ins see the same audio 480 samples apart publish host times corrected by their own
    // offset (host - offset); the aligner then pairs the frames of the same musical moment
    FrameAligner pa, pb;
    for (int k = 0; k < 100; ++k) {
        FrameCopy x; x.index = uint64_t(k); x.playing = true; x.host = int64_t(k) * 120; pa.push(x, 120);
        FrameCopy y = x; y.host = int64_t(k) * 120 + 480 - 480; pb.push(y, 120);   // reported k*120+480, corrected by -480
    }
    CHECK(pb.find(50 * 120, 0, true, 120, 2.5e6)->index == pa.find(50 * 120, 0, true, 120, 2.5e6)->index);
}

#include "maskcore/AnalysisWorker.h"
#include <numbers>
TEST_CASE("bus + worker: an Analyzer sees aligned frames of Track instances; CPU of the roles", "[bus][worker]") {
    const auto g = testGroup("worker"); unlinkGroup(g);
    const double fs = 48000; const int block = 512;
    SharedBus busA, busB, busC;
    REQUIRE(busA.open(g)); REQUIRE(busB.open(g)); REQUIRE(busC.open(g));
    busA.claim("Vocal", Role::Analyzer, 1, fs, 2.5); busB.claim("Guitar", Role::Track, 2, fs, 2.5); busC.claim("Keys", Role::Track, 3, fs, 2.5);
    auto wa = std::make_unique<AnalysisWorker>(), wb = std::make_unique<AnalysisWorker>(), wc = std::make_unique<AnalysisWorker>();
    wa->setBus(&busA); wb->setBus(&busB); wc->setBus(&busC);
    wa->prepare(fs, block, defaultTuning(), false); wb->prepare(fs, block, defaultTuning(), false); wc->prepare(fs, block, defaultTuning(), false);
    wa->role = int(Role::Analyzer); wb->role = int(Role::Track); wc->role = int(Role::Track);
    wc->hostOffset = 480;   // its plug-in chain is reported 480 samples early (PDC); corrected before publishing
    const int n = int(fs * 2.0);
    std::vector<float> a(static_cast<size_t>(n)), bb(static_cast<size_t>(n)), z(size_t(n), 0.0f);
    for (int i = 0; i < n; ++i) { a[size_t(i)] = float(0.05 * std::sin(2 * std::numbers::pi * 300 * i / fs)); bb[size_t(i)] = float(0.05 * std::sin(2 * std::numbers::pi * 3000 * i / fs)); }
    int got = 0, aligned = 0; double tA = 0, tB = 0;
    for (int p = 0; p < n; p += block) {
        const float* ma[2] = { a.data() + p, a.data() + p }; const float* mb[2] = { bb.data() + p, bb.data() + p }; const float* sc[2] = { z.data() + p, z.data() + p };
        wb->pushAudio(mb, 2, sc, 2, block, p, true);
        wc->pushAudio(mb, 2, sc, 2, block, p + 480, true);   // same audio, host time shifted by its PDC
        wa->pushAudio(ma, 2, sc, 2, block, p, true);
        auto t0 = std::chrono::steady_clock::now();
        wb->processPendingForTest(); wc->processPendingForTest();
        auto t1 = std::chrono::steady_clock::now();
        wa->processPendingForTest();
        auto t2 = std::chrono::steady_clock::now();
        tB += std::chrono::duration<double>(t1 - t0).count() / 2; tA += std::chrono::duration<double>(t2 - t1).count();
        DisplayFrame d; while (wa->display.pop(d)) {}
        MultiFrame m;
        while (wa->multi.pop(m)) {
            ++got;
            if (m.nTracks == 3 && m.tracks[1].aligned && m.tracks[2].aligned) {
                // both Track instances carry the 3 kHz tone, the Analyzer itself the 300 Hz tone
                int pk1 = 0, pk2 = 0, pk0 = 0;
                for (int i = 0; i < m.nch; ++i) {
                    if (m.tracks[0].E[i] > m.tracks[0].E[pk0]) pk0 = i;
                    if (m.tracks[1].E[i] > m.tracks[1].E[pk1]) pk1 = i;
                    if (m.tracks[2].E[i] > m.tracks[2].E[pk2]) pk2 = i;
                }
                const double f0 = wa->bank().fc(pk0), f1 = wa->bank().fc(pk1), f2 = wa->bank().fc(pk2);
                if (std::abs(f0 - 300) < 30 && std::abs(f1 - 3000) < 200 && std::abs(f2 - 3000) < 200 && m.tracks[1].E[pk1] == m.tracks[2].E[pk2]) ++aligned;
            }
        }
    }
    std::printf("analyzer: %d multi-track snapshots, %d with both tracks aligned and identical; CPU: Track role %.2f %%, Analyzer role %.2f %% of one core\n",
                got, aligned, 100 * tB / 2.0, 100 * tA / 2.0);
    CHECK(got > 100); CHECK(aligned > got * 8 / 10);
    CHECK(tB < tA);   // the Track role costs less than the Analyzer role
    unlinkGroup(g);
}
