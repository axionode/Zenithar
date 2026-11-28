#pragma once
// One filter model for the calendar, side panels and the tasks page (ADR-0012).
#include <string>
#include <vector>

#include "core/model.h"

namespace zn {

struct Filter {
    int scope = 0;                   // 0 all, 1 work, 2 personal
    std::vector<i64> projects;       // 0 = "no project"
    std::vector<i64> connections;
    std::vector<i64> people;
    int peopleMode = 0;              // 0 any role, 1 responsible, 2 executor
    std::vector<i64> statuses;
    std::vector<int> importance;     // 1 low, 2 normal, 3 high, 4 critical
    std::vector<int> efforts;
    std::vector<i64> tags;
    bool tagsAll = false;
    std::wstring text;
    bool milestonesOnly = false;

    bool empty() const;
    int activeCount() const;
    std::string toJson() const;
    static Filter fromJson(const std::string& s);
};

struct SqlParam {
    bool text = false;
    long long i = 0;
    std::string s;
};

std::string importanceSql(const char* taskAlias);   // SQL expression with the task importance (ADR-0004)
std::string ftsQuery(const std::wstring& text);     // prefix query for FTS5, quotes escaped

// Appends " AND ..." conditions for tasks aliased t joined with LEFT JOIN project p.
// connProjects: projects of the selected connections; personalNoProject: tasks without project count as personal.
void filterTaskSql(const Filter& f, const std::vector<i64>& connProjects, bool personalNoProject, std::string& where,
                   std::vector<SqlParam>& params);

enum class FocusKey : int { Importance = 0, Due, Effort };
struct FocusOptions {
    std::vector<FocusKey> order{FocusKey::Importance, FocusKey::Due, FocusKey::Effort};
    bool overdueFirst = true;
    bool effortDesc = true;
};
void sortFocus(std::vector<Task>& v, const FocusOptions& o, Date today);

}  // namespace zn
