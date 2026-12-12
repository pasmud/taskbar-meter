#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <deque>
#include <map>
#include <string>
#include <utility>

namespace meter {

using Tick = std::uint64_t;
constexpr int Slots = 6;
constexpr int Metrics = 8;
constexpr Tick WindowMs = 60000;
using Readings = std::array<int, Slots>;
using Values = std::array<double, Metrics>;

struct Bytes { Tick received, sent; };
using Interfaces = std::map<Tick, Bytes>;
struct Rates {
    double down = -1, up = -1;
    bool operator!=(const Rates &r) const { return down != r.down || up != r.up; }
};

// Take differences per interface so plugging in an adapter never turns its
// lifetime byte count into a one-second spike.
class Traffic {
    Interfaces previous;
    Tick timestamp = 0;
public:
    Rates measure(Tick now, Interfaces current) {
        Rates rates;
        if (timestamp && now > timestamp && now - timestamp <= WindowMs) {
            const double factor = 1000.0 / double(now - timestamp);
            rates = {0, 0};
            for (const auto &[id, bytes] : current) {
                auto it = previous.find(id);
                if (it == previous.end()) continue;
                const auto &base = it->second;
                if (bytes.received >= base.received)
                    rates.down += double(bytes.received - base.received) * factor;
                if (bytes.sent >= base.sent)
                    rates.up += double(bytes.sent - base.sent) * factor;
            }
        }
        previous = std::move(current);
        timestamp = now;
        return rates;
    }
};

inline std::wstring rateText(double value) {
    if (value < 0 || !std::isfinite(value)) return L"\u2013";
    constexpr const wchar_t *units[] = {L"B/s", L"kB/s", L"MB/s", L"GB/s", L"TB/s"};
    int u = 0;
    while (value >= 999.5 && u < 4) { value /= 1000.; ++u; }
    wchar_t s[32];
    swprintf_s(s, L"%.*f %ls", (u && value < 9.95) ? 1 : 0, value, units[u]);
    return s;
}

inline std::wstring metricText(int i, double value) {
    if (value < 0) return L"\u2013";
    if (i >= Slots) return rateText(value);
    return std::to_wstring(int(value + .5)) + L"%";
}

struct Sample {
    Tick begin, end;
    Values values;
};

struct Summary {
    Tick start = 0, end = 0;
    Values mean{}, peak{};
};

struct History {
    std::deque<Sample> samples;
    Tick last = 0;

    void reset(Tick now) { samples.clear(); last = now; }
    void push(Tick now, const Readings &percentages, Rates rates) {
        if (!last || now <= last || now - last > WindowMs) { reset(now); return; }
        Sample s{last, now, {}};
        std::copy(percentages.begin(), percentages.end(), s.values.begin());
        s.values[6] = rates.down;
        s.values[7] = rates.up;
        samples.push_back(s);
        last = now;
        while (!samples.empty() && now - samples.front().end >= WindowMs)
            samples.pop_front();
    }

    // Weight samples by elapsed time and clip the oldest interval at 60 s.
    Summary summarize() const {
        Summary out;
        out.peak.fill(-1);
        out.end = last;
        out.start = samples.empty() ? last : std::max(samples.front().begin, last > WindowMs ? last - WindowMs : Tick(0));
        Values duration{};
        for (const auto &s : samples) {
            const double ms = double(s.end - std::max(out.start, s.begin));
            for (int i = 0; i < Metrics; ++i) {
                const double v = s.values[i];
                if (v < 0) continue;
                out.mean[i] += ms * v;
                duration[i] += ms;
                out.peak[i] = std::max(out.peak[i], v);
            }
        }
        for (int i = 0; i < Metrics; ++i)
            out.mean[i] = duration[i] > 0 ? out.mean[i] / duration[i] : -1;
        return out;
    }
};

} // namespace meter
