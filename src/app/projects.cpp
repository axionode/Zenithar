// Projects list, project page with tabs, strategic plan editor (ADR-0010, ADR-0011).
#include <algorithm>
#include <cmath>
#include <map>

#include "app/app.h"

namespace zn {

using namespace ui;
using namespace ui::theme;

// ---------------------------------------------------------------- projects list

void drawProjectsPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    static int scope = 0;
    static bool showArchived = false;
    const float pad = 28;
    Rect hdr{r.x + pad, r.y + 18, r.w - 2 * pad, 36};
    pageHeader(a, hdr, tr(S::NavProjects));
    float bw = buttonWidth(c, tr(S::ProjectNew), Icon::Plus);
    if (button(c, makeId("pj-new"), {hdr.r() - bw, hdr.y, bw, 36}, tr(S::ProjectNew), Btn::Primary, Icon::Plus)) a.showDialog(makeProjectDialog(a, nullptr));
    float fy = hdr.b() + 14;
    scope = segmented(c, makeId("pj-scope"), {r.x + pad, fy, 240, 32}, {tr(S::ScopeAll), tr(S::ScopeWork), tr(S::ScopePersonal)}, scope, look.accent);
    bool sa = showArchived;
    float cw = g.measure(tr(S::Archived), Font::Body) + 30;
    if (checkbox(c, makeId("pj-arch"), {r.x + pad + 256, fy, cw, 32}, sa, tr(S::Archived), look.accent)) showArchived = sa;
    std::vector<const Project*> list;
    for (auto& p : a.st.projects) {
        if (p.deleted) continue;
        if (!showArchived && p.status == ProjectStatus::Archived) continue;
        if (scope == 1 && p.personal) continue;
        if (scope == 2 && !p.personal) continue;
        list.push_back(&p);
    }
    Rect body{r.x + pad - 6, fy + 46, r.w - 2 * pad + 12, r.b() - fy - 52};
    if (list.empty()) {
        drawEmpty(a, body, Icon::Folder, tr(S::EmptyProjectsTitle), tr(S::EmptyProjectsHint));
        if (button(c, makeId("pj-new2"), {body.cx() - 90, body.cy() + 96, 180, 36}, tr(S::ProjectNew), Btn::Primary, Icon::Plus))
            a.showDialog(makeProjectDialog(a, nullptr));
        return;
    }
    // stats cached per revision
    static int rev = -1;
    static std::map<i64, ProjectStats> stats;
    if (rev != a.st.rev()) {
        rev = a.st.rev();
        stats.clear();
        for (auto& p : a.st.projects) if (!p.deleted) stats[p.id] = a.st.projectStats(p.id, a.today);
    }
    const float gap = 14, minW = 300, cardH = 176;
    int cols = std::max(1, (int)((body.w - 8 + gap) / (minW + gap)));
    float cwid = (body.w - 8 - gap * (cols - 1)) / cols;
    int rows = ((int)list.size() + cols - 1) / cols;
    float off = c.scrollBegin(makeId("pj-scroll"), body, rows * (cardH + gap) + 20);
    i64 dropBefore = -1;
    bool dragging = c.dragging(DragProject);
    for (size_t i = 0; i < list.size(); ++i) {
        const Project& p = *list[i];
        int col = (int)i % cols, row = (int)i / cols;
        Rect cr{body.x + 4 + col * (cwid + gap), body.y + 4 + row * (cardH + gap) - off, cwid, cardH};
        if (cr.b() < body.y || cr.y > body.b()) continue;
        Id id = makeId(p.id, makeId("pj-card"));
        bool over = c.mouseOver(cr);
        if (dragging && over && !c.draggingId(id)) dropBefore = p.id;
        float h = c.anim(makeId(id, 1), over ? 1.0f : 0.0f, 22);
        if (c.draggingId(id)) g.pushOpacity(0.4f);
        Color pc = palette(p.color);
        g.fillRound(cr, radiusM, mix(night2, night3, h * 0.6f));
        g.strokeRound(cr, radiusM, dragging && dropBefore == p.id ? look.accent : hairline);
        g.fillRound({cr.x + 14, cr.y, cr.w - 28, 3}, 1.5f, pc);
        iconBadge(c, {cr.x + 16, cr.y + 18, 40, 40}, p.icon, pc, 0.48f);
        g.text(p.name, {cr.x + 66, cr.y + 18, cr.w - 82, 22}, Font::Subtitle, p.status == ProjectStatus::Archived ? snow3 : snow1);
        std::wstring sub = p.key;
        if (p.personal) sub += (sub.empty() ? L"" : L" · ") + std::wstring(tr(S::PersonalShort));
        if (p.status != ProjectStatus::Active) sub += (sub.empty() ? L"" : L" · ") + projectStatusName(p.status);
        g.text(sub, {cr.x + 66, cr.y + 40, cr.w - 82, 18}, Font::Caption, snow3);
        auto& s = stats[p.id];
        float py = cr.y + 74;
        float frac = s.total ? (float)s.done / s.total : 0;
        g.fillRound({cr.x + 16, py, cr.w - 32, 5}, 2.5f, night4);
        if (frac > 0) g.fillRound({cr.x + 16, py, (cr.w - 32) * frac, 5}, 2.5f, pc);
        py += 14;
        std::wstring line = std::to_wstring(s.done) + L"/" + std::to_wstring(s.total) + L" · " + tr(S::OpenShort) + L" " + std::to_wstring(s.open);
        g.text(line, {cr.x + 16, py, cr.w - 32, 20}, Font::Caption, snow2);
        if (s.overdue) g.text(std::wstring(tr(S::OverdueShort)) + L" " + std::to_wstring(s.overdue), {cr.x + 16, py, cr.w - 32, 20}, Font::Caption, overdue, Align::Right);
        py += 24;
        if (s.nextDue.set()) {
            g.icon(Icon::Calendar, {cr.x + 16, py + 3, 13, 13}, snow3, 1.4f);
            g.text(std::wstring(tr(S::NextDue)) + L": " + dateRelative(s.nextDue, a.today), {cr.x + 36, py, cr.w - 52, 20}, Font::Caption, snow2);
        }
        if (p.target.set()) g.text(std::wstring(tr(S::TargetDate)) + L" " + dateShort(p.target), {cr.x + 16, py, cr.w - 32, 20}, Font::Caption, snow3, Align::Right);
        py += 26;
        auto mem = a.st.members(p.id);
        std::vector<std::pair<std::wstring, Color>> ppl;
        for (auto& m : mem) ppl.push_back({a.personInitials(m.first), a.personColor(m.first)});
        avatarStack(c, cr.x + 16, py + 10, 10, ppl, 6);
        auto links = a.st.connectionsOf(p.id);
        if (!links.empty()) {
            g.icon(Icon::Link, {cr.r() - 50, py + 3, 14, 14}, snow3, 1.5f);
            g.text(std::to_wstring(links.size()), {cr.r() - 32, py, 20, 20}, Font::Caption, snow3);
        }
        if (c.draggingId(id)) g.popOpacity();
        if (over) {
            c.cursor = Cursor::Hand;
            if (c.dragSource(id, cr, DragProject, p.id, true)) { a.dragLabel = p.name; a.dragColor = pc; }
            if (c.rightClicked(cr)) {
                c.in.rpressed = false;
                std::vector<MenuItem> m{{tr(S::Open), 1, Icon::ArrowRight}, {tr(S::Edit), 2, Icon::Pencil},
                                        {p.status == ProjectStatus::Archived ? tr(S::Unarchive) : tr(S::Archive), 3, Icon::Archive},
                                        MenuItem::sep(), {tr(S::ToTrash), 4, Icon::Trash, red}};
                a.menuTaskId = p.id;
                c.openMenu(makeId("pj-menu"), c.in.mx, c.in.my, std::move(m));
            }
            if (c.clicked(id, cr, true)) a.openProject(p.id);
        }
    }
    c.scrollEnd();
    if (c.dropReleased(DragProject) && dropBefore > 0) {
        double sort = 0;
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i]->id == dropBefore) sort = i ? (list[i - 1]->sort + list[i]->sort) / 2 : list[i]->sort - 1;
        a.st.moveProject(c.drag.payload, sort);
    }
    int cmd = 0;
    if (c.takeMenuResult(makeId("pj-menu"), cmd)) {
        const Project* p = a.st.project(a.menuTaskId);
        if (p) {
            if (cmd == 1) a.openProject(p->id);
            else if (cmd == 2) a.showDialog(makeProjectDialog(a, p));
            else if (cmd == 3) {
                Project after = *p;
                after.status = p->status == ProjectStatus::Archived ? ProjectStatus::Active : ProjectStatus::Archived;
                a.st.saveProject(*p, after);
            } else if (cmd == 4) {
                i64 pid = p->id;
                a.showDialog(makeConfirmDialog(tr(S::ConfirmDelete), tr(S::ConfirmDeleteProject), tr(S::ToTrash), [pid](App& app) {
                    app.st.deleteProject(pid);
                    app.showToast(tr(S::MovedToTrash), true);
                }));
            }
        }
    }
}

