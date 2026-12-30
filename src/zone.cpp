// SPDX-License-Identifier: GPL-3.0-or-later
#include "presentation.hpp"
namespace files {
namespace {
struct Rules {
    View text;
    bool take(char token) {
        if (!text.starts_with(token)) return false;
        text.remove_prefix(1);
        return true;
    }
    bool zone() {
        if (take('<')) {
            auto i = text.find('>');
            if (i == View::npos || i < 3) return false;
            text.remove_prefix(i + 1);
            return true;
        }
        auto before = text.size();
        while (!text.empty() && lower(text.front()) >= 'a' && lower(text.front()) <= 'z')
            text.remove_prefix(1);
        return before - text.size() >= 3;
    }
    bool number(long &out, long maximum) {
        out = 0;
        bool seen = false;
        while (!text.empty() && digit(text.front())) {
            seen = true;
            out = out * 10 + text.front() - '0';
            text.remove_prefix(1);
            if (out > maximum) return false;
        }
        return seen;
    }
    bool clock(long &time, long max_hour) {
        bool minus = take('-');
        if (!minus) take('+');
        long hour, minute = 0, second = 0;
        if (!number(hour, max_hour)) return false;
        if (take(':') && (!number(minute, 59) || (take(':') && !number(second, 59)))) return false;
        time = (minus ? -1 : 1) * (hour * 3600 + minute * 60 + second);
        return true;
    }
    bool transition(int year, long offset, long &epoch) {
        long month, week, weekday, time = 7200;
        if (!take(',') || !take('M') || !number(month, 12) || !month || !take('.') ||
            !number(week, 5) || !week || !take('.') || !number(weekday, 6) ||
            (take('/') && !clock(time, 167)))
            return false;
        auto first = infiltratr_temporal_gregorian_to_jdn(year, int(month), 1);
        long day = 1 + (7 + weekday - infiltratr_temporal_iso_weekday(first)) % 7 + (week - 1) * 7;
        if (day > infiltratr_temporal_gregorian_month_length(year, int(month))) day -= 7;
        epoch = (first + day - 1 - 2440588) * 86400 + time - offset;
        return true;
    }
};
} // namespace
bool seasonal_offset(View rule, long epoch, long &delta) {
    Rules r{rule};
    if (epoch < -62135596800L || epoch > 253402300799L) return false;
    long standard;
    if (!r.zone() || !r.clock(standard, 24)) return false;
    standard = -standard;
    if (r.text.empty()) {
        delta = standard;
        return true;
    }
    long summer = standard + 3600;
    if (!r.zone()) return false;
    if (!r.text.starts_with(',')) {
        if (!r.clock(summer, 24)) return false;
        summer = -summer;
    }
    long local = epoch + standard;
    std::int32_t year, month, day;
    infiltratr_temporal_jdn_to_gregorian(2440588 + local / 86400 - (local % 86400 < 0), &year, &month,
                                         &day);
    long start, end;
    if (!r.transition(year, standard, start) || !r.transition(year, summer, end) || !r.text.empty())
        return false;
    bool daylight = start < end ? (epoch >= start && epoch < end) : (epoch >= start || epoch < end);
    delta = daylight ? summer : standard;
    return true;
}
} // namespace files
