#pragma once
// Public holidays (ADR-0007): rules compiled in, Easter computed, no network.
#include <string>
#include <vector>

#include "core/date.h"

namespace zn {

struct Holiday {
    Date date;              // the holiday itself
    Date observed;          // day off when moved (US federal, GB substitute, LV); equals date otherwise
    std::string country;    // "US", "CZ", ...
    std::wstring nameEn, nameRu;
    bool dayOff = true;     // false: commemorated but a working day (e.g. SK since 2024)
};

Date easterSunday(int year);
const std::vector<std::string>& holidayCountries();
std::vector<Holiday> holidaysInRange(Date from, Date to, const std::vector<std::string>& countries);  // inclusive

}  // namespace zn
