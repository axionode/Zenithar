// Core tests: build on Linux (g++ -Isrc tests/test_core.cpp tests/main.cpp src/core/*.cpp) and Windows.
#include <algorithm>
#include <cmath>
#include <string>

#include "core/date.h"
#include "core/filter.h"
#include "core/graph.h"
#include "core/holidays.h"
#include "core/i18n.h"
#include "core/ics.h"
#include "core/journal.h"
#include "core/json.h"
#include "core/layout.h"
#include "core/markdown.h"
#include "core/quickadd.h"
#include "core/recurrence.h"
#include "core/text.h"
#include "runner.h"

using namespace zn;

TEST(dates) {
    CHECK(Date{1970, 1, 1}.days() == 0);
    CHECK(Date::fromDays(Date{2026, 11, 28}.days()) == (Date{2026, 11, 28}));
    CHECK((Date{2026, 11, 28}.weekday()) == 5);
    CHECK((Date{2024, 1, 31}.addMonths(1)) == (Date{2024, 2, 29}));
    CHECK((Date{2026, 11, 28}).iso() == "2026-11-28");
    CHECK(Date::parseIso("2026-02-30") == Date{});
    CHECK(Date::parseIso("2026-12-01") == (Date{2026, 12, 1}));
    CHECK((Date{2026, 1, 1}).isoWeek() == 1);
    CHECK((Date{2027, 1, 1}).isoWeek() == 53);
    CHECK((Date{2026, 11, 28}).isoWeek() == 48);
    CHECK(weekStart(Date{2026, 11, 28}, 0) == (Date{2026, 11, 23}));
    CHECK(weekStart(Date{2026, 11, 28}, 6) == (Date{2026, 11, 22}));
    CHECK(!Date{}.set());
    CHECK(localDateOfUtc("2026-11-28T12:00:00.000Z").set());
}

TEST(text) {
    CHECK(initialsOf(L"Иван Петров") == L"ИП");
    CHECK(initialsOf(L"anna") == L"A");
    CHECK(upper(L"привет") == L"ПРИВЕТ");
    CHECK(firstLine(L"\n  hello\nworld") == L"hello");
    CHECK(splitLines(L"a\r\nb\n").size() == 3);
    CHECK(fromUtf8(toUtf8(L"Ёжик 🦔")) == L"Ёжик 🦔");
}

TEST(json_roundtrip) {
    json::Value v = json::Value::obj();
    v.set("a", json::Value::num(3));
    v.set("s", json::Value::str("кот \"x\"\n"));
    json::Value arr = json::Value::arr();
    arr.push(json::Value::boolean(true));
    v.set("arr", arr);
    json::Value back;
    CHECK(json::parse(json::write(v), back));
    CHECK(back.getNum("a") == 3);
    CHECK(back.getStr("s") == "кот \"x\"\n");
    CHECK(!json::parse("{\"a\":", back));
    CHECK(!json::parse("[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]", back));
    CHECK(json::parse("\"\\u0416\"", back) && back.s == "Ж");
}

TEST(markdown) {
    auto L = mdParse(L"# Заголовок\n- пункт **жирный** и *курсив*\n[x] готово\n- [ ] нет\n1. раз\n> цитата\n---\n```\ncode *x*\n```\n\ntext ~~strike~~ `c`");
    CHECK(L.size() == 10);
    CHECK(L[0].kind == MdKind::H1 && L[0].text == L"Заголовок");
    CHECK(L[1].kind == MdKind::Bullet && L[1].text == L"пункт жирный и курсив");
    CHECK(L[1].spans.size() == 2 && L[1].spans[0].style == MdBold && L[1].spans[1].style == MdItalic);
    CHECK(L[2].kind == MdKind::Check && L[2].checked && L[2].text == L"готово");
    CHECK(L[3].kind == MdKind::Check && !L[3].checked);
    CHECK(L[4].kind == MdKind::Number && L[4].number == 1);
    CHECK(L[5].kind == MdKind::Quote);
    CHECK(L[6].kind == MdKind::Rule);
    CHECK(L[7].kind == MdKind::Code && L[7].text == L"code *x*");
    CHECK(L[8].kind == MdKind::Blank);
    CHECK(L[9].text == L"text strike c" && L[9].spans.size() == 2);
    CHECK(mdToggleCheck(L"a\n[ ] b", 1) == L"a\n[x] b");
    CHECK(mdParse(L"snake_case_name")[0].text == L"snake_case_name");
    CHECK(mdParse(L"2 * 3 = 6")[0].text == L"2 * 3 = 6");
    int done = 0;
    CHECK(mdCheckCount(L"[ ] a\n[x] b\n- [x] c", &done) == 3 && done == 2);
}

