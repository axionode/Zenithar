// Task page: detail level 3 (ADR-0006, ADR-0008). Properties on the right, content blocks on the left.
#include <algorithm>
#include <cmath>

#include "app/app.h"
#include "core/recurrence.h"

namespace zn {

using namespace ui;
using namespace ui::theme;

namespace {

struct TaskPageState {
    i64 id = 0;
    int rev = -1;
    Task t;                         // as stored
    std::wstring title, desc, waiting, time;
    bool titleDirty = false, descDirty = false, waitDirty = false;
    double lastEdit = 0;
    std::vector<TaskPerson> people;
    std::vector<ChecklistItem> checks;
    std::vector<Approval> approvals;
    std::vector<Activity> acts;
    std::vector<Note> notes;
    std::vector<PlanItem> plans;
    Recurrence rec;
    bool hasRec = false;
    std::wstring newCheck;
    i64 editingCheck = 0;
    std::wstring checkText;
    bool descEditing = false;
    bool historyAll = false;
};
TaskPageState S_;

void flush(App& a) {
    if (!S_.id) return;
    Task cur;
    if (!a.st.getTask(S_.id, cur)) return;
    Task after = cur;
    bool any = false;
    if (S_.titleDirty) { std::wstring t = trim(S_.title); if (!t.empty() && t != cur.title) { after.title = t; any = true; } }
    if (S_.descDirty && S_.desc != cur.description) { after.description = S_.desc; any = true; }
    if (S_.waitDirty && S_.waiting != cur.waitingFor) { after.waitingFor = trim(S_.waiting); any = true; }
    S_.titleDirty = S_.descDirty = S_.waitDirty = false;
    if (any) a.st.saveTask(cur, after);
}

void reload(App& a, i64 id) {
    bool sameTask = S_.id == id;
    S_.id = id;
    S_.rev = a.st.rev();
    if (!a.st.getTask(id, S_.t)) { S_.id = 0; return; }
    if (!sameTask || !S_.titleDirty) S_.title = S_.t.title;
    if (!sameTask || !S_.descDirty) S_.desc = S_.t.description;
    if (!sameTask || !S_.waitDirty) S_.waiting = S_.t.waitingFor;
    S_.time = S_.t.dueTime;
    S_.people = a.st.taskPeople(id);
    S_.checks = a.st.checklist(id);
    S_.approvals = a.st.approvals(id);
    ActivityQuery q;
    q.byEntity = true;
    q.entity = Entity::Task;
    q.entityId = id;
    q.limit = 300;
    S_.acts = a.st.activities(q);
    S_.notes = notesFor(a, id, 0, {});
    S_.plans = S_.t.projectId ? a.st.planItems(S_.t.projectId, 0) : std::vector<PlanItem>{};
    S_.hasRec = S_.t.recurrenceId && a.st.getRecurrence(S_.t.recurrenceId, S_.rec);
    if (!sameTask) {
        S_.newCheck.clear();
        S_.editingCheck = 0;
        S_.descEditing = false;
        S_.historyAll = false;
    }
}

void save(App& a, const Task& after) { a.st.saveTask(S_.t, after); }

std::wstring recText(const RecRule& r) {
    std::wstring s;
    switch (r.freq) {
        case Freq::Day: s = tr(S::FreqDay); break;
        case Freq::Week: s = tr(S::FreqWeek); break;
        case Freq::Month: s = tr(S::FreqMonth); break;
        case Freq::Year: s = tr(S::FreqYear); break;
    }
    if (r.interval > 1) s = std::wstring(tr(S::RepeatEvery)) + L" " + std::to_wstring(r.interval) + L" · " + s;
    if (r.freq == Freq::Week && r.weekdays) {
        s += L":";
        for (int i = 0; i < 7; ++i) if (r.weekdays & (1u << i)) s += L" " + weekdayShort(i);
    }
    if (r.until.set()) s += L" · " + std::wstring(tr(S::RepeatUntil)) + L" " + dateShort(r.until);
    return s;
}

// "9", "9:5", "09:30", "930" -> "09:30"; empty when not a time
std::wstring normalizeTime(const std::wstring& in) {
    std::wstring v = trim(in);
    int hh = -1, mm = 0, cur = 0, digits = 0;
    bool colon = false;
    for (wchar_t ch : v) {
        if (ch >= L'0' && ch <= L'9') { cur = cur * 10 + (ch - L'0'); ++digits; }
        else if ((ch == L':' || ch == L'.') && !colon) { hh = cur; cur = 0; colon = true; digits = 0; }
        else return L"";
    }
    if (colon) mm = cur;
    else if (digits >= 3) { hh = cur / 100; mm = cur % 100; }
    else hh = cur;
    if (v.empty() || hh < 0 || hh > 23 || mm < 0 || mm > 59) return L"";
    return pad2(hh) + L":" + pad2(mm);
}

// one labelled property row; returns the control rect
Rect propRow(App& a, float x, float& y, float w, const std::wstring& label, float h = 34) {
    a.gfx.text(label, {x, y, 110, h}, Font::Small, snow3);
    Rect r{x + 116, y, w - 116, h};
    y += h + 8;
    return r;
}

void drawPeopleBlock(App& a, float x, float& y, float w) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    Task& t = S_.t;
    sectionLabel(c, {x, y, w, 20}, tr(S::Participants));
    y += 28;
    // responsible (single)
    {
        Rect rr = propRow(a, x, y, w, tr(S::RoleResponsible));
        int sel = 0, k = 1;
        auto items = a.personItems(true);
        std::vector<i64> ids{0};
        for (auto& p : a.st.people) if (!p.archived) { if (p.id == t.responsibleId) sel = k; ids.push_back(p.id); ++k; }
        if (dropdown(c, makeId("tp-resp"), rr, items, sel, tr(S::NoResponsible))) {
            auto people = S_.people;
            people.erase(std::remove_if(people.begin(), people.end(), [](const TaskPerson& p) { return p.role == Role::Responsible; }), people.end());
            if (ids[sel]) {
                people.erase(std::remove_if(people.begin(), people.end(), [&](const TaskPerson& p) { return p.personId == ids[sel]; }), people.end());
                people.insert(people.begin(), {ids[sel], Role::Responsible, L""});
            }
            a.st.setPeople(t.id, people);
        }
    }
    // executors, approvers, observers with assignments ("who does what", ADR-0008)
    Role roles[] = {Role::Executor, Role::Approver, Role::Observer};
    S labels[] = {S::RoleExecutors, S::RoleApprover, S::RoleObservers};
    for (int ri = 0; ri < 3; ++ri) {
        Role role = roles[ri];
        std::vector<i64> sel;
        for (auto& p : S_.people) if (p.role == role) sel.push_back(p.personId);
        g.text(tr(labels[ri]), {x, y, 110, 30}, Font::Small, snow3);
        Id addId = makeId((int64_t)ri, makeId("tp-addp"));
        static std::vector<i64> ids[3];
        Rect ab{x + w - 30, y, 30, 30};
        if (iconButton(c, addId, ab, Icon::Plus, snow2, false, 15)) c.openMulti(addId, ab, peopleDrop(a, sel, ids[ri]), true, 280);
        peopleDrop(a, sel, ids[ri]);
        std::vector<i64> before = sel;
        bool changed = takeMulti(a, addId, ids[ri], sel);
        std::wstring created;
        if (c.takeMultiCreate(addId, created)) {
            Person p;
            p.name = created;
            p.initials = initialsOf(created);
            p.color = (int)(a.st.people.size() * 5 % 16);
            i64 pid = a.st.createPerson(p);
            if (pid) { sel.push_back(pid); changed = true; }
        }
        if (changed) {
            auto people = S_.people;
            for (i64 pid : before)
                if (std::find(sel.begin(), sel.end(), pid) == sel.end())
                    people.erase(std::remove_if(people.begin(), people.end(), [&](const TaskPerson& p) { return p.personId == pid && p.role == role; }), people.end());
            for (i64 pid : sel)
                if (std::find(before.begin(), before.end(), pid) == before.end()) {
                    people.erase(std::remove_if(people.begin(), people.end(), [&](const TaskPerson& p) { return p.personId == pid; }), people.end());
                    people.push_back({pid, role, L""});
                }
            a.st.setPeople(t.id, people);
            c.updateMultiItems(addId, peopleDrop(a, sel, ids[ri]));
        }
        if (sel.empty()) { g.text(L"—", {x + 116, y, 60, 30}, Font::Small, snow3); y += 34; continue; }
        for (auto& p : S_.people) {
            if (p.role != role) continue;
            const Person* pp = a.st.person(p.personId);
            if (!pp) continue;
            Rect row{x + 116, y, w - 150, 30};
            avatar(c, row.x + 11, row.cy(), 11, pp->initials, palette(pp->color));
            Rect nr{row.x + 28, row.y, row.w - 28, 30};
            bool overN = c.mouseOver({nr.x, nr.y, std::min(nr.w, g.measure(pp->name, Font::Small) + 4), 30});
            g.text(pp->name, nr, Font::Small, overN ? look.accent : snow1);
            if (overN) c.cursor = Cursor::Hand;
            if (overN && c.clicked(makeId(p.personId, makeId("tp-pn")), nr, true)) { a.openPerson(p.personId); return; }
            y += 30;
            if (role == Role::Executor) {
                // assignment: what this person does
                Id aid = makeId(p.personId, makeId("tp-asg"));
                static std::wstring buf;
                static Id bufFor = 0;
                if (c.focus != aid && bufFor == aid) bufFor = 0;
                std::wstring local = p.assignment;
                std::wstring& text = (bufFor == aid) ? buf : local;
                FieldOpts fo;
                fo.font = Font::Caption;
                fo.flat = true;
                fo.textColor = snow2;
                FieldResult fr = textField(c, aid, {row.x + 24, y - 2, row.w - 24, 24}, text, tr(S::AssignmentPh), fo);
                if (fr.focused && bufFor != aid) { bufFor = aid; buf = p.assignment; }
                if ((fr.blurred || fr.submitted) && bufFor == aid) {
                    auto people = S_.people;
                    for (auto& q : people) if (q.personId == p.personId && q.role == role) q.assignment = trim(buf);
                    bufFor = 0;
                    a.st.setPeople(t.id, people);
                    if (fr.submitted) c.focus = 0;
                }
                y += 24;
            }
        }
        y += 6;
    }
}

}  // namespace

void drawTaskPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    i64 id = a.nav.id;
    if (S_.id != id) { flush(a); S_.id = 0; }
    if (S_.id != id || S_.rev != a.st.rev()) reload(a, id);
    if (!S_.id) {
        drawEmpty(a, r, Icon::Checklist, tr(S::ErrNotFound), L"");
        return;
    }
    a.flushEdits = [&a] { flush(a); };
    // debounce text saving
    if ((S_.titleDirty || S_.descDirty || S_.waitDirty) && c.time - S_.lastEdit > 1.2) flush(a);
    if (S_.titleDirty || S_.descDirty || S_.waitDirty) c.repaint = true;
    Task& t = S_.t;
    if (t.deleted) {
        drawEmpty(a, r, Icon::Trash, tr(S::MovedToTrash), t.title);
        if (button(c, makeId("tp-restore"), {r.cx() - 80, r.cy() + 80, 160, 36}, tr(S::Restore), Btn::Primary, Icon::Return)) a.st.restoreTask(t.id);
        return;
    }
    const float pad = 28;
    float sideW = r.w > 1100 ? 340.0f : 300.0f;
    bool twoCols = r.w > 860;
    Rect main{r.x + pad, r.y, twoCols ? r.w - sideW - 3 * pad : r.w - 2 * pad, r.h};
    Rect side{main.r() + pad, r.y, sideW, r.h};
    // breadcrumbs and actions
    {
        float y = r.y + 16, x = main.x;
        Color pc = a.projectColor(t.projectId);
        g.icon(projectIcon(a, t.projectId), {x, y + 4, 15, 15}, pc, 1.6f);
        std::wstring pn = projectLabel(a, t.projectId);
        float pw = g.measure(pn, Font::Small) + 4;
        Rect pr{x + 22, y, pw, 24};
        bool overP = c.mouseOver(pr) && t.projectId;
        g.text(pn, pr, Font::Small, overP ? look.accent : snow2);
        if (overP) c.cursor = Cursor::Hand;
        if (overP && c.clicked(makeId("tp-bc"), pr, true)) { a.openProject(t.projectId); return; }
        if (t.planItemId) {
            for (auto& p : S_.plans)
                if (p.id == t.planItemId) {
                    g.icon(Icon::ChevRight, {pr.r() + 4, y + 6, 12, 12}, snow3);
                    g.icon(Icon::Plan, {pr.r() + 20, y + 4, 15, 15}, snow3, 1.5f);
                    g.text(p.title, {pr.r() + 40, y, std::max(0.0f, main.r() - pr.r() - 160), 24}, Font::Small, snow3);
                }
        }
        float bx = main.r();
        if (iconButton(c, makeId("tp-menu"), {bx - 34, y - 4, 32, 32}, Icon::Dots, snow2, false, 18)) a.taskMenu(t.id, bx - 34, y + 30);
        bx -= 42;
        bool closed = t.closed();
        float bw = buttonWidth(c, closed ? tr(S::Restore) : tr(S::Done), Icon::Check);
        if (button(c, makeId("tp-done"), {bx - bw, y - 4, bw, 32}, closed ? tr(S::Restore) : tr(S::Done), closed ? Btn::Ghost : Btn::Primary,
                   closed ? Icon::Return : Icon::Check))
            toggleTaskDone(a, t);
        bx -= bw + 8;
        // status chip
        Id sid = makeId("tp-status");
        std::wstring sn = statusLabel(a, t);
        float sw = chipWidth(c, sn) + 10;
        Rect sr{bx - sw, y - 2, sw, 28};
        if (chip(c, sid, sr, sn, a.statusColor(t.statusId))) {
            int sel = 0, k = 0;
            for (auto& s : a.st.statuses) { if (s.archived) continue; if (s.id == t.statusId) sel = k; ++k; }
            c.openList(sid, sr, a.statusItems(), sel, 220);
        }
        int pick = -1;
        if (c.takeListResult(sid, pick)) {
            int k = 0;
            for (auto& s : a.st.statuses) {
                if (s.archived) continue;
                if (k++ == pick) { a.setTaskStatus(t.id, s.id); break; }
            }
        }
    }
    // ---------------- main column
    static float mainH = 600;
    Rect mview{main.x - 6, r.y + 52, main.w + 12, r.h - 52};
    float off = c.scrollBegin(makeId("tp-main"), mview, mainH);
    float x = main.x, w = main.w, y = mview.y + 6 - off;
    float y0 = y;
    // title (multi-line, grows)
    {
        AreaOpts ao;
        ao.font = Font::Title;
        ao.flat = true;
        ao.minH = 36;
        ao.pad = 0;
        ao.maxLen = 500;
        AreaResult ar = textArea(c, makeId("tp-title"), {x, y, w, 0}, S_.title, tr(S::TaskTitlePh), ao);
        if (ar.changed) { S_.titleDirty = true; S_.lastEdit = c.time; }
        if (ar.blurred || ar.submitted) { flush(a); if (ar.submitted) c.focus = 0; }
        // Enter alone finishes the title (no line breaks in titles)
        if (c.focus == makeId("tp-title") && c.consumeKey(VK_RETURN)) { S_.title.erase(std::remove(S_.title.begin(), S_.title.end(), L'\n'), S_.title.end()); flush(a); c.focus = 0; }
        y += ar.height + 10;
    }
    // compact meta line
    {
        float mx = x;
        if (t.overdue(a.today)) {
            Rect b{mx, y, chipWidth(c, tr(S::OverdueLabel)), 24};
            chip(c, makeId("tp-od"), b, tr(S::OverdueLabel), overdue);
            mx += b.w + 6;
        }
        if (t.milestone) {
            Rect b{mx, y, chipWidth(c, tr(S::Milestone), Icon::Diamond), 24};
            chip(c, makeId("tp-ms"), b, tr(S::Milestone), a.projectColor(t.projectId), Icon::Diamond);
            mx += b.w + 6;
        }
        if (S_.hasRec) {
            std::wstring rt = recText(S_.rec.rule);
            Rect b{mx, y, std::min(chipWidth(c, rt, Icon::Repeat), w - (mx - x)), 24};
            if (chip(c, makeId("tp-rec"), b, rt, snow2, Icon::Repeat) == 1) a.showDialog(makeRepeatDialog(a, t.id));
            mx += b.w + 6;
        }
        if (mx > x) y += 34;
    }
    // description: Markdown preview, click to edit (ADR-0009)
    if (a.prefs.blkDescription) {
        sectionLabel(c, {x, y, w, 20}, tr(S::Description));
        y += 26;
        Id did = makeId("tp-desc");
        if (S_.descEditing || S_.desc.empty() || c.focus == did) {
            AreaOpts ao;
            ao.minH = 80;
            ao.maxH = 2000;
            AreaResult ar = textArea(c, did, {x, y, w, 0}, S_.desc, tr(S::DescriptionPh), ao);
            if (ar.changed) { S_.descDirty = true; S_.lastEdit = c.time; }
            if (ar.blurred) { flush(a); S_.descEditing = false; }
            if (ar.submitted) { flush(a); S_.descEditing = false; c.focus = 0; }
            y += ar.height + 16;
        } else {
            float h = drawMarkdown(c, did, {x + 2, y + 4, w - 4, 0}, S_.desc, snow1, nullptr, true);
            Rect dr{x - 6, y - 4, w + 12, h + 16};
            bool over = c.mouseOver(dr);
            if (over) g.fillRound(dr, 8, night2);
            int toggled = -1;
            drawMarkdown(c, did, {x + 2, y + 4, w - 4, 0}, S_.desc, snow1, &toggled);
            if (toggled >= 0) {
                std::wstring nd = mdToggleCheck(S_.desc, toggled);
                Task after = t;
                after.description = nd;
                save(a, after);
                S_.desc = nd;
            } else if (over) {
                c.cursor = Cursor::IBeam;
                if (c.clicked(makeId("tp-desc-view"), dr, true)) { S_.descEditing = true; c.requestFocus(did); }
            }
            y += h + 22;
        }
    }
    // checklist
    if (a.prefs.blkChecklist) {
        int done = 0;
        for (auto& ci : S_.checks) done += ci.done;
        sectionLabel(c, {x, y, w, 20}, std::wstring(tr(S::Checklist)) + (S_.checks.empty() ? L"" : L" · " + std::to_wstring(done) + L"/" + std::to_wstring(S_.checks.size())));
        if (!S_.checks.empty()) {
            float bw = 120;
            g.fillRound({x + w - bw, y + 8, bw, 4}, 2, night4);
            g.fillRound({x + w - bw, y + 8, bw * done / (float)S_.checks.size(), 4}, 2, green);
        }
        y += 28;
        i64 dropBefore = -1;
        bool dragCheck = c.dragging(DragCheck);
        for (size_t i = 0; i < S_.checks.size(); ++i) {
            ChecklistItem& ci = S_.checks[i];
            Rect row{x - 6, y, w + 12, 32};
            Id rid = makeId(ci.id, makeId("tp-ck"));
            bool over = c.mouseOver(row);
            if (dragCheck && over) { dropBefore = ci.id; g.fill({row.x, row.y - 1, row.w, 2}, look.accent); }
            if (over && !c.draggingId(rid)) g.fillRound(row, 6, night2);
            if (c.draggingId(rid)) g.pushOpacity(0.4f);
            Rect grip{row.x, row.y, 14, 32};
            if (over) g.icon(Icon::Grip, {grip.x + 1, grip.cy() - 6, 12, 12}, snow3, 1.4f);
            c.dragSource(rid, grip, DragCheck, ci.id, c.mouseOver(grip));
            bool dv = ci.done;
            if (checkbox(c, makeId(rid, 1), {x + 10, y, 20, 32}, dv)) a.st.toggleCheck(ci.id);
            Rect tr2{x + 38, y, w - 120, 32};
            if (S_.editingCheck == ci.id) {
                FieldOpts fo;
                fo.font = Font::Small;
                FieldResult fr = textField(c, makeId(rid, 2), {tr2.x - 6, y + 2, tr2.w + 6, 28}, S_.checkText, L"", fo);
                if (fr.submitted || fr.blurred) {
                    ChecklistItem after = ci;
                    after.title = trim(S_.checkText);
                    if (!after.title.empty() && after.title != ci.title) a.st.saveCheck(ci, after);
                    S_.editingCheck = 0;
                    c.focus = 0;
                }
            } else {
                g.text(ci.title, tr2, Font::Small, ci.done ? snow3 : snow1);
                if (ci.done) g.line(tr2.x, tr2.cy() + 1, tr2.x + std::min(tr2.w, g.measure(ci.title, Font::Small)), tr2.cy() + 1, snow3);
                if (c.mouseOver(tr2)) c.cursor = Cursor::IBeam;
                if (c.clicked(makeId(rid, 3), tr2, c.mouseOver(tr2))) {
                    S_.editingCheck = ci.id;
                    S_.checkText = ci.title;
                    c.requestFocus(makeId(rid, 2));
                }
            }
            // assignee and due on the right
            float rx = x + w - 6;
            if (over || ci.personId) {
                Id pid = makeId(rid, 4);
                Rect pr{rx - 26, y + 4, 24, 24};
                if (ci.personId) avatar(c, pr.cx(), pr.cy(), 10, a.personInitials(ci.personId), a.personColor(ci.personId));
                else g.icon(Icon::User, pr.inset(5), snow3, 1.4f);
                bool o = c.mouseOver(pr);
                if (o) { c.cursor = Cursor::Hand; c.tooltip(pr, ci.personId ? a.st.personName(ci.personId) : std::wstring(tr(S::Who))); }
                if (o && c.clicked(pid, pr, true)) {
                    int sel = 0, k = 1;
                    for (auto& p : a.st.people) if (!p.archived) { if (p.id == ci.personId) sel = k; ++k; }
                    c.openList(pid, pr, a.personItems(true), sel, 240);
                }
                int pick = -1;
                if (c.takeListResult(pid, pick)) {
                    ChecklistItem after = ci;
                    after.personId = 0;
                    int k = 1;
                    for (auto& p : a.st.people) if (!p.archived) { if (k == pick) after.personId = p.id; ++k; }
                    a.st.saveCheck(ci, after);
                }
            }
            rx -= 30;
            if (over) {
                if (iconButton(c, makeId(rid, 5), {rx - 26, y + 4, 24, 24}, Icon::Trash, snow3, false, 13)) a.st.deleteCheck(ci.id);
            }
            if (c.draggingId(rid)) g.popOpacity();
            y += 32;
        }
        if (dragCheck && c.dropReleased(DragCheck) && c.mouseOver({x - 6, y - 32.0f * S_.checks.size(), w + 12, 32.0f * S_.checks.size() + 32})) {
            i64 mid = c.drag.payload;
            double sort = 0;
            if (dropBefore > 0) {
                for (size_t i = 0; i < S_.checks.size(); ++i)
                    if (S_.checks[i].id == dropBefore) sort = i ? (S_.checks[i - 1].sort + S_.checks[i].sort) / 2 : S_.checks[i].sort - 1;
            } else if (!S_.checks.empty()) sort = S_.checks.back().sort + 1;
            if (dropBefore != mid) a.st.moveCheck(mid, sort);
        }
        // add item
        FieldOpts fo;
        fo.icon = Icon::Plus;
        fo.font = Font::Small;
        FieldResult fr = textField(c, makeId("tp-newcheck"), {x, y + 4, w, 34}, S_.newCheck, tr(S::ChecklistAddPh), fo);
        if (fr.submitted && !trim(S_.newCheck).empty()) {
            a.st.addCheck(t.id, trim(S_.newCheck));
            S_.newCheck.clear();
            c.requestFocus(makeId("tp-newcheck"));
        }
        y += 54;
    }
    // approval (ADR-0008): a separate step
    if (a.prefs.blkApproval) {
        bool hasApprover = false;
        for (auto& p : S_.people) if (p.role == Role::Approver) hasApprover = true;
        if (hasApprover || !S_.approvals.empty() || t.cat == StatusCat::Review) {
            sectionLabel(c, {x, y, w, 20}, tr(S::Approval));
            y += 28;
            for (auto& ap : S_.approvals) {
                bool ok = ap.decision == 0;
                g.icon(ok ? Icon::Approve : Icon::Return, {x, y + 3, 16, 16}, ok ? green : orange, 1.6f);
                std::wstring line = std::wstring(ok ? tr(S::ApprovedBy) : tr(S::ReturnedBy)) + L" " + a.st.personName(ap.personId) + L" · " +
                                    dateShort(localDateOfUtc(ap.createdAt)) + L" " + fromUtf8(localTimeOfUtc(ap.createdAt));
                g.text(line, {x + 24, y, w - 24, 22}, Font::Small, snow1);
                y += 24;
                if (!ap.comment.empty()) {
                    float h = g.wrappedHeight(ap.comment, Font::Small, w - 24);
                    g.textWrapped(ap.comment, {x + 24, y, w - 24, h + 2}, Font::Small, snow2);
                    y += h + 6;
                }
            }
            if (S_.approvals.empty()) { g.text(tr(S::ApprovalPending), {x, y, w, 22}, Font::Small, snow3); y += 26; }
            float bw = buttonWidth(c, tr(S::Approve), Icon::Approve);
            if (button(c, makeId("tp-approve"), {x, y + 4, bw, 34}, tr(S::Approve), Btn::Secondary, Icon::Approve)) a.showDialog(makeApproveDialog(a, t.id, true));
            float rw = buttonWidth(c, tr(S::ReturnForWork), Icon::Return);
            if (button(c, makeId("tp-return"), {x + bw + 8, y + 4, rw, 34}, tr(S::ReturnForWork), Btn::Ghost, Icon::Return))
                a.showDialog(makeApproveDialog(a, t.id, false));
            y += 54;
        }
    }
    // notes of the task
    if (a.prefs.blkNotes) {
        sectionLabel(c, {x, y, w, 20}, std::wstring(tr(S::Notes)) + (S_.notes.empty() ? L"" : L" · " + std::to_wstring(S_.notes.size())));
        if (iconButton(c, makeId("tp-addnote"), {x + w - 28, y - 4, 28, 28}, Icon::Plus, look.accent, false, 15)) a.newNote(t.id, t.projectId, {});
        y += 28;
        int cols = w > 640 ? 2 : 1;
        float cw = (w - (cols - 1) * 12) / cols;
        std::vector<float> colY(cols, y);
        for (auto& n : S_.notes) {
            int ci = (int)(std::min_element(colY.begin(), colY.end()) - colY.begin());
            float h = noteMiniHeight(a, n, cw);
            drawNoteMini(a, {x + ci * (cw + 12), colY[ci], cw, h}, n, makeId(n.id, makeId("tp-note")));
            colY[ci] += h + 10;
        }
        y = *std::max_element(colY.begin(), colY.end());
        if (S_.notes.empty()) {
            if (button(c, makeId("tp-addnote2"), {x, y, buttonWidth(c, tr(S::AddNote), Icon::Note), 32}, tr(S::AddNote), Btn::Subtle, Icon::Note))
                a.newNote(t.id, t.projectId, {});
            y += 40;
        }
        y += 16;
    }
    // history (ADR-0011)
    if (a.prefs.blkHistory && !S_.acts.empty()) {
        sectionLabel(c, {x, y, w, 20}, tr(S::History));
        y += 28;
        size_t n = S_.historyAll ? S_.acts.size() : std::min<size_t>(S_.acts.size(), 12);
        std::vector<Activity> part(S_.acts.begin(), S_.acts.begin() + n);
        drawHistory(a, {x, mview.y, w, mview.h}, part, y, true);
        if (n < S_.acts.size()) {
            if (button(c, makeId("tp-hist-all"), {x, y, 160, 30}, tr(S::ShowAll), Btn::Ghost)) S_.historyAll = true;
            y += 36;
        }
    }
    y += 40;
    float newH = y - y0 + 12;
    if (std::fabs(newH - mainH) > 1) { mainH = newH; c.repaint = true; }
    c.scrollEnd();
    if (!twoCols) return;
    // ---------------- side column: properties
    g.fill({side.x - pad / 2, r.y + 52, 1, r.h - 60}, hairline);
    static float sideH = 600;
    Rect sview{side.x - 4, r.y + 52, side.w + 8, r.h - 52};
    float soff = c.scrollBegin(makeId("tp-side"), sview, sideH);
    float sx = side.x, sw = side.w, sy = sview.y + 8 - soff, sy0 = sy;
    // project
    {
        Rect pr = propRow(a, sx, sy, sw, tr(S::Project));
        int sel = 0, k = 1;
        std::vector<i64> ids{0};
        for (auto& p : a.st.projects)
            if (!p.deleted && p.status != ProjectStatus::Archived) { if (p.id == t.projectId) sel = k; ids.push_back(p.id); ++k; }
        if (dropdown(c, makeId("tp-proj"), pr, a.projectItems(true), sel, tr(S::NoProject))) {
            Task after = t;
            after.projectId = ids[sel];
            after.planItemId = 0;
            save(a, after);
        }
    }
    // plan link
    if (a.prefs.blkPlan && t.projectId && !S_.plans.empty()) {
        Rect pr = propRow(a, sx, sy, sw, tr(S::PlanLink));
        std::vector<DropItem> items{{tr(S::None), Icon::None, snow3}};
        std::vector<i64> ids{0};
        int sel = 0;
        for (auto& p : S_.plans) {
            items.push_back({(p.parentId ? L"   " : L"") + p.title, Icon::None, planStatusColor(p.status)});
            if (p.id == t.planItemId) sel = (int)ids.size();
            ids.push_back(p.id);
        }
        if (dropdown(c, makeId("tp-plan"), pr, items, sel)) {
            Task after = t;
            after.planItemId = ids[sel];
            save(a, after);
        }
    }
    // dates
    {
        Rect dr = propRow(a, sx, sy, sw, tr(S::DueDate));
        Date d = t.due;
        if (dateField(c, makeId("tp-due"), dr, d, a.prefs.fdow, tr(S::NoDate))) {
            Date ns = t.start;
            if (!d.set()) ns = {};
            else if (ns.set() && ns > d) ns = d;
            a.st.reschedule(t.id, ns, d);
        }
        Rect sr = propRow(a, sx, sy, sw, tr(S::StartDate));
        Date s = t.start;
        if (dateField(c, makeId("tp-start"), sr, s, a.prefs.fdow, L"—")) {
            Date nd = t.due;
            if (s.set() && (!nd.set() || nd < s)) nd = s;
            if (s == nd) s = {};
            a.st.reschedule(t.id, s, nd);
        }
        Rect tr2 = propRow(a, sx, sy, sw, tr(S::TimeLabel));
        FieldOpts fo;
        fo.icon = Icon::Clock;
        fo.maxLen = 5;
        FieldResult fr = textField(c, makeId("tp-time"), {tr2.x, tr2.y, 120, tr2.h}, S_.time, L"HH:MM", fo);
        if (fr.blurred || fr.submitted) {
            std::wstring nv = normalizeTime(S_.time);
            if (nv != t.dueTime) {
                Task after = t;
                after.dueTime = nv;
                save(a, after);
            }
            S_.time = nv;
        }
    }
    // repeat
    {
        Rect rr = propRow(a, sx, sy, sw, tr(S::Repeat));
        std::wstring label = S_.hasRec ? recText(S_.rec.rule) : std::wstring(tr(S::NoRepeat));
        if (button(c, makeId("tp-repeat"), rr, label, Btn::Secondary, Icon::Repeat)) a.showDialog(makeRepeatDialog(a, t.id));
    }
    // effort (levels, ADR-0004)
    {
        Rect er = propRow(a, sx, sy, sw, tr(S::FEffort));
        std::vector<std::wstring> items{L"—", L"1", L"2", L"3", L"4"};
        int ne = segmented(c, makeId("tp-effort"), er, items, t.effort, look.accent);
        for (int k = 1; k <= 4; ++k) c.tooltip({er.x + er.w / 5 * k, er.y, er.w / 5, er.h}, a.effortName(k));
        if (ne != t.effort) { Task after = t; after.effort = ne; save(a, after); }
    }
    // tags (importance comes from tags, ADR-0004)
    {
        g.text(tr(S::Tags), {sx, sy, 110, 30}, Font::Small, snow3);
        float tx = sx + 116, ty = sy;
        Id tid = makeId("tp-tags");
        static std::vector<i64> tagIds;
        std::vector<i64> sel = t.tags;
        for (i64 g2 : t.tags) {
            const Tag* tg = a.st.tag(g2);
            if (!tg) continue;
            Icon ic = tg->importance >= 3 ? Icon::Flag : Icon::None;
            float cw = chipWidth(c, tg->name, ic, true);
            if (tx + cw > sx + sw) { tx = sx + 116; ty += 30; }
            int res = chip(c, makeId(g2, tid), {tx, ty + 2, cw, 26}, tg->name, palette(tg->color), ic, true);
            if (res == 2) {
                std::vector<i64> nt = t.tags;
                nt.erase(std::remove(nt.begin(), nt.end(), g2), nt.end());
                a.st.setTaskTags(t.id, nt);
            }
            tx += cw + 6;
        }
        if (tx + 30 > sx + sw) { tx = sx + 116; ty += 30; }
        Rect ab{tx, ty + 2, 28, 26};
        if (iconButton(c, tid, ab, Icon::Plus, snow2, false, 15)) c.openMulti(tid, ab, tagsDrop(a, sel, tagIds), true, 260);
        tagsDrop(a, sel, tagIds);
        if (takeMulti(a, tid, tagIds, sel)) { a.st.setTaskTags(t.id, sel); c.updateMultiItems(tid, tagsDrop(a, sel, tagIds)); }
        std::wstring created;
        if (c.takeMultiCreate(tid, created)) {
            i64 nid = a.st.findOrCreateTag(created);
            if (nid) { sel.push_back(nid); a.st.setTaskTags(t.id, sel); c.updateMultiItems(tid, tagsDrop(a, sel, tagIds)); }
        }
        sy = ty + 40;
        if (t.importance != 2) {
            importanceFlag(c, sx + 122, sy - 6, 11, a.importanceColor(t.importance));
            g.text(a.importanceName(t.importance), {sx + 134, sy - 16, sw - 134, 20}, Font::Caption, snow2);
            sy += 14;
        }
    }
    // milestone, waiting
    {
        Rect mr = propRow(a, sx, sy, sw, tr(S::Milestone), 30);
        bool ms = t.milestone;
        if (toggle(c, makeId("tp-mstone"), {mr.x, mr.y + 3, 44, 24}, ms)) { Task after = t; after.milestone = ms; save(a, after); }
        if (t.cat == StatusCat::Waiting || !t.waitingFor.empty()) {
            Rect wr = propRow(a, sx, sy, sw, tr(S::WaitingFor));
            FieldResult fr = textField(c, makeId("tp-wait"), wr, S_.waiting, L"", {});
            if (fr.changed) { S_.waitDirty = true; S_.lastEdit = c.time; }
            if (fr.blurred || fr.submitted) flush(a);
        }
    }
    sy += 8;
    g.fill({sx, sy, sw, 1}, hairline);
    sy += 16;
    if (a.prefs.blkPeople) drawPeopleBlock(a, sx, sy, sw);
    sy += 10;
    g.text(std::wstring(tr(S::CreatedLabel)) + L" " + dateShort(localDateOfUtc(t.createdAt)) + L" · " + tr(S::UpdatedLabel) + L" " +
               dateShort(localDateOfUtc(t.updatedAt)),
           {sx, sy, sw, 20}, Font::Caption, snow3);
    sy += 40;
    float nsh = sy - sy0;
    if (std::fabs(nsh - sideH) > 1) { sideH = nsh; c.repaint = true; }
    c.scrollEnd();
}

}  // namespace zn
