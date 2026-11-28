// Home screen: filter bar, three zones (panels + calendar), month/week/day views, and the day page (ADR-0006, 0007).
#include <algorithm>
#include <cmath>
#include <map>

#include "app/app.h"
#include "core/layout.h"

namespace zn {

using namespace ui;
using namespace ui::theme;

namespace {

// ---------------------------------------------------------------- data

void loadRange(App& a, Date from, Date to) {
    std::string key = a.filter.toJson() + "|" + std::to_string(a.prefs.completed) + "|" + a.prefs.holidays + "|" +
                      std::to_string(a.prefs.noProjectPersonal);
    if (a.cal.rev == a.st.rev() && a.cal.from == from && a.cal.to == to && a.cal.filterKey == key) return;
    a.cal.rev = a.st.rev();
    a.cal.from = from;
    a.cal.to = to;
    a.cal.filterKey = key;
    TaskQuery q;
    q.from = from;
    q.to = to;
    q.filter = &a.filter;
    q.connProjects = a.connProjects();
    q.personalNoProject = a.prefs.noProjectPersonal != 0;
    q.hideClosed = a.prefs.completed == 2;
    q.openOnly = q.hideClosed;
    a.cal.tasks = a.st.queryTasks(q);
    auto rep = a.st.virtualRepeats(from, to, q);
    a.cal.tasks.insert(a.cal.tasks.end(), rep.begin(), rep.end());
    std::stable_sort(a.cal.tasks.begin(), a.cal.tasks.end(), [](const Task& x, const Task& y) {
        if (x.closed() != y.closed()) return !x.closed();
        if (x.importance != y.importance) return x.importance > y.importance;
        if (x.dueTime != y.dueTime) return x.dueTime.empty() ? false : (y.dueTime.empty() ? true : x.dueTime < y.dueTime);
        return x.sort < y.sort;
    });
    a.cal.holidays = holidaysInRange(from, to, a.holidayList());
    a.cal.noteCount.clear();
    NoteQuery nq;
    nq.from = from;
    nq.to = to;
    nq.types = 8;
    for (auto& n : a.st.queryNotes(nq)) a.cal.noteCount[n.date.key()]++;
}

struct DayInfo {
    std::vector<const Holiday*> hol;
    bool dayOff = false;
};

std::map<int, DayInfo> dayInfos(App& a) {
    std::map<int, DayInfo> m;
    for (auto& h : a.cal.holidays) {
        m[h.date.key()].hol.push_back(&h);
        if (h.dayOff && a.prefs.holidaysOff) m[h.observed.key()].dayOff = true;
    }
    return m;
}

Date taskFirst(const Task& t) { return t.start.set() ? t.start : t.due; }
Date taskLast(const Task& t) { return t.due.set() ? t.due : t.start; }
bool multiDay(const Task& t) { return t.start.set() && t.due.set() && t.start < t.due; }

std::wstring holidayName(const Holiday& h) { return lang() == Lang::Ru ? h.nameRu : h.nameEn; }

// Drop of a task on a day: keeps the length; payload2 = days from the first day to the grabbed day.
void dropTaskOn(App& a, Date day) {
    auto& c = a.ctx;
    i64 id = c.drag.payload;
    int offset = (int)c.drag.payload2;
    Task t;
    if (!a.st.getTask(id, t)) return;
    int len = multiDay(t) ? t.due.days() - t.start.days() : 0;
    Date first = day.addDays(-offset);
    Date ns = len ? first : Date{}, nd = first.addDays(len);
    if (c.drag.copy) {
        a.st.duplicateTask(id, ns, nd);
        a.showToast(tr(S::Duplicate), true);
    } else if (t.due != nd || t.start != ns) {
        a.st.reschedule(id, ns, nd);
    }
}

// ---------------------------------------------------------------- side panels (ADR-0006)

struct PanelCache {
    int rev = -1;
    std::string key;
    std::vector<Task> tasks;
    std::vector<Note> notes;
};
PanelCache g_panels[2];

std::wstring focusReason(App& a, const Task& t) {
    if (t.overdue(a.today)) {
        int d = a.today.days() - t.due.days();
        return std::wstring(tr(S::ReasonOverdue)) + L" " + std::to_wstring(d) + L" " + tr(S::DayShort);
    }
    if (t.due == a.today) return tr(S::ReasonToday);
    if (t.due == a.today.addDays(1)) return tr(S::ReasonTomorrow);
    if (t.due.set()) {
        int d = t.due.days() - a.today.days();
        return std::wstring(tr(S::ReasonIn)) + L" " + std::to_wstring(d) + L" " + tr(S::DayShort);
    }
    if (t.effort >= 3) return tr(S::ReasonHard);
    return L"";
}

void loadPanel(App& a, int slot, int widget, bool ignoreFilter) {
    PanelCache& pc = g_panels[slot];
    std::string key = std::to_string(widget) + "|" + std::to_string(ignoreFilter) + "|" + (ignoreFilter ? "" : a.filter.toJson()) + "|" +
                      a.today.iso() + "|" + std::to_string(a.prefs.horizon) + "|" + std::to_string(a.prefs.focusHorizon) + "|" +
                      std::to_string(a.prefs.focusSize) + "|" + std::to_string(a.prefs.focusOrder) + std::to_string(a.prefs.overdueFirst) +
                      "|" + (widget == 3 ? a.selectedDay.iso() : "");
    if (pc.rev == a.st.rev() && pc.key == key) return;
    pc.rev = a.st.rev();
    pc.key = key;
    pc.tasks.clear();
    pc.notes.clear();
    TaskQuery q;
    if (!ignoreFilter) { q.filter = &a.filter; q.connProjects = a.connProjects(); }
    q.personalNoProject = a.prefs.noProjectPersonal != 0;
    q.openOnly = true;
    if (widget == 1) {
        TaskQuery o = q;
        o.overdue = true;
        o.today = a.today;
        o.withDate = true;
        pc.tasks = a.st.queryTasks(o);
        q.from = a.today;
        q.to = a.today.addDays(a.prefs.horizon);
        auto rest = a.st.queryTasks(q);
        auto rep = a.st.virtualRepeats(q.from, q.to, q);
        rest.insert(rest.end(), rep.begin(), rep.end());
        // a task belongs to its due day in this list
        for (auto& t : rest) if (t.due.set() && t.due >= a.today) pc.tasks.push_back(t);
        std::stable_sort(pc.tasks.begin(), pc.tasks.end(), [](const Task& x, const Task& y) {
            if (x.due != y.due) return x.due < y.due;
            if (x.importance != y.importance) return x.importance > y.importance;
            return x.dueTime < y.dueTime;
        });
    } else if (widget == 2) {
        TaskQuery o = q;
        o.overdue = true;
        o.today = a.today;
        o.withDate = true;
        pc.tasks = a.st.queryTasks(o);
        q.from = a.today;
        q.to = a.today.addDays(a.prefs.focusHorizon);
        for (auto& t : a.st.queryTasks(q)) if (t.due.set() && t.due >= a.today) pc.tasks.push_back(t);
        // important tasks without a date also deserve focus
        TaskQuery nd = q;
        nd.from = {};
        nd.to = {};
        nd.onlyNoDate = true;
        for (auto& t : a.st.queryTasks(nd)) if (t.importance >= 3) pc.tasks.push_back(t);
        // a repeating task takes one place: its nearest instance
        std::vector<Task> uniq;
        std::vector<i64> seen;
        std::stable_sort(pc.tasks.begin(), pc.tasks.end(), [](const Task& x, const Task& y) { return x.due < y.due; });
        for (auto& t : pc.tasks) {
            if (t.recurrenceId) {
                if (std::find(seen.begin(), seen.end(), t.recurrenceId) != seen.end()) continue;
                seen.push_back(t.recurrenceId);
            }
            uniq.push_back(t);
        }
        pc.tasks.swap(uniq);
        sortFocus(pc.tasks, a.focusOptions(), a.today);
        if ((int)pc.tasks.size() > a.prefs.focusSize) pc.tasks.resize(a.prefs.focusSize);
    } else if (widget == 4) {
        q.onlyNoDate = true;
        pc.tasks = a.st.queryTasks(q);
        std::stable_sort(pc.tasks.begin(), pc.tasks.end(), [](const Task& x, const Task& y) { return x.importance > y.importance; });
    } else if (widget == 3) {
        Date d = a.selectedDay.set() ? a.selectedDay : a.today;
        NoteQuery nq;
        nq.from = d;
        nq.to = d;
        nq.types = 8;
        pc.notes = a.st.queryNotes(nq);
        TaskQuery tq = q;
        tq.openOnly = false;
        tq.from = d;
        tq.to = d;
        pc.tasks = a.st.queryTasks(tq);
    }
}

std::wstring widgetTitle(int w) {
    switch (w) {
        case 1: return tr(S::PanelMonthAhead);
        case 2: return tr(S::PanelFocus);
        case 3: return tr(S::PanelDayNotes);
        case 4: return tr(S::PanelNoDate);
    }
    return L"";
}
Icon widgetIcon(int w) {
    switch (w) {
        case 1: return Icon::List;
        case 2: return Icon::Target;
        case 3: return Icon::Note;
        case 4: return Icon::Inbox;
    }
    return Icon::None;
}

struct Row {
    int kind = 0;  // 0 header, 1 task
    std::wstring text;
    Color color{};
    size_t task = 0;
    int count = 0;
};

void drawPanel(App& a, const Rect& r, bool left) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    int& widget = left ? a.prefs.leftWidget : a.prefs.rightWidget;
    int& ignore = left ? a.prefs.leftIgnoreFilter : a.prefs.rightIgnoreFilter;
    int& collapsed = left ? a.prefs.leftCollapsed : a.prefs.rightCollapsed;
    Id pid = makeId(left ? "panel-left" : "panel-right");
    g.fill(r, night1);
    if (collapsed) {
        Rect b{r.x + 6, r.y + 10, r.w - 12, 34};
        if (iconButton(c, makeId(pid, 1), b, left ? Icon::ChevsRight : Icon::ChevsLeft, snow2, false, 16)) collapsed = 0;
        c.tooltip(b, widgetTitle(widget));
        Rect ib{r.x + 6, r.y + 50, r.w - 12, 34};
        if (iconButton(c, makeId(pid, 2), ib, widgetIcon(widget), snow3, false, 18)) collapsed = 0;
        return;
    }
    // header
    Rect hr{r.x + 14, r.y + 8, r.w - 28, 34};
    g.icon(widgetIcon(widget), {hr.x, hr.cy() - 8, 16, 16}, look.accent, 1.6f);
    std::wstring title = widgetTitle(widget);
    if (widget == 3) title += L" · " + dateShort(a.selectedDay.set() ? a.selectedDay : a.today);
    g.text(title, {hr.x + 24, hr.y, hr.w - 90, hr.h}, Font::BodyStrong, snow1);
    if (ignore) g.icon(Icon::Filter, {hr.r() - 82, hr.cy() - 6, 12, 12}, snow3, 1.4f);
    Rect mb{hr.r() - 62, hr.y + 3, 28, 28}, cb{hr.r() - 30, hr.y + 3, 28, 28};
    if (iconButton(c, makeId(pid, 3), mb, Icon::Dots, snow3, false, 16)) {
        std::vector<MenuItem> m;
        MenuItem w{tr(S::PanelWidget), 0, Icon::Grid};
        for (int k = 1; k <= 4; ++k) {
            MenuItem it{widgetTitle(k), 10 + k, widgetIcon(k)};
            it.checked = widget == k;
            w.sub.push_back(it);
        }
        m.push_back(w);
        if (widget == 1) {
            MenuItem gr{tr(S::Grouping), 0, Icon::Columns};
            S names[] = {S::ByWeek, S::ByProject, S::ByPerson, S::ByDay};
            for (int k = 0; k < 4; ++k) {
                MenuItem it{tr(names[k]), 20 + k};
                it.checked = a.prefs.monthGroup == k;
                gr.sub.push_back(it);
            }
            m.push_back(gr);
        }
        if (widget == 2) {
            MenuItem fo{tr(S::FocusOrder), 0, Icon::Sliders};
            S names[] = {S::FocusImportance, S::FocusDue, S::FocusEffort};
            for (int k = 0; k < 3; ++k) {
                MenuItem it{tr(names[k]), 30 + k};
                it.checked = a.prefs.focusOrder == k;
                fo.sub.push_back(it);
            }
            m.push_back(fo);
        }
        MenuItem ig{tr(S::IgnoreFilter), 2, Icon::Filter};
        ig.checked = ignore != 0;
        m.push_back(ig);
        m.push_back({tr(S::PanelMove), 3, left ? Icon::ArrowRight : Icon::ArrowLeft});
        m.push_back(MenuItem::sep());
        m.push_back({tr(S::PanelHide), 4, Icon::EyeOff});
        c.openMenu(makeId(pid, 4), mb.x, mb.b() + 4, std::move(m));
    }
    int cmd = 0;
    if (c.takeMenuResult(makeId(pid, 4), cmd)) {
        if (cmd >= 11 && cmd <= 14) widget = cmd - 10;
        else if (cmd >= 20 && cmd < 24) a.prefs.monthGroup = cmd - 20;
        else if (cmd >= 30 && cmd < 33) a.prefs.focusOrder = cmd - 30;
        else if (cmd == 2) ignore = !ignore;
        else if (cmd == 3) {
            std::swap(a.prefs.leftWidget, a.prefs.rightWidget);
            std::swap(a.prefs.leftIgnoreFilter, a.prefs.rightIgnoreFilter);
            std::swap(a.prefs.leftW, a.prefs.rightW);
        } else if (cmd == 4) widget = 0;
        g_panels[0].rev = g_panels[1].rev = -1;
        a.savePrefs();
    }
    if (iconButton(c, makeId(pid, 5), cb, left ? Icon::ChevsLeft : Icon::ChevsRight, snow3, false, 16)) collapsed = 1;
    Rect body{r.x + 6, r.y + 48, r.w - 12, r.h - 52};
    int slot = left ? 0 : 1;
    loadPanel(a, slot, widget, ignore != 0);
    PanelCache& pc = g_panels[slot];
    // build rows
    std::vector<Row> rows;
    if (widget == 1) {
        Date wkEnd = weekStart(a.today, a.prefs.fdow).addDays(6);
        auto groupOf = [&](const Task& t) -> std::pair<std::wstring, Color> {
            if (t.overdue(a.today)) return {tr(S::GroupOverdue), overdue};
            switch (a.prefs.monthGroup) {
                case 1: return {projectLabel(a, t.projectId), a.projectColor(t.projectId)};
                case 2: return {t.responsibleId ? a.st.personName(t.responsibleId) : std::wstring(tr(S::NoResponsible)), a.personColor(t.responsibleId)};
                case 3: return {dateRelative(t.due, a.today) + L", " + weekdayShort(t.due.weekday()), t.due == a.today ? look.accent : snow3};
                default:
                    if (t.due <= wkEnd) return {tr(S::GroupThisWeek), look.accent};
                    if (t.due <= wkEnd.addDays(7)) return {tr(S::GroupNextWeek), snow2};
                    return {tr(S::GroupLater), snow3};
            }
        };
        std::vector<std::pair<std::wstring, Color>> order;
        std::map<std::wstring, std::vector<size_t>> groups;
        for (size_t i = 0; i < pc.tasks.size(); ++i) {
            auto gk = groupOf(pc.tasks[i]);
            if (!groups.count(gk.first)) order.push_back(gk);
            groups[gk.first].push_back(i);
        }
        if (a.prefs.monthGroup == 1 || a.prefs.monthGroup == 2) {
            std::stable_sort(order.begin(), order.end(), [&](auto& x, auto& y) {
                bool ox = x.first == tr(S::GroupOverdue), oy = y.first == tr(S::GroupOverdue);
                if (ox != oy) return ox;
                return x.first < y.first;
            });
        }
        for (auto& gk : order) {
            rows.push_back({0, gk.first, gk.second, 0, (int)groups[gk.first].size()});
            for (size_t i : groups[gk.first]) rows.push_back({1, L"", {}, i});
        }
    } else if (widget == 2 || widget == 4) {
        for (size_t i = 0; i < pc.tasks.size(); ++i) rows.push_back({1, L"", {}, i});
    } else if (widget == 3) {
        if (!pc.tasks.empty()) rows.push_back({0, tr(S::NavTasks), snow3, 0, (int)pc.tasks.size()});
        for (size_t i = 0; i < pc.tasks.size(); ++i) rows.push_back({1, L"", {}, i});
    }
    const float taskH = 48, headH = 30;
    float contentH = 4;
    for (auto& rw : rows) contentH += rw.kind == 0 ? headH : taskH;
    float notesTop = contentH;
    std::vector<float> noteH;
    if (widget == 3) {
        contentH += 36;
        for (auto& n : pc.notes) { noteH.push_back(noteMiniHeight(a, n, body.w - 8)); contentH += noteH.back() + 8; }
        contentH += 44;
    }
    if (rows.empty() && widget != 3) {
        S empty = widget == 1 ? S::NoTasksInRange : widget == 2 ? S::FocusEmpty : S::NoDateEmpty;
        g.textWrapped(tr(empty), {body.x + 12, body.y + 16, body.w - 24, 60}, Font::Small, snow3, Align::Center);
        // still a drop target for "no date"
    }
    float off = c.scrollBegin(makeId(pid, 6), body, contentH);
    float y = body.y + 4 - off;
    for (size_t k = 0; k < rows.size(); ++k) {
        auto& rw = rows[k];
        float h = rw.kind == 0 ? headH : taskH;
        if (y + h > body.y - 4 && y < body.b() + 4) {
            if (rw.kind == 0) {
                Rect hr2{body.x + 8, y + 6, body.w - 16, 22};
                g.circle(hr2.x + 4, hr2.cy(), 3.5f, rw.color);
                sectionLabel(c, {hr2.x + 14, hr2.y, hr2.w - 50, hr2.h}, rw.text);
                g.text(std::to_wstring(rw.count), {hr2.r() - 40, hr2.y, 40, hr2.h}, Font::Tiny, snow3, Align::Right);
            } else {
                const Task& t = pc.tasks[rw.task];
                std::wstring reason = widget == 2 ? focusReason(a, t) : L"";
                bool showDate = widget == 2 || widget == 4 || (widget == 1 && a.prefs.monthGroup != 3);
                drawTaskRow(a, {body.x + 2, y + 1, body.w - 4, h - 2}, t, makeId(t.id, makeId(pid, 7)), showDate, true, reason);
            }
        }
        y += h;
    }
    if (widget == 3) {
        y = body.y + 4 - off + notesTop;
        Date d = a.selectedDay.set() ? a.selectedDay : a.today;
        sectionLabel(c, {body.x + 10, y + 8, body.w - 60, 20}, tr(S::Notes));
        if (iconButton(c, makeId(pid, 8), {body.r() - 36, y + 2, 30, 30}, Icon::Plus, look.accent, false, 16)) a.newNote(0, 0, d);
        y += 36;
        for (size_t i = 0; i < pc.notes.size(); ++i) {
            drawNoteMini(a, {body.x + 4, y, body.w - 8, noteH[i]}, pc.notes[i], makeId(pc.notes[i].id, makeId(pid, 9)));
            y += noteH[i] + 8;
        }
        if (pc.notes.empty()) g.text(tr(S::DayNotesEmpty), {body.x + 10, y, body.w - 20, 24}, Font::Small, snow3);
    }
    c.scrollEnd();
    // dropping a task on the "no date" panel clears its date
    if (widget == 4 && c.dragging(DragTask) && c.mouseOver(body)) g.dashedRound(body.inset(2), radiusM, look.accent);
    if (widget == 4 && c.dropReleased(DragTask) && c.mouseOver(body)) a.st.reschedule(c.drag.payload, {}, {});
}

// ---------------------------------------------------------------- month view (ADR-0007)

void drawDayHeader(App& a, const Rect& cell, Date d, bool inMonth, const DayInfo* info, int noteCount) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    bool isToday = d == a.today;
    std::wstring num = std::to_wstring(d.d);
    if (d.d == 1 && !inMonth) num = monthShort(d.m) + L" " + num;
    float nw = std::max(22.0f, g.measure(num, Font::DayStrong) + 12);
    Rect nr{cell.x + 4, cell.y + 3, nw, 20};
    bool overN = c.mouseOver(nr);
    if (isToday) g.fillRound(nr, 10, look.accent);
    else if (overN) g.fillRound(nr, 10, night4);
    Color nc = isToday ? night0 : (inMonth ? snow1 : snow3);
    if (info && info->dayOff && !isToday) nc = red;
    g.text(num, nr, isToday ? Font::DayStrong : Font::Day, nc, Align::Center);
    if (overN) { c.cursor = Cursor::Hand; c.tooltip(nr, tr(S::DayPage)); }
    if (overN && c.clicked(makeId(d.key(), makeId("day-num")), nr, true)) a.openDay(d);
    float x = nr.r() + 6;
    float right = cell.r() - 6;
    if (noteCount > 0) {
        g.icon(Icon::Note, {right - 13, cell.y + 6, 13, 13}, snow3, 1.4f);
        if (noteCount > 1) g.text(std::to_wstring(noteCount), {right - 30, cell.y + 3, 16, 20}, Font::Tiny, snow3, Align::Right);
        right -= noteCount > 1 ? 34 : 18;
    }
    if (info && !info->hol.empty() && right - x > 24) {
        std::wstring hn = holidayName(*info->hol[0]);
        if (info->hol.size() > 1) hn += L" +" + std::to_wstring(info->hol.size() - 1);
        Rect hr{x, cell.y + 3, right - x, 20};
        g.text(hn, hr, Font::Tiny, info->hol[0]->dayOff ? red.withAlpha(0.85f) : snow3);
        std::wstring tip;
        for (auto* h : info->hol) {
            if (!tip.empty()) tip += L"\n";
            tip += holidayName(*h) + L" (" + fromUtf8(h->country) + L")";
            if (!h->dayOff) tip += L", " + std::wstring(tr(S::WorkingDay));
            if (h->observed != h->date) tip += L", " + std::wstring(tr(S::DayOffMoved)) + L" " + dateShort(h->observed);
        }
        c.tooltip(hr, tip);
    }
}

