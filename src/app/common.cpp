// Shared components: filter bar, task rows and chips, brief card, note grid, journal lines (ADR-0006, 0009, 0012).
#include <algorithm>
#include <cmath>

#include "app/app.h"
#include "core/journal.h"
#include "core/layout.h"
#include "core/markdown.h"

namespace zn {

using namespace ui;
using namespace ui::theme;

// ---------------------------------------------------------------- small helpers

std::wstring catName(StatusCat c) {
    static const S n[] = {S::CatTodo, S::CatActive, S::CatWaiting, S::CatReview, S::CatDone, S::CatCancelled};
    return tr(n[(int)c]);
}
std::wstring planStatusName(PlanStatus s) {
    static const S n[] = {S::PlIdea, S::PlPlanned, S::PlInWork, S::PlDone, S::PlDropped};
    return tr(n[(int)s]);
}
Color planStatusColor(PlanStatus s) {
    switch (s) {
        case PlanStatus::Idea: return purple;
        case PlanStatus::Planned: return blue;
        case PlanStatus::InWork: return frost;
        case PlanStatus::Done: return green;
        default: return snow3;
    }
}
std::wstring horizonName(Horizon h) {
    static const S n[] = {S::HorNone, S::HorMonth, S::HorQuarter, S::HorYear, S::HorSomeday};
    return tr(n[(int)h]);
}
std::wstring projectStatusName(ProjectStatus s) {
    static const S n[] = {S::PStatusActive, S::PStatusPaused, S::PStatusCompleted, S::PStatusArchived};
    return tr(n[(int)s]);
}
Icon projectIcon(App& a, i64 projectId) {
    const Project* p = a.st.project(projectId);
    return p ? p->icon : Icon::Inbox;
}
std::wstring statusLabel(App& a, const Task& t) { return a.st.statusName(t.statusId); }

void drawEmpty(App& a, const Rect& r, Icon icon, const std::wstring& title, const std::wstring& hint) {
    float cy = r.cy() - 60;
    iconBadge(a.ctx, {r.cx() - 28, cy, 56, 56}, icon, snow3, 0.44f);
    a.gfx.text(title, {r.x + 16, cy + 68, r.w - 32, 26}, Font::Subtitle, snow1, Align::Center);
    if (!hint.empty()) {
        float w = std::min(420.0f, r.w - 32);
        a.gfx.textWrapped(hint, {r.cx() - w / 2, cy + 98, w, 60}, Font::Small, snow3, Align::Center);
    }
}

void pageHeader(App& a, const Rect& r, const std::wstring& title, const std::wstring& subtitle) {
    a.gfx.text(title, {r.x, r.y, r.w, 30}, Font::Title, snow1);
    if (!subtitle.empty()) a.gfx.text(subtitle, {r.x, r.y + 32, r.w, 20}, Font::Small, snow3);
}

float pillWidth(App& a, const std::wstring& text, Icon icon, int count) {
    float w = a.gfx.measure(text, Font::Caption) + 24 + (icon != Icon::None ? 20 : 0);
    if (count > 0) w += a.gfx.measure(std::to_wstring(count), Font::Tiny) + 14;
    return w;
}

bool pill(App& a, Id id, const Rect& r, const std::wstring& text, Icon icon, bool active, int count) {
    auto& c = a.ctx;
    bool over = c.mouseOver(r);
    if (over) c.cursor = Cursor::Hand;
    float h = c.anim(makeId(id, 1), over ? 1.0f : 0.0f, 22);
    Color bg = active ? mix(night3, look.accent, 0.18f) : mix(night2, night3, h);
    a.gfx.fillRound(r, r.h / 2, bg);
    a.gfx.strokeRound(r, r.h / 2, active ? look.accent.withAlpha(0.4f) : hairline);
    float x = r.x + 12;
    if (icon != Icon::None) { a.gfx.icon(icon, {x, r.cy() - 7, 14, 14}, active ? look.accent : snow2); x += 20; }
    float tw = a.gfx.measure(text, Font::Caption);
    a.gfx.text(text, {x, r.y, tw + 2, r.h}, Font::Caption, active ? snow1 : snow2);
    x += tw + 6;
    if (count > 0) {
        std::wstring n = std::to_wstring(count);
        float nw = a.gfx.measure(n, Font::Tiny) + 10;
        Rect b{x, r.cy() - 8, nw, 16};
        a.gfx.fillRound(b, 8, look.accent);
        a.gfx.text(n, b, Font::Tiny, night0, Align::Center);
    }
    return c.clicked(id, r, over);
}

bool takeMulti(App& a, Id id, const std::vector<i64>& ids, std::vector<i64>& sel) {
    int idx = -1;
    if (!a.ctx.takeMultiToggle(id, idx) || idx < 0 || idx >= (int)ids.size()) return false;
    i64 v = ids[idx];
    auto it = std::find(sel.begin(), sel.end(), v);
    if (it != sel.end()) sel.erase(it);
    else sel.push_back(v);
    return true;
}

bool takeMultiInt(App& a, Id id, const std::vector<int>& ids, std::vector<int>& sel) {
    int idx = -1;
    if (!a.ctx.takeMultiToggle(id, idx) || idx < 0 || idx >= (int)ids.size()) return false;
    int v = ids[idx];
    auto it = std::find(sel.begin(), sel.end(), v);
    if (it != sel.end()) sel.erase(it);
    else sel.push_back(v);
    return true;
}

static bool has(const std::vector<i64>& v, i64 x) { return std::find(v.begin(), v.end(), x) != v.end(); }

std::vector<DropItem> peopleDrop(App& a, const std::vector<i64>& checked, std::vector<i64>& ids, bool withArchived) {
    std::vector<DropItem> v;
    ids.clear();
    for (auto& p : a.st.people) {
        if (p.archived && !withArchived && !has(checked, p.id)) continue;
        DropItem d{p.name, Icon::None, palette(p.color), p.isMe ? std::wstring(tr(S::Me)) : p.title};
        d.initials = p.initials;
        d.checked = has(checked, p.id);
        v.push_back(d);
        ids.push_back(p.id);
    }
    return v;
}

std::vector<DropItem> projectsDrop(App& a, const std::vector<i64>& checked, std::vector<i64>& ids, bool withNone) {
    std::vector<DropItem> v;
    ids.clear();
    if (withNone) {
        DropItem d{tr(S::NoProject), Icon::Inbox, snow3};
        d.checked = has(checked, 0);
        v.push_back(d);
        ids.push_back(0);
    }
    for (auto& p : a.st.projects) {
        if (p.deleted || (p.status == ProjectStatus::Archived && !has(checked, p.id))) continue;
        DropItem d{p.name, p.icon, palette(p.color), p.personal ? std::wstring(tr(S::PersonalShort)) : p.key};
        d.checked = has(checked, p.id);
        v.push_back(d);
        ids.push_back(p.id);
    }
    return v;
}

std::vector<DropItem> tagsDrop(App& a, const std::vector<i64>& checked, std::vector<i64>& ids) {
    std::vector<DropItem> v;
    ids.clear();
    for (auto& t : a.st.tags) {
        if (t.archived && !has(checked, t.id)) continue;
        DropItem d{t.name, t.importance >= 3 ? Icon::Flag : Icon::Tag, palette(t.color),
                   t.importance ? a.importanceName(t.importance) : std::wstring()};
        d.checked = has(checked, t.id);
        v.push_back(d);
        ids.push_back(t.id);
    }
    return v;
}

void drawProjectDot(App& a, float cx, float cy, i64 projectId, float r) {
    if (!projectId) { a.gfx.ring(cx, cy, r - 0.5f, snow3, 1.2f); return; }
    a.gfx.circle(cx, cy, r, a.projectColor(projectId));
}

std::wstring projectLabel(App& a, i64 projectId) {
    if (!projectId) return tr(S::NoProject);
    return a.st.projectName(projectId);
}

void drawPersonChipLine(App& a, float x, float cy, i64 personId, const std::wstring& extra) {
    const Person* p = a.st.person(personId);
    if (!p) return;
    avatar(a.ctx, x + 10, cy, 10, p->initials, palette(p->color));
    std::wstring t = p->name;
    if (!extra.empty()) t += L" · " + extra;
    a.gfx.text(t, {x + 26, cy - 10, 260, 20}, Font::Small, snow1);
}

void toggleTaskDone(App& a, const Task& t) {
    if (t.id <= 0) return;
    if (t.closed()) a.st.setStatus(t.id, a.st.defaultStatusId());
    else a.setTaskStatus(t.id, a.st.firstStatus(StatusCat::Done));
}

// ---------------------------------------------------------------- filter bar (ADR-0012)

float drawFilterBar(App& a, const Rect& r, Filter& f, bool withViews, int viewScope) {
    auto& c = a.ctx;
    float x = r.x, cy = r.cy(), ph = 30;
    bool changed = false;
    static std::vector<i64> idsP, idsC, idsPe, idsS, idsT;
    if (withViews) {
        auto views = a.st.views(viewScope);
        std::wstring label = tr(S::AllTasksView);
        for (auto& v : views) if (v.id == a.activeView) label = v.name;
        float w = std::min(200.0f, pillWidth(a, label, Icon::Columns) + 14);
        Rect vr{x, cy - ph / 2, w, ph};
        if (pill(a, makeId("fb-views"), vr, label, Icon::Columns, a.activeView != 0)) {
            std::vector<MenuItem> items;
            MenuItem all{tr(S::AllTasksView), 1, Icon::Grid};
            all.checked = a.activeView == 0;
            items.push_back(all);
            int i = 0;
            for (auto& v : views) {
                MenuItem m{v.name, 100 + i, Icon::Columns};
                m.checked = v.id == a.activeView;
                if (i < 9) m.hint = L"Ctrl+" + std::to_wstring(i + 1);
                items.push_back(m);
                ++i;
            }
            items.push_back(MenuItem::sep());
            items.push_back({tr(S::SaveView), 2, Icon::Plus});
            if (a.activeView) items.push_back({tr(S::DeleteView), 3, Icon::Trash, red});
            c.openMenu(makeId("fb-views-menu"), vr.x, vr.b() + 4, std::move(items));
        }
        int cmd = 0;
        if (c.takeMenuResult(makeId("fb-views-menu"), cmd)) {
            if (cmd == 1) { a.activeView = 0; f = Filter{}; changed = true; }
            else if (cmd == 2) {
                Filter copy = f;
                a.showDialog(makeTextDialog(tr(S::SaveView), tr(S::ViewNamePh), L"", [copy, viewScope](App& app, const std::wstring& name) {
                    SavedView v;
                    v.name = name;
                    v.scope = viewScope;
                    v.payload = copy.toJson();
                    app.activeView = app.st.saveView(v);
                }));
            } else if (cmd == 3) { a.st.deleteView(a.activeView); a.activeView = 0; }
            else if (cmd >= 100 && cmd - 100 < (int)views.size()) {
                a.activeView = views[cmd - 100].id;
                f = Filter::fromJson(views[cmd - 100].payload);
                changed = true;
            }
        }
        // Ctrl+1..9 switches views (ADR-0012)
        if (!c.focus && c.in.ctrl && !a.dialog)
            for (int k = 0; k < 9 && k < (int)views.size(); ++k)
                if (c.consumeKey('1' + k)) { a.activeView = views[k].id; f = Filter::fromJson(views[k].payload); changed = true; }
        x += w + 8;
    }
    // scope: all / work / personal (ADR-0012)
    {
        std::vector<std::wstring> items{tr(S::ScopeAll), tr(S::ScopeWork), tr(S::ScopePersonal)};
        float sw = 0;
        for (auto& s : items) sw += a.gfx.measure(s, Font::Caption) + 26;
        sw = std::max(sw, 210.0f);
        int ns = segmented(c, makeId("fb-scope"), {x, cy - 16, sw, 32}, items, f.scope, look.accent);
        if (ns != f.scope) { f.scope = ns; changed = true; }
        x += sw + 10;
    }
    struct P { Id id; std::wstring label; Icon icon; int count; };
    float searchW = std::clamp(r.r() - x - 560, 150.0f, 240.0f);
    float limit = r.r() - searchW - 12 - (f.empty() ? 0 : 90);
    auto pillAt = [&](Id id, const std::wstring& label, Icon icon, int count) -> Rect {
        float w = pillWidth(a, label, icon, count);
        Rect pr{x, cy - ph / 2, w, ph};
        if (x + w > limit) return {};
        x += w + 6;
        return pr;
    };
    // projects
    {
        Id id = makeId("fb-projects");
        Rect pr = pillAt(id, tr(S::FProjects), Icon::Folder, (int)f.projects.size());
        if (pr.w > 0 && pill(a, id, pr, tr(S::FProjects), Icon::Folder, !f.projects.empty(), (int)f.projects.size()))
            c.openMulti(id, pr, projectsDrop(a, f.projects, idsP, true), false, 280);
        projectsDrop(a, f.projects, idsP, true);
        if (takeMulti(a, id, idsP, f.projects)) { changed = true; c.updateMultiItems(id, projectsDrop(a, f.projects, idsP, true)); }
    }
    // connections
    if (!a.st.connections.empty()) {
        Id id = makeId("fb-links");
        Rect pr = pillAt(id, tr(S::FConnections), Icon::Link, (int)f.connections.size());
        auto build = [&]() {
            std::vector<DropItem> v;
            idsC.clear();
            for (auto& cn : a.st.connections) {
                if (cn.deleted) continue;
                DropItem d{cn.name, Icon::Link, palette(cn.color)};
                d.checked = has(f.connections, cn.id);
                v.push_back(d);
                idsC.push_back(cn.id);
            }
            return v;
        };
        if (pr.w > 0 && pill(a, id, pr, tr(S::FConnections), Icon::Link, !f.connections.empty(), (int)f.connections.size()))
            c.openMulti(id, pr, build(), false, 280);
        build();
        if (takeMulti(a, id, idsC, f.connections)) { changed = true; c.updateMultiItems(id, build()); }
    }
    // people
    {
        Id id = makeId("fb-people");
        Rect pr = pillAt(id, tr(S::FPeople), Icon::Users, (int)f.people.size());
        if (pr.w > 0 && pill(a, id, pr, tr(S::FPeople), Icon::Users, !f.people.empty(), (int)f.people.size()))
            c.openMulti(id, pr, peopleDrop(a, f.people, idsPe), false, 280);
        peopleDrop(a, f.people, idsPe);
        if (takeMulti(a, id, idsPe, f.people)) { changed = true; c.updateMultiItems(id, peopleDrop(a, f.people, idsPe)); }
    }
    // status
    {
        Id id = makeId("fb-status");
        Rect pr = pillAt(id, tr(S::FStatus), Icon::Target, (int)f.statuses.size());
        auto build = [&]() {
            std::vector<DropItem> v;
            idsS.clear();
            for (auto& s : a.st.statuses) {
                DropItem d{s.name, Icon::None, palette(s.color), catName(s.cat)};
                d.checked = has(f.statuses, s.id);
                v.push_back(d);
                idsS.push_back(s.id);
            }
            return v;
        };
        if (pr.w > 0 && pill(a, id, pr, tr(S::FStatus), Icon::Target, !f.statuses.empty(), (int)f.statuses.size()))
            c.openMulti(id, pr, build(), false, 260);
        build();
        if (takeMulti(a, id, idsS, f.statuses)) { changed = true; c.updateMultiItems(id, build()); }
    }
    // importance
    {
        Id id = makeId("fb-imp");
        static const std::vector<int> levels{4, 3, 2, 1};
        Rect pr = pillAt(id, tr(S::FImportance), Icon::Flag, (int)f.importance.size());
        auto build = [&]() {
            std::vector<DropItem> v;
            for (int l : levels) {
                DropItem d{a.importanceName(l), l >= 3 ? Icon::Flag : Icon::None, a.importanceColor(l)};
                d.checked = std::find(f.importance.begin(), f.importance.end(), l) != f.importance.end();
                v.push_back(d);
            }
            return v;
        };
        if (pr.w > 0 && pill(a, id, pr, tr(S::FImportance), Icon::Flag, !f.importance.empty(), (int)f.importance.size()))
            c.openMulti(id, pr, build(), false, 240);
        if (takeMultiInt(a, id, levels, f.importance)) { changed = true; c.updateMultiItems(id, build()); }
    }
    // tags
    if (!a.st.tags.empty()) {
        Id id = makeId("fb-tags");
        Rect pr = pillAt(id, tr(S::FTags), Icon::Tag, (int)f.tags.size());
        if (pr.w > 0 && pill(a, id, pr, tr(S::FTags), Icon::Tag, !f.tags.empty(), (int)f.tags.size()))
            c.openMulti(id, pr, tagsDrop(a, f.tags, idsT), false, 260);
        tagsDrop(a, f.tags, idsT);
        if (takeMulti(a, id, idsT, f.tags)) { changed = true; c.updateMultiItems(id, tagsDrop(a, f.tags, idsT)); }
    }
    // effort
    {
        Id id = makeId("fb-effort");
        static const std::vector<int> levels{1, 2, 3, 4, 0};
        Rect pr = pillAt(id, tr(S::FEffort), Icon::Pulse, (int)f.efforts.size());
        auto build = [&]() {
            std::vector<DropItem> v;
            for (int l : levels) {
                DropItem d{a.effortName(l), Icon::None, snow2};
                d.checked = std::find(f.efforts.begin(), f.efforts.end(), l) != f.efforts.end();
                v.push_back(d);
            }
            return v;
        };
        if (pr.w > 0 && pill(a, id, pr, tr(S::FEffort), Icon::Pulse, !f.efforts.empty(), (int)f.efforts.size()))
            c.openMulti(id, pr, build(), false, 220);
        if (takeMultiInt(a, id, levels, f.efforts)) { changed = true; c.updateMultiItems(id, build()); }
    }
    // reset
    if (!f.empty()) {
        Rect rr{r.r() - searchW - 98, cy - ph / 2, 86, ph};
        if (button(c, makeId("fb-reset"), rr, tr(S::FReset), Btn::Ghost, Icon::Close)) { f = Filter{}; a.activeView = 0; changed = true; }
    }
    // text search inside the filter
    {
        FieldOpts fo;
        fo.icon = Icon::Search;
        fo.font = Font::Small;
        Rect sr{r.r() - searchW, cy - 16, searchW, 32};
        if (textField(c, makeId("fb-text"), sr, f.text, tr(S::FilterSearchPh), fo).changed) changed = true;
    }
    if (changed) { a.cal.rev = -1; a.ctx.repaint = true; }
    return r.h;
}

// ---------------------------------------------------------------- task row and chip

void taskInteractions(App& a, const Rect& r, const Task& t, Id id, bool over) {
    auto& c = a.ctx;
    if (over) a.hoverNext = t.id;
    if (t.id <= 0) {
        if (over) c.tooltip(r, std::wstring(tr(S::Repeat)) + L": " + t.title);
        return;
    }
    if (c.dragSource(id, r, DragTask, t.id, over)) { a.dragLabel = t.title; a.dragColor = a.projectColor(t.projectId); }
    if (over && c.in.pressed && c.in.dbl) { c.consumeMouse(); c.cancelDrag(); a.openTask(t.id); return; }
    if (c.rightClicked(r)) { c.in.rpressed = false; a.taskMenu(t.id, c.in.mx, c.in.my); return; }
    if (c.clicked(id, r, over)) {
        if (a.briefTask == t.id) a.briefTask = 0;
        else a.openBrief(t.id, r);
    }
}

void drawTaskRow(App& a, const Rect& r, const Task& t, Id id, bool showDate, bool showProject, const std::wstring& reason) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    bool over = c.mouseOver(r);
    bool hl = over || a.hoverTaskId == t.id || a.briefTask == t.id;
    float h = c.anim(makeId(id, 1), hl ? 1.0f : 0.0f, 22);
    bool dragged = c.draggingId(id);
    if (h > 0.01f) g.fillRound(r, 8, night3.withAlpha(0.85f * h));
    if (a.briefTask == t.id) g.strokeRound(r, 8, look.accent.withAlpha(0.35f));
    if (dragged) g.pushOpacity(0.4f);
    bool dim = t.closed();
    Color sc = a.statusColor(t.statusId);
    // status glyph: click toggles done
    Rect gr{r.x + 6, r.y + 6, 20, 20};
    bool overG = c.mouseOver(gr) && t.id > 0;
    if (overG) { c.cursor = Cursor::Hand; c.tooltip(gr, statusLabel(a, t)); }
    if (t.milestone) g.icon(Icon::Diamond, {gr.cx() - 7, gr.cy() - 7, 14, 14}, sc, 1.8f);
    else statusGlyph(c, gr.cx(), gr.cy(), overG ? 7.5f : 6.5f, (int)t.cat, sc);
    if (overG && c.clicked(makeId(id, 9), gr, true)) toggleTaskDone(a, t);
    float x = r.x + 32, right = r.r() - 8;
    float line1 = r.y + 4, lh1 = 20;
    // right side: importance and avatar
    if (t.importance >= 3) { importanceFlag(c, right - 9, line1 + lh1 / 2, 11, a.importanceColor(t.importance)); right -= 16; }
    if (!reason.empty()) {
        float rw = std::min(110.0f, g.measure(reason, Font::Tiny) + 4);
        g.text(reason, {right - rw, r.y + 24, rw, 16}, Font::Tiny, t.overdue(a.today) ? overdue : snow3, Align::Right);
    }
    g.text(t.title, {x, line1, right - x, lh1}, Font::Small, dim ? snow3 : snow1);
    if (dim) {
        float tw = std::min(g.measure(t.title, Font::Small), right - x);
        g.line(x, line1 + lh1 / 2 + 1, x + tw, line1 + lh1 / 2 + 1, snow3, 1);
    }
    // second line
    float y2 = r.y + 24, cx = x;
    float limit = r.r() - 8 - (reason.empty() ? 0 : 112);
    if (showProject) {
        drawProjectDot(a, cx + 3, y2 + 8, t.projectId, 3);
        std::wstring pn = t.projectId ? a.st.projectName(t.projectId) : std::wstring(tr(S::NoProject));
        float pw = std::min(g.measure(pn, Font::Tiny) + 2, std::max(30.0f, (limit - cx) * 0.45f));
        g.text(pn, {cx + 10, y2, pw, 16}, Font::Tiny, snow3);
        cx += pw + 18;
    }
    if (showDate && t.due.set() && cx < limit - 30) {
        std::wstring d = a.dueText(t);
        float dw = std::min(g.measure(d, Font::Tiny) + 2, limit - cx);
        g.text(d, {cx, y2, dw, 16}, Font::Tiny, t.overdue(a.today) ? overdue : snow3);
        cx += dw + 10;
    } else if (!t.dueTime.empty() && cx < limit - 30) {
        g.text(a.timeText(t.dueTime), {cx, y2, 60, 16}, Font::Tiny, snow3);
        cx += g.measure(a.timeText(t.dueTime), Font::Tiny) + 10;
    }
    if (t.checkTotal > 0 && cx < limit - 34) {
        g.icon(Icon::Checklist, {cx, y2 + 2, 12, 12}, snow3, 1.4f);
        std::wstring cl = std::to_wstring(t.checkDone) + L"/" + std::to_wstring(t.checkTotal);
        g.text(cl, {cx + 15, y2, 40, 16}, Font::Tiny, snow3);
        cx += 20 + g.measure(cl, Font::Tiny) + 8;
    }
    if (t.responsibleId && cx < limit - 18) avatar(c, cx + 8, y2 + 8, 8, a.personInitials(t.responsibleId), a.personColor(t.responsibleId));
    if (t.virtualRepeat) g.icon(Icon::Repeat, {r.r() - 22, y2 + 1, 13, 13}, snow3, 1.4f);
    if (dragged) g.popOpacity();
    if (over && !overG) c.cursor = Cursor::Hand;
    taskInteractions(a, r, t, id, over && !overG);
}

