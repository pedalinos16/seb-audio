#pragma once
// Reveal / maskcore - multi-instance communication across threads and processes (spec section 3).
//
// One shared region per group ("session"): POSIX shared memory (shm_open + mmap; on Windows a named file mapping in the
// session namespace), or, if that is not allowed (e.g. a sandboxed out-of-process host), a memory-mapped file in the
// temp directory. The region holds kSlots instance slots;
// each slot has an owner token, a heartbeat (monotonic clock, system-wide), the instance's name / colour / role and a
// lock-free ring of analysis frames (excitation + tonality per ERB channel, time stamps; no audio).
//   - registration: claim a free or dead slot with compare-and-swap on the owner token
//   - heartbeat: the owner refreshes it (frames and a timer); readers treat a slot as dead after kDeadMs without a
//     heartbeat or when its process is gone; dead slots are reclaimed by the next registration
//   - frames: single writer per slot; each entry is protected by a sequence lock (readers never block the writer)
// Pure C++ with POSIX (macOS, Linux) or Win32 calls. All atomics used here are lock-free and address-free.
#include "MaskEngine.h"
#include <atomic>
#include <cstdint>
#include <string>

namespace maskcore::bus {

constexpr uint32_t kMagic = 0x52564231;   // "RVB1"
constexpr uint32_t kVersion = 6;   // 6: unmask state per slot, command kind / sender
constexpr int kSlots = 64;                // instances per group (spec: 2-32)
constexpr int kRing = 128;                // frames per instance (0.32 s at 2.5-ms hop)
constexpr int kNameLen = 64;
constexpr int64_t kDeadMs = 2000;         // heartbeat timeout

enum class Role : int32_t { Track = 0, Analyzer = 1 };
// What the track is meant to be in the mix. A conflict is only reported when a track masks one that is at least as
// important (a lead vocal covering a pad is the intended balance, a pad covering the lead vocal is a conflict).
enum class Priority : int32_t { Background = 0, Normal = 1, Lead = 2 };
// default priority from a track name: lead vocals / leads -> Lead, pads / ambience / backing vocals -> Background
Priority autoPriority(const std::string& name) noexcept;
inline const char* priorityName(Priority p) noexcept { return p == Priority::Lead ? "lead" : p == Priority::Background ? "background" : "normal"; }

struct BusFrame {
    std::atomic<uint32_t> seq { 0 };      // sequence lock: odd while written
    uint32_t flags = 0;                   // bit 0: transport playing, bit 1: side chain connected
    uint64_t index = 0;                   // running frame number of the writer
    int64_t host = 0;                     // host time line position of the frame centre (samples, already corrected)
    int64_t wallNs = 0;                   // CLOCK_MONOTONIC of the frame centre (ns)
    float levelDb = -100.0f;
    float scLevelDb = -100.0f;            // side-chain input level of the writer (dBFS RMS over one hop; identifies the side-chain track)
    int32_t nch = 0;
    float E[kFrameChannels] {};
    float tonality[kFrameChannels] {};
};

struct Slot {
    std::atomic<uint64_t> owner { 0 };     // 0 = free, else token (pid << 32 | random)
    std::atomic<int64_t> heartbeatNs { 0 };
    std::atomic<uint64_t> written { 0 };   // frames written so far (next index)
    std::atomic<uint32_t> infoSeq { 0 };   // sequence lock for the fields below
    int32_t pid = 0;
    int32_t role = 0;
    int32_t priority = 1;   // Priority
    uint32_t colour = 0;
    float sampleRate = 0, hopMs = 0;
    char name[kNameLen] {};
    // mailbox: settings sent to this instance by an Analyzer (one-click suggestion); sequence lock + counter
    std::atomic<uint32_t> cmdSeq { 0 };
    float cmd[8] {};
    // what this instance's Unmask processor does right now (shown in the Analyzer's conflict list); sequence lock
    std::atomic<uint32_t> unmaskSeq { 0 };
    float unmask[8] {};
    BusFrame ring[kRing];
};

struct Region {
    uint32_t magic = 0, version = 0, slots = 0, ring = 0;
    uint64_t bytes = 0;
    std::atomic<uint32_t> initState { 0 }; // 0 new, 1 initialising, 2 ready
    std::atomic<uint32_t> setSeq { 0 };     // group-wide listening settings (sequence lock; 0 = never set)
    float settings[8] {};
    std::atomic<uint32_t> effBits { 0 };    // effective calibration found by an Analyzer in Auto mode (float bits)
    Slot slot[kSlots];
};

// what a track's Unmask processor does (published by every instance, read by the Analyzers)
struct UnmaskState {
    enum Flags : uint32_t { kActive = 1, kBypassed = 2, kNoSideChain = 4, kBySuggestion = 8, kChangedByHand = 16 };
    float mode = 0, freqLo = 0, freqHi = 0, maxCut = 0, amount = 0;
    float nowDb = 0;        // largest gain change right now (dB, negative = cut)
    uint32_t flags = 0;
    int from = -1;          // slot of the Analyzer whose suggestion set the values (kBySuggestion)
};

// copy of a slot's description
struct InstanceInfo {
    int slot = -1; uint64_t owner = 0; int pid = 0; Role role = Role::Track; uint32_t colour = 0; Priority priority = Priority::Normal;
    float sampleRate = 0, hopMs = 0; std::string name; bool alive = false; int64_t heartbeatAgeMs = 0; uint64_t written = 0;
};
// copy of one frame
struct FrameCopy {
    uint64_t index = 0; int64_t host = 0, wallNs = 0; bool playing = false; float levelDb = -100; int32_t nch = 0;
    bool scConnected = false; float scLevelDb = -100;
    float E[kFrameChannels] {}, tonality[kFrameChannels] {};
};

int64_t monotonicNs() noexcept;
bool processAlive(int pid) noexcept;
int currentPid() noexcept;

class SharedBus {
public:
    enum class Backend { None, Shm, File };
    SharedBus() = default;
    ~SharedBus() { close(); }
    SharedBus(const SharedBus&) = delete; SharedBus& operator=(const SharedBus&) = delete;

