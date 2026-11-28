#include "core/ics.h"

#include <cstdio>
#include <cstdlib>

namespace zn {

std::string icsEscape(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
            case '\\': o += "\\\\"; break;
            case ';': o += "\\;"; break;
            case ',': o += "\\,"; break;
            case '\n': o += "\\n"; break;
            case '\r': break;
            default: o += c;
        }
    }
    return o;
}

std::string icsFold(const std::string& line) {
    std::string o;
    size_t n = 0;  // octets on the current physical line
    size_t limit = 75;
    for (size_t i = 0; i < line.size();) {
        unsigned char c = (unsigned char)line[i];
        size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        if (n + len > limit) {
            o += "\r\n ";
            n = 1;
            limit = 75;
        }
        o.append(line, i, len);
        n += len;
        i += len;
    }
    o += "\r\n";
    return o;
}

static std::string ymd(Date d) {
    char b[16];
    std::snprintf(b, sizeof(b), "%04d%02d%02d", d.y, d.m, d.d);
    return b;
}

std::string icsCalendar(const std::vector<IcsEvent>& events, const std::string& stamp) {
    std::string o;
    o += icsFold("BEGIN:VCALENDAR");
    o += icsFold("VERSION:2.0");
    o += icsFold("PRODID:-//Zenithar//Zenithar 0.1//EN");
    o += icsFold("CALSCALE:GREGORIAN");
    o += icsFold("METHOD:PUBLISH");
    for (const IcsEvent& e : events) {
        if (!e.start.set()) continue;
        o += icsFold("BEGIN:VEVENT");
        o += icsFold("UID:" + e.uid);
        o += icsFold("DTSTAMP:" + stamp);
        if (e.time.size() == 5) {
            int h = std::atoi(e.time.substr(0, 2).c_str()), m = std::atoi(e.time.substr(3, 2).c_str());
            Date endDay = e.start;
            int total = h * 60 + m + e.durationMin;
            if (total >= 24 * 60) { endDay = e.start.addDays(1); total -= 24 * 60; }
            char a[32], b[32];
            std::snprintf(a, sizeof(a), "%sT%02d%02d00", ymd(e.start).c_str(), h, m);
            std::snprintf(b, sizeof(b), "%sT%02d%02d00", ymd(endDay).c_str(), total / 60, total % 60);
            o += icsFold(std::string("DTSTART:") + a);
            o += icsFold(std::string("DTEND:") + b);
        } else {
            Date last = e.end.set() && e.start <= e.end ? e.end : e.start;
            o += icsFold("DTSTART;VALUE=DATE:" + ymd(e.start));
            o += icsFold("DTEND;VALUE=DATE:" + ymd(last.addDays(1)));
        }
        o += icsFold("SUMMARY:" + icsEscape(e.summary));
        if (!e.description.empty()) o += icsFold("DESCRIPTION:" + icsEscape(e.description));
        if (!e.categories.empty()) o += icsFold("CATEGORIES:" + e.categories);
        o += icsFold("TRANSP:TRANSPARENT");
        o += icsFold("END:VEVENT");
    }
    o += icsFold("END:VCALENDAR");
    return o;
}

}  // namespace zn