void drawTaskChip(App& a, const Rect& r, const Task& t, Id id, bool dimmed) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    bool over = c.mouseOver(r);
    bool hl = over || a.hoverTaskId == t.id || a.briefTask == t.id;
    float h = c.anim(makeId(id, 1), hl ? 1.0f : 0.0f, 24);
    Color pc = a.prefs.chipColor ? a.projectColor(t.projectId) : snow3;
    if (c.draggingId(id)) g.pushOpacity(0.35f);
    else if (dimmed) g.pushOpacity(0.55f);
    else g.pushOpacity(1);
    float rad = std::min(6.0f, r.h / 2);
    if (t.virtualRepeat) {
        g.dashedRound(r, rad, pc.withAlpha(0.55f));
    } else {
        g.fillRound(r, rad, mix(mix(night2, pc, 0.16f), night4, h * 0.6f));
        if (t.milestone) g.strokeRound(r, rad, pc.withAlpha(0.6f));
        g.fillRound({r.x, r.y, 3, r.h}, 1.5f, pc);
    }
    if (a.briefTask == t.id) g.strokeRound(r, rad, look.accent);
    float x = r.x + 7, right = r.r() - 4, cy = r.cy();
    if (t.milestone) { g.icon(Icon::Diamond, {x - 1, cy - 6, 12, 12}, pc, 1.8f); x += 14; }
    else if (a.prefs.chipStatus) { statusGlyph(c, x + 4, cy, 4.2f, (int)t.cat, a.statusColor(t.statusId)); x += 12; }
    if (a.prefs.chipAvatar && t.responsibleId && r.w > 90) {
        avatar(c, right - 8, cy, std::min(8.0f, r.h / 2 - 2), a.personInitials(t.responsibleId), a.personColor(t.responsibleId));
        right -= 19;
    }
    if (a.prefs.chipImportance && t.importance >= 3 && r.w > 70) {
        importanceFlag(c, right - 7, cy, 9, a.importanceColor(t.importance));
        right -= 12;
    }
    if (a.prefs.chipTime && !t.dueTime.empty() && r.w > 100) {
        std::wstring tm = a.timeText(t.dueTime);
        float tw = g.measure(tm, Font::Tiny) + 5;
        g.text(tm, {x, r.y, tw, r.h}, Font::Tiny, snow2);
        x += tw;
    }
    if (a.prefs.chipTags && !t.tags.empty() && r.w > 150) {
        for (i64 tid : t.tags) {
            const Tag* tg = a.st.tag(tid);
            if (!tg || tg->importance) continue;
            g.circle(right - 3, cy, 2.5f, palette(tg->color));
            right -= 7;
        }
    }
    g.text(t.title, {x, r.y, std::max(0.0f, right - x), r.h}, Font::Caption, t.closed() ? snow3 : snow1);
    if (t.closed()) {
        float tw = std::min(g.measure(t.title, Font::Caption), right - x);
        g.line(x, cy + 0.5f, x + tw, cy + 0.5f, snow3, 1);
    }
    g.popOpacity();
    if (over) {
        c.cursor = Cursor::Hand;
        if (r.w < g.measure(t.title, Font::Caption) + 40) c.tooltip(r, t.title);
    }
    taskInteractions(a, r, t, id, over);
}