TEST(grid_pack) {
    std::vector<GridItem> items = {{2, 2}, {1, 1}, {1, 1}, {3, 1}, {1, 2}};
    int rows = 0;
    auto p = gridPack(items, 4, &rows);
    CHECK(p[0].col == 0 && p[0].row == 0);
    CHECK(p[1].col == 2 && p[1].row == 0);
    CHECK(p[2].col == 3 && p[2].row == 0);
    CHECK(p[3].col == 0 && p[3].row == 2);   // 3-wide does not fit next to the 2x2
    CHECK(p[4].col == 3 && p[4].row == 1);   // fills the hole
    CHECK(rows == 3);
    auto narrow = gridPack(items, 2);
    CHECK(narrow[3].w == 2);
    std::vector<GridItem> many(1000, {1, 2});
    auto big = gridPack(many, 5, &rows);
    CHECK(rows == 400);
    CHECK(assignLanes({{0, 3}, {2, 5}, {4, 6}}) == std::vector<int>({0, 1, 0}));
}

TEST(holidays) {
    CHECK(easterSunday(2026) == (Date{2026, 4, 5}));
    CHECK(easterSunday(2025) == (Date{2025, 4, 20}));
    auto us = holidaysInRange({2026, 1, 1}, {2026, 12, 31}, {"US"});
    CHECK(us.size() == 11);
    auto find = [&](const std::vector<Holiday>& v, const wchar_t* name) {
        for (auto& h : v) if (h.nameEn == name) return h;
        return Holiday{};
    };
    CHECK(find(us, L"Thanksgiving Day").date == (Date{2026, 11, 26}));
    CHECK(find(us, L"Independence Day").observed == (Date{2026, 7, 3}));  // Saturday -> Friday
    CHECK(find(us, L"Memorial Day").date == (Date{2026, 5, 25}));
    auto cz = holidaysInRange({2026, 1, 1}, {2026, 12, 31}, {"CZ"});
    CHECK(cz.size() == 13);
    CHECK(find(cz, L"Good Friday").date == (Date{2026, 4, 3}));
    auto sk = holidaysInRange({2026, 9, 1}, {2026, 9, 30}, {"SK"});
    CHECK(sk.size() == 2 && !sk[0].dayOff && !sk[1].dayOff);
    auto gb = holidaysInRange({2026, 12, 20}, {2026, 12, 31}, {"GB"});
    CHECK(gb.size() == 2 && gb[1].observed == (Date{2026, 12, 28}));  // Boxing Day Saturday -> Monday
    auto it = holidaysInRange({2026, 10, 4}, {2026, 10, 4}, {"IT"});
    CHECK(it.size() == 1);
    auto pl = holidaysInRange({2024, 12, 24}, {2024, 12, 24}, {"PL"});
    CHECK(pl.empty());
}

TEST(recurrence) {
    RecRule r;
    r.freq = Freq::Week;
    r.weekdays = 1 | 4;  // Mon, Wed
    auto d = recOccurrences(r, {2026, 11, 25}, {2026, 11, 25}, {2026, 12, 9});
    CHECK(d.size() == 5 && d[0] == (Date{2026, 11, 25}) && d[1] == (Date{2026, 11, 30}) && d[4] == (Date{2026, 12, 9}));
    RecRule m;
    m.freq = Freq::Month;
    m.monthDay = 31;
    auto md = recOccurrences(m, {2026, 1, 31}, {2026, 1, 1}, {2026, 4, 30});
    CHECK(md.size() == 4 && md[1] == (Date{2026, 2, 28}) && md[3] == (Date{2026, 4, 30}));
    RecRule nth;
    nth.freq = Freq::Month;
    nth.nth = 2;
    nth.nthWeekday = 1;  // second Tuesday
    auto nd = recOccurrences(nth, {2026, 1, 1}, {2026, 1, 1}, {2026, 3, 31});
    CHECK(nd.size() == 3 && nd[0] == (Date{2026, 1, 13}));
    RecRule c;
    c.freq = Freq::Day;
    c.interval = 2;
    c.count = 3;
    auto cd = recOccurrences(c, {2026, 1, 1}, {2026, 1, 1}, {2026, 12, 31});
    CHECK(cd.size() == 3 && cd[2] == (Date{2026, 1, 5}));
    RecRule back = recFromJson(recToJson(nth));
    CHECK(back.freq == Freq::Month && back.nth == 2 && back.nthWeekday == 1);
    RecRule y;
    y.freq = Freq::Year;
    auto yd = recOccurrences(y, {2024, 2, 29}, {2025, 1, 1}, {2025, 12, 31});
    CHECK(yd.size() == 1 && yd[0] == (Date{2025, 2, 28}));
}

