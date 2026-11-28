#include "core/recurrence.h"

#include <algorithm>

#include "core/json.h"

namespace zn {

static Date monthCandidate(const RecRule& r, Date start, int y, int m) {
    int dim = Date::daysInMonth(y, m);
    if (r.monthDay == -1) return {y, m, dim};
    if (r.monthDay > 0) return {y, m, std::min(r.monthDay, dim)};
    if (r.nth != 0) {
        if (r.nth > 0) {
            Date first{y, m, 1};
            int off = (r.nthWeekday - first.weekday() + 7) % 7;
            Date d = first.addDays(off + 7 * (r.nth - 1));
            return d.m == m ? d : Date{};
        }
        Date last{y, m, dim};
        return last.addDays(-((last.weekday() - r.nthWeekday + 7) % 7));
    }
    return {y, m, std::min(start.d, dim)};
}

std::vector<Date> recOccurrences(const RecRule& r, Date start, Date from, Date to, int maxN) {
    std::vector<Date> out;
    if (!start.set() || !to.set()) return out;
    int interval = std::max(1, r.interval);
    int counted = 0;
    auto take = [&](Date d) -> bool {  // false = stop
        if (d < start) return true;
        if (r.until.set() && d > r.until) return false;
        if (d > to) return false;
        ++counted;
        if (r.count > 0 && counted > r.count) return false;
        if (d >= from) out.push_back(d);
        return (int)out.size() < maxN;
    };
    const int kGuard = 100000;
    switch (r.freq) {
        case Freq::Day:
            for (int k = 0; k < kGuard; ++k) if (!take(start.addDays(k * interval))) break;
            break;
        case Freq::Week: {
            unsigned days = r.weekdays ? r.weekdays : (1u << start.weekday());
            Date w0 = weekStart(start, 0);
            bool stop = false;
            for (int k = 0; k < kGuard && !stop; ++k) {
                Date wk = w0.addDays(7 * interval * k);
                if (wk > to.addDays(7)) break;
                for (int wd = 0; wd < 7 && !stop; ++wd)
                    if (days & (1u << wd)) stop = !take(wk.addDays(wd));
            }
            break;
        }
        case Freq::Month:
            for (int k = 0; k < kGuard; ++k) {
                Date base = Date{start.y, start.m, 1}.addMonths(k * interval);
                if (base > to) break;
                Date c = monthCandidate(r, start, base.y, base.m);
                if (c.set() && !take(c)) break;
            }
            break;
        case Freq::Year:
            for (int k = 0; k < kGuard; ++k) {
                int y = start.y + k * interval;
                if (y > to.y) break;
                Date c{y, start.m, std::min(start.d, Date::daysInMonth(y, start.m))};
                if (!take(c)) break;
            }
            break;
    }
    return out;
}

std::string recToJson(const RecRule& r) {
    json::Value v = json::Value::obj();
    const char* f[] = {"day", "week", "month", "year"};
    v.set("freq", json::Value::str(f[(int)r.freq]));
    v.set("n", json::Value::num(r.interval));
    if (r.weekdays) v.set("days", json::Value::num(r.weekdays));
    if (r.monthDay) v.set("mday", json::Value::num(r.monthDay));
    if (r.nth) { v.set("nth", json::Value::num(r.nth)); v.set("nthwd", json::Value::num(r.nthWeekday)); }
    if (r.until.set()) v.set("until", json::Value::str(r.until.iso()));
    if (r.count) v.set("count", json::Value::num(r.count));
    return json::write(v);
}

RecRule recFromJson(const std::string& s) {
    RecRule r;
    json::Value v;
    if (!json::parse(s, v)) return r;
    std::string f = v.getStr("freq", "week");
    r.freq = f == "day" ? Freq::Day : f == "month" ? Freq::Month : f == "year" ? Freq::Year : Freq::Week;
    r.interval = std::max(1, (int)v.getNum("n", 1));
    r.weekdays = (unsigned)v.getNum("days", 0);
    r.monthDay = (int)v.getNum("mday", 0);
    r.nth = (int)v.getNum("nth", 0);
    r.nthWeekday = (int)v.getNum("nthwd", 0);
    r.until = Date::parseIso(v.getStr("until"));
    r.count = (int)v.getNum("count", 0);
    return r;
}

}  // namespace zn
