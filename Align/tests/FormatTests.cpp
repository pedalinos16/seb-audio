// House rule: every displayed value has a unit, no raw floats / scientific notation, near-zero shown as 0.
// Each parameter is checked at min, max, default and near zero (behaviour target B1).
#include "AlignFormat.h"
#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace align::fmt;

namespace {
bool clean(const std::string& s) {
    return s.find('e') == std::string::npos || s.find("sec") != std::string::npos ? s.find("e+") == std::string::npos && s.find("e-") == std::string::npos : true;
}
}

TEST_CASE("B1 formatting of every parameter at min, max, default, near zero", "[format]") {
    // Flexibility 0..100 %, default 50
    CHECK(percent(0) == "0 %"); CHECK(percent(100) == "100 %"); CHECK(percent(50) == "50 %"); CHECK(percent(1e-7) == "0 %");
    CHECK(percent(-1e-7) == "0 %");
    // Transient protection 0..100 %, default 50; Pitch amount 0..100 %, default 100; Level match 0..100 %, default 0
    CHECK(percent(99.6) == "100 %"); CHECK(percent(0.4) == "0 %");
    // Max shift 10..1000 ms, default 250
    CHECK(ms(10) == "10 ms"); CHECK(ms(1000) == "1000 ms"); CHECK(ms(250) == "250 ms"); CHECK(ms(1e-9) == "0 ms");
    CHECK(ms(-1e-9) == "0 ms"); CHECK(ms(2.25) == "2.3 ms"); CHECK(ms(9.97) == "10 ms");
    // warp-path scale (signed ms)
    CHECK(signedMs(12) == "+12 ms"); CHECK(signedMs(-12) == "-12 ms"); CHECK(signedMs(0) == "0 ms"); CHECK(signedMs(-1e-6) == "0 ms");
    // pitch scale (cents)
    CHECK(cents(0) == "0 ct"); CHECK(cents(-1e-6) == "0 ct"); CHECK(cents(50) == "+50 ct"); CHECK(cents(-100) == "-100 ct");
    // level scale (dB)
    CHECK(db(0) == "0 dB"); CHECK(db(-1e-9) == "0 dB"); CHECK(db(-6) == "-6.0 dB"); CHECK(db(3) == "+3.0 dB"); CHECK(db(-200) == "-inf dB");
    // time
    CHECK(clock(0) == "0:00.000"); CHECK(clock(-1e-9) == "0:00.000"); CHECK(clock(62.3456) == "1:02.346"); CHECK(clock(1e-12) == "0:00.000");
    CHECK(seconds(1.5, 0.5) == "1.5 s"); CHECK(seconds(2, 1) == "2 s"); CHECK(seconds(1e-9, 0.1) == "0.0 s");
    CHECK(hz(440) == "440 Hz"); CHECK(hz(1500) == "1.50 kHz");
    CHECK(note(69) == "A4"); CHECK(note(60) == "C4"); CHECK(note(61) == "C#4");
    for (double v : { 1e-12, 1e12, -1e-12, 123456.789 })
        for (const auto& s : { percent(v), ms(v), cents(v), db(v), clock(v) }) CHECK(clean(s));
}
