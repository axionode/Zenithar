// Store tests (ADR-0019): run on Linux (sqlite3mc is portable) and on Windows.
#ifdef _WIN32
#include <windows.h>
#endif
#include <algorithm>
#include <cstdio>
#include <string>

#include "core/i18n.h"
#include "core/text.h"
#include "runner.h"
#include "services/store.h"
#include "storage/schema.h"

using namespace zn;

static std::wstring tempPath(const char* name) {
#ifdef _WIN32
    wchar_t buf[512];
    GetTempPathW(512, buf);
    std::wstring p = std::wstring(buf) + fromUtf8(name);
#else
    std::wstring p = L"/tmp/" + fromUtf8(name);
#endif
    std::remove(toUtf8(p).c_str());
    std::remove((toUtf8(p) + "-wal").c_str());
    std::remove((toUtf8(p) + "-shm").c_str());
    return p;
}

static const u8 kKey[32] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32};

static int countActs(Store& st, Action a, i64 entityId = 0) {
    ActivityQuery q;
    int n = 0;
    for (auto& x : st.activities(q)) if (x.action == a && (!entityId || (x.entityId == entityId && x.entity == Entity::Task))) ++n;
    return n;
}

TEST(store_basics) {
    setLang(Lang::Ru);
    Store st;
    std::wstring path = tempPath("zn_test_basics.zndb");
    CHECK(st.open(path, kKey, true).ok());
    st.seed(L"Serge");
    CHECK(st.statuses.size() == 6 && st.tags.size() == 3 && st.meId() != 0);
    CHECK(st.status(st.defaultStatusId())->cat == StatusCat::Todo);

    Person ivan;
    ivan.name = L"Иван Петров";
    i64 iv = st.createPerson(ivan);
    Person anna;
    anna.name = L"Анна";
    i64 an = st.createPerson(anna);
    CHECK(st.person(iv)->initials == L"ИП");

    Project p;
    p.name = L"JP Building";
    p.key = L"JPB";
    p.ownerId = st.meId();
    i64 pid = st.createProject(p);
    Project home;
    home.name = L"Дом";
    home.personal = true;
    i64 hid = st.createProject(home);

    Task t;
    t.projectId = pid;
    t.title = L"Смета для клиента";
    t.due = {2026, 12, 2};
    t.start = {2026, 11, 27};
    t.tags = {st.tags[1].id};  // "Важно"
    i64 tid = st.createTask(t, {{iv, Role::Responsible, L""}, {an, Role::Executor, L"замер"}, {st.meId(), Role::Responsible, L""}}, {L"Замер", L"Расчёт"});
    Task g;
    CHECK(st.getTask(tid, g));
    CHECK(g.responsibleId == iv && g.executors.size() == 2 && g.checkTotal == 2 && g.importance == 3);
    CHECK(st.members(pid).size() == 3);  // owner + Ivan + Anna
    CHECK(countActs(st, Action::Created, tid) == 1);

    // range overlap: multi-day task visible on Nov 30
    TaskQuery q;
    q.from = {2026, 11, 30};
    q.to = {2026, 11, 30};
    CHECK(st.queryTasks(q).size() == 1);
    q.from = {2026, 12, 3};
    q.to = {2026, 12, 10};
    CHECK(st.queryTasks(q).empty());

    // filter by scope and importance
    Task t2;
    t2.projectId = hid;
    t2.title = L"Купить краску";
    t2.due = {2026, 11, 29};
    st.createTask(t2, {});
    Filter f;
    f.scope = 2;
    TaskQuery fq;
    fq.filter = &f;
    CHECK(st.queryTasks(fq).size() == 1);
    f.scope = 1;
    CHECK(st.queryTasks(fq).size() == 1 && st.queryTasks(fq)[0].id == tid);
    f.scope = 0;
    f.importance = {3};
    CHECK(st.queryTasks(fq).size() == 1);
    f.importance = {};
    f.text = L"смет";
    CHECK(st.queryTasks(fq).size() == 1);

    // edits: reschedule + title, description coalesces
    Task b = g, a = g;
    a.title = L"Смета v2";
    a.due = {2026, 12, 5};
    st.saveTask(b, a);
    CHECK(countActs(st, Action::Rescheduled, tid) == 1);
    st.getTask(tid, b);
    a = b;
    a.description = L"черновик";
    st.saveTask(b, a);
    b = a;
    a.description = L"черновик 2";
    st.saveTask(b, a);
    ActivityQuery aq;
    aq.byEntity = true;
    aq.entityId = tid;
    int descEntries = 0;
    for (auto& x : st.activities(aq)) for (auto& c : x.changes) if (c.field == L"description") ++descEntries;
    CHECK(descEntries == 1);

    // status to done -> Completed, completed_at
    st.setStatus(tid, st.firstStatus(StatusCat::Done), iv);
    st.getTask(tid, g);
    CHECK(g.cat == StatusCat::Done && !g.completedAt.empty());
    CHECK(countActs(st, Action::Completed, tid) == 1);
    ActivityQuery ca;
    ca.byEntity = true;
    ca.entityId = tid;
    auto acts = st.activities(ca);
    CHECK(!acts.empty() && acts[0].action == Action::Completed && acts[0].actorName == L"Иван Петров");
    CHECK(acts[0].responsibleName == L"Иван Петров");

    // approval
    st.setStatus(tid, st.firstStatus(StatusCat::Review));
    st.approve(tid, st.meId(), true, L"ок");
    st.getTask(tid, g);
    CHECK(g.cat == StatusCat::Done);
    CHECK(countActs(st, Action::Approved, tid) == 1 && st.approvalsCount(pid, true) == 1);

    // undo / redo of creation
    Task t3;
    t3.title = L"Временная";
    i64 t3id = st.createTask(t3, {});
    st.undo();
    CHECK(!st.getTask(t3id, g) || g.deleted);
    st.redo();
    CHECK(st.getTask(t3id, g) && !g.deleted);

    // notes
    Note n;
    n.taskId = tid;
    n.body = L"[ ] позвонить\n[x] написать";
    i64 nid = st.createNote(n);
    Note gn;
    CHECK(st.getNote(nid, gn) && gn.projectId == pid);
    Note sticker;
    sticker.body = L"просто стикер";
    st.createNote(sticker);
    NoteQuery nq;
    nq.types = 1;
    CHECK(st.queryNotes(nq).size() == 1);
    nq.types = 0;
    nq.projects = {pid};
    CHECK(st.queryNotes(nq).size() == 1);
    nq.projects = {};
    nq.people = {an};
    CHECK(st.queryNotes(nq).size() == 1);  // via task participants
    st.toggleNoteCheck(nid, 0);
    st.getNote(nid, gn);
    CHECK(gn.body.find(L"[x] позвонить") == 0);
    st.setNoteGrid(nid, 2, 3);
    st.getNote(nid, gn);
    CHECK(gn.gw == 2 && gn.gh == 3);

    // trash: project hides its tasks
    st.deleteProject(pid);
    TaskQuery all;
    for (auto& x : st.queryTasks(all)) CHECK(x.projectId != pid);
    st.restoreProject(pid);
    CHECK(st.getTask(tid, g));
    bool seen = false;
    for (auto& x : st.queryTasks(all)) if (x.id == tid) seen = true;
    CHECK(seen);

    // plan
    PlanItem pi;
    pi.projectId = pid;
    pi.title = L"Сайт с портфолио";
    i64 plid = st.createPlan(pi);
    Task pt;
    pt.title = L"Собрать фото";
    i64 ptid = st.planToTask(plid, pt, {});
    auto items = st.planItems(pid, 0);
    CHECK(items.size() == 1 && items[0].tasksTotal == 1 && items[0].status == PlanStatus::Planned);
    st.getTask(ptid, g);
    CHECK(g.projectId == pid && g.planItemId == plid);

    // connections
    Connection c;
    c.name = L"Блог + бизнес";
    c.projects = {pid, hid};
    i64 cid = st.createConnection(c);
    CHECK(st.linkedProjects(pid) == std::vector<i64>({hid}));
    CHECK(countActs(st, Action::Linked) == 2);
    PlanItem syn;
    syn.connectionId = cid;
    syn.title = L"Серия роликов";
    st.createPlan(syn);
    CHECK(st.planItems(0, cid).size() == 1);

    // search
    auto hits = st.search(L"портфол", 10);
    CHECK(!hits.empty() && hits[0].kind == "plan");

    st.close();
    // wrong key must not open
    u8 bad[32] = {9};
    Store other;
    CHECK(!other.open(path, bad, false).ok());
    CHECK(other.open(path, kKey, false).ok());
    other.close();
}