void drawMonth(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    Date first = a.calAnchor.firstOfMonth();
    Date gs = weekStart(first, a.prefs.fdow);
    int lead = first.days() - gs.days();
    int weeks = a.prefs.sixWeeks ? 6 : (lead + Date::daysInMonth(first.y, first.m) + 6) / 7;
    Date ge = gs.addDays(weeks * 7 - 1);
    loadRange(a, gs, ge);
    auto infos = dayInfos(a);
    float wkW = a.prefs.weekNumbers ? 30 : 0;
    float headH = 28;
    float cellW = (r.w - wkW) / 7, cellH = (r.h - headH) / weeks;
    // weekday header
    for (int i = 0; i < 7; ++i) {
        int wd = (a.prefs.fdow + i) % 7;
        g.text(weekdayShort(wd), {r.x + wkW + i * cellW + 8, r.y, cellW - 8, headH}, Font::Label, wd >= 5 ? snow3 : snow2);
    }
    // project shading (ADR-0007): a single selected project with dates
    Date shadeA, shadeB;
    Color shadeC{};
    if (a.prefs.shadeProject && a.filter.projects.size() == 1) {
        const Project* p = a.st.project(a.filter.projects[0]);
        if (p && (p->start.set() || p->target.set())) {
            shadeA = p->start.set() ? p->start : gs;
            shadeB = p->target.set() ? p->target : ge;
            shadeC = palette(p->color);
        }
    }
    const float chipH = look.chipH(), gap = 2, topH = 26;
    int maxFit = std::max(1, (int)((cellH - topH - 4) / (chipH + gap)));
    if (a.prefs.maxChips > 0) maxFit = std::min(maxFit, a.prefs.maxChips);
    bool dragTask = c.dragging(DragTask);
    std::vector<std::pair<Rect, Date>> cells;
    for (int w = 0; w < weeks; ++w) {
        Date ws = gs.addDays(w * 7), we = ws.addDays(6);
        float y = r.y + headH + w * cellH;
        if (wkW > 0) g.text(std::to_wstring(ws.addDays(3).isoWeek()), {r.x, y + 4, wkW - 4, 18}, Font::Tiny, snow3, Align::Center);
        // backgrounds
        for (int i = 0; i < 7; ++i) {
            Date d = ws.addDays(i);
            Rect cell{r.x + wkW + i * cellW, y, cellW, cellH};
            bool inMonth = d.m == first.m;
            auto it = infos.find(d.key());
            bool weekend = d.weekday() >= 5 || (it != infos.end() && it->second.dayOff);
            Color bg = night0;
            if (a.prefs.shadeWeekends && weekend) bg = mix(night0, night1, 0.9f);
            if (!inMonth) bg = mix(bg, night0, 0.5f);
            g.fill(cell, bg);
            if (shadeC.a > 0 && d >= shadeA && d <= shadeB) g.fill(cell, shadeC.withAlpha(0.05f));
            if (d == a.selectedDay && d != a.today) g.fill(cell, look.accent.withAlpha(0.05f));
            g.fill({cell.x, cell.y, cell.w, 1}, hairline);
            if (i > 0) g.fill({cell.x, cell.y, 1, cell.h}, hairline);
            if (dragTask && c.mouseOver(cell)) g.fillRound(cell.inset(2), 8, look.accent.withAlpha(0.12f));
            auto nc = a.cal.noteCount.find(d.key());
            drawDayHeader(a, cell, d, inMonth, it != infos.end() ? &it->second : nullptr, nc == a.cal.noteCount.end() ? 0 : nc->second);
            cells.push_back({cell, d});
        }
        // lanes for multi-day tasks
        std::vector<const Task*> spans;
        std::vector<LaneSpan> ls;
        for (auto& t : a.cal.tasks) {
            if (!multiDay(t)) continue;
            if (taskLast(t) < ws || taskFirst(t) > we) continue;
            int s = std::max(0, taskFirst(t).days() - ws.days()), e = std::min(6, taskLast(t).days() - ws.days());
            spans.push_back(&t);
            ls.push_back({s, e});
        }
        int laneCount = 0;
        auto lanes = assignLanes(ls, &laneCount);
        int lanesShown = std::min(laneCount, maxFit);
        std::vector<int> hiddenPerDay(7, 0);
        for (size_t k = 0; k < spans.size(); ++k) {
            if (lanes[k] >= lanesShown) {
                for (int i = ls[k].a; i <= ls[k].b; ++i) hiddenPerDay[i]++;
                continue;
            }
            const Task& t = *spans[k];
            float x0 = r.x + wkW + ls[k].a * cellW + 3, x1 = r.x + wkW + (ls[k].b + 1) * cellW - 3;
            Rect br{x0, y + topH + lanes[k] * (chipH + gap), x1 - x0, chipH};
            Id id = makeId(t.id, makeId(ws.key(), makeId("lane")));
            // remember which day was grabbed so the length is kept on drop
            if (c.mouseOver(br) && c.in.pressed) {
                int grabbed = (int)((c.in.mx - (r.x + wkW)) / cellW);
                Date gd = ws.addDays(std::clamp(grabbed, 0, 6));
                drawTaskChip(a, br, t, id, a.prefs.completed == 1 && t.closed());
                if (c.drag.armed && c.drag.src == id) c.drag.payload2 = gd.days() - taskFirst(t).days();
            } else {
                drawTaskChip(a, br, t, id, a.prefs.completed == 1 && t.closed());
            }
            if (taskFirst(t) < ws) g.icon(Icon::ChevLeft, {br.x - 2, br.cy() - 5, 10, 10}, snow3, 1.4f);
            if (taskLast(t) > we) g.icon(Icon::ChevRight, {br.r() - 8, br.cy() - 5, 10, 10}, snow3, 1.4f);
        }
        // single-day chips
        for (int i = 0; i < 7; ++i) {
            Date d = ws.addDays(i);
            Rect cell{r.x + wkW + i * cellW, y, cellW, cellH};
            std::vector<const Task*> day;
            for (auto& t : a.cal.tasks) if (!multiDay(t) && taskLast(t) == d) day.push_back(&t);
            int lanesHere = 0;
            for (size_t k = 0; k < spans.size(); ++k) if (lanes[k] < lanesShown && ls[k].a <= i && ls[k].b >= i) lanesHere = std::max(lanesHere, lanes[k] + 1);
            int slots = maxFit - lanesShown;
            int total = (int)day.size() + hiddenPerDay[i];
            int show = (int)day.size();
            if (total > slots) show = std::max(0, slots - 1);
            show = std::min(show, (int)day.size());
            float cy = y + topH + lanesShown * (chipH + gap);
            (void)lanesHere;
            for (int k = 0; k < show; ++k) {
                const Task& t = *day[k];
                Rect chr{cell.x + 3, cy + k * (chipH + gap), cell.w - 6, chipH};
                drawTaskChip(a, chr, t, makeId(t.id, makeId(d.key(), makeId("chip"))), a.prefs.completed == 1 && t.closed());
            }
            int more = total - show;
            if (more > 0) {
                Rect mr{cell.x + 6, cy + show * (chipH + gap), cell.w - 12, chipH};
                bool o = c.mouseOver(mr);
                g.text(L"+" + std::to_wstring(more) + L" " + tr(S::More), mr, Font::Caption, o ? look.accent : snow2);
                if (o) c.cursor = Cursor::Hand;
                if (o && c.clicked(makeId(d.key(), makeId("more")), mr, true)) a.openDay(d);
            }
        }
    }
    // cell interactions after the chips had their chance
    for (auto& [cell, d] : cells) {
        bool over = c.mouseOver(cell);
        if (!over) continue;
        if (c.dropReleased(DragTask)) { dropTaskOn(a, d); continue; }
        Rect plus{cell.r() - 26, cell.b() - 26, 22, 22};
        if (!c.drag.started && iconButton(c, makeId(d.key(), makeId("cell-add")), plus, Icon::Plus, snow3, false, 14)) { a.quickAdd(d, 0); continue; }
        if (c.in.pressed && c.in.dbl) { c.consumeMouse(); a.quickAdd(d, 0); continue; }
        if (c.clicked(makeId(d.key(), makeId("cell")), cell, true)) { a.selectedDay = d; g_panels[0].rev = g_panels[1].rev = -1; }
        if (c.rightClicked(cell)) {
            c.in.rpressed = false;
            a.selectedDay = d;
            std::vector<MenuItem> m{{tr(S::AddTask), 1, Icon::Plus}, {tr(S::NoteNew), 2, Icon::Note}, {tr(S::DayPage), 3, Icon::Calendar}};
            c.openMenu(makeId("cell-menu"), c.in.mx, c.in.my, std::move(m));
        }
    }
    int cmd = 0;
    if (c.takeMenuResult(makeId("cell-menu"), cmd)) {
        if (cmd == 1) a.quickAdd(a.selectedDay, 0);
        else if (cmd == 2) a.newNote(0, 0, a.selectedDay);
        else if (cmd == 3) a.openDay(a.selectedDay);
    }
}