TEST(quick_add) {
    QuickAddCtx ctx;
    ctx.today = {2026, 11, 28};  // Saturday
    ctx.projects = {{1, L"JPB", L"JP Building"}, {2, L"BLOG", L"Медиаблог"}};
    ctx.people = {{10, L"Иван Петров"}, {11, L"Анна"}};
    ctx.tags = {{20, L"Критично", 4}, {21, L"Важно", 3}, {22, L"клиент", 0}};
    auto q = parseQuickAdd(L"Смета для клиента #JPB @Иван завтра ! +клиент ~3", ctx);
    CHECK(q.title == L"Смета для клиента");
    CHECK(q.projectId == 1 && q.responsibleId == 10);
    CHECK(q.due == (Date{2026, 11, 29}));
    CHECK(q.tags.size() == 2 && q.effort == 3);
    auto q2 = parseQuickAdd(L"Планёрка каждый пн в 9 #блог @Анна @Иван", ctx);
    CHECK(q2.repeat && q2.rule.freq == Freq::Week && q2.rule.weekdays == 1);
    CHECK(q2.due == (Date{2026, 11, 30}) && q2.time == L"09:00");
    CHECK(q2.projectId == 2 && q2.responsibleId == 11 && q2.executors.size() == 1);
    CHECK(q2.title == L"Планёрка");
    auto q3 = parseQuickAdd(L"Отпуск 15.12-20.12 +отдых @Пётр", ctx);
    CHECK(q3.start == (Date{2026, 12, 15}) && q3.due == (Date{2026, 12, 20}));
    CHECK(q3.newTags.size() == 1 && q3.newPeople.size() == 1 && q3.newResponsible);
    auto q4 = parseQuickAdd(L"Report 05.01 every month", ctx);
    CHECK(q4.due == (Date{2027, 1, 5}) && q4.repeat && q4.rule.freq == Freq::Month);
    auto q5 = parseQuickAdd(L"Call fri 14:30", ctx);
    CHECK(q5.due == (Date{2026, 12, 4}) && q5.time == L"14:30" && q5.title == L"Call");
    auto q6 = parseQuickAdd(L"Каждое 1 число отчёт", ctx);
    CHECK(q6.repeat && q6.rule.monthDay == 1 && q6.due == (Date{2026, 12, 1}));
}

TEST(ics) {
    std::string longLine(200, 'a');
    std::string f = icsFold("SUMMARY:" + longLine);
    size_t first = f.find("\r\n");
    CHECK(first == 75);
    std::string cyr = "SUMMARY:" + toUtf8(std::wstring(60, L'ж'));
    std::string fc = icsFold(cyr);
    CHECK(fc.find("\r\n") <= 75);
    CHECK(fromUtf8(fc).find(L'\xFFFD') == std::wstring::npos);
    CHECK(icsEscape("a,b;c\\d\ne") == "a\\,b\\;c\\\\d\\ne");
    IcsEvent e;
    e.uid = "x@zenithar";
    e.start = {2026, 12, 1};
    e.end = {2026, 12, 3};
    e.summary = "Test";
    std::string cal = icsCalendar({e}, "20261128T120000Z");
    CHECK(cal.find("DTSTART;VALUE=DATE:20261201\r\n") != std::string::npos);
    CHECK(cal.find("DTEND;VALUE=DATE:20261204\r\n") != std::string::npos);
    e.time = "23:45";
    cal = icsCalendar({e}, "20261128T120000Z");
    CHECK(cal.find("DTEND:20261202T001500") != std::string::npos);
}

TEST(filter_sql) {
    Filter f;
    CHECK(f.empty());
    f.projects = {1, 0};
    f.people = {5};
    f.peopleMode = 1;
    f.tags = {7, 8};
    f.tagsAll = true;
    f.text = L"смета \"x";
    std::string w;
    std::vector<SqlParam> ps;
    filterTaskSql(f, {3}, true, w, ps);
    CHECK(w.find("t.project_id IN (?,?)") != std::string::npos);
    CHECK(w.find("t.project_id IS NULL") != std::string::npos);
    CHECK(w.find("tp.role = 0") != std::string::npos);
    CHECK(ps.size() == 2 + 1 + 2 + 1 + 1);
    CHECK(ps.back().text && ps.back().s == "\"смета\"* \"\"\"x\"*");
    Filter back = Filter::fromJson(f.toJson());
    CHECK(back.projects == f.projects && back.tagsAll && back.text == f.text);
}

