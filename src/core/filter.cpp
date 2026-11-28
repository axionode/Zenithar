#include "core/filter.h"

#include <algorithm>

#include "core/json.h"
#include "core/text.h"

namespace zn {

bool Filter::empty() const { return activeCount() == 0; }

int Filter::activeCount() const {
    return (scope != 0) + !projects.empty() + !connections.empty() + !people.empty() + !statuses.empty() +
           !importance.empty() + !efforts.empty() + !tags.empty() + !text.empty() + milestonesOnly;
}

template <class T> static json::Value arrOf(const std::vector<T>& v) {
    json::Value a = json::Value::arr();
    for (auto x : v) a.push(json::Value::num((double)x));
    return a;
}
template <class T> static std::vector<T> vecOf(const json::Value* v) {
    std::vector<T> r;
    if (v && v->t == json::Value::T::Arr)
        for (auto& x : v->a) if (x.t == json::Value::T::Num) r.push_back((T)x.n);
    return r;
}

std::string Filter::toJson() const {
    json::Value v = json::Value::obj();
    v.set("scope", json::Value::num(scope));
    v.set("projects", arrOf(projects));
    v.set("connections", arrOf(connections));
    v.set("people", arrOf(people));
    v.set("peopleMode", json::Value::num(peopleMode));
    v.set("statuses", arrOf(statuses));
    v.set("importance", arrOf(importance));
    v.set("efforts", arrOf(efforts));
    v.set("tags", arrOf(tags));
    v.set("tagsAll", json::Value::boolean(tagsAll));
    v.set("text", json::Value::str(toUtf8(text)));
    v.set("milestones", json::Value::boolean(milestonesOnly));
    return json::write(v);
}

Filter Filter::fromJson(const std::string& s) {
    Filter f;
    json::Value v;
    if (!json::parse(s, v) || v.t != json::Value::T::Obj) return f;
    f.scope = (int)v.getNum("scope");
    f.projects = vecOf<i64>(v.get("projects"));
    f.connections = vecOf<i64>(v.get("connections"));
    f.people = vecOf<i64>(v.get("people"));
    f.peopleMode = (int)v.getNum("peopleMode");
    f.statuses = vecOf<i64>(v.get("statuses"));
    f.importance = vecOf<int>(v.get("importance"));
    f.efforts = vecOf<int>(v.get("efforts"));
    f.tags = vecOf<i64>(v.get("tags"));
    f.tagsAll = v.getBool("tagsAll");
    f.text = fromUtf8(v.getStr("text"));
    f.milestonesOnly = v.getBool("milestones");
    return f;
}

std::string importanceSql(const char* t) {
    return std::string("COALESCE((SELECT MAX(g.importance) FROM task_tag tt JOIN tag g ON g.id = tt.tag_id WHERE tt.task_id = ") + t +
           ".id AND g.importance > 0), 2)";
}

std::string ftsQuery(const std::wstring& text) {
    std::string q;
    std::wstring cur;
    auto flush = [&]() {
        if (cur.empty()) return;
        std::string w = toUtf8(cur);
        std::string e;
        for (char c : w) { if (c == '"') e += "\"\""; else e += c; }
        if (!q.empty()) q += ' ';
        q += "\"" + e + "\"*";
        cur.clear();
    };
    for (wchar_t c : text) {
        if (c == L' ' || c == L'\t' || c == L'\n') flush();
        else cur += c;
    }
    flush();
    return q;
}

static std::string inList(size_t n) {
    std::string s = "(";
    for (size_t i = 0; i < n; ++i) s += i ? ",?" : "?";
    return s + ")";
}

void filterTaskSql(const Filter& f, const std::vector<i64>& connProjects, bool personalNoProject, std::string& w,
                   std::vector<SqlParam>& ps) {
    auto addInts = [&](const auto& v) { for (auto x : v) ps.push_back({false, (long long)x, {}}); };
    if (f.scope == 1) w += personalNoProject ? " AND t.project_id IS NOT NULL AND p.is_personal = 0" : " AND (p.is_personal IS NULL OR p.is_personal = 0)";
    if (f.scope == 2) w += personalNoProject ? " AND (t.project_id IS NULL OR p.is_personal = 1)" : " AND p.is_personal = 1";
    std::vector<i64> projs = f.projects;
    for (i64 id : connProjects) if (std::find(projs.begin(), projs.end(), id) == projs.end()) projs.push_back(id);
    if (!projs.empty()) {
        bool none = std::find(projs.begin(), projs.end(), 0) != projs.end();
        std::vector<i64> real;
        for (i64 id : projs) if (id) real.push_back(id);
        w += " AND (";
        if (!real.empty()) { w += "t.project_id IN " + inList(real.size()); addInts(real); }
        if (none) w += std::string(real.empty() ? "" : " OR ") + "t.project_id IS NULL";
        w += ")";
    }
    if (!f.people.empty()) {
        std::string roles = f.peopleMode == 1 ? " AND tp.role = 0" : f.peopleMode == 2 ? " AND tp.role = 1" : "";
        w += " AND EXISTS (SELECT 1 FROM task_person tp WHERE tp.task_id = t.id" + roles + " AND tp.person_id IN " + inList(f.people.size()) + ")";
        addInts(f.people);
    }
    if (!f.statuses.empty()) { w += " AND t.status_id IN " + inList(f.statuses.size()); addInts(f.statuses); }
    if (!f.importance.empty()) { w += " AND " + importanceSql("t") + " IN " + inList(f.importance.size()); addInts(f.importance); }
    if (!f.efforts.empty()) { w += " AND t.effort IN " + inList(f.efforts.size()); addInts(f.efforts); }
    if (!f.tags.empty()) {
        if (f.tagsAll) {
            w += " AND (SELECT COUNT(DISTINCT tt2.tag_id) FROM task_tag tt2 WHERE tt2.task_id = t.id AND tt2.tag_id IN " + inList(f.tags.size()) + ") = ?";
            addInts(f.tags);
            ps.push_back({false, (long long)f.tags.size(), {}});
        } else {
            w += " AND EXISTS (SELECT 1 FROM task_tag tt2 WHERE tt2.task_id = t.id AND tt2.tag_id IN " + inList(f.tags.size()) + ")";
            addInts(f.tags);
        }
    }
    if (!trim(f.text).empty()) {
        std::string q = ftsQuery(trim(f.text));
        if (!q.empty()) {
            w += " AND t.id IN (SELECT ref FROM search WHERE kind = 'task' AND search MATCH ?)";
            ps.push_back({true, 0, q});
        }
    }
    if (f.milestonesOnly) w += " AND t.is_milestone = 1";
}

void sortFocus(std::vector<Task>& v, const FocusOptions& o, Date today) {
    std::stable_sort(v.begin(), v.end(), [&](const Task& a, const Task& b) {
        if (o.overdueFirst) {
            bool oa = a.overdue(today), ob = b.overdue(today);
            if (oa != ob) return oa;
        }
        for (FocusKey k : o.order) {
            switch (k) {
                case FocusKey::Importance:
                    if (a.importance != b.importance) return a.importance > b.importance;
                    break;
                case FocusKey::Due: {
                    int da = a.due.set() ? a.due.key() : 99999999, db = b.due.set() ? b.due.key() : 99999999;
                    if (da != db) return da < db;
                    break;
                }
                case FocusKey::Effort:
                    if (a.effort != b.effort) return o.effortDesc ? a.effort > b.effort : a.effort < b.effort;
                    break;
            }
        }
        return a.id < b.id;
    });
}

}  // namespace zn
