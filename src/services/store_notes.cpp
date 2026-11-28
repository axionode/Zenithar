// Notes (ADR-0009).
#include "core/i18n.h"
#include "core/markdown.h"
#include "services/store_util.h"

namespace zn {

namespace {
const char* kNoteCols =
    "n.id,n.uuid,n.title,n.body,n.color,n.task_id,n.project_id,n.note_date,n.pinned,n.grid_w,n.grid_h,n.grid_order,n.created_at,"
    "n.updated_at,n.deleted_at IS NOT NULL,(SELECT GROUP_CONCAT(person_id) FROM note_person WHERE note_id=n.id),"
    "(SELECT GROUP_CONCAT(tag_id) FROM note_tag WHERE note_id=n.id)";

void readNote(Stmt& s, Note& n) {
    n.id = s.i(0);
    n.uuid = colUuid(s, 1);
    n.title = s.text(2);
    n.body = s.text(3);
    n.color = (int)s.i(4);
    n.taskId = s.i(5);
    n.projectId = s.i(6);
    n.date = colDate(s, 7);
    n.pinned = s.i(8) != 0;
    n.gw = (int)s.i(9);
    n.gh = (int)s.i(10);
    n.order = s.d(11);
    n.createdAt = s.utf8(12);
    n.updatedAt = s.utf8(13);
    n.deleted = s.i(14) != 0;
    n.people = parseIds(s.utf8(15));
    n.tags = parseIds(s.utf8(16));
}

std::wstring noteTitle(const Note& n) {
    if (!trim(n.title).empty()) return trim(n.title);
    std::wstring f = firstLine(mdPlain(n.body), 60);
    return f.empty() ? std::wstring(tr(S::Sticker)) : f;
}
}  // namespace

std::vector<Note> Store::queryNotes(const NoteQuery& q) {
    std::string sql = std::string("SELECT ") + kNoteCols +
                      " FROM note n LEFT JOIN project p ON p.id=n.project_id LEFT JOIN task t ON t.id=n.task_id "
                      "WHERE n.deleted_at IS NULL AND (p.id IS NULL OR p.deleted_at IS NULL) AND (t.id IS NULL OR t.deleted_at IS NULL)";
    std::vector<SqlParam> ps;
    auto in = [&](const std::vector<i64>& v) {
        std::string s = "(";
        for (size_t i = 0; i < v.size(); ++i) { s += i ? ",?" : "?"; ps.push_back({false, v[i], {}}); }
        return s + ")";
    };
    if (!q.projects.empty()) {
        bool none = std::find(q.projects.begin(), q.projects.end(), 0) != q.projects.end();
        std::vector<i64> real;
        for (i64 id : q.projects) if (id) real.push_back(id);
        sql += " AND (";
        if (!real.empty()) {
            sql += "n.project_id IN " + in(real);
            if (!q.projectsIncludeTasks) sql += " AND n.task_id IS NULL";
        }
        if (none) sql += std::string(real.empty() ? "" : " OR ") + "n.project_id IS NULL";
        sql += ")";
    }
    if (!q.tasks.empty()) sql += " AND n.task_id IN " + in(q.tasks);
    if (!q.people.empty()) {
        std::string a = "EXISTS (SELECT 1 FROM note_person np WHERE np.note_id=n.id AND np.person_id IN " + in(q.people) + ")";
        if (q.peopleViaTask) a = "(" + a + " OR EXISTS (SELECT 1 FROM task_person tp WHERE tp.task_id=n.task_id AND tp.person_id IN " + in(q.people) + "))";
        sql += " AND " + a;
    }
    if (!q.tags.empty()) sql += " AND EXISTS (SELECT 1 FROM note_tag nt WHERE nt.note_id=n.id AND nt.tag_id IN " + in(q.tags) + ")";
    if (q.from.set()) { sql += " AND n.note_date >= ?"; ps.push_back({true, 0, q.from.iso()}); }
    if (q.to.set()) { sql += " AND n.note_date <= ?"; ps.push_back({true, 0, q.to.iso()}); }
    if (q.noDate) sql += " AND n.note_date IS NULL";
    if (q.types) {
        std::vector<std::string> c;
        if (q.types & 1) c.push_back("(n.task_id IS NULL AND n.project_id IS NULL AND n.note_date IS NULL)");
        if (q.types & 2) c.push_back("n.task_id IS NOT NULL");
        if (q.types & 4) c.push_back("(n.project_id IS NOT NULL AND n.task_id IS NULL)");
        if (q.types & 8) c.push_back("n.note_date IS NOT NULL");
        sql += " AND (";
        for (size_t i = 0; i < c.size(); ++i) sql += (i ? " OR " : "") + c[i];
        sql += ")";
    }
    if (!trim(q.text).empty()) {
        std::string f = ftsQuery(trim(q.text));
        if (!f.empty()) { sql += " AND n.id IN (SELECT ref FROM search WHERE kind='note' AND search MATCH ?)"; ps.push_back({true, 0, f}); }
    }
    switch (q.sort) {
        case 1: sql += " ORDER BY n.pinned DESC, n.updated_at DESC"; break;
        case 2: sql += " ORDER BY n.pinned DESC, n.created_at DESC"; break;
        case 3: sql += " ORDER BY n.pinned DESC, n.note_date IS NULL, n.note_date DESC, n.updated_at DESC"; break;
        default: sql += " ORDER BY n.pinned DESC, n.grid_order, n.id"; break;
    }
    Stmt s = db_.prep(sql);
    for (size_t i = 0; i < ps.size(); ++i) {
        if (ps[i].text) s.bind((int)i + 1, ps[i].s);
        else s.bind((int)i + 1, (i64)ps[i].i);
    }
    std::vector<Note> out;
    while (s.step()) {
        Note n;
        readNote(s, n);
        out.push_back(std::move(n));
    }
    return out;
}

bool Store::getNote(i64 id, Note& n) {
    Stmt s = db_.prep(std::string("SELECT ") + kNoteCols + " FROM note n WHERE n.id=?");
    s.bind(1, id);
    if (!s.step()) return false;
    readNote(s, n);
    return true;
}

void Store::writeNoteLinks(const Note& n) {
    Stmt a = db_.prep("DELETE FROM note_person WHERE note_id=?");
    a.bind(1, n.id).run();
    for (i64 p : n.people) {
        Stmt s = db_.prep("INSERT OR IGNORE INTO note_person(note_id, person_id) VALUES(?,?)");
        s.bind(1, n.id).bind(2, p).run();
    }
    Stmt b = db_.prep("DELETE FROM note_tag WHERE note_id=?");
    b.bind(1, n.id).run();
    for (i64 t : n.tags) {
        Stmt s = db_.prep("INSERT OR IGNORE INTO note_tag(note_id, tag_id) VALUES(?,?)");
        s.bind(1, n.id).bind(2, t).run();
    }
}

static std::wstring bindingText(const Store& st, const Note& n, Store& self) {
    std::wstring r;
    if (n.taskId) {
        Task t;
        if (self.getTask(n.taskId, t)) r += std::wstring(tr(S::BindTask)) + L" " + t.title;
    }
    if (n.projectId && !n.taskId) r += (r.empty() ? L"" : L", ") + std::wstring(tr(S::BindProject)) + L" " + st.projectName(n.projectId);
    if (n.date.set()) r += (r.empty() ? L"" : L", ") + dateNum(n.date);
    return r.empty() ? std::wstring(tr(S::Sticker)) : r;
}

i64 Store::createNote(Note n) {
    Tx tx(db_);
    if (n.taskId) {
        Task t;
        if (getTask(n.taskId, t)) n.projectId = t.projectId;
    }
    n.uuid = newUuidBytes();
    std::string now = utcNowIso();
    if (n.order == 0) {
        Stmt m = db_.prep("SELECT COALESCE(MIN(grid_order),0) FROM note");
        n.order = m.step() ? m.d(0) - 1 : 0;  // new notes appear first
    }
    Stmt s = db_.prep("INSERT INTO note(uuid,title,body,color,task_id,project_id,note_date,pinned,grid_w,grid_h,grid_order,created_at,updated_at)"
                      " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?)");
    bindUuid(s, 1, n.uuid);
    s.bind(2, n.title).bind(3, n.body).bind(4, n.color);
    bindId(s, 5, n.taskId);
    bindId(s, 6, n.projectId);
    bindDate(s, 7, n.date);
    s.bind(8, n.pinned ? 1 : 0).bind(9, std::clamp(n.gw, 1, 4)).bind(10, std::clamp(n.gh, 1, 6)).bind(11, n.order).bind(12, now).bind(13, now).run();
    n.id = db_.lastId();
    writeNoteLinks(n);
    searchPut("note", n.id, n.title, n.body);
    if (n.taskId) {
        Task t;
        if (getTask(n.taskId, t)) {
            Activity a = taskActivity(t, Action::NoteAdded);
            a.changes = {{L"", L"", noteTitle(n)}};
            log(a);
        }
    } else {
        Activity a;
        a.entity = Entity::Note;
        a.entityId = n.id;
        a.entityUuid = n.uuid;
        a.entityTitle = noteTitle(n);
        a.projectId = n.projectId;
        a.action = Action::Created;
        log(a);
    }
    tx.commit();
    i64 id = n.id;
    pushUndo([this, id] { deleteNote(id); }, [this, id] { restoreNote(id); });
    changed();
    return id;
}

void Store::saveNote(const Note& before, const Note& afterIn) {
    Note n = afterIn;
    Tx tx(db_);
    if (n.taskId) {
        Task t;
        if (getTask(n.taskId, t)) n.projectId = t.projectId;
    }
    Stmt s = db_.prep("UPDATE note SET title=?, body=?, color=?, task_id=?, project_id=?, note_date=?, pinned=?, grid_w=?, grid_h=?, updated_at=? WHERE id=?");
    s.bind(1, n.title).bind(2, n.body).bind(3, n.color);
    bindId(s, 4, n.taskId);
    bindId(s, 5, n.projectId);
    bindDate(s, 6, n.date);
    s.bind(7, n.pinned ? 1 : 0).bind(8, std::clamp(n.gw, 1, 4)).bind(9, std::clamp(n.gh, 1, 6)).bind(10, utcNowIso()).bind(11, n.id).run();
    writeNoteLinks(n);
    searchPut("note", n.id, n.title, n.body);
    Activity a;
    a.entity = Entity::Note;
    a.entityId = n.id;
    a.entityUuid = n.uuid;
    a.entityTitle = noteTitle(n);
    a.projectId = n.projectId;
    a.action = Action::Updated;
    if (before.taskId != n.taskId || before.projectId != n.projectId || before.date != n.date) {
        a.changes = {{L"binding", bindingText(*this, before, *this), bindingText(*this, n, *this)}};
        log(a);
    }
    if (before.body != n.body || before.title != n.title) {
        a.changes = {{L"body", L"", L""}};
        log(a, "note:" + std::to_string(n.id) + ":body");
    }
    tx.commit();
    Note b = before;
    pushUndo([this, n, b] { saveNote(n, b); }, [this, n, b] { saveNote(b, n); });
    changed();
}

void Store::setNoteGrid(i64 id, int w, int h) {
    Note n;
    if (!getNote(id, n)) return;
    int ow = n.gw, oh = n.gh;
    Stmt s = db_.prep("UPDATE note SET grid_w=?, grid_h=? WHERE id=?");
    s.bind(1, std::clamp(w, 1, 4)).bind(2, std::clamp(h, 1, 6)).bind(3, id).run();
    pushUndo([this, id, ow, oh] { setNoteGrid(id, ow, oh); }, [this, id, w, h] { setNoteGrid(id, w, h); });
    changed();
}

void Store::moveNote(i64 id, double order) {
    Note n;
    if (!getNote(id, n)) return;
    double old = n.order;
    Stmt s = db_.prep("UPDATE note SET grid_order=? WHERE id=?");
    s.bind(1, order).bind(2, id).run();
    pushUndo([this, id, old] { moveNote(id, old); }, [this, id, order] { moveNote(id, order); });
    changed();
}

double Store::noteOrderBefore(i64 beforeId) {
    if (!beforeId) {
        Stmt m = db_.prep("SELECT COALESCE(MAX(grid_order),0)+1 FROM note");
        return m.step() ? m.d(0) : 1;
    }
    Note n;
    if (!getNote(beforeId, n)) return 0;
    Stmt p = db_.prep("SELECT MAX(grid_order) FROM note WHERE grid_order < ? AND deleted_at IS NULL");
    p.bind(1, n.order);
    double prev = (p.step() && !p.isNull(0)) ? p.d(0) : n.order - 2;
    return (prev + n.order) / 2;
}

void Store::toggleNoteCheck(i64 id, int srcLine) {
    Note n;
    if (!getNote(id, n)) return;
    Note m = n;
    m.body = mdToggleCheck(n.body, srcLine);
    saveNote(n, m);
}

void Store::deleteNote(i64 id) {
    Note n;
    if (!getNote(id, n)) return;
    Tx tx(db_);
    Stmt s = db_.prep("UPDATE note SET deleted_at=? WHERE id=?");
    s.bind(1, utcNowIso()).bind(2, id).run();
    Activity a;
    a.entity = Entity::Note;
    a.entityId = id;
    a.entityUuid = n.uuid;
    a.entityTitle = noteTitle(n);
    a.projectId = n.projectId;
    a.action = Action::Deleted;
    log(a);
    tx.commit();
    pushUndo([this, id] { restoreNote(id); }, [this, id] { deleteNote(id); });
    changed();
}

void Store::restoreNote(i64 id) {
    Stmt s = db_.prep("UPDATE note SET deleted_at=NULL WHERE id=?");
    s.bind(1, id).run();
    Note n;
    if (getNote(id, n)) {
        Activity a;
        a.entity = Entity::Note;
        a.entityId = id;
        a.entityUuid = n.uuid;
        a.entityTitle = noteTitle(n);
        a.projectId = n.projectId;
        a.action = Action::Restored;
        log(a);
    }
    pushUndo([this, id] { deleteNote(id); }, [this, id] { restoreNote(id); });
    changed();
}

}  // namespace zn