// ---------------------------------------------------------------- week view

// A task card in a narrow week column: the title wraps to three lines instead of being cut.
float weekCardHeight(App& a, const Task& t, float w) {
    float lh = a.gfx.lineHeight(Font::Caption) * 1.42f;
    float th = std::min(a.gfx.wrappedHeight(t.title, Font::Caption, w - 26), lh * 3);
    float h = th + 14;
    if (!t.dueTime.empty() || t.responsibleId) h += 16;
    return std::max(h, 32.0f);
}

void drawWeekCard(App& a, const Rect& r, const Task& t, Id id, bool dimmed) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    bool over = c.mouseOver(r);
    bool hl = over || a.hoverTaskId == t.id || a.briefTask == t.id;
    float h = c.anim(makeId(id, 1), hl ? 1.0f : 0.0f, 24);
    Color pc = a.projectColor(t.projectId);
    g.pushOpacity(c.draggingId(id) ? 0.35f : dimmed ? 0.55f : 1.0f);
    if (t.virtualRepeat) g.dashedRound(r, 7, pc.withAlpha(0.55f));
    else {
        g.fillRound(r, 7, mix(mix(night2, pc, 0.14f), night4, h * 0.6f));
        g.fillRound({r.x, r.y + 4, 3, r.h - 8}, 1.5f, pc);
    }
    if (a.briefTask == t.id) g.strokeRound(r, 7, look.accent);
    if (t.milestone) g.icon(Icon::Diamond, {r.x + 8, r.y + 8, 12, 12}, pc, 1.8f);
    else statusGlyph(c, r.x + 14, r.y + 14, 4.5f, (int)t.cat, a.statusColor(t.statusId));
    float lh = g.lineHeight(Font::Caption) * 1.42f;
    float tw = r.w - 30;
    float th = std::min(g.wrappedHeight(t.title, Font::Caption, tw), lh * 3);
    c.pushClip({r.x + 22, r.y + 5, tw + 2, th + 2});
    g.textWrapped(t.title, {r.x + 22, r.y + 5, tw, th + 2}, Font::Caption, t.closed() ? snow3 : snow1);
    c.popClip();
    float y2 = r.y + 7 + th;
    if (!t.dueTime.empty()) g.text(a.timeText(t.dueTime), {r.x + 22, y2, 60, 16}, Font::Tiny, snow2);
    if (t.responsibleId) avatar(c, r.r() - 12, y2 + 8, 7, a.personInitials(t.responsibleId), a.personColor(t.responsibleId));
    if (t.importance >= 3) importanceFlag(c, r.r() - 9, r.y + 12, 9, a.importanceColor(t.importance));
    g.popOpacity();
    if (over) { c.cursor = Cursor::Hand; c.tooltip(r, t.title + L"\n" + projectLabel(a, t.projectId)); }
    taskInteractions(a, r, t, id, over);
}

