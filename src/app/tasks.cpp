// Tasks page: one table for all tasks with grouping, sorting and bulk actions (ADR-0006, ADR-0012).
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "app/app.h"

namespace zn {

using namespace ui;
using namespace ui::theme;

namespace {

struct TasksState {
    Filter filter;
    int rev = -1;
    std::string key;
    std::vector<Task> tasks;
    int group = 1;          // 0 none, 1 project, 2 status, 3 person, 4 due
    int sortCol = 3;        // column index
    bool sortDesc = false;
    bool showClosed = false;
    std::set<i64> selected;
    std::set<std::wstring> collapsed;
    bool loadedPrefs = false;
};
TasksState T_;

enum Col { CStatus = 0, CTitle, CProject, CDue, CResp, CImp, CEffort, CCheck, CUpdated, CCount };

void load(App& a) {
    std::string key = T_.filter.toJson() + "|" + std::to_string(T_.showClosed) + a.today.iso();
    if (T_.rev == a.st.rev() && T_.key == key) return;
    T_.rev = a.st.rev();
    T_.key = key;
    TaskQuery q;
    q.filter = &T_.filter;
    std::vector<i64> cp;
    for (i64 cid : T_.filter.connections) if (auto cn = a.st.connection(cid)) cp.insert(cp.end(), cn->projects.begin(), cn->projects.end());
    q.connProjects = cp;
    q.personalNoProject = a.prefs.noProjectPersonal != 0;
    q.openOnly = !T_.showClosed;
    T_.tasks = a.st.queryTasks(q);
    // drop selections that disappeared
    std::set<i64> keep;
    for (auto& t : T_.tasks) if (T_.selected.count(t.id)) keep.insert(t.id);
    T_.selected.swap(keep);
}

int cmpDate(Date x, Date y) {
    if (x == y) return 0;
    if (!x.set()) return 1;
    if (!y.set()) return -1;
    return x < y ? -1 : 1;
}

void sortTasks(App& a) {
    auto& v = T_.tasks;
    int col = T_.sortCol;
    bool desc = T_.sortDesc;
    std::stable_sort(v.begin(), v.end(), [&](const Task& x, const Task& y) {
        int r = 0;
        switch (col) {
            case CStatus: r = (int)x.cat - (int)y.cat; break;
            case CTitle: r = lower(x.title).compare(lower(y.title)); break;
            case CProject: r = lower(projectLabel(a, x.projectId)).compare(lower(projectLabel(a, y.projectId))); break;
            case CDue: r = cmpDate(x.due, y.due); break;
            case CResp: r = lower(a.st.personName(x.responsibleId)).compare(lower(a.st.personName(y.responsibleId))); break;
            case CImp: r = y.importance - x.importance; break;
            case CEffort: r = y.effort - x.effort; break;
            case CCheck: r = (x.checkTotal ? x.checkDone * 100 / x.checkTotal : -1) - (y.checkTotal ? y.checkDone * 100 / y.checkTotal : -1); break;
            case CUpdated: r = y.updatedAt.compare(x.updatedAt); break;
        }
        if (r == 0) r = cmpDate(x.due, y.due);
        return desc ? r > 0 : r < 0;
    });
}

std::pair<std::wstring, Color> groupOf(App& a, const Task& t) {
    switch (T_.group) {
        case 1: return {projectLabel(a, t.projectId), a.projectColor(t.projectId)};
        case 2: return {a.st.statusName(t.statusId), a.statusColor(t.statusId)};
        case 3: return {t.responsibleId ? a.st.personName(t.responsibleId) : std::wstring(tr(S::NoResponsible)), a.personColor(t.responsibleId)};
        case 4: {
            if (!t.due.set()) return {tr(S::GroupNoDate), snow3};
            if (t.overdue(a.today)) return {tr(S::GroupOverdue), overdue};
            Date we = weekStart(a.today, a.prefs.fdow).addDays(6);
            if (t.due <= we) return {tr(S::GroupThisWeek), look.accent};
            if (t.due <= we.addDays(7)) return {tr(S::GroupNextWeek), snow2};
            return {tr(S::GroupLater), snow3};
        }
    }
    return {L"", snow3};
}

}  // namespace

void drawTasksPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    if (!T_.loadedPrefs) {
        T_.loadedPrefs = true;
        T_.group = a.st.settingInt("tasks.group", 1);
        T_.showClosed = a.st.settingInt("tasks.show_closed", 0) != 0;
        T_.filter = Filter::fromJson(a.st.setting("tasks.filter", "{}"));
    }
    const float pad = 28;
    Rect hdr{r.x + pad, r.y + 18, r.w - 2 * pad, 36};
    load(a);
    sortTasks(a);
    pageHeader(a, hdr, tr(S::NavTasks));
    g.text(std::to_wstring(T_.tasks.size()), {hdr.x + g.measure(tr(S::NavTasks), Font::Title) + 12, hdr.y + 6, 80, 24}, Font::Subtitle, snow3);
    float bw = buttonWidth(c, tr(S::AddTask), Icon::Plus);
    if (button(c, makeId("tk-add"), {hdr.r() - bw, hdr.y, bw, 36}, tr(S::AddTask), Btn::Primary, Icon::Plus)) a.newTask({});
    // grouping and closed toggle
    float gx = hdr.r() - bw - 12;
    {
        std::vector<DropItem> items{{tr(S::NoGrouping)}, {tr(S::ByProject)}, {tr(S::ByStatus)}, {tr(S::ByPerson)}, {tr(S::ByDue)}};
        Rect dr{gx - 190, hdr.y, 190, 36};
        int sel = T_.group;
        if (dropdown(c, makeId("tk-group"), dr, items, sel)) { T_.group = sel; a.st.setSettingInt("tasks.group", sel); }
        gx = dr.x - 12;
        bool sc = T_.showClosed;
        float cw = g.measure(tr(S::ShowClosed), Font::Body) + 30;
        if (checkbox(c, makeId("tk-closed"), {gx - cw, hdr.y, cw, 36}, sc, tr(S::ShowClosed), look.accent)) {
            T_.showClosed = sc;
            a.st.setSettingInt("tasks.show_closed", sc);
            T_.rev = -1;
        }
    }
    Rect fb{r.x + pad, hdr.b() + 12, r.w - 2 * pad, 40};
    std::string before = T_.filter.toJson();
    drawFilterBar(a, fb, T_.filter, true, 1);
    if (T_.filter.toJson() != before) { T_.rev = -1; a.st.setSetting("tasks.filter", T_.filter.toJson()); }
    // bulk actions bar
    float top = fb.b() + 10;
    if (!T_.selected.empty()) {
        Rect bb{r.x + pad, top, r.w - 2 * pad, 40};
        g.fillRound(bb, 10, mix(night2, look.accent, 0.1f));
        g.strokeRound(bb, 10, look.accent.withAlpha(0.3f));
        g.text(std::wstring(tr(S::Selected)) + L": " + std::to_wstring(T_.selected.size()), {bb.x + 14, bb.y, 160, bb.h}, Font::BodyStrong, snow1);
        float x = bb.x + 170;
        auto bulkBtn = [&](const char* id, const std::wstring& label, Icon ic) -> Rect {
            float w = buttonWidth(c, label, ic) - 6;
            Rect rr{x, bb.y + 4, w, 32};
            x += w + 6;
            if (button(c, makeId(id), rr, label, Btn::Ghost, ic)) return rr;
            return {};
        };
        Rect sr = bulkBtn("tk-b-status", tr(S::SetStatus), Icon::Target);
        if (sr.w > 0) c.openList(makeId("tk-b-status-l"), sr, a.statusItems(), -1, 220);
        Rect dr = bulkBtn("tk-b-date", tr(S::Reschedule), Icon::Calendar);
        if (dr.w > 0) c.openCalendar(makeId("tk-b-date-c"), dr, a.today, a.prefs.fdow);
        Rect pr = bulkBtn("tk-b-resp", tr(S::RoleResponsible), Icon::User);
        if (pr.w > 0) c.openList(makeId("tk-b-resp-l"), pr, a.personItems(true), -1, 240);
        Rect jr = bulkBtn("tk-b-proj", tr(S::MoveToProject), Icon::Folder);
        if (jr.w > 0) c.openList(makeId("tk-b-proj-l"), jr, a.projectItems(true), -1, 260);
        Rect tr2 = bulkBtn("tk-b-tag", tr(S::AddTag), Icon::Tag);
        static std::vector<i64> tagIds;
        if (tr2.w > 0) { std::vector<i64> none; c.openList(makeId("tk-b-tag-l"), tr2, tagsDrop(a, none, tagIds), -1, 240); }
        if (bulkBtn("tk-b-del", tr(S::ToTrash), Icon::Trash).w > 0) {
            for (i64 id : T_.selected) a.st.deleteTask(id);
            a.showToast(tr(S::MovedToTrash), true);
            T_.selected.clear();
        }
        if (iconButton(c, makeId("tk-b-clear"), {bb.r() - 36, bb.y + 4, 32, 32}, Icon::Close, snow2, false, 15)) T_.selected.clear();
        int pick = -1;
        if (c.takeListResult(makeId("tk-b-status-l"), pick)) {
            int k = 0;
            for (auto& s : a.st.statuses) {
                if (s.archived) continue;
                if (k++ == pick) for (i64 id : T_.selected) a.st.setStatus(id, s.id);
            }
        }
        Date d;
        if (c.takeDateResult(makeId("tk-b-date-c"), d)) {
            for (i64 id : T_.selected) {
                Task t;
                if (!a.st.getTask(id, t)) continue;
                int len = t.start.set() && t.due.set() ? t.due.days() - t.start.days() : 0;
                a.st.reschedule(id, len ? d.addDays(-len) : Date{}, d);
            }
        }
        if (c.takeListResult(makeId("tk-b-resp-l"), pick)) {
            i64 pid = 0;
            int k = 1;
            for (auto& p : a.st.people) if (!p.archived) { if (k == pick) pid = p.id; ++k; }
            for (i64 id : T_.selected) {
                auto people = a.st.taskPeople(id);
                people.erase(std::remove_if(people.begin(), people.end(), [&](const TaskPerson& p) { return p.role == Role::Responsible || p.personId == pid; }), people.end());
                if (pid) people.insert(people.begin(), {pid, Role::Responsible, L""});
                a.st.setPeople(id, people);
            }
        }
        if (c.takeListResult(makeId("tk-b-proj-l"), pick)) {
            i64 pid = 0;
            int k = 1;
            for (auto& p : a.st.projects) if (!p.deleted && p.status != ProjectStatus::Archived) { if (k == pick) pid = p.id; ++k; }
            for (i64 id : T_.selected) {
                Task t;
                if (!a.st.getTask(id, t) || t.projectId == pid) continue;
                Task after = t;
                after.projectId = pid;
                after.planItemId = 0;
                a.st.saveTask(t, after);
            }
        }
        if (c.takeListResult(makeId("tk-b-tag-l"), pick) && pick >= 0 && pick < (int)tagIds.size()) {
            for (i64 id : T_.selected) {
                Task t;
                if (!a.st.getTask(id, t)) continue;
                if (std::find(t.tags.begin(), t.tags.end(), tagIds[pick]) != t.tags.end()) continue;
                auto tags = t.tags;
                tags.push_back(tagIds[pick]);
                a.st.setTaskTags(id, tags);
            }
        }
        top = bb.b() + 8;
    }
    // table
    Rect table{r.x + pad - 8, top, r.w - 2 * pad + 16, r.b() - top - 8};
    if (T_.tasks.empty()) {
        drawEmpty(a, table, Icon::Checklist, tr(S::EmptyTasksTitle), T_.filter.empty() ? L"" : std::wstring(tr(S::FReset)));
        return;
    }
    // columns: widths adapt to the window
    float W = table.w - 36;
    struct ColDef { S label; float w; bool show; Align al; };
    ColDef cols[CCount] = {
        {S::ColStatus, 120, W > 900, Align::Left},  {S::ColTask, 0, true, Align::Left},       {S::ColProject, 150, W > 700, Align::Left},
        {S::ColDue, 110, true, Align::Left},        {S::ColResp, 140, W > 800, Align::Left},  {S::ColImportance, 100, W > 1000, Align::Left},
        {S::ColEffort, 70, W > 1100, Align::Left},  {S::ColChecklist, 70, W > 960, Align::Left}, {S::ColUpdated, 90, W > 1250, Align::Right},
    };
    float fixed = 0;
    for (auto& cd : cols) if (cd.show && cd.w > 0) fixed += cd.w;
    cols[CTitle].w = std::max(200.0f, W - fixed);
    float hy = table.y;
    // header with select-all
    {
        bool all = T_.selected.size() == T_.tasks.size();
        bool v = all;
        if (checkbox(c, makeId("tk-all"), {table.x + 10, hy, 20, 32}, v)) {
            if (all) T_.selected.clear();
            else for (auto& t : T_.tasks) T_.selected.insert(t.id);
        }
        float x = table.x + 36;
        for (int k = 0; k < CCount; ++k) {
            if (!cols[k].show) continue;
            Rect hr{x, hy, cols[k].w, 32};
            bool over = c.mouseOver(hr);
            std::wstring label = tr(cols[k].label);
            Color col = T_.sortCol == k ? snow1 : (over ? snow2 : snow3);
            sectionLabel(c, {hr.x + 6, hr.y, hr.w - 24, hr.h}, label);
            if (T_.sortCol == k) {
                float lw = std::min(hr.w - 24, g.measure(label, Font::Label) * 1.15f + 4);
                g.icon(T_.sortDesc ? Icon::ChevDown : Icon::ChevUp, {hr.x + 8 + lw, hr.cy() - 6, 12, 12}, col);
            }
            if (over) c.cursor = Cursor::Hand;
            if (c.clicked(makeId((int64_t)k, makeId("tk-hdr")), hr, over)) {
                if (T_.sortCol == k) T_.sortDesc = !T_.sortDesc;
                else { T_.sortCol = k; T_.sortDesc = false; }
            }
            x += cols[k].w;
        }
        g.fill({table.x, hy + 32, table.w, 1}, hairline);
    }
    // rows, grouped
    struct Item { int kind; size_t idx; std::wstring group; Color color; int count; };
    std::vector<Item> items;
    if (T_.group == 0) {
        for (size_t i = 0; i < T_.tasks.size(); ++i) items.push_back({1, i, L"", {}, 0});
    } else {
        std::vector<std::pair<std::wstring, Color>> order;
        std::map<std::wstring, std::vector<size_t>> groups;
        for (size_t i = 0; i < T_.tasks.size(); ++i) {
            auto gk = groupOf(a, T_.tasks[i]);
            if (!groups.count(gk.first)) order.push_back(gk);
            groups[gk.first].push_back(i);
        }
        if (T_.group != 4) std::stable_sort(order.begin(), order.end(), [](auto& x, auto& y) { return lower(x.first) < lower(y.first); });
        if (T_.group == 2) {
            std::map<std::wstring, double> rank;
            for (auto& s : a.st.statuses) rank[s.name] = s.sort;
            std::stable_sort(order.begin(), order.end(), [&](auto& x, auto& y) { return rank[x.first] < rank[y.first]; });
        }
        if (T_.group == 4) {
            std::wstring seq[] = {tr(S::GroupOverdue), tr(S::GroupThisWeek), tr(S::GroupNextWeek), tr(S::GroupLater), tr(S::GroupNoDate)};
            std::stable_sort(order.begin(), order.end(), [&](auto& x, auto& y) {
                int ix = 9, iy = 9;
                for (int k = 0; k < 5; ++k) { if (seq[k] == x.first) ix = k; if (seq[k] == y.first) iy = k; }
                return ix < iy;
            });
        }
        for (auto& gk : order) {
            items.push_back({0, 0, gk.first, gk.second, (int)groups[gk.first].size()});
            if (T_.collapsed.count(gk.first)) continue;
            for (size_t i : groups[gk.first]) items.push_back({1, i, gk.first, {}, 0});
        }
    }
    const float rowH = look.rowH() + 6, groupH = 38;
    float contentH = 8;
    for (auto& it : items) contentH += it.kind ? rowH : groupH;
    Rect body{table.x, hy + 34, table.w, table.b() - hy - 34};
    float off = c.scrollBegin(makeId("tk-scroll"), body, contentH);
    float y = body.y + 4 - off;
    for (auto& it : items) {
        float h = it.kind ? rowH : groupH;
        if (y + h < body.y - 4 || y > body.b() + 4) { y += h; continue; }
        if (it.kind == 0) {
            Rect gr{table.x, y + 4, table.w, groupH - 6};
            bool col = T_.collapsed.count(it.group) > 0;
            Id gid = makeId(it.group, makeId("tk-grp"));
            if (hoverArea(c, gid, gr, 8, night2)) {
                if (col) T_.collapsed.erase(it.group);
                else T_.collapsed.insert(it.group);
            }
            g.icon(col ? Icon::ChevRight : Icon::ChevDown, {gr.x + 10, gr.cy() - 7, 14, 14}, snow3);
            g.circle(gr.x + 34, gr.cy(), 4.5f, it.color);
            g.text(it.group, {gr.x + 46, gr.y, gr.w - 120, gr.h}, Font::BodyStrong, snow1);
            g.text(std::to_wstring(it.count), {gr.x + 52 + g.measure(it.group, Font::BodyStrong), gr.y, 60, gr.h}, Font::Caption, snow3);
            y += h;
            continue;
        }
        const Task& t = T_.tasks[it.idx];
        Rect row{table.x, y, table.w, rowH - 2};
        Id rid = makeId(t.id, makeId("tk-row"));
        bool over = c.mouseOver(row);
        bool sel = T_.selected.count(t.id) > 0;
        float hv = c.anim(makeId(rid, 1), over || a.briefTask == t.id ? 1.0f : 0.0f, 22);
        if (sel) g.fillRound(row, 8, mix(night2, look.accent, 0.12f));
        else if (hv > 0.01f) g.fillRound(row, 8, night2.withAlpha(hv));
        bool v = sel;
        if (checkbox(c, makeId(rid, 2), {row.x + 10, row.y, 20, row.h}, v)) {
            if (sel) T_.selected.erase(t.id);
            else T_.selected.insert(t.id);
        }
        float x = row.x + 36;
        Font f = Font::Small;
        for (int k = 0; k < CCount; ++k) {
            if (!cols[k].show) continue;
            Rect cell{x + 6, row.y, cols[k].w - 12, row.h};
            switch (k) {
                case CStatus: {
                    Rect gr{cell.x, cell.y, 18, cell.h};
                    statusGlyph(c, gr.cx(), gr.cy(), 6, (int)t.cat, a.statusColor(t.statusId));
                    if (c.mouseOver(gr)) { c.cursor = Cursor::Hand; if (c.clicked(makeId(rid, 3), gr, true)) toggleTaskDone(a, t); }
                    g.text(a.st.statusName(t.statusId), {cell.x + 22, cell.y, cell.w - 22, cell.h}, Font::Caption, snow2);
                    break;
                }
                case CTitle: {
                    float tx = cell.x;
                    if (!cols[CStatus].show) {
                        statusGlyph(c, tx + 7, cell.cy(), 6, (int)t.cat, a.statusColor(t.statusId));
                        tx += 20;
                    }
                    if (t.milestone) { g.icon(Icon::Diamond, {tx, cell.cy() - 6, 12, 12}, a.projectColor(t.projectId), 1.8f); tx += 16; }
                    g.text(t.title, {tx, cell.y, cell.r() - tx, cell.h}, Font::Body, t.closed() ? snow3 : snow1);
                    break;
                }
                case CProject:
                    drawProjectDot(a, cell.x + 4, cell.cy(), t.projectId, 3.5f);
                    g.text(projectLabel(a, t.projectId), {cell.x + 14, cell.y, cell.w - 14, cell.h}, f, t.projectId ? snow2 : snow3);
                    break;
                case CDue:
                    if (t.due.set()) g.text(a.dueText(t), cell, f, t.overdue(a.today) ? overdue : snow2);
                    else g.text(L"—", cell, f, snow3);
                    break;
                case CResp:
                    if (t.responsibleId) {
                        avatar(c, cell.x + 10, cell.cy(), 10, a.personInitials(t.responsibleId), a.personColor(t.responsibleId));
                        g.text(a.st.personName(t.responsibleId), {cell.x + 26, cell.y, cell.w - 26, cell.h}, f, snow2);
                    }
                    break;
                case CImp:
                    if (t.importance != 2) {
                        importanceFlag(c, cell.x + 5, cell.cy(), 10, a.importanceColor(t.importance));
                        g.text(a.importanceName(t.importance), {cell.x + 16, cell.y, cell.w - 16, cell.h}, Font::Caption, snow2);
                    }
                    break;
                case CEffort:
                    if (t.effort) effortBars(c, cell.x, cell.cy(), t.effort, snow2);
                    break;
                case CCheck:
                    if (t.checkTotal) g.text(std::to_wstring(t.checkDone) + L"/" + std::to_wstring(t.checkTotal), cell, Font::Num, t.checkDone == t.checkTotal ? green : snow2);
                    break;
                case CUpdated:
                    g.text(dateShort(localDateOfUtc(t.updatedAt)), cell, Font::Caption, snow3, Align::Right);
                    break;
            }
            x += cols[k].w;
        }
        // interactions (the checkbox and glyph took theirs already)
        if (over) {
            a.hoverNext = t.id;
            c.cursor = Cursor::Hand;
            if (c.in.pressed && c.in.dbl) { c.consumeMouse(); a.openTask(t.id); }
            else if (c.rightClicked(row)) { c.in.rpressed = false; a.taskMenu(t.id, c.in.mx, c.in.my); }
            else if (c.clicked(rid, row, true)) {
                if (c.in.ctrl) { if (sel) T_.selected.erase(t.id); else T_.selected.insert(t.id); }
                else a.openBrief(t.id, {row.x + 240, row.y, 200, row.h});
            }
        }
        y += h;
    }
    c.scrollEnd();
    if (!c.focus && !a.dialog && c.in.ctrl && c.consumeKey('A')) for (auto& t : T_.tasks) T_.selected.insert(t.id);
    if (!c.focus && !a.dialog && !T_.selected.empty() && c.consumeKey(VK_DELETE)) {
        for (i64 id : T_.selected) a.st.deleteTask(id);
        a.showToast(tr(S::MovedToTrash), true);
        T_.selected.clear();
    }
}

}  // namespace zn
