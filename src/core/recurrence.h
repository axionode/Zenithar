#pragma once
// Repeating tasks (ADR-0020).
#include <string>
#include <vector>

#include "core/model.h"

namespace zn {

// All occurrences of the rule in [from, to] (inclusive), counting from start. maxN caps the result.
std::vector<Date> recOccurrences(const RecRule& r, Date start, Date from, Date to, int maxN = 1000);
std::string recToJson(const RecRule& r);
RecRule recFromJson(const std::string& s);

}  // namespace zn
