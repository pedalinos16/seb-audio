#include "TimeTracker.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hours {

Status TimeTracker::tick(double now, const Inputs& in, bool leader) {
    const double dt = lastTick < 0 ? 0.0 : std::clamp(now - lastTick, 0.0, 5.0);   // computer sleep / stalls never count
    lastTick = now;
    Status s;
    if (!leader) s = Status::OtherInstance;
    else if (paused) s = Status::Paused;
    else if (in.playing && countPlayback) s = Status::Playing;
    else if (!in.foreground && !countInBackground) s = Status::Background;
    else if (in.idleSeconds >= idleThreshold) s = Status::Idle;
    else s = Status::Counting;
    last = s;
    const bool active = s == Status::Counting || s == Status::Playing;
    if (!active) { open = false; return s; }
    if (dt <= 0) return s;
    session += dt;
    if (open && !segments.empty() && !segments.back().manual && segments.back().task == task && now - segments.back().end <= 10.0) {
        auto& g = segments.back(); g.end = now; g.seconds += dt;
    } else {
        Segment g; g.start = now - dt; g.end = now; g.task = task; g.seconds = dt; g.who = who;
        segments.push_back(g); open = true;
    }
    return s;
}

void TimeTracker::addManual(double now, double seconds, const std::string& note) {
    Segment g; g.start = g.end = now; g.task = task; g.seconds = seconds; g.manual = true; g.who = who;
    g.note = note.empty() ? std::string(seconds >= 0 ? "manual +" : "manual -") + formatHms(std::abs(seconds)) : note;
    segments.push_back(g); open = false;
}

void TimeTracker::setNote(const std::string& note) { if (!segments.empty()) segments.back().note = note; }

double TimeTracker::total() const noexcept { double t = 0; for (auto& g : segments) t += g.seconds; return t; }
double TimeTracker::taskTotal(int t) const noexcept { double s = 0; for (auto& g : segments) if (g.task == t) s += g.seconds; return s; }
double TimeTracker::between(double from, double to) const noexcept {
    double s = 0; for (auto& g : segments) if (g.end >= from && g.end < to) s += g.seconds; return s;
}

std::string formatHms(double seconds) {
    const bool neg = seconds < 0; long long t = (long long) std::llround(std::abs(seconds));
    char b[48]; std::snprintf(b, sizeof b, "%s%lld:%02lld:%02lld", neg ? "-" : "", t / 3600, (t / 60) % 60, t % 60); return b;
}
std::string formatDecimalHours(double seconds) { char b[32]; std::snprintf(b, sizeof b, "%.2f h", seconds / 3600.0); return b; }
} // namespace hours