TEST(focus_sort) {
    Date today{2026, 11, 28};
    std::vector<Task> v(4);
    v[0].id = 1; v[0].due = {2026, 12, 1}; v[0].importance = 2;
    v[1].id = 2; v[1].due = {2026, 11, 20}; v[1].importance = 2;   // overdue
    v[2].id = 3; v[2].due = {2026, 12, 5}; v[2].importance = 4;
    v[3].id = 4; v[3].due = {2026, 12, 1}; v[3].importance = 2; v[3].effort = 4;
    FocusOptions o;
    sortFocus(v, o, today);
    CHECK(v[0].id == 2 && v[1].id == 3 && v[2].id == 4 && v[3].id == 1);
    o.order = {FocusKey::Due, FocusKey::Importance, FocusKey::Effort};
    sortFocus(v, o, today);
    CHECK(v[0].id == 2 && v[1].id == 4 && v[2].id == 1 && v[3].id == 3);
}

TEST(graph) {
    std::vector<GNode> n(4);
    for (int i = 0; i < 4; ++i) n[i].id = i + 1;
    std::vector<GEdge> e = {{0, 1, 1}, {1, 2, 1}};
    auto a = n;
    graphLayout(a, e);
    auto b = n;
    graphLayout(b, e);
    CHECK(a[2].x == b[2].x && a[2].y == b[2].y);
    double d01 = std::hypot(a[0].x - a[1].x, a[0].y - a[1].y);
    CHECK(d01 > 40);
    auto h = convexHull({{0, 0}, {10, 0}, {10, 10}, {0, 10}, {5, 5}});
    CHECK(h.size() == 4);
}

TEST(journal_md) {
    setLang(Lang::Ru);
    Activity a;
    a.entity = Entity::Task;
    a.entityTitle = L"Смета | клиент";
    a.action = Action::Status;
    a.changes = {{L"status", L"В работе", L"На согласовании"}};
    CHECK(activityText(a) == L"«Смета | клиент»: статус «В работе» → «На согласовании»");
    ProjectLogData d;
    d.title = L"JP Building";
    d.today = {2026, 11, 28};
    d.exportedAt = L"28.11.2026 14:05";
    d.appVersion = L"0.1.0";
    d.tasks.push_back({{2026, 12, 2}, L"Смета | клиент", L"Завершено", L"Иван", L"Анна"});
    a.ts = "2026-11-27T13:02:00.000Z";
    a.localDate = {2026, 11, 27};
    a.actorName = L"Serge";
    a.responsibleName = L"Иван";
    d.events.push_back(a);
    std::wstring md = renderProjectLog(d);
    CHECK(md.find(L"# JP Building: журнал проекта") == 0);
    CHECK(md.find(L"Смета \\| клиент") != std::wstring::npos);
    CHECK(md.find(L"### 27.11.2026, пятница") != std::wstring::npos);
    if (md.find(L"### 27.11.2026, пятница") == std::wstring::npos) ztest::logf("%s\n", toUtf8(md).c_str());
    CHECK(md.find(L"Сделал: Serge. Ответственный: Иван.") != std::wstring::npos);
    setLang(Lang::En);
    CHECK(plural(1, S::TaskOne, S::TaskFew, S::TaskMany) == L"task");
    setLang(Lang::Ru);
    CHECK(countOf(22, S::TaskOne, S::TaskFew, S::TaskMany) == L"22 задачи");
    CHECK(countOf(11, S::TaskOne, S::TaskFew, S::TaskMany) == L"11 задач");
}

TEST(core_render_diary) {
    setLang(Lang::Ru);
    std::vector<MdDiaryItem> items;
    items.push_back({Date{2026, 11, 28}, L"09:15", L"Утро", L"Настроение: Хорошо", L"Текст\n- пункт\n\n", true});
    items.push_back({Date{2026, 11, 28}, L"", L"", L"", L"Вечером", false});
    items.push_back({Date{2026, 11, 29}, L"", L"", L"", L"Новый день", false});
    std::wstring md = renderDiary(L"Дневник", L"подзаголовок", items);
    CHECK(md.find(L"# Дневник\n\nподзаголовок") == 0);
    CHECK(md.find(L"## 28.11.2026, суббота") != std::wstring::npos);
    CHECK(md.find(L"### 09:15 · Утро ★") != std::wstring::npos);
    CHECK(md.find(L"_Настроение: Хорошо_") != std::wstring::npos);
    CHECK(md.find(L"- пункт\n\nВечером") != std::wstring::npos);   // trailing blank lines trimmed, same date not repeated
    size_t first = md.find(L"## 28.11.2026"), second = md.find(L"## 28.11.2026", first + 1);
    CHECK(second == std::wstring::npos);
    CHECK(md.find(L"## 29.11.2026, воскресенье") != std::wstring::npos);
}