void drawWeek(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    Date ws = weekStart(a.calAnchor, a.prefs.fdow), we = ws.addDays(6);
    loadRange(a, ws, we);
    auto infos = dayInfos(a);
    float colW = r.w / 7, headH = 54;
    bool dragTask = c.dragging(DragTask);
    // multi-day lanes on top
    std::vector<const Task*> spans;
    std::vector<LaneSpan> ls;
    for (auto& t : a.cal.tasks) {
        if (!multiDay(t)) continue;
        int s = std::max(0, taskFirst(t).days() - ws.days()), e = std::min(6, taskLast(t).days() - ws.days());
        spans.push_back(&t);
        ls.push_back({s, e});
    }
    int laneCount = 0;
    auto lanes = assignLanes(ls, &laneCount);
    float chipH = look.chipH() + 2;
    float lanesH = laneCount ? laneCount * (chipH + 3) + 8 : 0;
    std::vector<std::vector<const Task*>> days(7);
    for (auto& t : a.cal.tasks)
        if (!multiDay(t) && taskLast(t) >= ws && taskLast(t) <= we) days[taskLast(t).days() - ws.days()].push_back(&t);
    float contentH = 0;
    for (auto& d : days) {
        float h = 0;
        for (auto* t : d) h += weekCardHeight(a, *t, colW - 8) + 4;
        contentH = std::max(contentH, h);
    }
    contentH += lanesH + 60;
    for (int i = 0; i < 7; ++i) {
        Date d = ws.addDays(i);
        Rect col{r.x + i * colW, r.y, colW, r.h};
        auto it = infos.find(d.key());
        bool weekend = d.weekday() >= 5 || (it != infos.end() && it->second.dayOff);
        if (a.prefs.shadeWeekends && weekend) g.fill(col, night1.withAlpha(0.6f));
        if (i > 0) g.fill({col.x, col.y, 1, col.h}, hairline);
        if (dragTask && c.mouseOver(col)) g.fillRound(col.inset(2), 8, look.accent.withAlpha(0.10f));
        bool isToday = d == a.today;
        Rect hd{col.x + 8, col.y + 4, colW - 16, headH - 8};
        g.text(weekdayShort(d.weekday()), {hd.x, hd.y, hd.w, 18}, Font::Label, isToday ? look.accent : snow3);
        Rect nr{hd.x - 2, hd.y + 18, 34, 26};
        bool overN = c.mouseOver(nr);
        if (isToday) g.fillRound(nr, 13, look.accent);
        else if (overN) g.fillRound(nr, 13, night4);
        g.text(std::to_wstring(d.d), nr, Font::Subtitle, isToday ? night0 : (it != infos.end() && it->second.dayOff ? red : snow1), Align::Center);
        if (overN) c.cursor = Cursor::Hand;
        if (overN && c.clicked(makeId(d.key(), makeId("wk-num")), nr, true)) a.openDay(d);
        if (it != infos.end() && !it->second.hol.empty()) {
            g.text(holidayName(*it->second.hol[0]), {nr.r() + 6, hd.y + 18, hd.w - 40, 26}, Font::Tiny, it->second.hol[0]->dayOff ? red : snow3);
            std::wstring tip;
            for (auto* h : it->second.hol) tip += (tip.empty() ? L"" : L"\n") + holidayName(*h) + L" (" + fromUtf8(h->country) + L")";
            c.tooltip(hd, tip);
        }
    }
    g.fill({r.x, r.y + headH, r.w, 1}, hairline);
    Rect body{r.x, r.y + headH + 1, r.w, r.h - headH - 1};
    float off = c.scrollBegin(makeId("week-scroll"), body, contentH);
    float y0 = body.y + 6 - off;
    for (size_t k = 0; k < spans.size(); ++k) {
        const Task& t = *spans[k];
        Rect br{r.x + ls[k].a * colW + 4, y0 + lanes[k] * (chipH + 3), (ls[k].b - ls[k].a + 1) * colW - 8, chipH};
        drawTaskChip(a, br, t, makeId(t.id, makeId("wk-lane")), a.prefs.completed == 1 && t.closed());
    }
    for (int i = 0; i < 7; ++i) {
        Date d = ws.addDays(i);
        float y = y0 + lanesH;
        for (auto* t : days[i]) {
            float ch = weekCardHeight(a, *t, colW - 8);
            Rect rr{r.x + i * colW + 4, y, colW - 8, ch};
            drawWeekCard(a, rr, *t, makeId(t->id, makeId(d.key(), makeId("wk-row"))), a.prefs.completed == 1 && t->closed());
            y += ch + 4;
        }
    }
    c.scrollEnd();
    for (int i = 0; i < 7; ++i) {
        Date d = ws.addDays(i);
        Rect col{r.x + i * colW, body.y, colW, body.h};
        if (!c.mouseOver(col)) continue;
        if (c.dropReleased(DragTask)) { dropTaskOn(a, d); continue; }
        if (c.in.pressed && c.in.dbl) { c.consumeMouse(); a.quickAdd(d, 0); continue; }
        if (c.clicked(makeId(d.key(), makeId("wk-col")), col, true)) a.selectedDay = d;
    }
}