TEST(store_recurrence) {
    Store st;
    std::wstring path = tempPath("zn_test_recur.zndb");
    CHECK(st.open(path, kKey, true).ok());
    st.seed(L"Me");
    Task t;
    t.title = L"Планёрка";
    t.due = Date::today();
    i64 tid = st.createTask(t, {{st.meId(), Role::Responsible, L""}});
    RecRule r;
    r.freq = Freq::Week;
    r.weekdays = 1u << Date::today().weekday();
    st.setRecurrence(tid, r);
    TaskQuery q;
    q.from = Date::today();
    q.to = Date::today().addDays(60);
    auto v = st.queryTasks(q);
    CHECK(v.size() >= 8 && v.size() <= 10);
    for (auto& x : v) CHECK(x.responsibleId == st.meId());
    auto virt = st.virtualRepeats(Date::today().addDays(61), Date::today().addDays(120), TaskQuery{});
    CHECK(virt.size() >= 7 && virt[0].virtualRepeat);
    // no journal noise from generated instances
    int created = 0;
    for (auto& a : st.activities(ActivityQuery{})) if (a.action == Action::Created) ++created;
    CHECK(created == 1);
    st.clearRecurrence(tid, true);
    CHECK(st.queryTasks(q).size() == 1);
    st.close();
}

