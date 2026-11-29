#include "services/store.h"

#include "core/i18n.h"
#include "core/journal.h"
#include "core/markdown.h"
#include "services/store_util.h"
#include "storage/schema.h"

namespace zn {

std::wstring statusDefaultName(StatusCat c) {
    switch (c) {
        case StatusCat::Todo: return tr(S::StTodo);
        case StatusCat::Active: return tr(S::StActive);
        case StatusCat::Waiting: return tr(S::StWaiting);
        case StatusCat::Review: return tr(S::StReview);
        case StatusCat::Done: return tr(S::StDone);
        case StatusCat::Cancelled: return tr(S::StCancelled);
    }
    return {};
}

// ---------------------------------------------------------------- lifecycle

Status Store::open(const std::wstring& path, const u8* key, bool create) {
    Status st = db_.open(path, key, create);
    if (!st) return st;
    db_.exec("PRAGMA journal_mode=WAL");
    db_.exec("PRAGMA synchronous=FULL");
    db_.exec("PRAGMA foreign_keys=ON");
    db_.exec("PRAGMA secure_delete=ON");
    int v = db_.userVersion();
    if (v > kSchemaVersion) { db_.close(); return Status::fail(Ec::TooNew); }
    if (v == 0) {
        Tx tx(db_);
        if (!db_.exec(kWorkspaceSchemaV1) || !db_.exec(kWorkspaceMigrateV2)) { db_.close(); return Status::fail(Ec::Corrupt, "schema"); }
        db_.setUserVersion(kSchemaVersion);
        tx.commit();
    } else if (v < kSchemaVersion) {
        // Upgrade an existing workspace. Migrations only add tables; the owner keeps a copy of the file first (ADR-0021).
        // The copy is best effort: the migration itself is additive and runs in one transaction.
        migrationCopied = false;
        if (beforeMigrate) {
            db_.exec("PRAGMA wal_checkpoint(TRUNCATE)");
            migrationCopied = beforeMigrate(v);
        }
        Tx tx(db_);
        bool ok = true;
        if (v < 2) ok = db_.exec(kWorkspaceMigrateV2);
        if (!ok) { db_.close(); return Status::fail(Ec::Corrupt, "migrate"); }
        db_.setUserVersion(kSchemaVersion);
        tx.commit();
        migratedFrom = v;
    }
    {
        Stmt s = db_.prep("PRAGMA quick_check");
        if (s.step() && s.utf8(0) != "ok") { db_.close(); return Status::fail(Ec::Corrupt, "quick_check"); }
    }
    loadRefs();
    actor = me_;
    changed();
    return {};
}

void Store::close() {
    db_.close();
    clearUndo();
    people.clear();
    projects.clear();
    connections.clear();
    statuses.clear();
    tags.clear();
    me_ = 0;
}

bool Store::integrityOk() {
    Stmt s = db_.prep("PRAGMA integrity_check");
    return s.step() && s.utf8(0) == "ok";
}

void Store::seed(const std::wstring& ownerName) {
    Tx tx(db_);
    std::string now = utcNowIso();
    if (people.empty() || !me_) {
        Stmt s = db_.prep("INSERT INTO person(uuid,name,initials,color,is_me,created_at,updated_at) VALUES(?,?,?,?,1,?,?)");
        std::string u = newUuidBytes();
        bindUuid(s, 1, u);
        s.bind(2, ownerName).bind(3, initialsOf(ownerName)).bind(4, 0).bind(5, now).bind(6, now).run();
    }
    Stmt cnt = db_.prep("SELECT COUNT(*) FROM status");
    if (cnt.step() && cnt.i(0) == 0) {
        struct Def { StatusCat c; int color; };
        // palette indices: 2 #81A1C1, 0 #88C0D0, 6 #EBCB8B, 8 #B48EAD, 7 #A3BE8C, 13 #9AA9BC
        Def defs[] = {{StatusCat::Todo, 2}, {StatusCat::Active, 0}, {StatusCat::Waiting, 6},
                      {StatusCat::Review, 8}, {StatusCat::Done, 7}, {StatusCat::Cancelled, 13}};
        int i = 0;
        for (auto& d : defs) {
            Stmt s = db_.prep("INSERT INTO status(uuid,name,color,category,sort,is_default) VALUES(?,?,?,?,?,?)");
            std::string u = newUuidBytes();
            bindUuid(s, 1, u);
            s.bind(2, statusDefaultName(d.c)).bind(3, d.color).bind(4, (int)d.c).bind(5, (double)++i).bind(6, d.c == StatusCat::Todo ? 1 : 0).run();
        }
    }
    Stmt tc = db_.prep("SELECT COUNT(*) FROM tag");
    if (tc.step() && tc.i(0) == 0) {
        struct T { S name; int color; int imp; };
        T defs[] = {{S::TagCritical, 4, 4}, {S::TagImportant, 5, 3}, {S::TagNotUrgent, 13, 1}};
        int i = 0;
        for (auto& d : defs) {
            Stmt s = db_.prep("INSERT INTO tag(uuid,name,color,importance,sort) VALUES(?,?,?,?,?)");
            std::string u = newUuidBytes();
            bindUuid(s, 1, u);
            s.bind(2, tr(d.name)).bind(3, d.color).bind(4, d.imp).bind(5, (double)++i).run();
        }
    }
    tx.commit();
    loadRefs();
    actor = me_;
    changed();
}

// ---------------------------------------------------------------- reference data

void Store::loadRefs() {
    people.clear();
    {
        Stmt s = db_.prep("SELECT id,uuid,name,initials,title,contacts,note,color,is_me,archived FROM person ORDER BY is_me DESC, name COLLATE NOCASE");
        while (s.step()) {
            Person p;
            p.id = s.i(0);
            p.uuid = colUuid(s, 1);
            p.name = s.text(2);
            p.initials = s.text(3);
            p.title = s.text(4);
            p.contacts = s.text(5);
            p.note = s.text(6);
            p.color = (int)s.i(7);
            p.isMe = s.i(8) != 0;
            p.archived = s.i(9) != 0;
            if (p.initials.empty()) p.initials = initialsOf(p.name);
            if (p.isMe) me_ = p.id;
            people.push_back(std::move(p));
        }
    }
    projects.clear();
    {
        Stmt s = db_.prep("SELECT id,uuid,name,key,description,color,icon,status,is_personal,start_date,target_date,owner_id,map_x,map_y,sort,"
                          "deleted_at IS NOT NULL FROM project ORDER BY sort, id");
        while (s.step()) {
            Project p;
            p.id = s.i(0);
            p.uuid = colUuid(s, 1);
            p.name = s.text(2);
            p.key = s.text(3);
            p.description = s.text(4);
            p.color = (int)s.i(5);
            p.icon = (Icon)s.i(6);
            if ((int)p.icon <= 0 || (int)p.icon >= (int)Icon::Count) p.icon = Icon::Folder;
            p.status = (ProjectStatus)s.i(7);
            p.personal = s.i(8) != 0;
            p.start = colDate(s, 9);
            p.target = colDate(s, 10);
            p.ownerId = s.i(11);
            p.hasMap = !s.isNull(12);
            p.mapX = s.d(12);
            p.mapY = s.d(13);
            p.sort = s.d(14);
            p.deleted = s.i(15) != 0;
            projects.push_back(std::move(p));
        }
    }
    connections.clear();
    {
        Stmt s = db_.prep("SELECT id,uuid,name,description,color,archived,deleted_at IS NOT NULL FROM connection ORDER BY id");
        while (s.step()) {
            Connection c;
            c.id = s.i(0);
            c.uuid = colUuid(s, 1);
            c.name = s.text(2);
            c.description = s.text(3);
            c.color = (int)s.i(4);
            c.archived = s.i(5) != 0;
            c.deleted = s.i(6) != 0;
            connections.push_back(std::move(c));
        }
        Stmt m = db_.prep("SELECT connection_id, project_id FROM connection_project");
        while (m.step())
            for (auto& c : connections) if (c.id == m.i(0)) c.projects.push_back(m.i(1));
    }
    statuses.clear();
    {
        Stmt s = db_.prep("SELECT id,uuid,name,color,category,sort,is_default,archived FROM status ORDER BY sort, id");
        while (s.step()) {
            TaskStatus t;
            t.id = s.i(0);
            t.uuid = colUuid(s, 1);
            t.name = s.text(2);
            t.color = (int)s.i(3);
            t.cat = (StatusCat)s.i(4);
            t.sort = s.d(5);
            t.isDefault = s.i(6) != 0;
            t.archived = s.i(7) != 0;
            statuses.push_back(std::move(t));
        }
    }
    tags.clear();
    {
        Stmt s = db_.prep("SELECT id,uuid,name,color,importance,sort,archived FROM tag ORDER BY sort, id");
        while (s.step()) {
            Tag t;
            t.id = s.i(0);
            t.uuid = colUuid(s, 1);
            t.name = s.text(2);
            t.color = (int)s.i(3);
            t.importance = (int)s.i(4);
            t.sort = s.d(5);
            t.archived = s.i(6) != 0;
            tags.push_back(std::move(t));
        }
    }
}

const Person* Store::person(i64 id) const { for (auto& p : people) if (p.id == id) return &p; return nullptr; }
const Project* Store::project(i64 id) const { for (auto& p : projects) if (p.id == id) return &p; return nullptr; }
const Connection* Store::connection(i64 id) const { for (auto& c : connections) if (c.id == id) return &c; return nullptr; }
const TaskStatus* Store::status(i64 id) const { for (auto& s : statuses) if (s.id == id) return &s; return nullptr; }
const Tag* Store::tag(i64 id) const { for (auto& t : tags) if (t.id == id) return &t; return nullptr; }
std::wstring Store::personName(i64 id) const { auto p = person(id); return p ? p->name : std::wstring(); }
std::wstring Store::projectName(i64 id) const { auto p = project(id); return p ? p->name : std::wstring(); }
std::wstring Store::statusName(i64 id) const { auto s = status(id); return s ? s->name : std::wstring(); }

i64 Store::defaultStatusId() const {
    for (auto& s : statuses) if (s.isDefault && !s.archived) return s.id;
    return statuses.empty() ? 0 : statuses.front().id;
}

i64 Store::firstStatus(StatusCat c) const {
    for (auto& s : statuses) if (s.cat == c && !s.archived) return s.id;
    return defaultStatusId();
}

i64 Store::afterApprovalStatusId() {
    i64 id = std::atoll(setting("status.after_approval").c_str());
    if (id && status(id)) return id;
    return firstStatus(StatusCat::Done);
}

std::vector<i64> Store::connectionsOf(i64 projectId) const {
    std::vector<i64> r;
    for (auto& c : connections)
        if (!c.deleted && !c.archived && std::find(c.projects.begin(), c.projects.end(), projectId) != c.projects.end()) r.push_back(c.id);
    return r;
}

std::vector<i64> Store::linkedProjects(i64 projectId) const {
    std::vector<i64> r;
    for (i64 cid : connectionsOf(projectId))
        for (i64 p : connection(cid)->projects)
            if (p != projectId && std::find(r.begin(), r.end(), p) == r.end()) r.push_back(p);
    return r;
}

// ---------------------------------------------------------------- settings

std::string Store::setting(const std::string& key, const std::string& def) {
    Stmt s = db_.prep("SELECT value FROM setting WHERE key=?");
    s.bind(1, key);
    return s.step() ? s.utf8(0) : def;
}

int Store::settingInt(const std::string& key, int def) {
    std::string v = setting(key);
    return v.empty() ? def : std::atoi(v.c_str());
}

void Store::setSetting(const std::string& key, const std::string& value) {
    Stmt s = db_.prep("INSERT INTO setting(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    s.bind(1, key).bind(2, value).run();
    changed();
}

void Store::resetSettings(const std::string& prefix) {
    Stmt s = db_.prep(prefix.empty() ? "DELETE FROM setting" : "DELETE FROM setting WHERE substr(key,1,?)=?");
    if (!prefix.empty()) s.bind(1, (int)prefix.size()).bind(2, prefix);
    s.run();
    changed();
}

// ---------------------------------------------------------------- journal

void Store::log(Activity a, const std::string& coalesceKey) {
    if (silent_) return;
    if (a.ts.empty()) a.ts = utcNowIso();
    if (!a.localDate.set()) a.localDate = Date::today();
    if (!a.actorId) a.actorId = actor ? actor : me_;
    if (a.actorName.empty()) a.actorName = personName(a.actorId);
    if (!coalesceKey.empty()) {
        // ADR-0011: edits of one text field within 5 minutes merge into one record
        Stmt last = db_.prep("SELECT id, ts, changes FROM activity WHERE coalesce_key=? ORDER BY id DESC LIMIT 1");
        last.bind(1, coalesceKey);
        if (last.step()) {
            std::string ts = last.utf8(1);
            Stmt maxId = db_.prep("SELECT MAX(id) FROM activity");
            bool isLast = maxId.step() && maxId.i(0) == last.i(0);
            auto secs = [](const std::string& t) {
                if (t.size() < 19) return 0LL;
                Date d = Date::parseIso(t.substr(0, 10));
                return (long long)d.days() * 86400 + std::atoi(t.substr(11, 2).c_str()) * 3600LL +
                       std::atoi(t.substr(14, 2).c_str()) * 60LL + std::atoi(t.substr(17, 2).c_str());
            };
            if (isLast && secs(a.ts) - secs(ts) < 300) {
                auto old = changesFromJson(last.utf8(2));
                std::vector<Change> merged = a.changes;
                if (!old.empty() && !merged.empty()) merged[0].oldV = old[0].oldV;
                Stmt up = db_.prep("UPDATE activity SET ts=?, changes=? WHERE id=?");
                up.bind(1, a.ts).bind(2, changesJson(merged)).bind(3, last.i(0)).run();
                return;
            }
        }
    }
    Stmt s = db_.prep(
        "INSERT INTO activity(ts,local_date,project_id,connection_id,entity,entity_id,entity_uuid,entity_title,action,actor_id,"
        "actor_name,responsible_name,executors,changes,comment,coalesce_key) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    s.bind(1, a.ts).bind(2, a.localDate.iso());
    bindId(s, 3, a.projectId);
    bindId(s, 4, a.connectionId);
    s.bind(5, (int)a.entity).bind(6, a.entityId);
    bindUuid(s, 7, a.entityUuid);
    s.bind(8, a.entityTitle).bind(9, (int)a.action);
    bindId(s, 10, a.actorId);
    s.bind(11, a.actorName).bind(12, a.responsibleName).bind(13, a.executors).bind(14, changesJson(a.changes)).bind(15, a.comment);
    if (coalesceKey.empty()) s.bindNull(16);
    else s.bind(16, coalesceKey);
    s.run();
}

std::vector<Activity> Store::activities(const ActivityQuery& q) {
    std::string sql = "SELECT id,ts,local_date,project_id,connection_id,entity,entity_id,entity_uuid,entity_title,action,actor_id,"
                      "actor_name,responsible_name,executors,changes,comment FROM activity WHERE 1=1";
    std::vector<SqlParam> ps;
    if (q.projectId >= 0) {
        if (q.projectId == 0) sql += " AND project_id IS NULL";
        else { sql += " AND project_id=?"; ps.push_back({false, q.projectId, {}}); }
    }
    if (q.connectionId) { sql += " AND connection_id=?"; ps.push_back({false, q.connectionId, {}}); }
    if (q.byEntity) {
        sql += " AND entity=? AND entity_id=?";
        ps.push_back({false, (long long)q.entity, {}});
        ps.push_back({false, q.entityId, {}});
    }
    if (q.from.set()) { sql += " AND local_date>=?"; ps.push_back({true, 0, q.from.iso()}); }
    if (q.to.set()) { sql += " AND local_date<=?"; ps.push_back({true, 0, q.to.iso()}); }
    if (q.actorId) { sql += " AND actor_id=?"; ps.push_back({false, q.actorId, {}}); }
    if (q.keyOnly) sql += " AND action IN (0,2,3,9,10,11,12,13,20)";
    sql += q.desc ? " ORDER BY id DESC" : " ORDER BY id ASC";
    if (q.limit > 0) sql += " LIMIT " + std::to_string(q.limit);
    Stmt s = db_.prep(sql);
    for (size_t i = 0; i < ps.size(); ++i) {
        if (ps[i].text) s.bind((int)i + 1, ps[i].s);
        else s.bind((int)i + 1, (i64)ps[i].i);
    }
    std::vector<Activity> out;
    while (s.step()) {
        Activity a;
        a.id = s.i(0);
        a.ts = s.utf8(1);
        a.localDate = Date::parseIso(s.utf8(2));
        a.projectId = s.i(3);
        a.connectionId = s.i(4);
        a.entity = (Entity)s.i(5);
        a.entityId = s.i(6);
        a.entityUuid = colUuid(s, 7);
        a.entityTitle = s.text(8);
        a.action = (Action)s.i(9);
        a.actorId = s.i(10);
        a.actorName = s.text(11);
        a.responsibleName = s.text(12);
        a.executors = s.text(13);
        a.changes = changesFromJson(s.utf8(14));
        a.comment = s.text(15);
        out.push_back(std::move(a));
    }
    return out;
}

int Store::approvalsCount(i64 projectId, bool approved) {
    Stmt s = db_.prep("SELECT COUNT(*) FROM approval a JOIN task t ON t.id=a.task_id WHERE t.project_id=? AND a.decision=?");
    s.bind(1, projectId).bind(2, approved ? 0 : 1);
    return s.step() ? (int)s.i(0) : 0;
}

// ---------------------------------------------------------------- search index

void Store::searchPut(const char* kind, i64 ref, const std::wstring& title, const std::wstring& body) {
    searchDel(kind, ref);
    Stmt s = db_.prep("INSERT INTO search(kind,ref,title,body) VALUES(?,?,?,?)");
    s.bind(1, kind).bind(2, ref).bind(3, title).bind(4, body).run();
}

void Store::searchDel(const char* kind, i64 ref) {
    Stmt s = db_.prep("DELETE FROM search WHERE kind=? AND ref=?");
    s.bind(1, kind).bind(2, ref).run();
}

std::vector<SearchHit> Store::search(const std::wstring& text, int limit) {
    std::vector<SearchHit> out;
    std::string q = ftsQuery(trim(text));
    if (q.empty()) return out;
    Stmt s = db_.prep("SELECT kind, ref, title, snippet(search, 3, '', '', '…', 12) FROM search WHERE search MATCH ? ORDER BY rank LIMIT ?");
    s.bind(1, q).bind(2, limit);
    while (s.step()) out.push_back({s.utf8(0), s.i(1), s.text(2), s.text(3)});
    return out;
}

// ---------------------------------------------------------------- undo

void Store::pushUndo(std::function<void()> u, std::function<void()> r) {
    if (replaying_ || silent_) return;
    undo_.push_back({std::move(u), std::move(r)});
    if (undo_.size() > 200) undo_.erase(undo_.begin());
    redo_.clear();
}

void Store::undo() {
    if (undo_.empty()) return;
    UndoEntry e = std::move(undo_.back());
    undo_.pop_back();
    replaying_ = true;
    e.undo();
    replaying_ = false;
    redo_.push_back(std::move(e));
    changed();
}

void Store::redo() {
    if (redo_.empty()) return;
    UndoEntry e = std::move(redo_.back());
    redo_.pop_back();
    replaying_ = true;
    e.redo();
    replaying_ = false;
    undo_.push_back(std::move(e));
    changed();
}

// ---------------------------------------------------------------- saved views

std::vector<SavedView> Store::views(int scope) {
    std::vector<SavedView> out;
    Stmt s = db_.prep("SELECT id,uuid,name,scope,payload,sort FROM saved_view WHERE scope=? ORDER BY sort, id");
    s.bind(1, scope);
    while (s.step()) out.push_back({s.i(0), colUuid(s, 1), s.text(2), (int)s.i(3), s.utf8(4), s.d(5)});
    return out;
}

i64 Store::saveView(SavedView v) {
    if (v.id) {
        Stmt s = db_.prep("UPDATE saved_view SET name=?, payload=? WHERE id=?");
        s.bind(1, v.name).bind(2, v.payload).bind(3, v.id).run();
    } else {
        Stmt s = db_.prep("INSERT INTO saved_view(uuid,name,scope,payload,sort) VALUES(?,?,?,?,(SELECT COALESCE(MAX(sort),0)+1 FROM saved_view))");
        v.uuid = newUuidBytes();
        bindUuid(s, 1, v.uuid);
        s.bind(2, v.name).bind(3, v.scope).bind(4, v.payload).run();
        v.id = db_.lastId();
    }
    changed();
    return v.id;
}

void Store::deleteView(i64 id) {
    Stmt s = db_.prep("DELETE FROM saved_view WHERE id=?");
    s.bind(1, id).run();
    changed();
}

// ---------------------------------------------------------------- statuses and tags

i64 Store::createStatus(TaskStatus st) {
    Stmt s = db_.prep("INSERT INTO status(uuid,name,color,category,sort,is_default) VALUES(?,?,?,?,(SELECT COALESCE(MAX(sort),0)+1 FROM status),0)");
    st.uuid = newUuidBytes();
    bindUuid(s, 1, st.uuid);
    s.bind(2, st.name).bind(3, st.color).bind(4, (int)st.cat).run();
    i64 id = db_.lastId();
    loadRefs();
    changed();
    return id;
}

void Store::saveStatus(const TaskStatus& st) {
    Tx tx(db_);
    if (st.isDefault) db_.exec("UPDATE status SET is_default=0");
    Stmt s = db_.prep("UPDATE status SET name=?, color=?, category=?, is_default=?, archived=? WHERE id=?");
    s.bind(1, st.name).bind(2, st.color).bind(3, (int)st.cat).bind(4, st.isDefault ? 1 : 0).bind(5, st.archived ? 1 : 0).bind(6, st.id).run();
    tx.commit();
    loadRefs();
    changed();
}

bool Store::deleteStatus(i64 id) {
    Stmt c = db_.prep("SELECT COUNT(*) FROM task WHERE status_id=?");
    c.bind(1, id);
    if (c.step() && c.i(0) > 0) return false;
    if (statuses.size() <= 1) return false;
    Stmt s = db_.prep("DELETE FROM status WHERE id=?");
    s.bind(1, id).run();
    loadRefs();
    if (!defaultStatusId() || !status(defaultStatusId())->isDefault) {
        Stmt d = db_.prep("UPDATE status SET is_default=1 WHERE id=?");
        d.bind(1, statuses.front().id).run();
        loadRefs();
    }
    changed();
    return true;
}

void Store::moveStatus(i64 id, double sort) {
    Stmt s = db_.prep("UPDATE status SET sort=? WHERE id=?");
    s.bind(1, sort).bind(2, id).run();
    loadRefs();
    changed();
}

i64 Store::createTag(Tag t) {
    Stmt s = db_.prep("INSERT INTO tag(uuid,name,color,importance,sort) VALUES(?,?,?,?,(SELECT COALESCE(MAX(sort),0)+1 FROM tag))");
    t.uuid = newUuidBytes();
    bindUuid(s, 1, t.uuid);
    s.bind(2, t.name).bind(3, t.color).bind(4, t.importance).run();
    i64 id = db_.lastId();
    loadRefs();
    changed();
    return id;
}

void Store::saveTag(const Tag& t) {
    Stmt s = db_.prep("UPDATE tag SET name=?, color=?, importance=?, archived=? WHERE id=?");
    s.bind(1, t.name).bind(2, t.color).bind(3, t.importance).bind(4, t.archived ? 1 : 0).bind(5, t.id).run();
    loadRefs();
    changed();
}

void Store::deleteTag(i64 id) {
    Stmt s = db_.prep("DELETE FROM tag WHERE id=?");
    s.bind(1, id).run();
    loadRefs();
    changed();
}

void Store::mergeTag(i64 from, i64 into) {
    if (from == into) return;
    Tx tx(db_);
    Stmt a = db_.prep("INSERT OR IGNORE INTO task_tag(task_id,tag_id) SELECT task_id, ? FROM task_tag WHERE tag_id=?");
    a.bind(1, into).bind(2, from).run();
    Stmt b = db_.prep("INSERT OR IGNORE INTO note_tag(note_id,tag_id) SELECT note_id, ? FROM note_tag WHERE tag_id=?");
    b.bind(1, into).bind(2, from).run();
    Stmt d = db_.prep("DELETE FROM tag WHERE id=?");
    d.bind(1, from).run();
    tx.commit();
    loadRefs();
    changed();
}

void Store::moveTag(i64 id, double sort) {
    Stmt s = db_.prep("UPDATE tag SET sort=? WHERE id=?");
    s.bind(1, sort).bind(2, id).run();
    loadRefs();
    changed();
}

i64 Store::findOrCreateTag(const std::wstring& name) {
    std::wstring n = trim(name);
    for (auto& t : tags) if (equalsCI(t.name, n)) return t.id;
    Tag t;
    t.name = n;
    t.color = (int)(tags.size() * 5 % 16);
    return createTag(t);
}

// ---------------------------------------------------------------- trash

std::vector<TrashItem> Store::trash() {
    std::vector<TrashItem> out;
    Stmt s = db_.prep(
        "SELECT 0, id, title, deleted_at FROM task WHERE deleted_at IS NOT NULL "
        "UNION ALL SELECT 1, id, name, deleted_at FROM project WHERE deleted_at IS NOT NULL "
        "UNION ALL SELECT 2, id, title, deleted_at FROM plan_item WHERE deleted_at IS NOT NULL "
        "UNION ALL SELECT 3, id, CASE WHEN title<>'' THEN title ELSE substr(body,1,80) END, deleted_at FROM note WHERE deleted_at IS NOT NULL "
        "UNION ALL SELECT 4, id, name, deleted_at FROM connection WHERE deleted_at IS NOT NULL "
        "UNION ALL SELECT 7, id, CASE WHEN title<>'' THEN title ELSE substr(body,1,80) END, deleted_at FROM diary_entry WHERE deleted_at IS NOT NULL "
        "ORDER BY 4 DESC");
    while (s.step()) out.push_back({(Entity)s.i(0), s.i(1), firstLine(s.text(2), 80), s.utf8(3)});
    return out;
}

void Store::deleteForever(Entity e, i64 id) {
    if (e == Entity::Diary) {
        // the diary has no search rows and no links
        Stmt d = db_.prep("DELETE FROM diary_entry WHERE id=?");
        d.bind(1, id).run();
        changed();
        return;
    }
    const char* table = e == Entity::Task ? "task" : e == Entity::Project ? "project" : e == Entity::Plan ? "plan_item"
                      : e == Entity::Note ? "note" : e == Entity::Connection ? "connection" : nullptr;
    if (!table) return;
    Tx tx(db_);
    const char* kind = e == Entity::Task ? "task" : e == Entity::Project ? "project" : e == Entity::Plan ? "plan" : e == Entity::Note ? "note" : "connection";
    if (e == Entity::Project) {
        // notes and tasks of the project go with it (ON DELETE CASCADE), drop their index rows
        db_.exec(("DELETE FROM search WHERE kind='task' AND ref IN (SELECT id FROM task WHERE project_id=" + std::to_string(id) + ")").c_str());
        db_.exec(("DELETE FROM search WHERE kind='note' AND ref IN (SELECT id FROM note WHERE project_id=" + std::to_string(id) + ")").c_str());
    }
    if (e == Entity::Task)
        db_.exec(("DELETE FROM search WHERE kind='note' AND ref IN (SELECT id FROM note WHERE task_id=" + std::to_string(id) + ")").c_str());
    searchDel(kind, id);
    Stmt s = db_.prep(std::string("DELETE FROM ") + table + " WHERE id=?");
    s.bind(1, id).run();
    tx.commit();
    loadRefs();
    clearUndo();
    changed();
}

void Store::purgeTrash(int days) {
    Date cutoff = Date::today().addDays(-days);
    std::string c = cutoff.iso();
    for (auto& t : trash())
        if (t.deletedAt.substr(0, 10) < c) deleteForever(t.entity, t.id);
}

void Store::emptyTrash() {
    for (auto& t : trash()) deleteForever(t.entity, t.id);
}

}  // namespace zn