// ---------------------------------------------------------------- day view in the center

void drawDayView(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    Date d = a.calAnchor;
    loadRange(a, d, d);
    float x = r.x + 24, w = std::min(760.0f, r.w - 48);
    float y = r.y + 12;
    std::vector<const Task*> list;
    for (auto& t : a.cal.tasks) list.push_back(&t);
    float contentH = 60 + list.size() * 52.0f + 80;
    float off = c.scrollBegin(makeId("dayview-scroll"), r, contentH);
    y -= off;
    if (list.empty()) g.text(tr(S::NoTasksDay), {x, y + 10, w, 24}, Font::Body, snow3);
    for (auto* t : list) {
        drawTaskRow(a, {x, y, w, 48}, *t, makeId(t->id, makeId("dayview")), multiDay(*t), true);
        y += 52;
    }
    y += 10;
    if (button(c, makeId("dayview-add"), {x, y, 150, 34}, tr(S::AddTask), Btn::Subtle, Icon::Plus)) a.quickAdd(d, 0);
    if (button(c, makeId("dayview-page"), {x + 160, y, 150, 34}, tr(S::DayPage), Btn::Ghost, Icon::ArrowRight)) a.openDay(d);
    c.scrollEnd();
    if (c.dropReleased(DragTask) && c.mouseOver(r)) dropTaskOn(a, d);
}

}  // namespace