TEST(store_status_settings) {
    Store st;
    std::wstring path = tempPath("zn_test_settings.zndb");
    CHECK(st.open(path, kKey, true).ok());
    st.seed(L"Me");
    st.setSetting("calendar.view", "1");
    CHECK(st.settingInt("calendar.view", 0) == 1);
    st.resetSettings("calendar.");
    CHECK(st.settingInt("calendar.view", 0) == 0);
    TaskStatus s;
    s.name = L"Блокировано";
    s.cat = StatusCat::Waiting;
    i64 sid = st.createStatus(s);
    Task t;
    t.title = L"x";
    t.statusId = sid;
    st.createTask(t, {});
    CHECK(!st.deleteStatus(sid));
    i64 tg = st.findOrCreateTag(L"Клиент");
    CHECK(st.findOrCreateTag(L"клиент") == tg);
    st.mergeTag(tg, st.tags[0].id);
    CHECK(!st.tag(tg));
    st.close();
}

TEST(store_restore_plan_link_member_role) {
    Store st;
    std::wstring path = tempPath("zn_test_restore.zndb");
    CHECK(st.open(path, kKey, true).ok());
    st.seed(L"Me");
    Project a, b;
    a.name = L"A";
    b.name = L"B";
    i64 pa = st.createProject(a), pb = st.createProject(b);
    PlanItem p;
    p.projectId = pa;
    p.title = L"Цель";
    i64 plan = st.createPlan(p);
    PlanItem child;
    child.projectId = pa;
    child.parentId = plan;
    child.title = L"Шаг";
    st.createPlan(child);
    CHECK(st.planItems(pa, 0).size() == 2);
    st.deletePlan(plan);
    CHECK(st.planItems(pa, 0).empty());
    st.restorePlan(plan);
    CHECK(st.planItems(pa, 0).size() == 2);
    Connection c;
    c.name = L"Связка";
    c.projects = {pa, pb};
    i64 cid = st.createConnection(c);
    st.deleteConnection(cid);
    CHECK(st.connectionsOf(pa).empty());
    st.restoreConnection(cid);
    CHECK(st.connectionsOf(pa).size() == 1);
    st.addMember(pa, st.meId());
    st.setMemberRole(pa, st.meId(), L"Заказчик");
    auto m = st.members(pa);
    CHECK(m.size() == 1 && m[0].second == L"Заказчик");
    st.close();
}