void drawDragGhost(App& a) {
    auto& c = a.ctx;
    if (!c.drag.started || a.dragLabel.empty()) return;
    if (c.drag.kind != DragTask && c.drag.kind != DragPlan && c.drag.kind != DragProject) return;
    float w = std::min(260.0f, a.gfx.measure(a.dragLabel, Font::Caption) + 34);
    Rect g{c.in.mx + 12, c.in.my + 6, w, 26};
    a.gfx.pushOpacity(0.92f);
    a.gfx.shadow(g, 8, 14, 0.8f);
    a.gfx.fillRound(g, 8, night4);
    a.gfx.fillRound({g.x, g.y, 3, g.h}, 1.5f, a.dragColor.a > 0 ? a.dragColor : look.accent);
    a.gfx.text(a.dragLabel, {g.x + 12, g.y, g.w - 18, g.h}, Font::Caption, snow1);
    if (c.drag.copy) a.gfx.icon(Icon::Plus, {g.r() - 18, g.y + 6, 14, 14}, look.accent);
    a.gfx.popOpacity();
    c.cursor = Cursor::SizeAll;
}

// ---------------------------------------------------------------- brief card (detail level 2, ADR-0006)

void App::drawBrief() {
    if (!briefTask) return;
    Task t;
    if (!st.getTask(briefTask, t) || t.deleted) { briefTask = 0; return; }
    auto& c = ctx;
    auto& g = gfx;
    float W = g.widthDip(), H = g.heightDip();
    float w = 372, h = briefH;
    Rect ar = briefAnchor;
    float x = ar.r() + 10;
    if (x + w > W - 12) x = ar.x - w - 10;
    if (x < 12) x = std::clamp(ar.cx() - w / 2, 12.0f, W - w - 12);
    float y = std::clamp(ar.y - 10, titleBarH + 8, std::max(titleBarH + 8, H - h - 12));
    Rect card{std::round(x), std::round(y), w, h};
    float t0 = c.anim(makeId("brief-anim"), 1.0f, 24);
    // outside click closes (a click on another task opens it instead)
    if (c.in.pressed && !card.contains(c.in.mx, c.in.my) && !c.popupOpen() && !dialog) { briefTask = 0; return; }
    if (c.key(VK_ESCAPE) && !c.popupOpen()) { c.consumeKey(VK_ESCAPE); briefTask = 0; return; }
    if (c.key(VK_RETURN) && !c.focus && !c.popupOpen()) { c.consumeKey(VK_RETURN); openTask(t.id); return; }
    c.block(card);
    g.pushOpacity(t0);
    g.pushTranslate(0, (1 - t0) * 6);
    g.shadow(card, radiusL, 28, 1.0f);
    g.fillRound(card, radiusL, night2);
    g.strokeRound(card, radiusL, hairlineStrong);
    Color pc = projectColor(t.projectId);
    g.fillRound({card.x, card.y + 14, 3, 28}, 1.5f, pc);
    float px = card.x + 18, pw = w - 36, yy = card.y + 14;
    // header: project
    if (prefs.cardProject) {
        Rect pr{px, yy, pw - 70, 22};
        bool overP = c.mouseOver(pr) && t.projectId;
        g.icon(projectIcon(*this, t.projectId), {px, yy + 3, 15, 15}, pc, 1.6f);
        g.text(projectLabel(*this, t.projectId), {px + 22, yy, pw - 92, 22}, Font::Caption, overP ? snow1 : snow2);
        if (overP) c.cursor = Cursor::Hand;
        if (overP && c.clicked(makeId("brief-proj"), pr, true)) { i64 pid = t.projectId; g.popTranslate(); g.popOpacity(); openProject(pid); return; }
    }
    if (iconButton(c, makeId("brief-close"), {card.r() - 40, card.y + 10, 28, 28}, Icon::Close, snow3, false, 14)) {
        g.popTranslate(); g.popOpacity(); briefTask = 0; return;
    }
    if (iconButton(c, makeId("brief-menu"), {card.r() - 72, card.y + 10, 28, 28}, Icon::Dots, snow3, false, 16))
        taskMenu(t.id, card.r() - 72, card.y + 40);
    yy += 28;
    // title
    float th = g.wrappedHeight(t.title, Font::Subtitle, pw);
    g.textWrapped(t.title, {px, yy, pw, th + 2}, Font::Subtitle, t.closed() ? snow2 : snow1);
    yy += th + 12;
    // status + importance + effort row
    if (prefs.cardStatus) {
        Id sid = makeId("brief-status");
        std::wstring sn = statusLabel(*this, t);
        float sw = chipWidth(c, sn) + 8;
        Rect sr{px, yy, sw, 26};
        if (chip(c, sid, sr, sn, statusColor(t.statusId))) {
            int sel = 0;
            auto items = statusItems();
            int k = 0;
            for (auto& s : st.statuses) { if (s.archived) continue; if (s.id == t.statusId) sel = k; ++k; }
            c.openList(sid, sr, items, sel, 220);
        }
        int pick = -1;
        if (c.takeListResult(sid, pick)) {
            int k = 0;
            for (auto& s : st.statuses) {
                if (s.archived) continue;
                if (k++ == pick) { setTaskStatus(t.id, s.id); break; }
            }
        }
        float rx = sr.r() + 12;
        if (prefs.cardImportance && t.importance != 2) {
            Color ic = importanceColor(t.importance);
            importanceFlag(c, rx + 5, yy + 13, 11, ic);
            g.text(importanceName(t.importance), {rx + 14, yy, 120, 26}, Font::Caption, snow2);
            rx += 22 + g.measure(importanceName(t.importance), Font::Caption);
        }
        if (prefs.cardEffort && t.effort > 0) {
            effortBars(c, rx, yy + 13, t.effort, snow2);
            g.text(effortName(t.effort), {rx + 22, yy, 120, 26}, Font::Caption, snow2);
        }
        yy += 36;
    }
    // dates
    if (prefs.cardDates) {
        g.icon(Icon::Calendar, {px, yy + 2, 15, 15}, t.overdue(today) ? overdue : snow3, 1.5f);
        std::wstring dt = dueText(t);
        if (t.overdue(today)) dt += L" · " + std::wstring(tr(S::OverdueLabel));
        g.text(dt, {px + 24, yy, pw - 50, 20}, Font::Small, t.overdue(today) ? overdue : snow1);
        if (t.recurrenceId) g.icon(Icon::Repeat, {card.r() - 36, yy + 2, 15, 15}, snow3, 1.5f);
        yy += 26;
        if (!t.waitingFor.empty() && t.cat == StatusCat::Waiting) {
            g.icon(Icon::Clock, {px, yy + 2, 15, 15}, yellow, 1.5f);
            g.text(std::wstring(tr(S::WaitingFor)) + L": " + t.waitingFor, {px + 24, yy, pw - 24, 20}, Font::Small, snow2);
            yy += 26;
        }
    }
    // people
    if (prefs.cardPeople) {
        auto people = st.taskPeople(t.id);
        for (auto& p : people) {
            if (p.role != Role::Responsible && p.role != Role::Executor) continue;
            if (yy > card.y + 520) break;
            std::wstring extra = roleName(p.role);
            if (!p.assignment.empty()) extra += L": " + p.assignment;
            drawPersonChipLine(*this, px - 2, yy + 11, p.personId, extra);
            yy += 26;
        }
        if (!people.empty()) yy += 4;
    }
    // tags
    if (prefs.cardTags && !t.tags.empty()) {
        float tx = px;
        for (i64 tid : t.tags) {
            const Tag* tg = st.tag(tid);
            if (!tg) continue;
            float cw = chipWidth(c, tg->name, tg->importance >= 3 ? Icon::Flag : Icon::None);
            if (tx + cw > px + pw) break;
            chip(c, makeId(tid, makeId("brief-tag")), {tx, yy, cw, 24}, tg->name, palette(tg->color), tg->importance >= 3 ? Icon::Flag : Icon::None);
            tx += cw + 6;
        }
        yy += 32;
    }
    // checklist
    if (prefs.cardChecklist && t.checkTotal > 0) {
        float frac = (float)t.checkDone / (float)t.checkTotal;
        g.fillRound({px, yy + 6, pw - 50, 4}, 2, night4);
        g.fillRound({px, yy + 6, (pw - 50) * frac, 4}, 2, green);
        g.text(std::to_wstring(t.checkDone) + L"/" + std::to_wstring(t.checkTotal), {px + pw - 44, yy - 2, 44, 20}, Font::Caption, snow2, Align::Right);
        yy += 18;
        auto items = st.checklist(t.id);
        int shown = 0;
        for (auto& it : items) {
            if (shown >= 5) break;
            Rect row{px - 4, yy, pw + 8, 24};
            bool done = it.done;
            if (checkbox(c, makeId(it.id, makeId("brief-check")), {px, yy, 20, 24}, done)) st.toggleCheck(it.id);
            g.text(it.title, {px + 26, yy, pw - 26, 24}, Font::Small, it.done ? snow3 : snow1);
            (void)row;
            yy += 25;
            ++shown;
        }
        if ((int)items.size() > shown) {
            g.text(L"+" + std::to_wstring(items.size() - shown), {px + 26, yy, 80, 18}, Font::Caption, snow3);
            yy += 20;
        }
        yy += 6;
    }
    // description
    if (prefs.cardDesc && !t.description.empty()) {
        Rect dr{px, yy, pw, 72};
        c.pushClip(dr);
        float dh = drawMarkdown(c, makeId("brief-desc"), dr, t.description, snow2, nullptr, false, Font::Small);
        c.popClip();
        yy += std::min(dh, 72.0f) + 10;
    }
    if (prefs.cardNotes && t.notes > 0) {
        g.icon(Icon::Note, {px, yy + 2, 15, 15}, snow3, 1.5f);
        g.text(countOf(t.notes, S::NoteOne, S::NoteFew, S::NoteMany), {px + 24, yy, 200, 20}, Font::Small, snow2);
        yy += 26;
    }
    // footer
    yy += 4;
    float bw = (pw - 10) / 2;
    if (button(c, makeId("brief-open"), {px, yy, bw, 34}, tr(S::Open), Btn::Secondary, Icon::ArrowRight)) {
        i64 id = t.id;
        g.popTranslate();
        g.popOpacity();
        openTask(id);
        return;
    }
    bool closed = t.closed();
    if (button(c, makeId("brief-done"), {px + bw + 10, yy, bw, 34}, closed ? tr(S::Restore) : tr(S::Done), closed ? Btn::Ghost : Btn::Primary,
               closed ? Icon::Return : Icon::Check))
        toggleTaskDone(*this, t);
    yy += 34 + 16;
    float newH = yy - card.y;
    if (std::fabs(newH - briefH) > 0.5f) { briefH = newH; c.repaint = true; }
    g.popTranslate();
    g.popOpacity();
}

