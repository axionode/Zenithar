#pragma once
// RFC 5545 export (ADR-0016): one-way file, no network.
#include <string>
#include <vector>

#include "core/date.h"

namespace zn {

struct IcsEvent {
    std::string uid;          // stable: task uuid + "@zenithar"
    Date start, end;          // end inclusive (all-day); converted to exclusive DTEND
    std::string time;         // "HH:MM" local floating time, empty = all day
    int durationMin = 30;
    std::string summary, description, categories;  // UTF-8
};

std::string icsEscape(const std::string& s);
std::string icsFold(const std::string& line);   // folds at 75 octets, CRLF, never splits UTF-8 sequences
std::string icsCalendar(const std::vector<IcsEvent>& events, const std::string& dtstampUtc /* 20261128T130500Z */);

}  // namespace zn