    // Opens (creating if needed) the region of `group`. forceFile: skip POSIX shm (tests / fallback).
    bool open(const std::string& group, bool forceFile = false);
    void close();
    Backend backend() const noexcept { return be; }
    const std::string& location() const noexcept { return where; }
    static std::string regionName(const std::string& group);   // "/rvb1_<hash>" (31-char limit on macOS)
    // removes the region of `group` (shared-memory name and fallback file; tests). Open mappings stay valid. On Windows
    // a named mapping disappears with its last user anyway, only the fallback file is deleted.
    static void removeRegion(const std::string& group);

    // ---- owner side ----
    // priority -1: from the name (autoPriority)
    int claim(const std::string& name, Role role, uint32_t colour, double sampleRate, double hopMs, int priority = -1);   // slot or -1
    void release();
    int slotIndex() const noexcept { return mine; }
    uint64_t token() const noexcept { return tok; }
    void heartbeat() noexcept;
    void setInfo(const std::string& name, Role role, uint32_t colour, int priority = -1) noexcept;
    // writer (one thread): publish a frame of this instance
    void publish(const AnalysisFrame& f, int64_t host, bool playing, int64_t wallNs,
                 bool scConnected = false, float scLevelDb = -100.0f) noexcept;

    // ---- reader side (any thread) ----
    int list(InstanceInfo* out, int maxOut, bool includeSelf = false) const;
    // frames of slot s written by `owner`, starting at *cursor (updated); returns frames copied (oldest first).
    // Frames that were overwritten before they could be read are skipped (cursor jumps forward).
    int read(int s, uint64_t owner, uint64_t* cursor, FrameCopy* out, int maxOut) const;
    // reclaim dead slots (sets their owner to 0); returns the number cleaned
    int cleanup();
    Region* region() const noexcept { return reg; }
    // mailbox (one-click suggestions): Analyzer -> owner of slot s; the owner polls in its timer
    struct Command {
        float mode = 0, freqLo = 100, freqHi = 12000, maxCut = 6, amount = 70, sensitivity = 50;
        int kind = 0;   // 0 apply these values, 1 undo the last suggestion (back to the values before it)
        int from = -1;  // slot of the sender
    };
    bool sendCommand(int s, uint64_t owner, const Command& c) noexcept;
    bool pollCommand(Command& c, uint32_t& lastSeq) noexcept;   // new command for this instance since lastSeq?
    void publishUnmask(const UnmaskState&) noexcept;               // own slot
    bool unmaskState(int s, uint64_t owner, UnmaskState&) const noexcept;   // false if not (yet) published or the owner changed
    // group-wide listening settings: one setting for all instances of a group (the calibration is global)
    struct Settings { float model = 0, levelMode = 1, listening = 0, calMonitors = 90, calHeadphones = 90; };
    void setSettings(const Settings&) noexcept;
    bool settings(Settings&, uint32_t& seq) const noexcept;   // false if never set
    void setEffectiveCalibration(float dbSpl) noexcept;
    bool effectiveCalibration(float& dbSpl) const noexcept;
private:
    bool adopt(void* mapped);   // checks / initialises a freshly mapped region (unmaps it on failure)
    Region* reg = nullptr;
    void* osHandle = nullptr;   // Windows: the mapping handle, kept open while mapped (the name lives only as long as a handle)
    Backend be = Backend::None;
    std::string where;
    int mine = -1; uint64_t tok = 0;
};

// Aligns frames of several instances on the host time line (spec: timestamps, PDC, jumps, loops, stopped transport).
// Feed each source's frames (in arrival order); query the frame of a source nearest to a reference time.
class FrameAligner {
public:
    static constexpr int kHist = 64;   // 160 ms at a 2.5-ms hop
    void reset() noexcept { count = 0; discontinuities = 0; lastHost = INT64_MIN; }
    void push(const FrameCopy& f, double hopSamples) noexcept;
    // nearest frame within half a hop of `host` (transport playing) or of `wallNs` (stopped); nullptr if none
    const FrameCopy* find(int64_t host, int64_t wallNs, bool playing, double hopSamples, double hopNs) const noexcept;
    int discontinuities = 0;   // transport jumps / loop wraps seen
private:
    FrameCopy hist[kHist]; int count = 0, head = 0;
    int64_t lastHost = INT64_MIN;
};

} // namespace maskcore::bus
