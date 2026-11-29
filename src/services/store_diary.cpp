// Personal diary (ADR-0021). Independent entity: no links, no journal rows, no global search index.
// Every change is still one statement or transaction with undo, like the rest of the store.
#include <algorithm>
#include <set>

#include "core/text.h"
#include "services/store.h"
#include "services/store_util.h"

namespace zn {

namespace {

const char* kCols = "id,uuid,entry_date,title,body,mood,favorite,created_at,updated_at,deleted_at";

void readEntry(Stmt& s, DiaryEntry& e) {
    e.id = s.i(0);
    e.uuid = colUuid(s, 1);
    e.date = colDate(s, 2);
    e.title = s.text(3);
    e.body = s.text(4);
    e.mood = (int)s.i(5);
    e.favorite = s.i(6) != 0;
    e.createdAt = s.utf8(7);
    e.updatedAt = s.utf8(8);
    e.deleted = !s.isNull(9);
}

int wordCount(const std::wstring& s) {
    int n = 0;
    bool in = false;
    for (wchar_t c : s) {
        bool w = c != L' ' && c != L'\n' && c != L'\t' && c != L'\r';
        if (w && !in) ++n;
        in = w;
    }
    return n;
}

}  // namespace

std::vector<DiaryEntry> Store::diary(const DiaryQuery& q) {
    std::vector<DiaryEntry> out;
    std::string sql = std::string("SELECT ") + kCols + " FROM diary_entry WHERE deleted_at IS NULL";
    if (q.from.set()) sql += " AND entry_date >= ?1";
    if (q.to.set()) sql += " AND entry_date <= ?2";
    if (q.favoritesOnly) sql += " AND favorite = 1";
    if (q.mood >= 0) sql += " AND mood = ?3";
    sql += q.newestFirst ? " ORDER BY entry_date DESC, created_at DESC" : " ORDER BY entry_date ASC, created_at ASC";
    Stmt s = db_.prep(sql);
    if (q.from.set()) s.bind(1, q.from.iso());
    if (q.to.set()) s.bind(2, q.to.iso());
    if (q.mood >= 0) s.bind(3, q.mood);
    std::wstring needle = trim(q.text);
    while (s.step()) {
        DiaryEntry e;
        readEntry(s, e);
        // SQLite LIKE folds only ASCII; Cyrillic needs our own case folding
        if (!needle.empty() && !containsCI(e.title, needle) && !containsCI(e.body, needle)) continue;
        out.push_back(std::move(e));
    }
    return out;
}

bool Store::getDiary(i64 id, DiaryEntry& e) {
    Stmt s = db_.prep(std::string("SELECT ") + kCols + " FROM diary_entry WHERE id=?");
    s.bind(1, id);
    if (!s.step()) return false;
    readEntry(s, e);
    return true;
}

i64 Store::createDiary(DiaryEntry e) {
    if (!e.date.set()) e.date = Date::today();
    if (e.uuid.empty()) e.uuid = newUuidBytes();
    std::string now = utcNowIso();
    if (e.createdAt.empty()) e.createdAt = now;
    Stmt s = db_.prep("INSERT INTO diary_entry(uuid,entry_date,title,body,mood,favorite,created_at,updated_at) VALUES(?,?,?,?,?,?,?,?)");
    bindUuid(s, 1, e.uuid);
    s.bind(2, e.date.iso()).bind(3, e.title).bind(4, e.body).bind(5, std::clamp(e.mood, 0, 5)).bind(6, e.favorite ? 1 : 0);
    s.bind(7, e.createdAt).bind(8, now);
    if (!s.run()) return 0;
    i64 id = db_.lastId();
    pushUndo([this, id] { deleteDiary(id); }, [this, id] { restoreDiary(id); });
    changed();
    return id;
}

void Store::saveDiary(const DiaryEntry& before, const DiaryEntry& after) {
    if (!after.id) return;
    Stmt s = db_.prep("UPDATE diary_entry SET entry_date=?, title=?, body=?, mood=?, favorite=?, updated_at=? WHERE id=?");
    s.bind(1, (after.date.set() ? after.date : before.date).iso()).bind(2, after.title).bind(3, after.body);
    s.bind(4, std::clamp(after.mood, 0, 5)).bind(5, after.favorite ? 1 : 0).bind(6, utcNowIso()).bind(7, after.id).run();
    DiaryEntry b = before, a = after;
    pushUndo([this, b, a] { saveDiary(a, b); }, [this, b, a] { saveDiary(b, a); });
    changed();
}

void Store::deleteDiary(i64 id) {
    Stmt s = db_.prep("UPDATE diary_entry SET deleted_at=? WHERE id=? AND deleted_at IS NULL");
    s.bind(1, utcNowIso()).bind(2, id).run();
    pushUndo([this, id] { restoreDiary(id); }, [this, id] { deleteDiary(id); });
    changed();
}

void Store::restoreDiary(i64 id) {
    Stmt s = db_.prep("UPDATE diary_entry SET deleted_at=NULL WHERE id=?");
    s.bind(1, id).run();
    pushUndo([this, id] { deleteDiary(id); }, [this, id] { restoreDiary(id); });
    changed();
}

std::vector<int> Store::diaryDays(Date from, Date to) {
    std::vector<int> out;
    Stmt s = db_.prep("SELECT DISTINCT entry_date FROM diary_entry WHERE deleted_at IS NULL AND entry_date BETWEEN ? AND ? ORDER BY entry_date");
    s.bind(1, from.iso()).bind(2, to.iso());
    while (s.step()) {
        Date d = Date::parseIso(s.utf8(0));
        if (d.set()) out.push_back(d.key());
    }
    return out;
}

DiaryStats Store::diaryStats(Date today) {
    DiaryStats st;
    std::set<int> days;
    Stmt s = db_.prep("SELECT entry_date, title, body FROM diary_entry WHERE deleted_at IS NULL");
    while (s.step()) {
        Date d = Date::parseIso(s.utf8(0));
        if (!d.set()) continue;
        ++st.entries;
        days.insert(d.key());
        st.words += wordCount(s.text(1)) + wordCount(s.text(2));
        if (!st.first.set() || d < st.first) st.first = d;
        if (!st.last.set() || d > st.last) st.last = d;
    }
    st.days = (int)days.size();
    // consecutive days ending today (or yesterday, so the streak survives until today's entry is written)
    Date d = days.count(today.key()) ? today : today.addDays(-1);
    while (days.count(d.key())) { ++st.streak; d = d.addDays(-1); }
    return st;
}

}  // namespace zn
