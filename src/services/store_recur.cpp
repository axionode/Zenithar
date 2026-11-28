// Repeating tasks (ADR-0020).
#include "core/i18n.h"
#include "core/recurrence.h"
#include "services/store_util.h"

namespace zn {

namespace {
std::string templateJson(const Recurrence& r) {
    json::Value v = json::Value::obj();
    v.set("project", json::Value::num((double)r.projectId));
    v.set("title", json::Value::str(toUtf8(r.title)));
    v.set("desc", json::Value::str(toUtf8(r.description)));
    v.set("effort", json::Value::num(r.effort));
    v.set("time", json::Value::str(toUtf8(r.dueTime)));
    json::Value ppl = json::Value::arr();
    for (auto& p : r.people) {
        json::Value o = json::Value::obj();
        o.set("id", json::Value::num((double)p.personId));
        o.set("role", json::Value::num((int)p.role));
        o.set("a", json::Value::str(toUtf8(p.assignment)));
        ppl.push(o);
    }
    v.set("people", ppl);
    json::Value tg = json::Value::arr();
    for (i64 t : r.tags) tg.push(json::Value::num((double)t));
    v.set("tags", tg);
    json::Value ch = json::Value::arr();
    for (auto& c : r.checklist) ch.push(json::Value::str(toUtf8(c)));
    v.set("checks", ch);
    return json::write(v);
}

void templateFrom(const std::string& s, Recurrence& r) {
    json::Value v;
    if (!json::parse(s, v)) return;
    r.projectId = (i64)v.getNum("project");
    r.title = fromUtf8(v.getStr("title"));
    r.description = fromUtf8(v.getStr("desc"));
    r.effort = (int)v.getNum("effort");
    r.dueTime = fromUtf8(v.getStr("time"));
    if (auto p = v.get("people"))
        for (auto& o : p->a) r.people.push_back({(i64)o.getNum("id"), (Role)(int)o.getNum("role"), fromUtf8(o.getStr("a")), 0});
    if (auto t = v.get("tags")) for (auto& x : t->a) r.tags.push_back((i64)x.n);
    if (auto c = v.get("checks")) for (auto& x : c->a) r.checklist.push_back(fromUtf8(x.s));
}
}  // namespace

bool Store::getRecurrence(i64 id, Recurrence& r) {
    Stmt s = db_.prep("SELECT id, uuid, rule, template, start_date, generated_until FROM recurrence WHERE id=? AND deleted_at IS NULL");
    s.bind(1, id);
    if (!s.step()) return false;
    r = Recurrence{};
    r.id = s.i(0);
    r.uuid = colUuid(s, 1);
    r.rule = recFromJson(s.utf8(2));
    templateFrom(s.utf8(3), r);
    r.start = colDate(s, 4);
    r.generatedUntil = colDate(s, 5);
    return true;
}

i64 Store::setRecurrence(i64 taskId, const RecRule& rule) {
    Task t;
    if (!getTask(taskId, t)) return 0;
    if (!t.due.set()) {
        Task n = t;
        n.due = Date::today();
        saveTask(t, n);
        getTask(taskId, t);
    }
    Recurrence r;
    r.rule = rule;
    r.start = t.due;
    r.generatedUntil = t.due;
    r.projectId = t.projectId;
    r.title = t.title;
    r.description = t.description;
    r.effort = t.effort;
    r.dueTime = t.dueTime;
    r.people = taskPeople(taskId);
    r.tags = t.tags;
    for (auto& c : checklist(taskId)) r.checklist.push_back(c.title);
    Tx tx(db_);
    std::string now = utcNowIso();
    i64 rid = t.recurrenceId;
    if (rid) {
        // "this and following": the rule restarts from this task, future open instances are rebuilt
        Stmt s = db_.prep("UPDATE recurrence SET rule=?, template=?, start_date=?, generated_until=?, updated_at=? WHERE id=?");
        s.bind(1, recToJson(rule)).bind(2, templateJson(r)).bind(3, r.start.iso()).bind(4, r.generatedUntil.iso()).bind(5, now).bind(6, rid).run();
        Stmt d = db_.prep("UPDATE task SET deleted_at=? WHERE recurrence_id=? AND id<>? AND due_date>? AND deleted_at IS NULL AND "
                          "status_id IN (SELECT id FROM status WHERE category NOT IN (4,5))");
        d.bind(1, now).bind(2, rid).bind(3, taskId).bind(4, t.due.iso()).run();
    } else {
        Stmt s = db_.prep("INSERT INTO recurrence(uuid, rule, template, start_date, generated_until, created_at, updated_at) VALUES(?,?,?,?,?,?,?)");
        std::string u = newUuidBytes();
        bindUuid(s, 1, u);
        s.bind(2, recToJson(rule)).bind(3, templateJson(r)).bind(4, r.start.iso()).bind(5, r.generatedUntil.iso()).bind(6, now).bind(7, now).run();
        rid = db_.lastId();
        Stmt l = db_.prep("UPDATE task SET recurrence_id=? WHERE id=?");
        l.bind(1, rid).bind(2, taskId).run();
    }
    log(taskActivity(t, Action::RecurrenceSet));
    tx.commit();
    generateRecurrences(Date::today());
    changed();
    return rid;
}

void Store::clearRecurrence(i64 taskId, bool deleteFuture) {
    Task t;
    if (!getTask(taskId, t) || !t.recurrenceId) return;
    Tx tx(db_);
    std::string now = utcNowIso();
    if (deleteFuture) {
        Stmt d = db_.prep("UPDATE task SET deleted_at=? WHERE recurrence_id=? AND id<>? AND due_date>? AND deleted_at IS NULL AND "
                          "status_id IN (SELECT id FROM status WHERE category NOT IN (4,5))");
        d.bind(1, now).bind(2, t.recurrenceId).bind(3, taskId).bind(4, t.due.iso()).run();
    }
    Stmt r = db_.prep("UPDATE recurrence SET deleted_at=? WHERE id=?");
    r.bind(1, now).bind(2, t.recurrenceId).run();
    Stmt u = db_.prep("UPDATE task SET recurrence_id=NULL WHERE id=?");
    u.bind(1, taskId).run();
    tx.commit();
    changed();
}

void Store::generateRecurrences(Date today, int horizonDays) {
    Date until = today.addDays(horizonDays);
    std::vector<i64> ids;
    {
        Stmt s = db_.prep("SELECT id FROM recurrence WHERE deleted_at IS NULL AND (generated_until IS NULL OR generated_until < ?)");
        s.bind(1, until.iso());
        while (s.step()) ids.push_back(s.i(0));
    }
    if (ids.empty()) return;
    bool keepSilent = silent_;
    silent_ = true;
    for (i64 id : ids) {
        Recurrence r;
        if (!getRecurrence(id, r)) continue;
        Date from = r.generatedUntil.set() ? r.generatedUntil.addDays(1) : r.start;
        for (Date d : recOccurrences(r.rule, r.start, from, until, 400)) {
            Stmt ex = db_.prep("SELECT 1 FROM task WHERE recurrence_id=? AND due_date=?");
            ex.bind(1, id).bind(2, d.iso());
            if (ex.step()) continue;
            Task t;
            t.projectId = (r.projectId && project(r.projectId)) ? r.projectId : 0;
            t.title = r.title;
            t.description = r.description;
            t.effort = r.effort;
            t.dueTime = r.dueTime;
            t.due = d;
            t.tags = r.tags;
            t.recurrenceId = id;
            std::vector<TaskPerson> ppl;
            for (auto& p : r.people) if (person(p.personId)) ppl.push_back(p);
            createTask(t, ppl, r.checklist);
        }
        Stmt u = db_.prep("UPDATE recurrence SET generated_until=? WHERE id=?");
        u.bind(1, until.iso()).bind(2, id).run();
    }
    silent_ = keepSilent;
    changed();
}

std::vector<Task> Store::virtualRepeats(Date from, Date to, const TaskQuery& base) {
    std::vector<Task> out;
    Stmt s = db_.prep("SELECT id FROM recurrence WHERE deleted_at IS NULL");
    std::vector<i64> ids;
    while (s.step()) ids.push_back(s.i(0));
    for (i64 id : ids) {
        Recurrence r;
        if (!getRecurrence(id, r)) continue;
        Date a = r.generatedUntil.set() ? std::max(from, r.generatedUntil.addDays(1)) : from;
        if (a > to) continue;
        if (base.filter) {
            const Filter& f = *base.filter;
            const Project* p = project(r.projectId);
            if (f.scope == 1 && (!p || p->personal)) continue;
            if (f.scope == 2 && p && !p->personal) continue;
            if (!f.projects.empty() && std::find(f.projects.begin(), f.projects.end(), r.projectId) == f.projects.end() &&
                std::find(base.connProjects.begin(), base.connProjects.end(), r.projectId) == base.connProjects.end())
                continue;
            if (!f.people.empty()) {
                bool hit = false;
                for (auto& pp : r.people) if (std::find(f.people.begin(), f.people.end(), pp.personId) != f.people.end()) hit = true;
                if (!hit) continue;
            }
            if (!f.tags.empty() || !f.importance.empty() || !f.statuses.empty() || !f.text.empty() || f.milestonesOnly) continue;
        }
        for (Date d : recOccurrences(r.rule, r.start, a, to, 60)) {
            Task t;
            t.id = -id;  // negative: virtual, keyed by recurrence
            t.projectId = r.projectId;
            t.title = r.title;
            t.due = d;
            t.dueTime = r.dueTime;
            t.effort = r.effort;
            t.recurrenceId = id;
            t.statusId = defaultStatusId();
            t.cat = StatusCat::Todo;
            t.tags = r.tags;
            for (auto& pp : r.people) if (pp.role == Role::Responsible) t.responsibleId = pp.personId;
            int imp = 0;
            for (i64 tg : t.tags) if (auto g = tag(tg)) imp = std::max(imp, g->importance);
            t.importance = imp ? imp : 2;
            t.virtualRepeat = true;
            out.push_back(std::move(t));
        }
    }
    return out;
}

}  // namespace zn
