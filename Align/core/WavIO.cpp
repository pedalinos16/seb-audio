// WAV reader / writer (adapted from Fix/cli/Wav.h): PCM 16/24/32 bit and IEEE float 32/64 in; float 32 or PCM 24 out.
#include "AlignCore.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace align {
Audio readWav(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb"); if (!f) throw std::runtime_error("cannot open " + path);
    std::vector<uint8_t> d; uint8_t buf[65536]; size_t n; while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + n); std::fclose(f);
    auto u16 = [&](size_t p) { return uint32_t(d[p] | d[p + 1] << 8); };
    auto u32 = [&](size_t p) { return uint32_t(d[p] | d[p + 1] << 8 | d[p + 2] << 16 | uint32_t(d[p + 3]) << 24); };
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) || std::memcmp(d.data() + 8, "WAVE", 4)) throw std::runtime_error("not a WAV file: " + path);
    int fmt = 0, nch = 0, bits = 0; Audio a; size_t pos = 12, dataPos = 0, dataLen = 0;
    while (pos + 8 <= d.size()) {
        const uint32_t len = u32(pos + 4);
        if (!std::memcmp(d.data() + pos, "fmt ", 4)) {
            fmt = int(u16(pos + 8)); nch = int(u16(pos + 10)); a.rate = u32(pos + 12); bits = int(u16(pos + 22));
            if (fmt == 0xFFFE && len >= 40) fmt = int(u16(pos + 32));
        } else if (!std::memcmp(d.data() + pos, "data", 4)) { dataPos = pos + 8; dataLen = std::min<size_t>(len, d.size() - dataPos); }
        pos += 8 + len + (len & 1);
    }
    if (!dataPos || nch < 1) throw std::runtime_error("no audio data in " + path);
    const int bps = bits / 8; const size_t frames = dataLen / size_t(bps * nch);
    a.ch.assign(size_t(nch), std::vector<float>(frames));
    for (size_t i = 0; i < frames; ++i)
        for (int c = 0; c < nch; ++c) {
            const uint8_t* p = d.data() + dataPos + (i * size_t(nch) + size_t(c)) * size_t(bps); double v = 0;
            if (fmt == 3 && bits == 32) { float x; std::memcpy(&x, p, 4); v = x; }
            else if (fmt == 3 && bits == 64) { std::memcpy(&v, p, 8); }
            else if (fmt == 1 && bits == 16) v = int16_t(p[0] | p[1] << 8) / 32768.0;
            else if (fmt == 1 && bits == 24) v = (int32_t(uint32_t(p[0]) << 8 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 24) >> 8) / 8388608.0;
            else if (fmt == 1 && bits == 32) v = int32_t(p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24) / 2147483648.0;
            else throw std::runtime_error("unsupported WAV format " + std::to_string(fmt) + "/" + std::to_string(bits) + " bit");
            a.ch[size_t(c)][i] = float(v);
        }
    return a;
}


void writeWav(const std::string& path, const Audio& a, int bits) {
    if (bits != 24) bits = 32;
    const uint32_t nch = uint32_t(a.ch.size()), frames = uint32_t(a.frames()), bps = uint32_t(bits / 8), dataLen = frames * nch * bps;
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) throw std::runtime_error("cannot write " + path);
    auto w32 = [&](uint32_t v) { uint8_t b[4] = { uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24) }; std::fwrite(b, 1, 4, f); };
    auto w16 = [&](uint32_t v) { uint8_t b[2] = { uint8_t(v), uint8_t(v >> 8) }; std::fwrite(b, 1, 2, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + dataLen); std::fwrite("WAVEfmt ", 1, 8, f); w32(16); w16(bits == 32 ? 3 : 1); w16(nch);
    w32(uint32_t(a.rate)); w32(uint32_t(a.rate) * nch * bps); w16(nch * bps); w16(uint32_t(bits)); std::fwrite("data", 1, 4, f); w32(dataLen);
    std::vector<uint8_t> row(nch * bps);
    for (uint32_t i = 0; i < frames; ++i) {
        for (uint32_t c = 0; c < nch; ++c) {
            const float x = a.ch[c][i];
            if (bits == 32) std::memcpy(&row[c * 4], &x, 4);
            else {
                const int32_t v = int32_t(std::lround(std::clamp(double(x), -1.0, 1.0 - 1.0 / 8388608.0) * 8388608.0));
                row[c * 3] = uint8_t(v); row[c * 3 + 1] = uint8_t(v >> 8); row[c * 3 + 2] = uint8_t(v >> 16);
            }
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
}
} // namespace align