// ---------------------------------------------------------------- notes (ADR-0009)

std::vector<Note> notesFor(App& a, i64 taskId, i64 projectId, Date day) {
    NoteQuery q;
    if (taskId) q.tasks = {taskId};
    if (projectId) { q.projects = {projectId}; q.projectsIncludeTasks = false; }
    if (day.set()) { q.from = day; q.to = day; }
    q.sort = 0;
    return a.st.queryNotes(q);
}

static Color noteBg(const Note& n) {
    if (n.color < 0) return night2;
    return mix(night2, palette(n.color), 0.13f);
}

float noteMiniHeight(App& a, const Note& n, float w) {
    float h = 12;
    if (!n.title.empty()) h += a.gfx.wrappedHeight(n.title, Font::BodyStrong, w - 24) + 4;
    float bh = drawMarkdown(a.ctx, 0, {0, 0, w - 24, 0}, n.body, snow2, nullptr, true, Font::Small);
    h += std::min(bh, 160.0f) + 12;
    return std::max(h, 44.0f);
}

void drawNoteMini(App& a, const Rect& r, const Note& n, Id id) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    bool over = c.mouseOver(r);
    float h = c.anim(makeId(id, 1), over ? 1.0f : 0.0f, 22);
    g.fillRound(r, 10, mix(noteBg(n), night3, h * 0.5f));
    g.strokeRound(r, 10, hairline);
    if (n.color >= 0) g.fillRound({r.x + 10, r.y, r.w - 20, 2.5f}, 1.2f, palette(n.color));
    float y = r.y + 10;
    if (!n.title.empty()) {
        float th = g.wrappedHeight(n.title, Font::BodyStrong, r.w - 24);
        g.textWrapped(n.title, {r.x + 12, y, r.w - 24, th + 2}, Font::BodyStrong, snow1);
        y += th + 4;
    }
    Rect br{r.x + 12, y, r.w - 24, r.b() - y - 8};
    c.pushClip(br);
    int toggled = -1;
    drawMarkdown(c, makeId(id, 2), br, n.body, snow2, &toggled, false, Font::Small);
    c.popClip();
    if (toggled >= 0) a.st.toggleNoteCheck(n.id, toggled);
    if (n.pinned) g.icon(Icon::Pin, {r.r() - 22, r.y + 8, 13, 13}, look.accent, 1.5f);
    if (over) c.cursor = Cursor::Hand;
    if (c.clicked(id, r, over)) a.editNote(n.id);
}

