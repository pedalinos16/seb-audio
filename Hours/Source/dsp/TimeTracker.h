#pragma once
#include <string>
#include <vector>

// Hours: work-time tracking core (no JUCE, no audio). Called once per second from the message thread.
namespace hours {

inline constexpr int kNumTasks = 6;

struct Segment {
    double start = 0, end = 0;   // unix seconds
    int task = 0;
    double seconds = 0;          // counted work time (manual corrections may be negative)
    bool manual = false;
    std::string who, note;
};

struct Inputs {
    bool foreground = true;      // the host application is the frontmost app
    double idleSeconds = 0;      // time since the last mouse / keyboard input (system wide)
    bool playing = false;        // the host transport is playing or recording
};

enum class Status { Counting, Playing, Idle, Background, Paused, OtherInstance };

class TimeTracker {
public:
    // settings
    double idleThreshold = 180.0;      // seconds without input before the clock stops
    bool countInBackground = false;    // keep counting while another app is in front
    bool countPlayback = true;         // playback / recording always counts
    // state
    int task = 0;
    bool paused = false;
    std::string who;
    std::vector<Segment> segments;

    // one step; `now` in unix seconds. Returns what happened in this step.
    Status tick(double now, const Inputs& in, bool leader = true);
    void addManual(double now, double seconds, const std::string& note = {});
    void setNote(const std::string& note);   // note of the current (or last) segment
    void resetClock() noexcept { lastTick = -1; open = false; }

    double total() const noexcept;
    double taskTotal(int t) const noexcept;
    double between(double from, double to) const noexcept;   // segments ending in [from, to)
    double sessionSeconds() const noexcept { return session; }
    Status status() const noexcept { return last; }

private:
    double lastTick = -1, session = 0;
    bool open = false;
    Status last = Status::Idle;
};

std::string formatHms(double seconds);         // "12:04:09" (hours may exceed 24), negative with '-'
std::string formatDecimalHours(double seconds); // "12.07 h"
} // namespace hours
