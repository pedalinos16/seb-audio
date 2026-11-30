#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "dsp/TimeTracker.h"
using namespace hours;

TEST_CASE("counts while active, stops when idle / in background / paused", "[hours]") {
    TimeTracker t; Inputs in; double now = 1'000'000;
    for (int i = 0; i <= 60; ++i) t.tick(now + i, in);                       // 60 s active
    CHECK(t.total() == Catch::Approx(60));
    in.idleSeconds = 200; for (int i = 61; i <= 120; ++i) t.tick(now + i, in);  // idle: not counted
    CHECK(t.total() == Catch::Approx(60)); CHECK(t.status() == Status::Idle);
    in.idleSeconds = 0; in.foreground = false; for (int i = 121; i <= 150; ++i) t.tick(now + i, in);
    CHECK(t.total() == Catch::Approx(60)); CHECK(t.status() == Status::Background);
    in.playing = true; for (int i = 151; i <= 180; ++i) t.tick(now + i, in);   // playback counts even in background
    CHECK(t.total() == Catch::Approx(90)); CHECK(t.status() == Status::Playing);
    in.playing = false; in.foreground = true; t.paused = true; for (int i = 181; i <= 200; ++i) t.tick(now + i, in);
    CHECK(t.total() == Catch::Approx(90)); CHECK(t.status() == Status::Paused);
    CHECK(t.segments.size() == 2);                                           // a gap starts a new segment
}

TEST_CASE("tasks, manual corrections, sleep jumps, other instance", "[hours]") {
    TimeTracker t; Inputs in; double now = 2'000'000;
    for (int i = 0; i <= 30; ++i) t.tick(now + i, in);
    t.task = 3; for (int i = 31; i <= 50; ++i) t.tick(now + i, in);
    CHECK(t.taskTotal(0) == Catch::Approx(30)); CHECK(t.taskTotal(3) == Catch::Approx(20)); CHECK(t.segments.size() == 2);
    t.tick(now + 50 + 3600, in);                                             // laptop slept for an hour: at most 5 s
    CHECK(t.total() == Catch::Approx(55));
    t.addManual(now + 4000, -15 * 60); CHECK(t.total() == Catch::Approx(55 - 900));
    CHECK(t.segments.back().manual); CHECK(t.segments.back().note == "manual -0:15:00");
    const double before = t.total();
    for (int i = 1; i <= 10; ++i) t.tick(now + 5000 + i, in, false);         // another instance counts
    CHECK(t.total() == Catch::Approx(before)); CHECK(t.status() == Status::OtherInstance);
    CHECK(formatHms(3725) == "1:02:05"); CHECK(formatHms(-61) == "-0:01:01"); CHECK(formatDecimalHours(5400) == "1.50 h");
}

TEST_CASE("between() attributes segments by their end time", "[hours]") {
    TimeTracker t; Inputs in; double now = 3'000'000;
    for (int i = 0; i <= 100; ++i) t.tick(now + i, in);
    CHECK(t.between(now, now + 200) == Catch::Approx(100));
    CHECK(t.between(now + 200, now + 300) == Catch::Approx(0));
}