float noteCardHeightForText(App& a, const Note& n, float w) { return noteMiniHeight(a, n, w); }

float drawNoteGrid(App& a, const Rect& view, std::vector<Note>& notes, NoteGridState& gs, Id gridId, bool allowReorder) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    const float pad = 4, gap = 12;
    float cellMin = a.prefs.noteCell == 0 ? 190.0f : a.prefs.noteCell == 2 ? 330.0f : 250.0f;
    int cols = std::max(1, (int)std::floor((view.w - 2 * pad + gap) / (cellMin + gap)));
    cols = std::min(cols, 8);
    float cellW = (view.w - 2 * pad - gap * (cols - 1)) / cols;
    float rowH = (float)std::clamp(a.prefs.noteRow, 70, 220);
    std::vector<GridItem> items;
    for (auto& n : notes) {
        int w = n.gw, h = n.gh;
        if (gs.resizing == n.id) { w = gs.resizeW; h = gs.resizeH; }
        items.push_back({std::clamp(w, 1, std::min(4, cols)), std::clamp(h, 1, 6)});
    }
    int rows = 0;
    auto pos = gridPack(items, cols, &rows);
    float contentH = rows * rowH + std::max(0, rows - 1) * gap + 2 * pad + 40;
    float off = c.scrollBegin(gridId, view, contentH);
    // reorder target
    i64 dropBefore = -1;
    bool draggingNote = c.dragging(DragNote) && allowReorder;
    for (size_t i = 0; i < notes.size(); ++i) {
        Note& n = notes[i];
        const GridPos& p = pos[i];
        Rect tgt{view.x + pad + p.col * (cellW + gap), view.y + pad + p.row * (rowH + gap), p.w * cellW + (p.w - 1) * gap,
                p.h * rowH + (p.h - 1) * gap};
        // animated position (reflow, ADR-0009)
        Id nid = makeId(n.id, gridId);
        float ax = c.anim(makeId(nid, 11), tgt.x, look.animations ? 16.0f : 1000.0f);
        float ay = c.anim(makeId(nid, 12), tgt.y, look.animations ? 16.0f : 1000.0f);
        float aw = c.anim(makeId(nid, 13), tgt.w, look.animations ? 20.0f : 1000.0f);
        float ah = c.anim(makeId(nid, 14), tgt.h, look.animations ? 20.0f : 1000.0f);
        Rect r{ax, ay - off, aw, ah};
        tgt.y -= off;
        if (r.b() < view.y - 20 || r.y > view.b() + 20) continue;
        bool over = c.mouseOver(r);
        bool isDragged = c.draggingId(nid);
        if (draggingNote && !isDragged && over) dropBefore = n.id;
        float h = c.anim(makeId(nid, 1), over ? 1.0f : 0.0f, 22);
        if (isDragged) g.pushOpacity(0.35f);
        g.fillRound(r, radiusM, mix(noteBg(n), night3, h * 0.35f));
        g.strokeRound(r, radiusM, draggingNote && dropBefore == n.id ? look.accent : hairline);
        if (draggingNote && dropBefore == n.id) g.fillRound({r.x - 7, r.y + 6, 3, r.h - 12}, 1.5f, look.accent);
        if (n.color >= 0) g.fillRound({r.x + 12, r.y, r.w - 24, 3}, 1.5f, palette(n.color));
        float y = r.y + 12;
        float tw = r.w - 28 - (n.pinned ? 18 : 0);
        if (!n.title.empty()) {
            float th = std::min(g.wrappedHeight(n.title, Font::BodyStrong, tw), 44.0f);
            c.pushClip({r.x + 14, y, tw, th + 2});
            g.textWrapped(n.title, {r.x + 14, y, tw, th + 2}, Font::BodyStrong, snow1);
            c.popClip();
            y += th + 6;
        }
        if (n.pinned) g.icon(Icon::Pin, {r.r() - 26, r.y + 12, 14, 14}, look.accent, 1.5f);
        // footer with links (ADR-0009)
        float footH = a.prefs.noteFooter ? 26 : 0;
        Rect br{r.x + 14, y, r.w - 28, r.b() - y - footH - 10};
        if (br.h > 10) {
            c.pushClip(br);
            int toggled = -1;
            float bh = drawMarkdown(c, makeId(nid, 2), br, n.body, snow2, &toggled, false, Font::Small);
            c.popClip();
            if (bh > br.h + 2) g.gradientRound({br.x, br.b() - 18, br.w, 18}, 0, noteBg(n).withAlpha(0), mix(noteBg(n), night3, h * 0.35f));
            if (toggled >= 0) a.st.toggleNoteCheck(n.id, toggled);
        }
        if (footH > 0) {
            float fy = r.b() - footH - 6, fx = r.x + 12, fr = r.r() - 12;
            if (a.prefs.noteDates) {
                std::wstring d = dateShort(localDateOfUtc(n.updatedAt));
                float dw = g.measure(d, Font::Tiny) + 4;
                g.text(d, {fr - dw, fy, dw, footH}, Font::Tiny, snow3, Align::Right);
                fr -= dw + 8;
            }
            auto footChip = [&](Id cid, Icon ic, Color col, const std::wstring& text, std::function<void()> go) {
                float w = std::min(g.measure(text, Font::Tiny) + 26, std::max(0.0f, fr - fx));
                if (w < 34) return;
                Rect cr{fx, fy + 3, w, footH - 6};
                bool o = c.mouseOver(cr);
                g.fillRound(cr, cr.h / 2, o ? night4 : night3.withAlpha(0.8f));
                g.icon(ic, {cr.x + 6, cr.cy() - 6, 12, 12}, col, 1.5f);
                g.text(text, {cr.x + 22, cr.y, cr.w - 26, cr.h}, Font::Tiny, snow2);
                if (o) c.cursor = Cursor::Hand;
                if (o && c.clicked(cid, cr, true)) go();
                fx += w + 5;
            };
            if (n.taskId) {
                Task t;
                if (a.st.getTask(n.taskId, t)) {
                    i64 tid = t.id;
                    footChip(makeId(nid, 21), Icon::Checklist, a.projectColor(t.projectId), t.title, [&a, tid] { a.openTask(tid); });
                }
            }
            if (n.projectId) {
                i64 pid = n.projectId;
                footChip(makeId(nid, 22), Icon::Folder, a.projectColor(pid), a.st.projectName(pid), [&a, pid] { a.openProject(pid); });
            }
            if (n.date.set()) {
                Date d = n.date;
                footChip(makeId(nid, 23), Icon::Calendar, snow2, dateShort(d), [&a, d] { a.openDay(d); });
            }
            if (!n.people.empty() && fr - fx > 24) {
                std::vector<std::pair<std::wstring, Color>> ppl;
                for (i64 pid : n.people) ppl.push_back({a.personInitials(pid), a.personColor(pid)});
                avatarStack(c, fx + 2, fy + footH / 2, 9, ppl, std::max(1, (int)((fr - fx - 10) / 13)));
            }
        }
        if (isDragged) g.popOpacity();
        // resize handle (ADR-0009): drag snaps to the grid
        Rect rh{r.r() - 20, r.b() - 20, 18, 18};
        Id rid = makeId(nid, 30);
        bool overR = c.mouseOver(rh);
        if (over || gs.resizing == n.id) g.icon(Icon::Resize, rh.inset(3), overR || gs.resizing == n.id ? snow1 : snow3, 1.5f);
        if (overR) c.cursor = Cursor::SizeNWSE;
        if (overR && c.in.pressed) {
            gs.resizing = n.id;
            gs.resizeW = p.w;
            gs.resizeH = p.h;
            c.active = rid;
            c.consumeMouse();
        }
        if (gs.resizing == n.id) {
            c.cursor = Cursor::SizeNWSE;
            float wPx = c.in.mx - tgt.x, hPx = c.in.my - tgt.y;
            gs.resizeW = std::clamp((int)std::round((wPx + gap) / (cellW + gap)), 1, std::min(4, cols));
            gs.resizeH = std::clamp((int)std::round((hPx + gap) / (rowH + gap)), 1, 6);
            g.dashedRound({tgt.x, tgt.y, gs.resizeW * cellW + (gs.resizeW - 1) * gap, gs.resizeH * rowH + (gs.resizeH - 1) * gap}, radiusM,
                          look.accent);
            c.repaint = true;
            if (!c.in.down) {
                if (gs.resizeW != n.gw || gs.resizeH != n.gh) a.st.setNoteGrid(n.id, gs.resizeW, gs.resizeH);
                gs.resizing = 0;
            }
            continue;
        }
        // drag to reorder; click opens the editor
        if (allowReorder && !overR && c.dragSource(nid, r, DragNote, n.id, over)) { a.dragLabel = n.title.empty() ? firstLine(n.body, 40) : n.title; }
        if (over && !overR) {
            c.cursor = Cursor::Hand;
            if (c.rightClicked(r)) {
                c.in.rpressed = false;
                std::vector<MenuItem> m;
                m.push_back({tr(S::Edit), 1, Icon::Pencil});
                m.push_back({n.pinned ? tr(S::Unpin) : tr(S::Pin), 2, Icon::Pin});
                MenuItem colors{tr(S::Color), 0, Icon::Sparkle};
                colors.sub.push_back({tr(S::NoColor), 100});
                for (int k = 0; k < 16; ++k) colors.sub.push_back({L"", 101 + k, Icon::None, palette(k)});
                m.push_back(colors);
                m.push_back({tr(S::Duplicate), 3, Icon::Copy});
                m.push_back(MenuItem::sep());
                m.push_back({tr(S::ToTrash), 4, Icon::Trash, red});
                a.menuTaskId = 0;
                c.openMenu(makeId("note-menu"), c.in.mx, c.in.my, std::move(m));
                gs.shown[-1] = Rect{(float)n.id, 0, 0, 0};
            }
            if (c.clicked(nid, r, true)) a.editNote(n.id);
        }
    }
    // drop: reorder before the hovered note, or to the end
    if (allowReorder && c.dropReleased(DragNote) && c.mouseOver(view)) {
        i64 id = c.drag.payload;
        if (dropBefore != id) a.st.moveNote(id, a.st.noteOrderBefore(dropBefore > 0 ? dropBefore : 0));
    }
    c.scrollEnd();
    // note context menu
    int cmd = 0;
    if (c.takeMenuResult(makeId("note-menu"), cmd)) {
        i64 id = (i64)gs.shown[-1].x;
        Note n;
        if (a.st.getNote(id, n)) {
            Note after = n;
            if (cmd == 1) a.editNote(id);
            else if (cmd == 2) { after.pinned = !n.pinned; a.st.saveNote(n, after); }
            else if (cmd == 3) { after.id = 0; after.uuid.clear(); a.st.createNote(after); }
            else if (cmd == 4) { a.st.deleteNote(id); a.showToast(tr(S::MovedToTrash), true); }
            else if (cmd == 100) { after.color = -1; a.st.saveNote(n, after); }
            else if (cmd > 100 && cmd <= 116) { after.color = cmd - 101; a.st.saveNote(n, after); }
        }
    }
    return contentH;
}