TEST(store_diary) {
    setLang(Lang::Ru);
    Store st;
    std::wstring path = tempPath("zn_test_diary.zndb");
    CHECK(st.open(path, kKey, true).ok());
    st.seed(L"Me");
    Date today = Date::today();
    DiaryEntry a;
    a.date = today;
    a.title = L"Утро";
    a.body = L"Пробежка и **кофе**. Думал о ПЛАНАХ на год";
    a.mood = 4;
    i64 ida = st.createDiary(a);
    DiaryEntry b;
    b.date = today.addDays(-1);
    b.body = L"Вчерашний день, тяжёлый";
    b.mood = 1;
    b.favorite = true;
    i64 idb = st.createDiary(b);
    DiaryEntry c;
    c.date = today.addDays(-3);
    c.body = L"Давно";
    st.createDiary(c);
    CHECK(ida > 0 && idb > 0);
    DiaryQuery q;
    auto all = st.diary(q);
    CHECK(all.size() == 3);
    CHECK(all.front().id == ida);                           // newest first
    q.newestFirst = false;
    CHECK(st.diary(q).front().date == today.addDays(-3));
    q = DiaryQuery{};
    q.text = L"планах";                                     // Cyrillic, other case
    CHECK(st.diary(q).size() == 1);
    q = DiaryQuery{};
    q.favoritesOnly = true;
    CHECK(st.diary(q).size() == 1 && st.diary(q)[0].id == idb);
    q = DiaryQuery{};
    q.mood = 1;
    CHECK(st.diary(q).size() == 1);
    q = DiaryQuery{};
    q.from = today.addDays(-1);
    q.to = today;
    CHECK(st.diary(q).size() == 2);
    DiaryStats s = st.diaryStats(today);
    CHECK(s.entries == 3 && s.days == 3 && s.streak == 2 && s.first == today.addDays(-3));
    CHECK(s.words == 1 + 8 + 3 + 1);
    CHECK(st.diaryDays(today.addDays(-7), today).size() == 3);
    // edit, undo, delete to trash, restore, purge
    DiaryEntry e;
    CHECK(st.getDiary(ida, e));
    DiaryEntry e2 = e;
    e2.title = L"Утро понедельника";
    st.saveDiary(e, e2);
    CHECK(st.getDiary(ida, e) && e.title == L"Утро понедельника");
    st.undo();
    CHECK(st.getDiary(ida, e) && e.title == L"Утро");
    st.deleteDiary(idb);
    CHECK(st.diary(DiaryQuery{}).size() == 2);
    bool inTrash = false;
    for (auto& t : st.trash()) if (t.entity == Entity::Diary && t.id == idb) inTrash = true;
    CHECK(inTrash);
    st.restoreDiary(idb);
    CHECK(st.diary(DiaryQuery{}).size() == 3);
    st.deleteDiary(idb);
    st.deleteForever(Entity::Diary, idb);
    CHECK(!st.getDiary(idb, e));
    // the diary stays out of the journal and the global search
    ActivityQuery aq;
    CHECK(st.activities(aq).empty() || std::none_of(st.activities(aq).begin(), st.activities(aq).end(),
                                                    [](const Activity& x) { return x.entity == Entity::Diary; }));
    CHECK(st.search(L"Пробежка", 10).empty());
    st.close();
}

TEST(store_migrates_v1_without_touching_data) {
    std::wstring path = tempPath("zn_test_migrate.zndb");
    {
        // a workspace as version 0.1 wrote it: schema v1 only
        Db db;
        CHECK(db.open(path, kKey, true).ok());
        CHECK(db.exec(kWorkspaceSchemaV1));
        db.setUserVersion(1);
        db.close();
    }
    {
        Store st;
        CHECK(st.open(path, kKey, false).ok());
        st.seed(L"Me");
        Project p;
        p.name = L"Старый проект";
        st.createProject(p);
        st.close();
        // back to v1 so the next open has to migrate
        Db db;
        CHECK(db.open(path, kKey, false).ok());
        db.exec("DROP TABLE diary_entry");
        db.setUserVersion(1);
        db.close();
    }
    Store st;
    int called = 0;
    st.beforeMigrate = [&](int from) { called = from; return true; };
    CHECK(st.open(path, kKey, false).ok());
    CHECK(called == 1 && st.migratedFrom == 1 && st.migrationCopied);
    CHECK(st.db().userVersion() == kSchemaVersion);
    CHECK(st.projects.size() == 1 && st.projects[0].name == L"Старый проект");
    DiaryEntry d;
    d.body = L"Первая запись";
    CHECK(st.createDiary(d) > 0);
    st.close();
    // a second open does not migrate again
    Store again;
    called = 0;
    again.beforeMigrate = [&](int from) { called = from; return true; };
    CHECK(again.open(path, kKey, false).ok());
    CHECK(called == 0 && again.migratedFrom == 0);
    CHECK(again.diary(DiaryQuery{}).size() == 1);
    again.close();
}
