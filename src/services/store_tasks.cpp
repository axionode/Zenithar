// Tasks, participants, checklist, approvals (ADR-0008).
#include "core/i18n.h"
#include "core/markdown.h"
#include "services/store_util.h"

namespace zn {

namespace {
const char* kTaskCols =
    "t.id,t.uuid,t.project_id,t.title,t.description,t.status_id,t.effort,t.start_date,t.due_date,t.due_time,t.is_milestone,"
    "t.waiting_for,t.plan_item_id,t.recurrence_id,t.sort,t.completed_at,t.created_at,t.updated_at,t.deleted_at IS NOT NULL,"
    "s.category,"
    "(SELECT person_id FROM task_person WHERE task_id=t.id AND role=0),"
    "(SELECT COUNT(*) FROM checklist_item c WHERE c.task_id=t.id AND c.done=1),"
    "(SELECT COUNT(*) FROM checklist_item c WHERE c.task_id=t.id),"
    "(SELECT COUNT(*) FROM note n WHERE n.task_id=t.id AND n.deleted_at IS NULL),"
    "(SELECT GROUP_CONCAT(tag_id) FROM task_tag WHERE task_id=t.id),"
    "(SELECT GROUP_CONCAT(person_id) FROM task_person WHERE task_id=t.id AND role=1)";
}  // namespace

void Store::readTask(Stmt& s, Task& t) {
    t.id = s.i(0);
    t.uuid = colUuid(s, 1);
    t.projectId = s.i(2);
    t.title = s.text(3);
    t.description = s.text(4);
    t.statusId = s.i(5);
    t.effort = (int)s.i(6);
    t.start = colDate(s, 7);
    t.due = colDate(s, 8);
    t.dueTime = s.text(9);
    t.milestone = s.i(10) != 0;
    t.waitingFor = s.text(11);
    t.planItemId = s.i(12);
    t.recurrenceId = s.i(13);
    t.sort = s.d(14);
    t.completedAt = s.utf8(15);
    t.createdAt = s.utf8(16);
    t.updatedAt = s.utf8(17);
    t.deleted = s.i(18) != 0;
    t.cat = (StatusCat)s.i(19);
    t.responsibleId = s.i(20);
    t.checkDone = (int)s.i(21);
    t.checkTotal = (int)s.i(22);
    t.notes = (int)s.i(23);
    t.tags = parseIds(s.utf8(24));
    t.executors = parseIds(s.utf8(25));
    int imp = 0;
    for (i64 id : t.tags) if (auto g = tag(id)) imp = std::max(imp, g->importance);
    t.importance = imp > 0 ? imp : 2;
}

std::vector<Task> Store::queryTasks(const TaskQuery& q) {
    std::string sql = std::string("SELECT ") + kTaskCols +
                      " FROM task t JOIN status s ON s.id=t.status_id LEFT JOIN project p ON p.id=t.project_id WHERE ";
    sql += q.includeDeleted ? "1=1" : "t.deleted_at IS NULL AND (p.id IS NULL OR p.deleted_at IS NULL)";
    std::vector<SqlParam> ps;
    if (q.from.set() && q.to.set()) {
        sql += " AND t.due_date IS NOT NULL AND COALESCE(t.start_date, t.due_date) <= ? AND t.due_date >= ?";
        ps.push_back({true, 0, q.to.iso()});
        ps.push_back({true, 0, q.from.iso()});
    } else if (q.to.set()) {
        sql += " AND t.due_date IS NOT NULL AND t.due_date <= ?";
        ps.push_back({true, 0, q.to.iso()});
    }
    if (q.onlyNoDate) sql += " AND t.due_date IS NULL";
    if (q.withDate) sql += " AND t.due_date IS NOT NULL";
    if (q.openOnly || q.hideClosed) sql += " AND s.category NOT IN (4,5)";
    if (q.overdue) { sql += " AND s.category NOT IN (4,5) AND t.due_date < ?"; ps.push_back({true, 0, q.today.iso()}); }
    if (q.projectId >= 0) {
        if (q.projectId == 0) sql += " AND t.project_id IS NULL";
        else { sql += " AND t.project_id=?"; ps.push_back({false, q.projectId, {}}); }
    }
    if (q.planItemId) { sql += " AND t.plan_item_id=?"; ps.push_back({false, q.planItemId, {}}); }
    if (q.personId) {
        sql += " AND EXISTS (SELECT 1 FROM task_person x WHERE x.task_id=t.id AND x.person_id=?";
        ps.push_back({false, q.personId, {}});
        if (q.personRole >= 0) { sql += " AND x.role=?"; ps.push_back({false, q.personRole, {}}); }
        sql += ")";
    }
    if (q.filter) filterTaskSql(*q.filter, q.connProjects, q.personalNoProject, sql, ps);
    sql += " ORDER BY t.due_date IS NULL, t.due_date, t.due_time IS NULL OR t.due_time='', t.due_time, t.sort, t.id";
    if (q.limit > 0) sql += " LIMIT " + std::to_string(q.limit);
    Stmt s = db_.prep(sql);
    for (size_t i = 0; i < ps.size(); ++i) {
        if (ps[i].text) s.bind((int)i + 1, ps[i].s);
        else s.bind((int)i + 1, (i64)ps[i].i);
    }
    std::vector<Task> out;
    while (s.step()) {
        Task t;
        readTask(s, t);
        out.push_back(std::move(t));
    }
    return out;
}

bool Store::getTask(i64 id, Task& t) {
    Stmt s = db_.prep(std::string("SELECT ") + kTaskCols + " FROM task t JOIN status s ON s.id=t.status_id WHERE t.id=?");
    s.bind(1, id);
    if (!s.step()) return false;
    readTask(s, t);
    return true;
}

std::vector<TaskPerson> Store::taskPeople(i64 taskId) {
    std::vector<TaskPerson> out;
    Stmt s = db_.prep("SELECT person_id, role, assignment, sort FROM task_person WHERE task_id=? ORDER BY role, sort");
    s.bind(1, taskId);
    while (s.step()) out.push_back({s.i(0), (Role)s.i(1), s.text(2), s.d(3)});
    return out;
}

std::vector<ChecklistItem> Store::checklist(i64 taskId) {
    std::vector<ChecklistItem> out;
    Stmt s = db_.prep("SELECT id, task_id, title, done, person_id, due_date, sort FROM checklist_item WHERE task_id=? ORDER BY sort, id");
    s.bind(1, taskId);
    while (s.step()) out.push_back({s.i(0), s.i(1), s.text(2), s.i(3) != 0, s.i(4), colDate(s, 5), s.d(6)});
    return out;
}

std::vector<Approval> Store::approvals(i64 taskId) {
    std::vector<Approval> out;
    Stmt s = db_.prep("SELECT id, task_id, person_id, decision, comment, created_at FROM approval WHERE task_id=? ORDER BY id");
    s.bind(1, taskId);
    while (s.step()) out.push_back({s.i(0), s.i(1), s.i(2), (int)s.i(3), s.text(4), s.utf8(5)});
    return out;
}

Activity Store::taskActivity(const Task& t, Action a) {
    Activity x;
    x.entity = Entity::Task;
    x.entityId = t.id;
    x.entityUuid = t.uuid;
    x.entityTitle = t.title;
    x.projectId = t.projectId;
    x.action = a;
    std::wstring execs;
    for (auto& p : taskPeople(t.id)) {
        if (p.role == Role::Responsible) x.responsibleName = personName(p.personId);
        if (p.role == Role::Executor) execs += (execs.empty() ? L"" : L", ") + personName(p.personId);
    }
    x.executors = execs;
    return x;
}

std::wstring Store::tagNames(const std::vector<i64>& ids) const {
    std::wstring r;
    for (i64 id : ids) if (auto t = tag(id)) r += (r.empty() ? L"" : L", ") + t->name;
    return r;
}

std::wstring Store::dateText(Date d) const { return d.set() ? dateNum(d) : std::wstring(); }

void Store::writeTaskRow(const Task& t) {
    Stmt s = db_.prep(
        "UPDATE task SET project_id=?, title=?, description=?, status_id=?, effort=?, start_date=?, due_date=?, due_time=?, "
        "is_milestone=?, waiting_for=?, plan_item_id=?, recurrence_id=?, sort=?, completed_at=?, updated_at=? WHERE id=?");
    bindId(s, 1, t.projectId);
    s.bind(2, t.title).bind(3, t.description).bind(4, t.statusId).bind(5, t.effort);
    bindDate(s, 6, t.start);
    bindDate(s, 7, t.due);
    if (t.dueTime.empty() || !t.due.set()) s.bindNull(8);
    else s.bind(8, t.dueTime);
    s.bind(9, t.milestone ? 1 : 0).bind(10, t.waitingFor);
    bindId(s, 11, t.planItemId);
    bindId(s, 12, t.recurrenceId);
    s.bind(13, t.sort);
    if (t.completedAt.empty()) s.bindNull(14);
    else s.bind(14, t.completedAt);
    s.bind(15, utcNowIso()).bind(16, t.id).run();
    searchPut("task", t.id, t.title, t.description);
}

void Store::writeTaskTags(i64 taskId, const std::vector<i64>& ids) {
    Stmt d = db_.prep("DELETE FROM task_tag WHERE task_id=?");
    d.bind(1, taskId).run();
    for (i64 id : ids) {
        Stmt s = db_.prep("INSERT OR IGNORE INTO task_tag(task_id, tag_id) VALUES(?,?)");
        s.bind(1, taskId).bind(2, id).run();
    }
}

void Store::addMemberRaw(i64 projectId, i64 personId, bool logIt) {
    if (!projectId || !personId) return;
    Stmt c = db_.prep("SELECT 1 FROM project_member WHERE project_id=? AND person_id=?");
    c.bind(1, projectId).bind(2, personId);
    if (c.step()) return;
    Stmt s = db_.prep("INSERT INTO project_member(project_id, person_id, role, added_at) VALUES(?,?,'',?)");
    s.bind(1, projectId).bind(2, personId).bind(3, utcNowIso()).run();
    if (logIt) {
        const Project* p = project(projectId);
        Activity a;
        a.entity = Entity::Project;
        a.entityId = projectId;
        a.entityUuid = p ? p->uuid : std::string();
        a.entityTitle = p ? p->name : std::wstring();
        a.projectId = projectId;
        a.action = Action::MemberAdded;
        a.changes = {{L"person", L"", personName(personId)}};
        log(a);
    }
}

static std::wstring roleName(Role r) {
    switch (r) {
        case Role::Responsible: return tr(S::RoleResponsible);
        case Role::Executor: return tr(S::RoleExecutor);
        case Role::Approver: return tr(S::RoleApprover);
        case Role::Observer: return tr(S::RoleObserver);
    }
    return {};
}

i64 Store::createTask(Task t, std::vector<TaskPerson> people, const std::vector<std::wstring>& checks) {
    Tx tx(db_);
    if (!t.statusId) t.statusId = defaultStatusId();
    if (t.uuid.empty()) t.uuid = newUuidBytes();
    std::string now = utcNowIso();
    if (t.sort == 0) t.sort = (double)unixNowMs() / 1000.0;
    Stmt s = db_.prep("INSERT INTO task(uuid, title, status_id, created_at, updated_at) VALUES(?,?,?,?,?)");
    bindUuid(s, 1, t.uuid);
    s.bind(2, t.title).bind(3, t.statusId).bind(4, now).bind(5, now).run();
    t.id = db_.lastId();
    const TaskStatus* st = status(t.statusId);
    if (st && isClosed(st->cat) && t.completedAt.empty()) t.completedAt = now;
    writeTaskRow(t);
    writeTaskTags(t.id, t.tags);
    // at most one responsible (ADR-0004)
    bool hasResp = false;
    double sort = 0;
    for (auto& p : people) {
        if (p.role == Role::Responsible) { if (hasResp) p.role = Role::Executor; hasResp = true; }
        Stmt ps = db_.prep("INSERT OR IGNORE INTO task_person(task_id, person_id, role, assignment, sort) VALUES(?,?,?,?,?)");
        ps.bind(1, t.id).bind(2, p.personId).bind(3, (int)p.role).bind(4, p.assignment).bind(5, ++sort).run();
        addMemberRaw(t.projectId, p.personId, true);
    }
    double cs = 0;
    for (auto& c : checks) {
        if (trim(c).empty()) continue;
        Stmt ci = db_.prep("INSERT INTO checklist_item(task_id, title, sort, created_at) VALUES(?,?,?,?)");
        ci.bind(1, t.id).bind(2, trim(c)).bind(3, ++cs).bind(4, now).run();
    }
    log(taskActivity(t, Action::Created));
    tx.commit();
    i64 id = t.id;
    pushUndo([this, id] { deleteTask(id); }, [this, id] { restoreTask(id); });
    changed();
    return id;
}

void Store::saveTask(const Task& before, const Task& after) {
    Tx tx(db_);
    Task t = after;
    std::vector<Change> ch;
    auto diff = [&](const wchar_t* f, const std::wstring& a, const std::wstring& b) { if (a != b) ch.push_back({f, a, b}); };
    bool textOnly = true;
    if (before.title != after.title) { diff(L"title", before.title, after.title); textOnly = false; }
    bool descChanged = before.description != after.description;
    if (before.effort != after.effort) {
        static const S eff[] = {S::Eff0, S::Eff1, S::Eff2, S::Eff3, S::Eff4};
        diff(L"effort", tr(eff[std::clamp(before.effort, 0, 4)]), tr(eff[std::clamp(after.effort, 0, 4)]));
        textOnly = false;
    }
    if (before.dueTime != after.dueTime) { diff(L"time", before.dueTime, after.dueTime); textOnly = false; }
    if (before.milestone != after.milestone) { diff(L"milestone", before.milestone ? tr(S::Yes) : tr(S::No), after.milestone ? tr(S::Yes) : tr(S::No)); textOnly = false; }
    if (before.waitingFor != after.waitingFor) { diff(L"waiting", before.waitingFor, after.waitingFor); textOnly = false; }
    if (before.projectId != after.projectId) {
        diff(L"project", before.projectId ? projectName(before.projectId) : tr(S::NoProject), after.projectId ? projectName(after.projectId) : tr(S::NoProject));
        textOnly = false;
        for (auto& p : taskPeople(t.id)) addMemberRaw(after.projectId, p.personId, true);
        // notes of the task follow the task (ADR-0004)
        Stmt n = db_.prep("UPDATE note SET project_id=? WHERE task_id=?");
        bindId(n, 1, after.projectId);
        n.bind(2, t.id).run();
    }
    if (!sameIds(before.tags, after.tags)) { diff(L"tags", tagNames(before.tags), tagNames(after.tags)); textOnly = false; writeTaskTags(t.id, after.tags); }
    if (before.planItemId != after.planItemId) textOnly = false;
    bool dates = before.due != after.due || before.start != after.start;
    if (before.statusId != after.statusId) {
        const TaskStatus* ns = status(after.statusId);
        if (ns && isClosed(ns->cat) && t.completedAt.empty()) t.completedAt = utcNowIso();
        if (ns && !isClosed(ns->cat)) t.completedAt.clear();
    }
    writeTaskRow(t);
    if (dates) {
        Activity a = taskActivity(t, Action::Rescheduled);
        auto span = [&](Date s, Date d) { return s.set() ? dateText(s) + L" - " + dateText(d) : dateText(d); };
        a.changes = {{L"due", span(before.start, before.due), span(after.start, after.due)}};
        log(a);
    }
    if (!ch.empty()) {
        Activity a = taskActivity(t, Action::Updated);
        a.changes = ch;
        log(a);
    }
    if (descChanged) {
        Activity a = taskActivity(t, Action::Updated);
        a.changes = {{L"description", L"", L""}};
        log(a, "task:" + std::to_string(t.id) + ":description");
    }
    if (before.statusId != after.statusId) {
        const TaskStatus* os = status(before.statusId);
        const TaskStatus* ns = status(after.statusId);
        Action act = Action::Status;
        if (ns && ns->cat == StatusCat::Done && !(os && os->cat == StatusCat::Done)) act = Action::Completed;
        else if (os && isClosed(os->cat) && ns && !isClosed(ns->cat)) act = Action::Reopened;
        Activity a = taskActivity(t, act);
        a.changes = {{L"status", statusName(before.statusId), statusName(after.statusId)}};
        log(a);
    }
    (void)textOnly;
    tx.commit();
    Task b = before, f = after;
    pushUndo([this, f, b] { saveTask(f, b); }, [this, f, b] { saveTask(b, f); });
    changed();
}

void Store::setStatus(i64 taskId, i64 statusId, i64 actorId) {
    Task t;
    if (!getTask(taskId, t) || t.statusId == statusId) return;
    Task n = t;
    n.statusId = statusId;
    i64 keep = actor;
    if (actorId) actor = actorId;
    saveTask(t, n);
    actor = keep;
}

void Store::reschedule(i64 taskId, Date start, Date due) {
    Task t;
    if (!getTask(taskId, t)) return;
    Task n = t;
    n.start = start.set() && due.set() && start < due ? start : Date{};
    n.due = due;
    if (!due.set()) n.dueTime.clear();
    if (n.start == t.start && n.due == t.due) return;
    saveTask(t, n);
}

i64 Store::duplicateTask(i64 taskId, Date start, Date due) {
    Task t;
    if (!getTask(taskId, t)) return 0;
    auto people = taskPeople(taskId);
    std::vector<std::wstring> checks;
    for (auto& c : checklist(taskId)) checks.push_back(c.title);
    Task n = t;
    n.id = 0;
    n.uuid.clear();
    n.statusId = defaultStatusId();
    n.completedAt.clear();
    n.recurrenceId = 0;
    n.start = start;
    n.due = due;
    n.sort = 0;
    return createTask(n, people, checks);
}

void Store::setPeople(i64 taskId, const std::vector<TaskPerson>& peopleIn) {
    Task t;
    if (!getTask(taskId, t)) return;
    auto before = taskPeople(taskId);
    std::vector<TaskPerson> after = peopleIn;
    bool hasResp = false;
    for (auto& p : after) { if (p.role == Role::Responsible) { if (hasResp) p.role = Role::Executor; hasResp = true; } }
    Tx tx(db_);
    Stmt d = db_.prep("DELETE FROM task_person WHERE task_id=?");
    d.bind(1, taskId).run();
    double sort = 0;
    for (auto& p : after) {
        Stmt s = db_.prep("INSERT OR IGNORE INTO task_person(task_id, person_id, role, assignment, sort) VALUES(?,?,?,?,?)");
        s.bind(1, taskId).bind(2, p.personId).bind(3, (int)p.role).bind(4, p.assignment).bind(5, ++sort).run();
        addMemberRaw(t.projectId, p.personId, true);
    }
    auto find = [](const std::vector<TaskPerson>& v, i64 pid, Role r) -> const TaskPerson* {
        for (auto& x : v) if (x.personId == pid && x.role == r) return &x;
        return nullptr;
    };
    for (auto& p : after) {
        const TaskPerson* old = find(before, p.personId, p.role);
        if (!old) {
            Activity a = taskActivity(t, Action::Assigned);
            a.changes = {{L"person", personName(p.personId), roleName(p.role)}};
            log(a);
        } else if (old->assignment != p.assignment) {
            Activity a = taskActivity(t, Action::Updated);
            a.changes = {{L"assignment", old->assignment, personName(p.personId) + L": " + p.assignment}};
            log(a, "task:" + std::to_string(taskId) + ":assign:" + std::to_string(p.personId));
        }
    }
    for (auto& p : before)
        if (!find(after, p.personId, p.role)) {
            Activity a = taskActivity(t, Action::Unassigned);
            a.changes = {{L"person", personName(p.personId), roleName(p.role)}};
            log(a);
        }
    tx.commit();
    pushUndo([this, taskId, before] { setPeople(taskId, before); }, [this, taskId, after] { setPeople(taskId, after); });
    changed();
}

void Store::setTaskTags(i64 taskId, const std::vector<i64>& tagIds) {
    Task t;
    if (!getTask(taskId, t)) return;
    Task n = t;
    n.tags = tagIds;
    saveTask(t, n);
}

i64 Store::addCheck(i64 taskId, const std::wstring& title, i64 personId, Date due) {
    Task t;
    if (!getTask(taskId, t) || trim(title).empty()) return 0;
    Tx tx(db_);
    Stmt s = db_.prep("INSERT INTO checklist_item(task_id, title, person_id, due_date, sort, created_at) VALUES(?,?,?,?,"
                      "(SELECT COALESCE(MAX(sort),0)+1 FROM checklist_item WHERE task_id=?),?)");
    s.bind(1, taskId).bind(2, trim(title));
    bindId(s, 3, personId);
    bindDate(s, 4, due);
    s.bind(5, taskId).bind(6, utcNowIso()).run();
    i64 id = db_.lastId();
    if (personId) addMemberRaw(t.projectId, personId, true);
    Activity a = taskActivity(t, Action::CheckAdded);
    a.changes = {{L"", L"", trim(title)}};
    log(a);
    tx.commit();
    pushUndo([this, id] { deleteCheck(id); }, [this, taskId, title, personId, due] { addCheck(taskId, title, personId, due); });
    changed();
    return id;
}

void Store::saveCheck(const ChecklistItem& b, const ChecklistItem& a) {
    Stmt s = db_.prep("UPDATE checklist_item SET title=?, person_id=?, due_date=? WHERE id=?");
    s.bind(1, a.title);
    bindId(s, 2, a.personId);
    bindDate(s, 3, a.due);
    s.bind(4, a.id).run();
    Task t;
    if (getTask(a.taskId, t)) {
        if (a.personId && a.personId != b.personId) addMemberRaw(t.projectId, a.personId, true);
        searchPut("task", t.id, t.title, t.description);
    }
    pushUndo([this, a, b] { saveCheck(a, b); }, [this, a, b] { saveCheck(b, a); });
    changed();
}

void Store::toggleCheck(i64 checkId) {
    Stmt q = db_.prep("SELECT task_id, title, done FROM checklist_item WHERE id=?");
    q.bind(1, checkId);
    if (!q.step()) return;
    i64 taskId = q.i(0);
    std::wstring title = q.text(1);
    bool done = q.i(2) != 0;
    Task t;
    if (!getTask(taskId, t)) return;
    Tx tx(db_);
    Stmt s = db_.prep("UPDATE checklist_item SET done=?, done_at=? WHERE id=?");
    s.bind(1, done ? 0 : 1);
    if (done) s.bindNull(2);
    else s.bind(2, utcNowIso());
    s.bind(3, checkId).run();
    Activity a = taskActivity(t, done ? Action::CheckUndone : Action::CheckDone);
    a.changes = {{L"", L"", title}};
    log(a);
    tx.commit();
    pushUndo([this, checkId] { toggleCheck(checkId); }, [this, checkId] { toggleCheck(checkId); });
    changed();
}

void Store::deleteCheck(i64 checkId) {
    Stmt q = db_.prep("SELECT task_id, title, person_id, due_date, sort, done FROM checklist_item WHERE id=?");
    q.bind(1, checkId);
    if (!q.step()) return;
    ChecklistItem c{checkId, q.i(0), q.text(1), q.i(5) != 0, q.i(2), colDate(q, 3), q.d(4)};
    Stmt s = db_.prep("DELETE FROM checklist_item WHERE id=?");
    s.bind(1, checkId).run();
    pushUndo(
        [this, c] {
            Stmt r = db_.prep("INSERT INTO checklist_item(id, task_id, title, done, person_id, due_date, sort, created_at) VALUES(?,?,?,?,?,?,?,?)");
            r.bind(1, c.id).bind(2, c.taskId).bind(3, c.title).bind(4, c.done ? 1 : 0);
            bindId(r, 5, c.personId);
            bindDate(r, 6, c.due);
            r.bind(7, c.sort).bind(8, utcNowIso()).run();
        },
        [this, checkId] { deleteCheck(checkId); });
    changed();
}

void Store::moveCheck(i64 checkId, double sort) {
    Stmt s = db_.prep("UPDATE checklist_item SET sort=? WHERE id=?");
    s.bind(1, sort).bind(2, checkId).run();
    changed();
}

void Store::approve(i64 taskId, i64 personId, bool approved, const std::wstring& comment) {
    Task t;
    if (!getTask(taskId, t)) return;
    Tx tx(db_);
    Stmt s = db_.prep("INSERT INTO approval(uuid, task_id, person_id, decision, comment, created_at) VALUES(?,?,?,?,?,?)");
    std::string u = newUuidBytes();
    bindUuid(s, 1, u);
    s.bind(2, taskId);
    bindId(s, 3, personId);
    s.bind(4, approved ? 0 : 1).bind(5, comment).bind(6, utcNowIso()).run();
    i64 newStatus = approved ? afterApprovalStatusId() : firstStatus(StatusCat::Active);
    Task n = t;
    n.statusId = newStatus;
    const TaskStatus* ns = status(newStatus);
    if (ns && isClosed(ns->cat) && n.completedAt.empty()) n.completedAt = utcNowIso();
    if (ns && !isClosed(ns->cat)) n.completedAt.clear();
    writeTaskRow(n);
    Activity a = taskActivity(n, approved ? Action::Approved : Action::Returned);
    a.actorId = personId ? personId : actor;
    a.comment = comment;
    if (t.statusId != newStatus) a.changes = {{L"status", statusName(t.statusId), statusName(newStatus)}};
    log(a);
    tx.commit();
    changed();
}

void Store::deleteTask(i64 taskId) {
    Task t;
    if (!getTask(taskId, t)) return;
    Tx tx(db_);
    std::string now = utcNowIso();
    Stmt s = db_.prep("UPDATE task SET deleted_at=? WHERE id=?");
    s.bind(1, now).bind(2, taskId).run();
    Stmt n = db_.prep("UPDATE note SET deleted_at=? WHERE task_id=? AND deleted_at IS NULL");
    n.bind(1, now).bind(2, taskId).run();
    log(taskActivity(t, Action::Deleted));
    tx.commit();
    pushUndo([this, taskId] { restoreTask(taskId); }, [this, taskId] { deleteTask(taskId); });
    changed();
}

void Store::restoreTask(i64 taskId) {
    Stmt q = db_.prep("SELECT deleted_at FROM task WHERE id=?");
    q.bind(1, taskId);
    if (!q.step() || q.isNull(0)) return;
    std::string when = q.utf8(0);
    Tx tx(db_);
    Stmt s = db_.prep("UPDATE task SET deleted_at=NULL WHERE id=?");
    s.bind(1, taskId).run();
    Stmt n = db_.prep("UPDATE note SET deleted_at=NULL WHERE task_id=? AND deleted_at=?");
    n.bind(1, taskId).bind(2, when).run();
    Task t;
    if (getTask(taskId, t)) log(taskActivity(t, Action::Restored));
    tx.commit();
    pushUndo([this, taskId] { deleteTask(taskId); }, [this, taskId] { restoreTask(taskId); });
    changed();
}

void Store::moveTaskSort(i64 taskId, double sort) {
    Stmt s = db_.prep("UPDATE task SET sort=? WHERE id=?");
    s.bind(1, sort).bind(2, taskId).run();
    changed();
}

}  // namespace zn
