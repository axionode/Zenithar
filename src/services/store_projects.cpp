// Projects, connections, strategic plan, people (ADR-0010).
#include "core/i18n.h"
#include "services/store_util.h"

namespace zn {

static std::wstring pstatusName(ProjectStatus s) {
    switch (s) {
        case ProjectStatus::Active: return tr(S::PStatusActive);
        case ProjectStatus::Paused: return tr(S::PStatusPaused);
        case ProjectStatus::Completed: return tr(S::PStatusCompleted);
        case ProjectStatus::Archived: return tr(S::PStatusArchived);
    }
    return {};
}

static Activity projectAct(const Project& p, Action a) {
    Activity x;
    x.entity = Entity::Project;
    x.entityId = p.id;
    x.entityUuid = p.uuid;
    x.entityTitle = p.name;
    x.projectId = p.id;
    x.action = a;
    return x;
}

// ---------------------------------------------------------------- projects

i64 Store::createProject(Project p, const std::vector<i64>& membersIn) {
    Tx tx(db_);
    p.uuid = newUuidBytes();
    std::string now = utcNowIso();
    if (p.sort == 0) {
        Stmt m = db_.prep("SELECT COALESCE(MAX(sort),0)+1 FROM project");
        p.sort = m.step() ? m.d(0) : 1;
    }
    Stmt s = db_.prep("INSERT INTO project(uuid,name,key,description,color,icon,status,is_personal,start_date,target_date,owner_id,sort,created_at,updated_at)"
                      " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    bindUuid(s, 1, p.uuid);
    s.bind(2, p.name).bind(3, p.key).bind(4, p.description).bind(5, p.color).bind(6, (int)p.icon).bind(7, (int)p.status).bind(8, p.personal ? 1 : 0);
    bindDate(s, 9, p.start);
    bindDate(s, 10, p.target);
    bindId(s, 11, p.ownerId);
    s.bind(12, p.sort).bind(13, now).bind(14, now).run();
    p.id = db_.lastId();
    searchPut("project", p.id, p.name, p.key + L" " + p.description);
    log(projectAct(p, Action::Created));
    loadRefs();
    std::vector<i64> mem = membersIn;
    if (p.ownerId && std::find(mem.begin(), mem.end(), p.ownerId) == mem.end()) mem.push_back(p.ownerId);
    for (i64 m : mem) addMemberRaw(p.id, m, false);
    tx.commit();
    i64 id = p.id;
    pushUndo([this, id] { deleteProject(id); }, [this, id] { restoreProject(id); });
    changed();
    return id;
}

void Store::saveProject(const Project& b, const Project& a) {
    Tx tx(db_);
    Stmt s = db_.prep("UPDATE project SET name=?, key=?, description=?, color=?, icon=?, status=?, is_personal=?, start_date=?, target_date=?, owner_id=?, updated_at=? WHERE id=?");
    s.bind(1, a.name).bind(2, a.key).bind(3, a.description).bind(4, a.color).bind(5, (int)a.icon).bind(6, (int)a.status).bind(7, a.personal ? 1 : 0);
    bindDate(s, 8, a.start);
    bindDate(s, 9, a.target);
    bindId(s, 10, a.ownerId);
    s.bind(11, utcNowIso()).bind(12, a.id).run();
    searchPut("project", a.id, a.name, a.key + L" " + a.description);
    std::vector<Change> ch;
    auto diff = [&](const wchar_t* f, const std::wstring& x, const std::wstring& y) { if (x != y) ch.push_back({f, x, y}); };
    diff(L"name", b.name, a.name);
    diff(L"key", b.key, a.key);
    diff(L"owner", personName(b.ownerId), personName(a.ownerId));
    diff(L"start", dateText(b.start), dateText(a.start));
    diff(L"target", dateText(b.target), dateText(a.target));
    if (b.personal != a.personal) diff(L"personal", b.personal ? tr(S::Yes) : tr(S::No), a.personal ? tr(S::Yes) : tr(S::No));
    if (b.status != a.status) diff(L"status", pstatusName(b.status), pstatusName(a.status));
    if (!ch.empty()) {
        Activity x = projectAct(a, a.status == ProjectStatus::Archived && b.status != a.status ? Action::Archived : Action::Updated);
        x.changes = ch;
        log(x);
    }
    if (b.description != a.description) {
        Activity x = projectAct(a, Action::Updated);
        x.changes = {{L"description", L"", L""}};
        log(x, "project:" + std::to_string(a.id) + ":description");
    }
    if (a.ownerId) addMemberRaw(a.id, a.ownerId, true);
    tx.commit();
    loadRefs();
    pushUndo([this, a, b] { saveProject(a, b); }, [this, a, b] { saveProject(b, a); });
    changed();
}

void Store::deleteProject(i64 id) {
    const Project* p = project(id);
    if (!p) return;
    Project copy = *p;
    Tx tx(db_);
    std::string now = utcNowIso();
    Stmt s = db_.prep("UPDATE project SET deleted_at=? WHERE id=?");
    s.bind(1, now).bind(2, id).run();
    log(projectAct(copy, Action::Deleted));
    tx.commit();
    loadRefs();
    pushUndo([this, id] { restoreProject(id); }, [this, id] { deleteProject(id); });
    changed();
}

void Store::restoreProject(i64 id) {
    Stmt s = db_.prep("UPDATE project SET deleted_at=NULL WHERE id=?");
    s.bind(1, id).run();
    loadRefs();
    if (const Project* p = project(id)) log(projectAct(*p, Action::Restored));
    pushUndo([this, id] { deleteProject(id); }, [this, id] { restoreProject(id); });
    changed();
}

std::vector<std::pair<i64, std::wstring>> Store::members(i64 projectId) {
    std::vector<std::pair<i64, std::wstring>> out;
    Stmt s = db_.prep("SELECT person_id, role FROM project_member WHERE project_id=? ORDER BY added_at");
    s.bind(1, projectId);
    while (s.step()) out.emplace_back(s.i(0), s.text(1));
    return out;
}

void Store::addMember(i64 projectId, i64 personId, const std::wstring& role) {
    addMemberRaw(projectId, personId, true);
    if (!role.empty()) {
        Stmt s = db_.prep("UPDATE project_member SET role=? WHERE project_id=? AND person_id=?");
        s.bind(1, role).bind(2, projectId).bind(3, personId).run();
    }
    changed();
}

void Store::setMemberRole(i64 projectId, i64 personId, const std::wstring& role) {
    Stmt s = db_.prep("UPDATE project_member SET role=? WHERE project_id=? AND person_id=?");
    s.bind(1, role).bind(2, projectId).bind(3, personId).run();
    changed();
}

void Store::removeMember(i64 projectId, i64 personId) {
    Stmt s = db_.prep("DELETE FROM project_member WHERE project_id=? AND person_id=?");
    s.bind(1, projectId).bind(2, personId).run();
    if (const Project* p = project(projectId)) {
        Activity a = projectAct(*p, Action::MemberRemoved);
        a.changes = {{L"person", L"", personName(personId)}};
        log(a);
    }
    changed();
}

ProjectStats Store::projectStats(i64 projectId, Date today) {
    ProjectStats st;
    Stmt s = db_.prep("SELECT s.category, t.due_date FROM task t JOIN status s ON s.id=t.status_id WHERE t.project_id=? AND t.deleted_at IS NULL");
    s.bind(1, projectId);
    while (s.step()) {
        StatusCat c = (StatusCat)s.i(0);
        Date due = colDate(s, 1);
        ++st.total;
        if (c == StatusCat::Done) ++st.done;
        if (c == StatusCat::Active || c == StatusCat::Review) ++st.active;
        if (c == StatusCat::Waiting) ++st.waiting;
        if (!isClosed(c)) {
            ++st.open;
            if (due.set() && due < today) ++st.overdue;
            if (due.set() && due >= today && (!st.nextDue.set() || due < st.nextDue)) st.nextDue = due;
        }
    }
    return st;
}

void Store::setProjectMap(i64 id, double x, double y, bool has) {
    Stmt s = db_.prep("UPDATE project SET map_x=?, map_y=? WHERE id=?");
    if (has) s.bind(1, x).bind(2, y);
    else s.bindNull(1).bindNull(2);
    s.bind(3, id).run();
    for (auto& p : projects) if (p.id == id) { p.mapX = x; p.mapY = y; p.hasMap = has; }
    changed();
}

void Store::moveProject(i64 id, double sort) {
    Stmt s = db_.prep("UPDATE project SET sort=? WHERE id=?");
    s.bind(1, sort).bind(2, id).run();
    loadRefs();
    changed();
}

// ---------------------------------------------------------------- connections

static Activity connAct(const Connection& c, Action a) {
    Activity x;
    x.entity = Entity::Connection;
    x.entityId = c.id;
    x.entityUuid = c.uuid;
    x.entityTitle = c.name;
    x.connectionId = c.id;
    x.action = a;
    return x;
}

i64 Store::createConnection(Connection c) {
    Tx tx(db_);
    c.uuid = newUuidBytes();
    std::string now = utcNowIso();
    Stmt s = db_.prep("INSERT INTO connection(uuid,name,description,color,created_at,updated_at) VALUES(?,?,?,?,?,?)");
    bindUuid(s, 1, c.uuid);
    s.bind(2, c.name).bind(3, c.description).bind(4, c.color).bind(5, now).bind(6, now).run();
    c.id = db_.lastId();
    for (i64 p : c.projects) {
        Stmt m = db_.prep("INSERT OR IGNORE INTO connection_project(connection_id, project_id) VALUES(?,?)");
        m.bind(1, c.id).bind(2, p).run();
    }
    searchPut("connection", c.id, c.name, c.description);
    log(connAct(c, Action::Created));
    // each project's journal records the link (ADR-0011)
    for (i64 p : c.projects)
        if (const Project* pr = project(p)) {
            Activity a = projectAct(*pr, Action::Linked);
            a.changes = {{L"", L"", c.name}};
            log(a);
        }
    tx.commit();
    loadRefs();
    i64 id = c.id;
    pushUndo([this, id] { deleteConnection(id); },
             [this, id] {
                 Stmt r = db_.prep("UPDATE connection SET deleted_at=NULL WHERE id=?");
                 r.bind(1, id).run();
                 loadRefs();
             });
    changed();
    return id;
}

void Store::saveConnection(const Connection& b, const Connection& a) {
    Tx tx(db_);
    Stmt s = db_.prep("UPDATE connection SET name=?, description=?, color=?, archived=?, updated_at=? WHERE id=?");
    s.bind(1, a.name).bind(2, a.description).bind(3, a.color).bind(4, a.archived ? 1 : 0).bind(5, utcNowIso()).bind(6, a.id).run();
    Stmt d = db_.prep("DELETE FROM connection_project WHERE connection_id=?");
    d.bind(1, a.id).run();
    for (i64 p : a.projects) {
        Stmt m = db_.prep("INSERT OR IGNORE INTO connection_project(connection_id, project_id) VALUES(?,?)");
        m.bind(1, a.id).bind(2, p).run();
    }
    searchPut("connection", a.id, a.name, a.description);
    std::vector<Change> ch;
    if (b.name != a.name) ch.push_back({L"name", b.name, a.name});
    if (!ch.empty()) {
        Activity x = connAct(a, Action::Updated);
        x.changes = ch;
        log(x);
    }
    for (i64 p : a.projects)
        if (std::find(b.projects.begin(), b.projects.end(), p) == b.projects.end())
            if (const Project* pr = project(p)) {
                Activity x = projectAct(*pr, Action::Linked);
                x.changes = {{L"", L"", a.name}};
                log(x);
            }
    for (i64 p : b.projects)
        if (std::find(a.projects.begin(), a.projects.end(), p) == a.projects.end())
            if (const Project* pr = project(p)) {
                Activity x = projectAct(*pr, Action::Unlinked);
                x.changes = {{L"", L"", a.name}};
                log(x);
            }
    tx.commit();
    loadRefs();
    pushUndo([this, a, b] { saveConnection(a, b); }, [this, a, b] { saveConnection(b, a); });
    changed();
}

void Store::restoreConnection(i64 id) {
    Stmt s = db_.prep("UPDATE connection SET deleted_at=NULL WHERE id=?");
    s.bind(1, id).run();
    loadRefs();
    if (const Connection* c = connection(id)) log(connAct(*c, Action::Restored));
    pushUndo([this, id] { deleteConnection(id); }, [this, id] { restoreConnection(id); });
    changed();
}

void Store::deleteConnection(i64 id) {
    const Connection* c = connection(id);
    if (!c) return;
    Connection copy = *c;
    Stmt s = db_.prep("UPDATE connection SET deleted_at=? WHERE id=?");
    s.bind(1, utcNowIso()).bind(2, id).run();
    log(connAct(copy, Action::Deleted));
    loadRefs();
    pushUndo(
        [this, id] {
            Stmt r = db_.prep("UPDATE connection SET deleted_at=NULL WHERE id=?");
            r.bind(1, id).run();
            loadRefs();
        },
        [this, id] { deleteConnection(id); });
    changed();
}

// ---------------------------------------------------------------- plan

static std::wstring planStatusName(PlanStatus s) {
    static const S n[] = {S::PlIdea, S::PlPlanned, S::PlInWork, S::PlDone, S::PlDropped};
    return tr(n[std::clamp((int)s, 0, 4)]);
}
static std::wstring horizonName(Horizon h) {
    static const S n[] = {S::HorNone, S::HorMonth, S::HorQuarter, S::HorYear, S::HorSomeday};
    return tr(n[std::clamp((int)h, 0, 4)]);
}

std::vector<PlanItem> Store::planItems(i64 projectId, i64 connectionId) {
    std::vector<PlanItem> out;
    std::string sql =
        "SELECT p.id,p.uuid,p.project_id,p.connection_id,p.parent_id,p.title,p.body,p.status,p.horizon,p.target_date,p.sort,"
        "(SELECT COUNT(*) FROM task t JOIN status s ON s.id=t.status_id WHERE t.plan_item_id=p.id AND t.deleted_at IS NULL AND s.category=4),"
        "(SELECT COUNT(*) FROM task t WHERE t.plan_item_id=p.id AND t.deleted_at IS NULL) "
        "FROM plan_item p WHERE p.deleted_at IS NULL";
    if (projectId > 0) sql += " AND p.project_id=?";
    else if (connectionId > 0) sql += " AND p.connection_id=?";
    sql += " ORDER BY p.sort, p.id";
    Stmt s = db_.prep(sql);
    if (projectId > 0) s.bind(1, projectId);
    else if (connectionId > 0) s.bind(1, connectionId);
    while (s.step()) {
        PlanItem p;
        p.id = s.i(0);
        p.uuid = colUuid(s, 1);
        p.projectId = s.i(2);
        p.connectionId = s.i(3);
        p.parentId = s.i(4);
        p.title = s.text(5);
        p.body = s.text(6);
        p.status = (PlanStatus)s.i(7);
        p.horizon = (Horizon)s.i(8);
        p.target = colDate(s, 9);
        p.sort = s.d(10);
        p.tasksDone = (int)s.i(11);
        p.tasksTotal = (int)s.i(12);
        out.push_back(std::move(p));
    }
    // order: parents with their children right after
    std::vector<PlanItem> ordered;
    for (auto& p : out)
        if (!p.parentId || std::none_of(out.begin(), out.end(), [&](const PlanItem& q) { return q.id == p.parentId; })) {
            ordered.push_back(p);
            for (auto& c : out) if (c.parentId == p.id) ordered.push_back(c);
        }
    return ordered;
}

static Activity planAct(const PlanItem& p, Action a) {
    Activity x;
    x.entity = Entity::Plan;
    x.entityId = p.id;
    x.entityUuid = p.uuid;
    x.entityTitle = p.title;
    x.projectId = p.projectId;
    x.connectionId = p.connectionId;
    x.action = a;
    return x;
}

i64 Store::createPlan(PlanItem p) {
    if (!p.projectId && !p.connectionId) return 0;
    Tx tx(db_);
    p.uuid = newUuidBytes();
    std::string now = utcNowIso();
    if (p.sort == 0) {
        Stmt m = db_.prep("SELECT COALESCE(MAX(sort),0)+1 FROM plan_item");
        p.sort = m.step() ? m.d(0) : 1;
    }
    Stmt s = db_.prep("INSERT INTO plan_item(uuid,project_id,connection_id,parent_id,title,body,status,horizon,target_date,sort,created_at,updated_at)"
                      " VALUES(?,?,?,?,?,?,?,?,?,?,?,?)");
    bindUuid(s, 1, p.uuid);
    bindId(s, 2, p.projectId);
    bindId(s, 3, p.connectionId);
    bindId(s, 4, p.parentId);
    s.bind(5, p.title).bind(6, p.body).bind(7, (int)p.status).bind(8, (int)p.horizon);
    bindDate(s, 9, p.target);
    s.bind(10, p.sort).bind(11, now).bind(12, now).run();
    p.id = db_.lastId();
    searchPut("plan", p.id, p.title, p.body);
    log(planAct(p, Action::Created));
    tx.commit();
    i64 id = p.id;
    pushUndo([this, id] { deletePlan(id); },
             [this, id] {
                 Stmt r = db_.prep("UPDATE plan_item SET deleted_at=NULL WHERE id=?");
                 r.bind(1, id).run();
             });
    changed();
    return id;
}

void Store::savePlan(const PlanItem& b, const PlanItem& a) {
    Tx tx(db_);
    Stmt s = db_.prep("UPDATE plan_item SET parent_id=?, title=?, body=?, status=?, horizon=?, target_date=?, updated_at=? WHERE id=?");
    bindId(s, 1, a.parentId);
    s.bind(2, a.title).bind(3, a.body).bind(4, (int)a.status).bind(5, (int)a.horizon);
    bindDate(s, 6, a.target);
    s.bind(7, utcNowIso()).bind(8, a.id).run();
    searchPut("plan", a.id, a.title, a.body);
    std::vector<Change> ch;
    if (b.title != a.title) ch.push_back({L"title", b.title, a.title});
    if (b.status != a.status) ch.push_back({L"planstatus", planStatusName(b.status), planStatusName(a.status)});
    if (b.horizon != a.horizon) ch.push_back({L"horizon", horizonName(b.horizon), horizonName(a.horizon)});
    if (b.target != a.target) ch.push_back({L"target", dateText(b.target), dateText(a.target)});
    if (!ch.empty()) {
        Activity x = planAct(a, Action::Updated);
        x.changes = ch;
        log(x, ch.size() == 1 && ch[0].field == L"title" ? "plan:" + std::to_string(a.id) + ":title" : std::string());
    }
    if (b.body != a.body) {
        Activity x = planAct(a, Action::Updated);
        x.changes = {{L"description", L"", L""}};
        log(x, "plan:" + std::to_string(a.id) + ":body");
    }
    tx.commit();
    pushUndo([this, a, b] { savePlan(a, b); }, [this, a, b] { savePlan(b, a); });
    changed();
}

void Store::deletePlan(i64 id) {
    Stmt q = db_.prep("SELECT id,uuid,project_id,connection_id,title FROM plan_item WHERE id=?");
    q.bind(1, id);
    if (!q.step()) return;
    PlanItem p;
    p.id = id;
    p.uuid = colUuid(q, 1);
    p.projectId = q.i(2);
    p.connectionId = q.i(3);
    p.title = q.text(4);
    Tx tx(db_);
    std::string now = utcNowIso();
    Stmt s = db_.prep("UPDATE plan_item SET deleted_at=? WHERE id=? OR parent_id=?");
    s.bind(1, now).bind(2, id).bind(3, id).run();
    log(planAct(p, Action::Deleted));
    tx.commit();
    pushUndo(
        [this, id, now] {
            Stmt r = db_.prep("UPDATE plan_item SET deleted_at=NULL WHERE (id=? OR parent_id=?) AND deleted_at=?");
            r.bind(1, id).bind(2, id).bind(3, now).run();
        },
        [this, id] { deletePlan(id); });
    changed();
}

void Store::restorePlan(i64 id) {
    Stmt q = db_.prep("SELECT id,uuid,project_id,connection_id,title,deleted_at FROM plan_item WHERE id=?");
    q.bind(1, id);
    if (!q.step()) return;
    PlanItem p;
    p.id = id;
    p.uuid = colUuid(q, 1);
    p.projectId = q.i(2);
    p.connectionId = q.i(3);
    p.title = q.text(4);
    std::string when = q.utf8(5);
    Tx tx(db_);
    Stmt s = db_.prep("UPDATE plan_item SET deleted_at=NULL WHERE (id=? OR parent_id=?) AND deleted_at=?");
    s.bind(1, id).bind(2, id).bind(3, when).run();
    log(planAct(p, Action::Restored));
    tx.commit();
    pushUndo([this, id] { deletePlan(id); }, [this, id] { restorePlan(id); });
    changed();
}

void Store::movePlan(i64 id, double sort, i64 parentId) {
    Stmt q = db_.prep("SELECT sort, parent_id FROM plan_item WHERE id=?");
    q.bind(1, id);
    if (!q.step()) return;
    double os = q.d(0);
    i64 op = q.i(1);
    if (parentId == id) parentId = 0;
    Stmt s = db_.prep("UPDATE plan_item SET sort=?, parent_id=? WHERE id=?");
    s.bind(1, sort);
    bindId(s, 2, parentId);
    s.bind(3, id).run();
    if (parentId) {
        // one level of nesting: children of a moved parent become top-level
        Stmt c = db_.prep("UPDATE plan_item SET parent_id=NULL WHERE parent_id=?");
        c.bind(1, id).run();
    }
    pushUndo([this, id, os, op] { movePlan(id, os, op); }, [this, id, sort, parentId] { movePlan(id, sort, parentId); });
    changed();
}

i64 Store::planToTask(i64 planId, Task t, std::vector<TaskPerson> people) {
    Stmt q = db_.prep("SELECT id,uuid,project_id,connection_id,title,status FROM plan_item WHERE id=?");
    q.bind(1, planId);
    if (!q.step()) return 0;
    PlanItem p;
    p.id = planId;
    p.uuid = colUuid(q, 1);
    p.projectId = q.i(2);
    p.connectionId = q.i(3);
    p.title = q.text(4);
    p.status = (PlanStatus)q.i(5);
    t.planItemId = planId;
    if (!t.projectId) t.projectId = p.projectId;
    i64 id = createTask(t, people);
    if (p.status == PlanStatus::Idea) {
        Stmt s = db_.prep("UPDATE plan_item SET status=? WHERE id=?");
        s.bind(1, (int)PlanStatus::Planned).bind(2, planId).run();
    }
    log(planAct(p, Action::ToTask));
    changed();
    return id;
}

// ---------------------------------------------------------------- people

static Activity personAct(const Person& p, Action a) {
    Activity x;
    x.entity = Entity::Person;
    x.entityId = p.id;
    x.entityUuid = p.uuid;
    x.entityTitle = p.name;
    x.action = a;
    return x;
}

i64 Store::createPerson(Person p) {
    Tx tx(db_);
    p.uuid = newUuidBytes();
    if (p.initials.empty()) p.initials = initialsOf(p.name);
    std::string now = utcNowIso();
    Stmt s = db_.prep("INSERT INTO person(uuid,name,initials,title,contacts,note,color,created_at,updated_at) VALUES(?,?,?,?,?,?,?,?,?)");
    bindUuid(s, 1, p.uuid);
    s.bind(2, p.name).bind(3, p.initials).bind(4, p.title).bind(5, p.contacts).bind(6, p.note).bind(7, p.color).bind(8, now).bind(9, now).run();
    p.id = db_.lastId();
    searchPut("person", p.id, p.name, p.title + L" " + p.contacts + L" " + p.note);
    log(personAct(p, Action::Created));
    tx.commit();
    loadRefs();
    changed();
    return p.id;
}

void Store::savePerson(const Person& b, const Person& a) {
    Tx tx(db_);
    Stmt s = db_.prep("UPDATE person SET name=?, initials=?, title=?, contacts=?, note=?, color=?, archived=?, updated_at=? WHERE id=?");
    s.bind(1, a.name).bind(2, a.initials.empty() ? initialsOf(a.name) : a.initials).bind(3, a.title).bind(4, a.contacts).bind(5, a.note)
        .bind(6, a.color).bind(7, a.archived ? 1 : 0).bind(8, utcNowIso()).bind(9, a.id).run();
    searchPut("person", a.id, a.name, a.title + L" " + a.contacts + L" " + a.note);
    if (b.name != a.name) {
        Activity x = personAct(a, Action::Renamed);
        x.changes = {{L"name", b.name, a.name}};
        log(x);
    }
    tx.commit();
    loadRefs();
    pushUndo([this, a, b] { savePerson(a, b); }, [this, a, b] { savePerson(b, a); });
    changed();
}

bool Store::personInUse(i64 id) {
    Stmt s = db_.prep("SELECT (SELECT COUNT(*) FROM task_person WHERE person_id=?) + (SELECT COUNT(*) FROM checklist_item WHERE person_id=?)");
    s.bind(1, id).bind(2, id);
    return s.step() && s.i(0) > 0;
}

void Store::archivePerson(i64 id, bool archived) {
    const Person* p = person(id);
    if (!p || p->isMe) return;
    Person b = *p, a = *p;
    a.archived = archived;
    savePerson(b, a);
    if (archived) log(personAct(a, Action::Archived));
}

}  // namespace zn