// ---------------------------------------------------------------- strategic plan (ADR-0010)

float drawPlanList(App& a, const Rect& r, i64 projectId, i64 connectionId, float scrollOff) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    static int rev = -1;
    static i64 forP = -1, forC = -1;
    static std::vector<PlanItem> items;
    static i64 expanded = 0, editing = 0;
    static std::wstring editText, bodyText, newText;
    static i64 bodyFor = 0;
    if (rev != a.st.rev() || forP != projectId || forC != connectionId) {
        rev = a.st.rev();
        if (forP != projectId || forC != connectionId) { expanded = editing = 0; newText.clear(); }
        forP = projectId;
        forC = connectionId;
        items = a.st.planItems(projectId, connectionId);
    }
    float y = r.y - scrollOff, x = r.x, w = r.w;
    float y0 = y;
    if (items.empty()) {
        g.text(tr(S::PlanEmpty), {x, y + 6, w, 22}, Font::Small, snow3);
        y += 36;
    }
    i64 dropBefore = -1;
    bool dragging = c.dragging(DragPlan);
    for (size_t i = 0; i < items.size(); ++i) {
        PlanItem& p = items[i];
        float indent = p.parentId ? 28 : 0;
        float rowH = p.body.empty() || expanded == p.id ? 40 : 54;
        Rect row{x + indent - 8, y, w - indent + 8, rowH};
        Id id = makeId(p.id, makeId("plan-row"));
        bool over = c.mouseOver(row);
        if (dragging && over && !c.draggingId(id)) { dropBefore = p.id; g.fill({row.x, row.y - 1, row.w, 2}, look.accent); }
        float hv = c.anim(makeId(id, 1), over || expanded == p.id ? 1.0f : 0.0f, 22);
        if (hv > 0.01f) g.fillRound(row, 8, night2.withAlpha(hv));
        if (c.draggingId(id)) g.pushOpacity(0.4f);
        Rect grip{row.x, row.y, 16, 40};
        if (over) g.icon(Icon::Grip, {grip.x + 2, grip.y + 14, 12, 12}, snow3, 1.4f);
        if (c.dragSource(id, grip, DragPlan, p.id, c.mouseOver(grip))) { a.dragLabel = p.title; a.dragColor = planStatusColor(p.status); }
        // status dot: click picks a status
        Color sc = planStatusColor(p.status);
        Rect sr{x + indent + 10, row.y + 10, 20, 20};
        bool overS = c.mouseOver(sr);
        if (p.status == PlanStatus::Done) { g.circle(sr.cx(), sr.cy(), 8, sc); g.icon(Icon::Check, sr.inset(5), night0, 2.2f); }
        else if (p.status == PlanStatus::Dropped) { g.ring(sr.cx(), sr.cy(), 7, sc, 1.5f); g.line(sr.x + 5, sr.cy(), sr.r() - 5, sr.cy(), sc, 1.5f); }
        else g.ring(sr.cx(), sr.cy(), 7, sc, p.status == PlanStatus::InWork ? 3.0f : 1.6f);
        if (overS) { c.cursor = Cursor::Hand; c.tooltip(sr, planStatusName(p.status)); }
        Id sid = makeId(id, 2);
        if (overS && c.clicked(sid, sr, true)) {
            std::vector<DropItem> st;
            for (int k = 0; k < 5; ++k) st.push_back({planStatusName((PlanStatus)k), Icon::None, planStatusColor((PlanStatus)k)});
            c.openList(sid, sr, st, (int)p.status, 180);
        }
        int pick = -1;
        if (c.takeListResult(sid, pick)) { PlanItem after = p; after.status = (PlanStatus)pick; a.st.savePlan(p, after); }
        // title: inline edit
        float tx = sr.r() + 10;
        float metaW = 300;
        Rect tr2{tx, row.y + 6, std::max(60.0f, row.r() - tx - metaW), 28};
        if (editing == p.id) {
            FieldResult fr = textField(c, makeId(id, 3), tr2, editText, L"", {});
            if (fr.submitted || fr.blurred) {
                PlanItem after = p;
                after.title = trim(editText);
                if (!after.title.empty() && after.title != p.title) a.st.savePlan(p, after);
                editing = 0;
                c.focus = 0;
            }
        } else {
            g.text(p.title, tr2, p.parentId ? Font::Body : Font::BodyStrong, p.status == PlanStatus::Done || p.status == PlanStatus::Dropped ? snow3 : snow1);
            if (c.mouseOver(tr2)) c.cursor = Cursor::IBeam;
            if (c.mouseOver(tr2) && c.in.pressed && c.in.dbl) { editing = p.id; editText = p.title; c.requestFocus(makeId(id, 3)); c.consumeMouse(); }
        }
        if (!p.body.empty() && expanded != p.id) g.text(firstLine(p.body, 140), {tx, row.y + 32, tr2.w, 18}, Font::Caption, snow3);
        // meta: horizon, target, progress
        float mx = row.r() - 12;
        if (over) {
            if (iconButton(c, makeId(id, 4), {mx - 28, row.y + 6, 28, 28}, Icon::Trash, snow3, false, 14)) {
                i64 pid = p.id;
                a.st.deletePlan(pid);
                a.showToast(tr(S::MovedToTrash), true);
            }
            if (iconButton(c, makeId(id, 5), {mx - 58, row.y + 6, 28, 28}, Icon::Checklist, snow3, false, 15)) {
                // plan item becomes a task (ADR-0010)
                a.newTask(p.target, p.projectId, p.id, p.title);
            }
            c.tooltip({mx - 58, row.y + 6, 28, 28}, tr(S::PlanToTask));
            if (!p.parentId && iconButton(c, makeId(id, 6), {mx - 88, row.y + 6, 28, 28}, Icon::Plus, snow3, false, 15)) {
                PlanItem n;
                n.projectId = projectId;
                n.connectionId = connectionId;
                n.parentId = p.id;
                n.title = tr(S::Untitled);
                i64 nid = a.st.createPlan(n);
                editing = nid;
                editText = n.title;
                c.requestFocus(makeId(makeId(nid, makeId("plan-row")), 3));
            }
            mx -= 96;
        } else {
            if (p.tasksTotal > 0) {
                std::wstring tt = std::to_wstring(p.tasksDone) + L"/" + std::to_wstring(p.tasksTotal);
                float tw = g.measure(tt, Font::Num) + 20;
                g.icon(Icon::Checklist, {mx - tw, row.y + 13, 13, 13}, snow3, 1.4f);
                g.text(tt, {mx - tw + 17, row.y + 6, tw, 28}, Font::Num, p.tasksDone == p.tasksTotal ? green : snow2);
                mx -= tw + 10;
            }
            if (p.target.set()) {
                std::wstring d = dateShort(p.target);
                float dw = g.measure(d, Font::Caption) + 4;
                g.text(d, {mx - dw, row.y + 6, dw, 28}, Font::Caption, p.target < a.today && p.status < PlanStatus::Done ? overdue : snow2);
                mx -= dw + 10;
            }
            if (p.horizon != Horizon::None) {
                std::wstring hn = horizonName(p.horizon);
                float hw = chipWidth(c, hn);
                chip(c, makeId(id, 7), {mx - hw, row.y + 9, hw, 22}, hn, snow3);
                mx -= hw + 8;
            }
        }
        if (c.draggingId(id)) g.popOpacity();
        // click toggles details
        if (over && editing != p.id && c.clicked(id, row, true)) {
            expanded = expanded == p.id ? 0 : p.id;
            bodyFor = 0;
        }
        y += rowH;
        if (expanded == p.id) {
            float ex = tx, ew = row.r() - tx - 12;
            if (bodyFor != p.id) { bodyFor = p.id; bodyText = p.body; }
            AreaOpts ao;
            ao.minH = 60;
            ao.font = Font::Small;
            AreaResult ar = textArea(c, makeId(id, 8), {ex, y, ew, 0}, bodyText, tr(S::DescriptionPh), ao);
            if (ar.blurred || ar.submitted) {
                if (bodyText != p.body) { PlanItem after = p; after.body = bodyText; a.st.savePlan(p, after); }
            }
            y += ar.height + 8;
            g.text(tr(S::HorizonLabel), {ex, y, 90, 30}, Font::Caption, snow3);
            std::vector<std::wstring> hz;
            for (int k = 0; k < 5; ++k) hz.push_back(horizonName((Horizon)k));
            int nh = segmented(c, makeId(id, 9), {ex + 90, y, std::min(ew - 90, 440.0f), 30}, hz, (int)p.horizon, look.accent);
            if (nh != (int)p.horizon) { PlanItem after = p; after.horizon = (Horizon)nh; a.st.savePlan(p, after); }
            y += 38;
            g.text(tr(S::TargetDate), {ex, y, 90, 34}, Font::Caption, snow3);
            Date d = p.target;
            if (dateField(c, makeId(id, 10), {ex + 90, y, 200, 34}, d, a.prefs.fdow, tr(S::NoDate))) { PlanItem after = p; after.target = d; a.st.savePlan(p, after); }
            y += 46;
            // tasks created from this item
            TaskQuery q;
            q.planItemId = p.id;
            auto tasks = a.st.queryTasks(q);
            for (auto& t : tasks) {
                drawTaskRow(a, {ex - 6, y, ew + 6, 46}, t, makeId(t.id, makeId(id, 11)), true, false);
                y += 48;
            }
            y += 8;
        }
    }
    if (dragging && c.dropReleased(DragPlan) && c.mouseOver({r.x - 8, r.y - scrollOff, r.w + 8, y - (r.y - scrollOff)})) {
        i64 mid = c.drag.payload;
        if (dropBefore > 0 && dropBefore != mid) {
            for (size_t i = 0; i < items.size(); ++i)
                if (items[i].id == dropBefore) {
                    double sort = i && items[i - 1].parentId == items[i].parentId ? (items[i - 1].sort + items[i].sort) / 2 : items[i].sort - 1;
                    a.st.movePlan(mid, sort, items[i].parentId);
                }
        }
    }
    // new item
    FieldOpts fo;
    fo.icon = Icon::Plus;
    FieldResult fr = textField(c, makeId(projectId * 31 + connectionId, makeId("plan-new")), {x, y + 8, w, 36}, newText, tr(S::PlanItemPh), fo);
    if (fr.submitted && !trim(newText).empty()) {
        PlanItem n;
        n.projectId = projectId;
        n.connectionId = connectionId;
        n.title = trim(newText);
        n.status = PlanStatus::Planned;
        a.st.createPlan(n);
        newText.clear();
        c.requestFocus(makeId(projectId * 31 + connectionId, makeId("plan-new")));
    }
    y += 60;
    return y - y0;
}