// ---------------------------------------------------------------- the home page

void drawCalendarPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    // keyboard (ADR-0019)
    if (!c.focus && !a.dialog && !c.popupOpen() && !a.searchOpen && !c.in.ctrl && !c.in.alt) {
        int step = a.prefs.calView == 0 ? 0 : a.prefs.calView == 1 ? 7 : 1;
        auto shift = [&](int dir) {
            if (step == 0) a.calAnchor = a.calAnchor.firstOfMonth().addMonths(dir);
            else a.calAnchor = a.calAnchor.addDays(step * dir);
        };
        if (c.consumeKey('T')) { a.calAnchor = a.today; a.selectedDay = a.today; }
        if (c.consumeKey(VK_PRIOR) || c.consumeKey(VK_LEFT)) shift(-1);
        if (c.consumeKey(VK_NEXT) || c.consumeKey(VK_RIGHT)) shift(1);
        if (c.consumeKey('M')) a.prefs.calView = 0;
        if (c.consumeKey('W')) a.prefs.calView = 1;
        if (c.consumeKey('D')) a.prefs.calView = 2;
    }
    // toolbar
    Rect tb{r.x + 20, r.y + 10, r.w - 40, 40};
    float x = tb.x;
    if (button(c, makeId("cal-today"), {x, tb.y + 2, buttonWidth(c, tr(S::Today)), 36}, tr(S::Today), Btn::Secondary)) {
        a.calAnchor = a.today;
        a.selectedDay = a.today;
    }
    x += buttonWidth(c, tr(S::Today)) + 8;
    int view = a.prefs.calView;
    auto shift = [&](int dir) {
        if (view == 0) a.calAnchor = a.calAnchor.firstOfMonth().addMonths(dir);
        else a.calAnchor = a.calAnchor.addDays((view == 1 ? 7 : 1) * dir);
    };
    if (iconButton(c, makeId("cal-prev"), {x, tb.y + 4, 32, 32}, Icon::ChevLeft, snow2, false, 18)) shift(-1);
    if (iconButton(c, makeId("cal-next"), {x + 34, tb.y + 4, 32, 32}, Icon::ChevRight, snow2, false, 18)) shift(1);
    x += 76;
    std::wstring title;
    if (view == 0) title = monthName(a.calAnchor.m, true) + L" " + std::to_wstring(a.calAnchor.y);
    else if (view == 1) {
        Date ws = weekStart(a.calAnchor, a.prefs.fdow), we = ws.addDays(6);
        title = dateShort(ws) + L" – " + dateShort(we) + L" " + std::to_wstring(we.y) + L"  ·  " + tr(S::WeekShort) + L" " +
                std::to_wstring(ws.addDays(3).isoWeek());
    } else title = dateHeading(a.calAnchor);
    Rect tr2{x, tb.y, std::max(0.0f, tb.r() - x - 400), 40};
    bool overT = c.mouseOver({x, tb.y, std::min(tr2.w, g.measure(title, Font::Title) + 10), 40});
    g.text(title, tr2, Font::Title, snow1);
    if (overT) { c.cursor = Cursor::Hand; c.tooltip({x, tb.y, 200, 40}, tr(S::SrGoToDate)); }
    if (overT && c.clicked(makeId("cal-title"), tr2, true)) c.openCalendar(makeId("cal-goto"), {x, tb.b(), 10, 1}, a.calAnchor, a.prefs.fdow);
    Date picked;
    if (c.takeDateResult(makeId("cal-goto"), picked)) { a.calAnchor = picked; a.selectedDay = picked; }
    // view switch and new task
    float addW = buttonWidth(c, tr(S::AddTask), Icon::Plus);
    Rect addR{tb.r() - addW, tb.y + 2, addW, 36};
    if (button(c, makeId("cal-add"), addR, tr(S::AddTask), Btn::Primary, Icon::Plus)) a.quickAdd(a.selectedDay.set() ? a.selectedDay : a.today, 0);
    std::vector<std::wstring> views{tr(S::ViewMonth), tr(S::ViewWeek), tr(S::ViewDay)};
    Rect vr{addR.x - 262, tb.y + 4, 250, 32};
    int nv = segmented(c, makeId("cal-view"), vr, views, view, look.accent);
    if (nv != view) a.prefs.calView = nv;
    // filter bar
    Rect fb{r.x + 20, tb.b() + 6, r.w - 40, 40};
    drawFilterBar(a, fb, a.filter, true, 0);
    // three zones
    Rect zone{r.x, fb.b() + 10, r.w, r.b() - fb.b() - 10};
    g.fill({zone.x, zone.y, zone.w, 1}, hairline);
    zone.y += 1;
    zone.h -= 1;
    float lw = a.prefs.leftWidget ? (a.prefs.leftCollapsed ? 44.0f : (float)a.prefs.leftW) : 0;
    float rw = a.prefs.rightWidget ? (a.prefs.rightCollapsed ? 44.0f : (float)a.prefs.rightW) : 0;
    // narrow windows: keep the calendar at least 420 wide
    if (zone.w - lw - rw < 420) {
        if (rw > 44) rw = 44, a.prefs.rightCollapsed = 1;
        if (zone.w - lw - rw < 420 && lw > 44) lw = 44, a.prefs.leftCollapsed = 1;
    }
    Rect left{zone.x, zone.y, lw, zone.h}, right{zone.r() - rw, zone.y, rw, zone.h};
    Rect center{zone.x + lw, zone.y, zone.w - lw - rw, zone.h};
    if (lw > 0) {
        drawPanel(a, left, true);
        g.fill({left.r() - 1, left.y, 1, left.h}, hairline);
        if (!a.prefs.leftCollapsed) {
            float v = (float)a.prefs.leftW;
            bool dbl = false;
            if (splitter(c, makeId("split-left"), {left.r() - 4, left.y, 8, left.h}, v, 220, 520, true, &dbl)) a.prefs.leftW = (int)v;
            if (dbl) a.prefs.leftW = 300;
        }
    }
    if (rw > 0) {
        drawPanel(a, right, false);
        g.fill({right.x, right.y, 1, right.h}, hairline);
        if (!a.prefs.rightCollapsed) {
            float v = (float)a.prefs.rightW;
            bool dbl = false;
            if (splitter(c, makeId("split-right"), {right.x - 4, right.y, 8, right.h}, v, 220, 520, false, &dbl)) a.prefs.rightW = (int)v;
            if (dbl) a.prefs.rightW = 292;
        }
    }
    c.pushClip(center);
    if (a.prefs.calView == 0) drawMonth(a, center.inset(8, 4));
    else if (a.prefs.calView == 1) drawWeek(a, center.inset(8, 4));
    else drawDayView(a, center);
    c.popClip();
    // panels released by the splitters are saved when the mouse goes up
    static bool wasActive = false;
    bool activeNow = c.active == makeId("split-left") || c.active == makeId("split-right");
    if (wasActive && !activeNow) a.savePrefs();
    wasActive = activeNow;
}