// ---------------------------------------------------------------- journal lines (ADR-0011)

std::wstring activityLine(App& a, const Activity& x) {
    (void)a;
    return activityText(x, false);
}

void drawHistory(App& a, const Rect& r, const std::vector<Activity>& acts, float& y, bool withDate) {
    auto& g = a.gfx;
    Date last;
    for (auto& x : acts) {
        if (withDate && x.localDate != last) {
            last = x.localDate;
            if (y > r.y) y += 6;
            if (y + 22 > r.y - 40 && y < r.b() + 40) sectionLabel(a.ctx, {r.x, y, r.w, 20}, dateHeading(x.localDate));
            y += 24;
        }
        std::wstring text = activityLine(a, x);
        float tw = r.w - 110;
        float th = std::max(20.0f, g.wrappedHeight(text, Font::Small, tw));
        if (y + th > r.y - 40 && y < r.b() + 40) {
            g.text(fromUtf8(localTimeOfUtc(x.ts)), {r.x, y, 44, 20}, Font::Num, snow3);
            std::wstring who = x.actorName.empty() ? a.st.personName(x.actorId) : x.actorName;
            avatar(a.ctx, r.x + 60, y + 10, 9, initialsOf(who), a.personColor(x.actorId));
            g.textWrapped(text, {r.x + 78, y, tw, th + 2}, Font::Small, isKeyEvent(x.action) ? snow1 : snow2);
            a.ctx.tooltip({r.x + 50, y, 20, 20}, who);
        }
        y += th + 8;
    }
}

}  // namespace zn
