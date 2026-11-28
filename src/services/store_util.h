#pragma once
// Internal helpers shared by store*.cpp.
#include <algorithm>
#include <string>
#include <vector>

#include "core/json.h"
#include "core/text.h"
#include "services/store.h"

namespace zn {

inline void bindDate(Stmt& s, int i, Date d) {
    if (d.set()) s.bind(i, d.iso());
    else s.bindNull(i);
}
inline Date colDate(Stmt& s, int c) { return s.isNull(c) ? Date{} : Date::parseIso(s.utf8(c)); }
inline void bindId(Stmt& s, int i, i64 id) {
    if (id) s.bind(i, id);
    else s.bindNull(i);
}
inline void bindUuid(Stmt& s, int i, const std::string& u) { s.bindBlob(i, u.data(), u.size()); }
inline std::string colUuid(Stmt& s, int c) {
    Bytes b = s.blob(c);
    return std::string(b.begin(), b.end());
}
inline std::vector<i64> parseIds(const std::string& s) {
    std::vector<i64> v;
    size_t a = 0;
    while (a < s.size()) {
        size_t e = s.find(',', a);
        if (e == std::string::npos) e = s.size();
        if (e > a) v.push_back(std::strtoll(s.c_str() + a, nullptr, 10));
        a = e + 1;
    }
    return v;
}
inline std::string changesJson(const std::vector<Change>& cs) {
    json::Value a = json::Value::arr();
    for (auto& c : cs) {
        json::Value o = json::Value::obj();
        o.set("f", json::Value::str(toUtf8(c.field)));
        o.set("o", json::Value::str(toUtf8(c.oldV)));
        o.set("n", json::Value::str(toUtf8(c.newV)));
        a.push(o);
    }
    return json::write(a);
}
inline std::vector<Change> changesFromJson(const std::string& s) {
    std::vector<Change> out;
    json::Value v;
    if (!json::parse(s, v) || v.t != json::Value::T::Arr) return out;
    for (auto& o : v.a) out.push_back({fromUtf8(o.getStr("f")), fromUtf8(o.getStr("o")), fromUtf8(o.getStr("n"))});
    return out;
}
inline bool sameIds(std::vector<i64> a, std::vector<i64> b) {
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b;
}

}  // namespace zn