// ---------------------------------------------------------------- day page (ADR-0006)

void drawDayPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    Date d = a.nav.date.set() ? a.nav.date : a.today;
    if (!c.focus && !a.dialog && !c.popupOpen() && !c.in.alt) {
        if (c.consumeKey(VK_LEFT) || c.consumeKey(VK_PRIOR)) a.nav.date = d.addDays(-1);
        if (c.consumeKey(VK_RIGHT) || c.consumeKey(VK_NEXT)) a.nav.date = d.addDays(1);
        if (c.consumeKey('T')) a.nav.date = a.today;
        d = a.nav.date.set() ? a.nav.date : a.today;
    }
    a.selectedDay = d;
    float pad = 28;
    Rect hdr{r.x + pad, r.y + 18, r.w - 2 * pad, 60};
    if (iconButton(c, makeId("day-prev"), {hdr.x, hdr.y + 2, 32, 32}, Icon::ChevLeft, snow2, false, 18)) a.nav.date = d.addDays(-1);
    if (iconButton(c, makeId("day-next"), {hdr.x + 34, hdr.y + 2, 32, 32}, Icon::ChevRight, snow2, false, 18)) a.nav.date = d.addDays(1);
    std::wstring rel = dateRelative(d, a.today);
    std::wstring title = dateLong(d) + L", " + weekdayLong(d.weekday());
    g.text(title, {hdr.x + 80, hdr.y, hdr.w - 400, 36}, Font::Title, snow1);
    std::wstring sub = (rel != dateShort(d)) ? rel : L"";
    auto hol = holidaysInRange(d, d, a.holidayList());
    for (auto& h : hol) {
        if (!sub.empty()) sub += L" · ";
        sub += (lang() == Lang::Ru ? h.nameRu : h.nameEn) + L" (" + fromUtf8(h.country) + L")";
    }
    if (!sub.empty()) g.text(sub, {hdr.x + 80, hdr.y + 36, hdr.w - 400, 20}, Font::Small, hol.empty() ? look.accent : red);
    float bx = hdr.r();
    float nw = buttonWidth(c, tr(S::NoteNew), Icon::Note);
    if (button(c, makeId("day-note"), {bx - nw, hdr.y, nw, 36}, tr(S::NoteNew), Btn::Secondary, Icon::Note)) a.newNote(0, 0, d);
    bx -= nw + 8;
    float tw = buttonWidth(c, tr(S::AddTask), Icon::Plus);
    if (button(c, makeId("day-task"), {bx - tw, hdr.y, tw, 36}, tr(S::AddTask), Btn::Primary, Icon::Plus)) a.quickAdd(d, 0);
    bx -= tw + 8;
    if (d != a.today && button(c, makeId("day-today"), {bx - 100, hdr.y, 100, 36}, tr(S::Today), Btn::Ghost)) a.nav.date = a.today;
    // data
    static int rev = -1;
    static Date loaded;
    static std::vector<Task> tasks, overdueTasks;
    static std::vector<Note> notes;
    static std::vector<Activity> acts;
    if (rev != a.st.rev() || loaded != d) {
        rev = a.st.rev();
        loaded = d;
        TaskQuery q;
        q.from = d;
        q.to = d;
        q.personalNoProject = a.prefs.noProjectPersonal != 0;
        tasks = a.st.queryTasks(q);
        auto rep = a.st.virtualRepeats(d, d, q);
        tasks.insert(tasks.end(), rep.begin(), rep.end());
        std::stable_sort(tasks.begin(), tasks.end(), [](const Task& x, const Task& y) {
            if (x.closed() != y.closed()) return !x.closed();
            if (x.dueTime != y.dueTime) return x.dueTime.empty() ? false : (y.dueTime.empty() ? true : x.dueTime < y.dueTime);
            return x.importance > y.importance;
        });
        overdueTasks.clear();
        if (d == a.today) {
            TaskQuery o;
            o.overdue = true;
            o.today = a.today;
            o.withDate = true;
            overdueTasks = a.st.queryTasks(o);
        }
        NoteQuery nq;
        nq.from = d;
        nq.to = d;
        notes = a.st.queryNotes(nq);
        ActivityQuery aq;
        aq.from = d;
        aq.to = d;
        aq.limit = 200;
        acts = a.st.activities(aq);
    }
    Rect body{r.x + pad, hdr.b() + 10, r.w - 2 * pad, r.b() - hdr.b() - 20};
    float colGap = 24;
    float lwid = std::max(320.0f, std::min(520.0f, body.w * 0.42f));
    if (body.w < 760) lwid = body.w;
    Rect lc{body.x, body.y, lwid, body.h};
    Rect rc{body.x + lwid + colGap, body.y, body.w - lwid - colGap, body.h};
    // left column: tasks, overdue, what happened
    float contentH = 40 + tasks.size() * 52.0f + (overdueTasks.empty() ? 0 : 40 + overdueTasks.size() * 52.0f) + 60;
    for (auto& x : acts) contentH += 28 + g.wrappedHeight(activityLine(a, x), Font::Small, lc.w - 110);
    float off = c.scrollBegin(makeId("day-left"), lc, contentH);
    float y = lc.y - off;
    sectionLabel(c, {lc.x, y + 4, lc.w, 20}, std::wstring(tr(S::NavTasks)) + L" · " + std::to_wstring(tasks.size()));
    y += 30;
    if (tasks.empty()) { g.text(tr(S::NoTasksDay), {lc.x, y, lc.w, 24}, Font::Small, snow3); y += 30; }
    for (auto& t : tasks) {
        drawTaskRow(a, {lc.x, y, lc.w, 48}, t, makeId(t.id, makeId("daypage-t")), multiDay(t), true);
        y += 52;
    }
    if (!overdueTasks.empty()) {
        y += 10;
        sectionLabel(c, {lc.x, y + 4, lc.w, 20}, std::wstring(tr(S::GroupOverdue)) + L" · " + std::to_wstring(overdueTasks.size()));
        y += 30;
        for (auto& t : overdueTasks) {
            drawTaskRow(a, {lc.x, y, lc.w, 48}, t, makeId(t.id, makeId("daypage-o")), true, true);
            y += 52;
        }
    }
    if (!acts.empty()) {
        y += 14;
        sectionLabel(c, {lc.x, y + 4, lc.w, 20}, tr(S::History));
        y += 30;
        std::vector<Activity> asc(acts.rbegin(), acts.rend());
        drawHistory(a, lc, asc, y, false);
    }
    c.scrollEnd();
    if (c.dropReleased(DragTask) && c.mouseOver(lc)) {
        Task t;
        if (a.st.getTask(c.drag.payload, t)) {
            int len = multiDay(t) ? t.due.days() - t.start.days() : 0;
            a.st.reschedule(t.id, len ? d.addDays(-len) : Date{}, d);
        }
    }
    // right column: notes of the day (grid)
    if (rc.w > 200) {
        sectionLabel(c, {rc.x, rc.y + 4, rc.w, 20}, std::wstring(tr(S::Notes)) + L" · " + std::to_wstring(notes.size()));
        Rect grid{rc.x - 4, rc.y + 30, rc.w + 8, rc.h - 30};
        if (notes.empty()) {
            Rect er{grid.x + 4, grid.y + 4, grid.w - 8, 120};
            g.dashedRound(er, radiusM, hairlineStrong);
            g.text(tr(S::DayNotesEmpty), {er.x, er.y + 30, er.w, 24}, Font::Small, snow3, Align::Center);
            if (button(c, makeId("day-note2"), {er.cx() - 80, er.y + 62, 160, 34}, tr(S::NoteNew), Btn::Subtle, Icon::Plus)) a.newNote(0, 0, d);
        } else {
            static NoteGridState gs;
            drawNoteGrid(a, grid, notes, gs, makeId("day-notes"), true);
        }
    }
}

}  // namespace zn