// ---------------------------------------------------------------- project page

namespace {

struct ProjState {
    i64 id = 0;
    int rev = -1;
    ProjectStats stats;
    std::vector<Task> tasks;
    std::vector<Activity> acts;
    std::vector<Note> notes;
    std::vector<std::pair<i64, std::wstring>> members;
    NoteGridState grid;
    bool onlyProjectNotes = false;
    int period = 0;      // journal: 0 all, 1 this month, 2 last month, 3 last 7 days
    bool keyOnly = false;
    bool showClosed = false;
};
ProjState P_;

void loadProject(App& a, i64 id) {
    P_.id = id;
    P_.rev = a.st.rev();
    P_.stats = a.st.projectStats(id, a.today);
    TaskQuery q;
    q.projectId = id;
    P_.tasks = a.st.queryTasks(q);
    ActivityQuery aq;
    aq.projectId = id;
    aq.keyOnly = P_.keyOnly;
    aq.limit = 1000;
    if (P_.period == 1) { aq.from = a.today.firstOfMonth(); aq.to = a.today; }
    else if (P_.period == 2) { aq.from = a.today.firstOfMonth().addMonths(-1); aq.to = a.today.firstOfMonth().addDays(-1); }
    else if (P_.period == 3) { aq.from = a.today.addDays(-6); aq.to = a.today; }
    P_.acts = a.st.activities(aq);
    NoteQuery nq;
    nq.projects = {id};
    nq.projectsIncludeTasks = !P_.onlyProjectNotes;
    P_.notes = a.st.queryNotes(nq);
    P_.members = a.st.members(id);
}

void statCard(App& a, const Rect& r, const std::wstring& label, int v, Color col) {
    card(a.ctx, r, night2);
    a.gfx.text(std::to_wstring(v), {r.x + 16, r.y + 10, r.w - 32, 36}, Font::Big, col);
    a.gfx.text(label, {r.x + 16, r.y + 48, r.w - 32, 20}, Font::Caption, snow3);
}

}  // namespace

void App::exportProjectMd(i64 projectId) { showDialog(makeMdExportDialog(*this, projectId)); }

void drawProjectPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    const Project* pp = a.st.project(a.nav.id);
    if (!pp) { drawEmpty(a, r, Icon::Folder, tr(S::ErrNotFound), L""); return; }
    Project p = *pp;
    if (P_.id != p.id || P_.rev != a.st.rev()) loadProject(a, p.id);
    if (p.deleted) {
        drawEmpty(a, r, Icon::Trash, tr(S::MovedToTrash), p.name);
        if (button(c, makeId("pp-restore"), {r.cx() - 80, r.cy() + 80, 160, 36}, tr(S::Restore), Btn::Primary, Icon::Return)) a.st.restoreProject(p.id);
        return;
    }
    const float pad = 28;
    Color pc = palette(p.color);
    // header
    Rect hdr{r.x + pad, r.y + 18, r.w - 2 * pad, 56};
    iconBadge(c, {hdr.x, hdr.y, 52, 52}, p.icon, pc, 0.46f);
    g.text(p.name, {hdr.x + 66, hdr.y + 2, hdr.w - 520, 30}, Font::Title, snow1);
    float sx = hdr.x + 66;
    auto subChip = [&](const std::wstring& t, Color col, Icon ic = Icon::None) {
        float w = chipWidth(c, t, ic);
        chip(c, makeId(t, makeId("pp-sub")), {sx, hdr.y + 34, w, 22}, t, col, ic);
        sx += w + 6;
    };
    if (!p.key.empty()) subChip(p.key, pc);
    subChip(projectStatusName(p.status), p.status == ProjectStatus::Active ? green : snow3);
    if (p.personal) subChip(tr(S::PersonalShort), purple, Icon::Home);
    if (p.target.set()) subChip(std::wstring(tr(S::TargetDate)) + L" " + dateShort(p.target), p.target < a.today ? overdue : snow3, Icon::Flag);
    float bx = hdr.r();
    if (iconButton(c, makeId("pp-menu"), {bx - 34, hdr.y + 2, 32, 32}, Icon::Dots, snow2, false, 18)) {
        std::vector<MenuItem> m{{tr(S::Edit), 1, Icon::Pencil},
                                {tr(S::LinkProject), 2, Icon::Link},
                                {tr(S::ExportMd), 3, Icon::FileMd},
                                {p.status == ProjectStatus::Archived ? tr(S::Unarchive) : tr(S::Archive), 4, Icon::Archive},
                                MenuItem::sep(),
                                {tr(S::ToTrash), 5, Icon::Trash, red}};
        c.openMenu(makeId("pp-menu-m"), bx - 34, hdr.y + 36, std::move(m));
    }
    int cmd = 0;
    if (c.takeMenuResult(makeId("pp-menu-m"), cmd)) {
        if (cmd == 1) a.showDialog(makeProjectDialog(a, pp));
        else if (cmd == 2) a.showDialog(makeConnectionDialog(a, nullptr, p.id));
        else if (cmd == 3) a.exportProjectMd(p.id);
        else if (cmd == 4) {
            Project after = p;
            after.status = p.status == ProjectStatus::Archived ? ProjectStatus::Active : ProjectStatus::Archived;
            a.st.saveProject(p, after);
        } else if (cmd == 5) {
            i64 pid = p.id;
            a.showDialog(makeConfirmDialog(tr(S::ConfirmDelete), tr(S::ConfirmDeleteProject), tr(S::ToTrash), [pid](App& app) {
                app.st.deleteProject(pid);
                app.goBack();
                app.showToast(tr(S::MovedToTrash), true);
            }));
        }
    }
    bx -= 42;
    float tw = buttonWidth(c, tr(S::AddTask), Icon::Plus);
    if (button(c, makeId("pp-task"), {bx - tw, hdr.y + 2, tw, 34}, tr(S::AddTask), Btn::Primary, Icon::Plus)) a.newTask({}, p.id);
    bx -= tw + 8;
    float ew = buttonWidth(c, tr(S::ExportMd), Icon::FileMd);
    if (button(c, makeId("pp-md"), {bx - ew, hdr.y + 2, ew, 34}, tr(S::ExportMd), Btn::Secondary, Icon::FileMd)) a.exportProjectMd(p.id);
    // tabs
    S tabs[] = {S::TabOverview, S::TabTasks, S::TabPlan, S::TabNotes, S::TabJournal, S::TabMembers};
    float tx = hdr.x, ty = hdr.b() + 14;
    int& tab = a.nav.tab;
    for (int k = 0; k < 6; ++k) {
        std::wstring label = tr(tabs[k]);
        if (k == 1) label += L" " + std::to_wstring(P_.stats.total);
        if (k == 3 && !P_.notes.empty()) label += L" " + std::to_wstring(P_.notes.size());
        float w = g.measure(label, Font::BodyStrong) + 28;
        Rect tr2{tx, ty, w, 36};
        bool sel = tab == k;
        if (hoverArea(c, makeId((int64_t)k, makeId("pp-tab")), tr2, 8, night2, false)) tab = k;
        g.text(label, tr2, Font::BodyStrong, sel ? snow1 : snow3, Align::Center);
        if (sel) g.fillRound({tr2.x + 12, tr2.b() - 2, tr2.w - 24, 2.5f}, 1.2f, pc);
        tx += w + 4;
    }
    g.fill({r.x + pad, ty + 37, r.w - 2 * pad, 1}, hairline);
    Rect body{r.x + pad, ty + 46, r.w - 2 * pad, r.b() - ty - 50};
    if (tab == 0) {
        // overview: stats, description, next tasks, key dates; side: links, members, recent
        static float h = 600;
        float off = c.scrollBegin(makeId("pp-ov"), {body.x - 6, body.y, body.w + 12, body.h}, h);
        float y = body.y + 6 - off, y0 = y;
        bool two = body.w > 900;
        float mw = two ? body.w - 340 : body.w;
        float cw = (mw - 3 * 12) / 4;
        statCard(a, {body.x, y, cw, 76}, tr(S::Total), P_.stats.total, snow1);
        statCard(a, {body.x + (cw + 12), y, cw, 76}, tr(S::StDone), P_.stats.done, green);
        statCard(a, {body.x + 2 * (cw + 12), y, cw, 76}, tr(S::StActive), P_.stats.active, frost);
        statCard(a, {body.x + 3 * (cw + 12), y, cw, 76}, tr(S::OverdueShort), P_.stats.overdue, P_.stats.overdue ? overdue : snow3);
        y += 92;
        float frac = P_.stats.total ? (float)P_.stats.done / P_.stats.total : 0;
        sectionLabel(c, {body.x, y, mw, 20}, std::wstring(tr(S::Progress)) + L" · " + std::to_wstring((int)std::round(frac * 100)) + L"%");
        y += 24;
        g.fillRound({body.x, y, mw, 6}, 3, night4);
        if (frac > 0) g.fillRound({body.x, y, mw * frac, 6}, 3, pc);
        y += 24;
        if (!p.description.empty()) {
            sectionLabel(c, {body.x, y, mw, 20}, tr(S::Description));
            y += 26;
            y += drawMarkdown(c, makeId("pp-desc"), {body.x, y, mw, 0}, p.description, snow1) + 18;
        }
        sectionLabel(c, {body.x, y, mw, 20}, tr(S::NextTasks));
        y += 26;
        int shown = 0;
        std::vector<const Task*> open;
        for (auto& t : P_.tasks) if (!t.closed()) open.push_back(&t);
        std::stable_sort(open.begin(), open.end(), [](const Task* x, const Task* y2) {
            if (x->due.set() != y2->due.set()) return x->due.set();
            return x->due < y2->due;
        });
        for (auto* t : open) {
            if (shown++ >= 8) break;
            drawTaskRow(a, {body.x - 6, y, mw + 6, 46}, *t, makeId(t->id, makeId("pp-next")), true, false);
            y += 48;
        }
        if (open.empty()) { g.text(tr(S::NoTasks), {body.x, y, mw, 22}, Font::Small, snow3); y += 28; }
        y += 14;
        std::vector<const Task*> ms;
        for (auto& t : P_.tasks) if (t.milestone) ms.push_back(&t);
        if (!ms.empty()) {
            sectionLabel(c, {body.x, y, mw, 20}, tr(S::KeyDates));
            y += 26;
            for (auto* t : ms) {
                g.icon(Icon::Diamond, {body.x, y + 4, 14, 14}, t->closed() ? green : pc, 1.8f);
                g.text(t->due.set() ? dateShort(t->due) : std::wstring(L"—"), {body.x + 22, y, 90, 22}, Font::Small, t->overdue(a.today) ? overdue : snow2);
                Rect tr2{body.x + 116, y, mw - 116, 22};
                bool o = c.mouseOver(tr2);
                g.text(t->title, tr2, Font::Small, o ? look.accent : snow1);
                if (o) c.cursor = Cursor::Hand;
                if (o && c.clicked(makeId(t->id, makeId("pp-ms")), tr2, true)) a.openTask(t->id);
                y += 26;
            }
        }
        float ly = two ? body.y + 6 - off : y + 20;
        float lx = two ? body.r() - 316 : body.x, lw = two ? 316 : mw;
        // links (ADR-0010)
        sectionLabel(c, {lx, ly, lw, 20}, tr(S::TabLinks));
        if (iconButton(c, makeId("pp-addlink"), {lx + lw - 28, ly - 4, 28, 28}, Icon::Plus, snow2, false, 15)) a.showDialog(makeConnectionDialog(a, nullptr, p.id));
        ly += 28;
        for (i64 cid : a.st.connectionsOf(p.id)) {
            const Connection* cn = a.st.connection(cid);
            if (!cn) continue;
            Rect lr{lx - 6, ly, lw + 6, 52};
            bool o = c.mouseOver(lr);
            if (o) g.fillRound(lr, 8, night2);
            g.icon(Icon::Link, {lx, ly + 8, 15, 15}, palette(cn->color), 1.6f);
            g.text(cn->name, {lx + 24, ly + 4, lw - 24, 22}, Font::BodyStrong, snow1);
            std::wstring others;
            for (i64 op : cn->projects) if (op != p.id) others += (others.empty() ? L"" : L", ") + a.st.projectName(op);
            g.text(others, {lx + 24, ly + 26, lw - 24, 20}, Font::Caption, snow3);
            if (o) c.cursor = Cursor::Hand;
            if (o && c.clicked(makeId(cid, makeId("pp-link")), lr, true)) a.openConnection(cid);
            ly += 56;
        }
        if (a.st.connectionsOf(p.id).empty()) { g.text(tr(S::EmptyLinksTitle), {lx, ly, lw, 20}, Font::Small, snow3); ly += 28; }
        ly += 12;
        sectionLabel(c, {lx, ly, lw, 20}, tr(S::TabMembers));
        ly += 28;
        if (p.ownerId) { drawPersonChipLine(a, lx, ly + 11, p.ownerId, tr(S::Owner)); ly += 28; }
        for (auto& m : P_.members) {
            if (m.first == p.ownerId) continue;
            drawPersonChipLine(a, lx, ly + 11, m.first, m.second);
            ly += 28;
        }
        ly += 12;
        sectionLabel(c, {lx, ly, lw, 20}, tr(S::RecentEvents));
        ly += 28;
        size_t n = std::min<size_t>(P_.acts.size(), 8);
        for (size_t i = 0; i < n; ++i) {
            std::wstring text = activityLine(a, P_.acts[i]);
            float th = g.wrappedHeight(text, Font::Caption, lw);
            g.text(dateShort(P_.acts[i].localDate), {lx, ly, lw, 16}, Font::Tiny, snow3);
            g.textWrapped(text, {lx, ly + 16, lw, th + 2}, Font::Caption, snow2);
            ly += th + 24;
        }
        float nh = std::max(y, ly) - y0 + 40;
        if (std::fabs(nh - h) > 1) { h = nh; c.repaint = true; }
        c.scrollEnd();
    } else if (tab == 1) {
        // tasks grouped by status
        bool sc = P_.showClosed;
        float cw = g.measure(tr(S::ShowClosed), Font::Body) + 30;
        if (checkbox(c, makeId("pp-closed"), {body.r() - cw, body.y - 2, cw, 30}, sc, tr(S::ShowClosed), look.accent)) P_.showClosed = sc;
        Rect list{body.x - 6, body.y + 34, body.w + 12, body.h - 34};
        std::map<double, std::vector<const Task*>> byStatus;
        for (auto& t : P_.tasks) {
            if (t.closed() && !P_.showClosed) continue;
            const TaskStatus* s = a.st.status(t.statusId);
            byStatus[s ? s->sort : 0].push_back(&t);
        }
        float h = 20;
        for (auto& [k, v] : byStatus) h += 36 + v.size() * 48.0f;
        float off = c.scrollBegin(makeId("pp-tasks"), list, h + 60);
        float y = list.y + 4 - off;
        for (auto& [k, v] : byStatus) {
            const Task& t0 = *v[0];
            g.circle(list.x + 12, y + 14, 4.5f, a.statusColor(t0.statusId));
            sectionLabel(c, {list.x + 24, y + 4, list.w, 20}, a.st.statusName(t0.statusId) + L" · " + std::to_wstring(v.size()));
            y += 32;
            for (auto* t : v) {
                drawTaskRow(a, {list.x + 6, y, list.w - 12, 46}, *t, makeId(t->id, makeId("pp-t")), true, false);
                y += 48;
            }
            y += 4;
        }
        if (byStatus.empty()) g.text(tr(S::NoTasks), {list.x + 6, y, list.w, 24}, Font::Small, snow3);
        c.scrollEnd();
    } else if (tab == 2) {
        static float h = 400;
        Rect view{body.x - 8, body.y, body.w + 16, body.h};
        float off = c.scrollBegin(makeId("pp-plan"), view, h);
        float nh = drawPlanList(a, {body.x + 8, body.y + 4, std::min(body.w - 16, 980.0f), 0}, p.id, 0, off) + 20;
        // synergy goals from links (ADR-0010)
        float y = body.y + 4 - off + nh;
        auto links = a.st.connectionsOf(p.id);
        if (!links.empty()) {
            sectionLabel(c, {body.x + 8, y, body.w, 20}, tr(S::SynergiesFromLinks));
            y += 28;
            for (i64 cid : links) {
                auto items = a.st.planItems(0, cid);
                const Connection* cn = a.st.connection(cid);
                for (auto& it : items) {
                    g.icon(Icon::Link, {body.x + 10, y + 5, 13, 13}, cn ? palette(cn->color) : snow3, 1.5f);
                    g.circle(body.x + 34, y + 11, 4, planStatusColor(it.status));
                    Rect tr2{body.x + 46, y, body.w - 60, 22};
                    bool o = c.mouseOver(tr2);
                    g.text(it.title + (cn ? L"  ·  " + cn->name : L""), tr2, Font::Small, o ? look.accent : snow2);
                    if (o) c.cursor = Cursor::Hand;
                    if (o && c.clicked(makeId(it.id, makeId("pp-syn")), tr2, true)) a.openConnection(cid);
                    y += 26;
                }
            }
            nh += 40 + 26 * 6;
        }
        if (std::fabs(nh - h) > 1) { h = nh; c.repaint = true; }
        c.scrollEnd();
    } else if (tab == 3) {
        bool only = P_.onlyProjectNotes;
        float cw = g.measure(tr(S::OnlyProjectNotes), Font::Body) + 30;
        if (checkbox(c, makeId("pp-onlyn"), {body.x, body.y - 2, cw, 30}, only, tr(S::OnlyProjectNotes), look.accent)) { P_.onlyProjectNotes = only; P_.rev = -1; }
        float nw = buttonWidth(c, tr(S::NoteNew), Icon::Plus);
        if (button(c, makeId("pp-newnote"), {body.r() - nw, body.y - 4, nw, 34}, tr(S::NoteNew), Btn::Secondary, Icon::Plus)) a.newNote(0, p.id, {});
        float ew = buttonWidth(c, tr(S::ExportMd), Icon::FileMd);
        if (button(c, makeId("pp-notesmd"), {body.r() - nw - ew - 8, body.y - 4, ew, 34}, tr(S::ExportMd), Btn::Ghost, Icon::FileMd))
            a.exportNotesMd(P_.notes, p.name + L": " + tr(S::Notes));
        Rect grid{body.x - 6, body.y + 38, body.w + 12, body.h - 38};
        if (P_.notes.empty()) drawEmpty(a, grid, Icon::Note, tr(S::EmptyNotesTitle), tr(S::EmptyNotesHint));
        else drawNoteGrid(a, grid, P_.notes, P_.grid, makeId(p.id, makeId("pp-notes")), true);
    } else if (tab == 4) {
        // journal (ADR-0011): who did what, who was responsible, what was approved
        std::vector<std::wstring> periods{tr(S::AllTime), tr(S::ThisMonth), tr(S::LastMonth), tr(S::Last7Days)};
        float pw = 0;
        for (auto& pl : periods) pw += g.measure(pl, Font::Caption) + 34;
        int np = segmented(c, makeId("pp-period"), {body.x, body.y - 4, pw, 32}, periods, P_.period, look.accent);
        if (np != P_.period) { P_.period = np; P_.rev = -1; }
        bool ko = P_.keyOnly;
        float kw = g.measure(tr(S::KeyEventsOnly), Font::Body) + 30;
        if (checkbox(c, makeId("pp-key"), {body.x + pw + 16, body.y - 4, kw, 32}, ko, tr(S::KeyEventsOnly), look.accent)) { P_.keyOnly = ko; P_.rev = -1; }
        float ew = buttonWidth(c, tr(S::ExportMd), Icon::FileMd);
        if (button(c, makeId("pp-jmd"), {body.r() - ew, body.y - 4, ew, 34}, tr(S::ExportMd), Btn::Secondary, Icon::FileMd)) a.exportProjectMd(p.id);
        Rect list{body.x, body.y + 40, std::min(body.w, 900.0f), body.h - 40};
        if (P_.acts.empty()) { g.text(tr(S::JournalEmpty), {list.x, list.y + 10, list.w, 24}, Font::Small, snow3); return; }
        static float h = 600;
        float off = c.scrollBegin(makeId("pp-journal"), {list.x - 4, list.y, list.w + 8, list.h}, h);
        float y = list.y + 4 - off, y0 = y;
        drawHistory(a, {list.x, list.y, list.w, list.h}, P_.acts, y, true);
        float nh = y - y0 + 30;
        if (std::fabs(nh - h) > 1) { h = nh; c.repaint = true; }
        c.scrollEnd();
    } else if (tab == 5) {
        // members
        float y = body.y;
        static std::vector<i64> ids;
        std::vector<i64> sel;
        for (auto& m : P_.members) sel.push_back(m.first);
        Id addId = makeId("pp-addm");
        float aw = buttonWidth(c, tr(S::AddPerson), Icon::Plus);
        Rect ab{body.x, y, aw, 34};
        if (button(c, addId, ab, tr(S::AddPerson), Btn::Secondary, Icon::Plus)) c.openMulti(addId, ab, peopleDrop(a, sel, ids), true, 280);
        peopleDrop(a, sel, ids);
        int idx = -1;
        if (c.takeMultiToggle(addId, idx) && idx >= 0 && idx < (int)ids.size()) {
            if (std::find(sel.begin(), sel.end(), ids[idx]) != sel.end()) a.st.removeMember(p.id, ids[idx]);
            else a.st.addMember(p.id, ids[idx]);
            std::vector<i64> ns;
            for (auto& m : a.st.members(p.id)) ns.push_back(m.first);
            c.updateMultiItems(addId, peopleDrop(a, ns, ids));
        }
        std::wstring created;
        if (c.takeMultiCreate(addId, created)) {
            Person np;
            np.name = created;
            np.initials = initialsOf(created);
            np.color = (int)(a.st.people.size() * 5 % 16);
            i64 pid = a.st.createPerson(np);
            if (pid) a.st.addMember(p.id, pid);
        }
        y += 50;
        if (P_.members.empty()) g.text(tr(S::NoMembers), {body.x, y, body.w, 24}, Font::Small, snow3);
        static std::wstring roleBuf;
        static i64 roleFor = 0;
        for (auto& m : P_.members) {
            const Person* pe = a.st.person(m.first);
            if (!pe) continue;
            Rect row{body.x - 8, y, std::min(body.w, 760.0f) + 16, 46};
            bool o = c.mouseOver(row);
            if (o) g.fillRound(row, 8, night2);
            avatar(c, body.x + 16, y + 23, 15, pe->initials, palette(pe->color));
            Rect nr{body.x + 42, y + 4, 240, 20};
            g.text(pe->name + (pe->id == p.ownerId ? L"  ·  " + std::wstring(tr(S::Owner)) : L""), nr, Font::BodyStrong, snow1);
            g.text(pe->title, {body.x + 42, y + 24, 240, 18}, Font::Caption, snow3);
            Id rid = makeId(m.first, makeId("pp-role"));
            std::wstring local = m.second;
            std::wstring& text = roleFor == m.first ? roleBuf : local;
            FieldOpts fo;
            fo.flat = true;
            fo.font = Font::Small;
            FieldResult fr = textField(c, rid, {body.x + 300, y + 8, 300, 30}, text, tr(S::FieldRole), fo);
            if (fr.focused && roleFor != m.first) { roleFor = m.first; roleBuf = m.second; }
            if ((fr.blurred || fr.submitted) && roleFor == m.first) {
                if (trim(roleBuf) != m.second) a.st.setMemberRole(p.id, m.first, trim(roleBuf));
                roleFor = 0;
                if (fr.submitted) c.focus = 0;
            }
            if (o && iconButton(c, makeId(m.first, makeId("pp-rm")), {row.r() - 40, y + 8, 30, 30}, Icon::Close, snow3, false, 14)) a.st.removeMember(p.id, m.first);
            if (o && c.clicked(makeId(m.first, makeId("pp-mrow")), nr, c.mouseOver(nr))) a.openPerson(m.first);
            y += 50;
        }
    }
}

}  // namespace zn
