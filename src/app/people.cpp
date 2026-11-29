// People list and person page, global journal, trash (ADR-0008, ADR-0011, ADR-0017).
#include <algorithm>
#include <cmath>
#include <map>

#include "app/app.h"
#include "core/journal.h"

namespace zn {

using namespace ui;
using namespace ui::theme;

// ---------------------------------------------------------------- people

void drawPeoplePage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    static std::wstring query;
    static bool showArchived = false;
    static int rev = -1;
    static std::map<i64, std::pair<int, int>> counts;   // open tasks as responsible, projects
    if (rev != a.st.rev()) {
        rev = a.st.rev();
        counts.clear();
        for (auto& p : a.st.people) {
            TaskQuery q;
            q.personId = p.id;
            q.personRole = (int)Role::Responsible;
            q.openOnly = true;
            int projects = 0;
            for (auto& pr : a.st.projects)
                if (!pr.deleted)
                    for (auto& m : a.st.members(pr.id)) if (m.first == p.id) { ++projects; break; }
            counts[p.id] = {(int)a.st.queryTasks(q).size(), projects};
        }
    }
    const float pad = 28;
    Rect hdr{r.x + pad, r.y + 18, r.w - 2 * pad, 36};
    pageHeader(a, hdr, tr(S::NavPeople));
    float bw = buttonWidth(c, tr(S::PersonNew), Icon::Plus);
    if (button(c, makeId("pe-new"), {hdr.r() - bw, hdr.y, bw, 36}, tr(S::PersonNew), Btn::Primary, Icon::Plus)) a.showDialog(makePersonDialog(a, nullptr));
    float fy = hdr.b() + 14;
    FieldOpts fo;
    fo.icon = Icon::Search;
    textField(c, makeId("pe-q"), {r.x + pad, fy, 280, 34}, query, tr(S::Search), fo);
    bool sa = showArchived;
    float cw = g.measure(tr(S::Archived), Font::Body) + 30;
    if (checkbox(c, makeId("pe-arch"), {r.x + pad + 296, fy, cw, 34}, sa, tr(S::Archived), look.accent)) showArchived = sa;
    std::vector<const Person*> list;
    for (auto& p : a.st.people) {
        if (p.archived && !showArchived) continue;
        if (!query.empty() && !containsCI(p.name, query) && !containsCI(p.title, query) && !containsCI(p.contacts, query)) continue;
        list.push_back(&p);
    }
    std::stable_sort(list.begin(), list.end(), [](const Person* x, const Person* y) {
        if (x->isMe != y->isMe) return x->isMe;
        return lower(x->name) < lower(y->name);
    });
    Rect body{r.x + pad - 6, fy + 50, r.w - 2 * pad + 12, r.b() - fy - 56};
    if (list.empty()) { drawEmpty(a, body, Icon::Users, tr(S::EmptyPeopleTitle), tr(S::EmptyPeopleHint)); return; }
    const float gap = 12, minW = 280, ch = 92;
    int cols = std::max(1, (int)((body.w - 8 + gap) / (minW + gap)));
    float cwid = (body.w - 8 - gap * (cols - 1)) / cols;
    int rows = ((int)list.size() + cols - 1) / cols;
    float off = c.scrollBegin(makeId("pe-scroll"), body, rows * (ch + gap) + 20);
    for (size_t i = 0; i < list.size(); ++i) {
        const Person& p = *list[i];
        Rect cr{body.x + 4 + (i % cols) * (cwid + gap), body.y + 4 + (i / cols) * (ch + gap) - off, cwid, ch};
        if (cr.b() < body.y || cr.y > body.b()) continue;
        Id id = makeId(p.id, makeId("pe-card"));
        bool o = c.mouseOver(cr);
        g.fillRound(cr, radiusM, o ? night3 : night2);
        g.strokeRound(cr, radiusM, hairline);
        avatar(c, cr.x + 36, cr.cy(), 20, p.initials, palette(p.color));
        g.text(p.name, {cr.x + 68, cr.y + 16, cr.w - 84, 22}, Font::BodyStrong, p.archived ? snow3 : snow1);
        std::wstring sub = p.isMe ? std::wstring(tr(S::Me)) : p.title;
        g.text(sub, {cr.x + 68, cr.y + 38, cr.w - 84, 18}, Font::Caption, snow3);
        auto cnt = counts[p.id];
        std::wstring line = countOf(cnt.first, S::TaskOne, S::TaskFew, S::TaskMany) + L" · " + countOf(cnt.second, S::ProjectOne, S::ProjectFew, S::ProjectMany);
        g.text(line, {cr.x + 68, cr.y + 58, cr.w - 84, 18}, Font::Caption, snow2);
        if (o) {
            c.cursor = Cursor::Hand;
            if (c.rightClicked(cr)) {
                c.in.rpressed = false;
                a.menuTaskId = p.id;
                std::vector<MenuItem> m{{tr(S::Open), 1, Icon::ArrowRight}, {tr(S::Edit), 2, Icon::Pencil}};
                if (!p.isMe) m.push_back({p.archived ? tr(S::Unarchive) : tr(S::Archive), 3, Icon::Archive});
                c.openMenu(makeId("pe-menu"), c.in.mx, c.in.my, std::move(m));
            }
            if (c.clicked(id, cr, true)) a.openPerson(p.id);
        }
    }
    c.scrollEnd();
    int cmd = 0;
    if (c.takeMenuResult(makeId("pe-menu"), cmd)) {
        const Person* p = a.st.person(a.menuTaskId);
        if (p) {
            if (cmd == 1) a.openPerson(p->id);
            else if (cmd == 2) a.showDialog(makePersonDialog(a, p));
            else if (cmd == 3) a.st.archivePerson(p->id, !p->archived);
        }
    }
}

void drawPersonPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    const Person* pp = a.st.person(a.nav.id);
    if (!pp) { drawEmpty(a, r, Icon::User, tr(S::ErrNotFound), L""); return; }
    Person p = *pp;
    static int rev = -1;
    static i64 forId = 0;
    static std::vector<Task> tasks[4];
    static std::vector<Note> notes;
    static std::vector<Activity> acts;
    static std::vector<i64> projects;
    if (rev != a.st.rev() || forId != p.id) {
        rev = a.st.rev();
        forId = p.id;
        for (int k = 0; k < 4; ++k) {
            TaskQuery q;
            q.personId = p.id;
            q.personRole = k;
            q.openOnly = true;
            tasks[k] = a.st.queryTasks(q);
        }
        NoteQuery nq;
        nq.people = {p.id};
        nq.peopleViaTask = false;
        notes = a.st.queryNotes(nq);
        ActivityQuery aq;
        aq.actorId = p.id;
        aq.limit = 60;
        acts = a.st.activities(aq);
        projects.clear();
        for (auto& pr : a.st.projects) {
            if (pr.deleted) continue;
            bool member = pr.ownerId == p.id;
            for (auto& m : a.st.members(pr.id)) if (m.first == p.id) member = true;
            if (member) projects.push_back(pr.id);
        }
    }
    const float pad = 28;
    Rect hdr{r.x + pad, r.y + 18, r.w - 2 * pad, 60};
    avatar(c, hdr.x + 28, hdr.y + 28, 28, p.initials, palette(p.color));
    g.text(p.name, {hdr.x + 70, hdr.y + 2, hdr.w - 300, 30}, Font::Title, snow1);
    std::wstring sub = p.title;
    if (p.isMe) sub = std::wstring(tr(S::Me)) + (sub.empty() ? L"" : L" · " + sub);
    if (p.archived) sub += (sub.empty() ? L"" : L" · ") + std::wstring(tr(S::Archived));
    g.text(sub, {hdr.x + 70, hdr.y + 34, hdr.w - 300, 20}, Font::Small, snow3);
    float bx = hdr.r();
    float ew = buttonWidth(c, tr(S::Edit), Icon::Pencil);
    if (button(c, makeId("ps-edit"), {bx - ew, hdr.y + 4, ew, 34}, tr(S::Edit), Btn::Secondary, Icon::Pencil)) a.showDialog(makePersonDialog(a, pp));
    bx -= ew + 8;
    if (!p.isMe) {
        std::wstring al = p.archived ? tr(S::Unarchive) : tr(S::Archive);
        float aw = buttonWidth(c, al, Icon::Archive);
        if (button(c, makeId("ps-arch"), {bx - aw, hdr.y + 4, aw, 34}, al, Btn::Ghost, Icon::Archive)) a.st.archivePerson(p.id, !p.archived);
    }
    Rect body{r.x + pad, hdr.b() + 16, r.w - 2 * pad, r.b() - hdr.b() - 22};
    static float h = 600;
    float off = c.scrollBegin(makeId("ps-scroll"), {body.x - 8, body.y, body.w + 16, body.h}, h);
    float y = body.y - off, y0 = y;
    bool two = body.w > 960;
    float mw = two ? body.w - 340 : body.w;
    // tasks by role ("who does what")
    S roleLabels[] = {S::RoleResponsible, S::RoleExecutor, S::RoleApprover, S::RoleObserver};
    bool any = false;
    for (int k = 0; k < 4; ++k) {
        if (tasks[k].empty()) continue;
        any = true;
        sectionLabel(c, {body.x, y, mw, 20}, std::wstring(tr(roleLabels[k])) + L" · " + std::to_wstring(tasks[k].size()));
        y += 26;
        for (auto& t : tasks[k]) {
            drawTaskRow(a, {body.x - 6, y, mw + 6, 46}, t, makeId(t.id, makeId((int64_t)k, makeId("ps-t"))), true, true);
            y += 48;
        }
        y += 12;
    }
    if (!any) { g.text(tr(S::NoTasks), {body.x, y, mw, 22}, Font::Small, snow3); y += 34; }
    if (!notes.empty()) {
        sectionLabel(c, {body.x, y, mw, 20}, std::wstring(tr(S::MentionedIn)) + L" · " + std::to_wstring(notes.size()));
        y += 26;
        int cols = mw > 640 ? 2 : 1;
        float cw = (mw - (cols - 1) * 12) / cols;
        std::vector<float> colY(cols, y);
        for (auto& n : notes) {
            int ci = (int)(std::min_element(colY.begin(), colY.end()) - colY.begin());
            float nh = noteMiniHeight(a, n, cw);
            drawNoteMini(a, {body.x + ci * (cw + 12), colY[ci], cw, nh}, n, makeId(n.id, makeId("ps-note")));
            colY[ci] += nh + 10;
        }
        y = *std::max_element(colY.begin(), colY.end()) + 10;
    }
    // side: contacts, note, projects, recent actions
    float lx = two ? body.r() - 316 : body.x, lw = two ? 316 : mw, ly = two ? body.y - off : y + 10;
    if (!p.contacts.empty()) {
        sectionLabel(c, {lx, ly, lw, 20}, tr(S::Contacts));
        ly += 26;
        float th = g.wrappedHeight(p.contacts, Font::Small, lw);
        g.textWrapped(p.contacts, {lx, ly, lw, th + 2}, Font::Small, snow1);
        ly += th + 16;
    }
    if (!p.note.empty()) {
        sectionLabel(c, {lx, ly, lw, 20}, tr(S::NoteLabel));
        ly += 26;
        ly += drawMarkdown(c, makeId("ps-note-md"), {lx, ly, lw, 0}, p.note, snow2, nullptr, false, Font::Small) + 16;
    }
    sectionLabel(c, {lx, ly, lw, 20}, tr(S::PersonProjects));
    ly += 26;
    for (i64 pid : projects) {
        Rect pr{lx - 6, ly, lw + 6, 30};
        bool o = c.mouseOver(pr);
        if (o) g.fillRound(pr, 6, night2);
        drawProjectDot(a, lx + 5, ly + 15, pid, 4);
        g.text(a.st.projectName(pid), {lx + 18, ly, lw - 18, 30}, Font::Small, o ? look.accent : snow1);
        if (o) c.cursor = Cursor::Hand;
        if (o && c.clicked(makeId(pid, makeId("ps-p")), pr, true)) a.openProject(pid);
        ly += 30;
    }
    if (projects.empty()) { g.text(L"—", {lx, ly, lw, 22}, Font::Small, snow3); ly += 26; }
    ly += 14;
    if (!acts.empty()) {
        sectionLabel(c, {lx, ly, lw, 20}, tr(S::History));
        ly += 26;
        for (auto& x : acts) {
            std::wstring text = activityLine(a, x);
            float th = g.wrappedHeight(text, Font::Caption, lw);
            g.text(dateShort(x.localDate), {lx, ly, lw, 16}, Font::Tiny, snow3);
            g.textWrapped(text, {lx, ly + 16, lw, th + 2}, Font::Caption, snow2);
            ly += th + 24;
        }
    }
    float nh = std::max(y, ly) - y0 + 40;
    if (std::fabs(nh - h) > 1) { h = nh; c.repaint = true; }
    c.scrollEnd();
}

// ---------------------------------------------------------------- global journal (ADR-0011)

void drawJournalPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    static int period = 0, projIdx = 0, actorIdx = 0;
    static bool keyOnly = false;
    static int rev = -1;
    static std::string key;
    static std::vector<Activity> acts;
    std::vector<i64> projIds{-1}, actorIds{0};
    std::vector<DropItem> projItems{{tr(S::All), Icon::Grid}}, actorItems{{tr(S::All), Icon::Users}};
    for (auto& p : a.st.projects) if (!p.deleted) { projItems.push_back({p.name, Icon::None, palette(p.color)}); projIds.push_back(p.id); }
    for (auto& p : a.st.people) { DropItem d{p.name, Icon::None, palette(p.color)}; d.initials = p.initials; actorItems.push_back(d); actorIds.push_back(p.id); }
    projIdx = std::clamp(projIdx, 0, (int)projIds.size() - 1);
    actorIdx = std::clamp(actorIdx, 0, (int)actorIds.size() - 1);
    std::string k = std::to_string(period) + "|" + std::to_string(projIds[projIdx]) + "|" + std::to_string(actorIds[actorIdx]) + "|" + std::to_string(keyOnly);
    if (rev != a.st.rev() || key != k) {
        rev = a.st.rev();
        key = k;
        ActivityQuery q;
        q.projectId = projIds[projIdx];
        q.actorId = actorIds[actorIdx];
        q.keyOnly = keyOnly;
        q.limit = 2000;
        if (period == 1) { q.from = a.today.firstOfMonth(); q.to = a.today; }
        else if (period == 2) { q.from = a.today.firstOfMonth().addMonths(-1); q.to = a.today.firstOfMonth().addDays(-1); }
        else if (period == 3) { q.from = a.today.addDays(-6); q.to = a.today; }
        acts = a.st.activities(q);
    }
    const float pad = 28;
    Rect hdr{r.x + pad, r.y + 18, r.w - 2 * pad, 36};
    pageHeader(a, hdr, tr(S::NavJournal));
    float ew = buttonWidth(c, tr(S::ExportMd), Icon::FileMd);
    if (button(c, makeId("jr-md"), {hdr.r() - ew, hdr.y, ew, 36}, tr(S::ExportMd), Btn::Secondary, Icon::FileMd))
        a.exportProjectMd(projIds[projIdx] > 0 ? projIds[projIdx] : 0);
    float fy = hdr.b() + 14, x = r.x + pad;
    std::vector<std::wstring> periods{tr(S::AllTime), tr(S::ThisMonth), tr(S::LastMonth), tr(S::Last7Days)};
    float pw = 0;
    for (auto& pl : periods) pw += g.measure(pl, Font::Caption) + 34;
    period = segmented(c, makeId("jr-period"), {x, fy, pw, 32}, periods, period, look.accent);
    x += pw + 12;
    dropdown(c, makeId("jr-proj"), {x, fy - 2, 200, 36}, projItems, projIdx);
    x += 210;
    dropdown(c, makeId("jr-actor"), {x, fy - 2, 200, 36}, actorItems, actorIdx);
    x += 214;
    bool ko = keyOnly;
    float kw = g.measure(tr(S::KeyEventsOnly), Font::Body) + 30;
    if (checkbox(c, makeId("jr-key"), {x, fy - 2, kw, 36}, ko, tr(S::KeyEventsOnly), look.accent)) keyOnly = ko;
    Rect body{r.x + pad, fy + 50, std::min(r.w - 2 * pad, 980.0f), r.b() - fy - 56};
    if (acts.empty()) { drawEmpty(a, body, Icon::History, tr(S::JournalEmpty), L""); return; }
    static float h = 600;
    float off = c.scrollBegin(makeId("jr-scroll"), {body.x - 4, body.y, body.w + 8, body.h}, h);
    float y = body.y - off, y0 = y;
    drawHistory(a, body, acts, y, true);
    float nh = y - y0 + 30;
    if (std::fabs(nh - h) > 1) { h = nh; c.repaint = true; }
    c.scrollEnd();
}

// ---------------------------------------------------------------- trash (ADR-0017)

void drawTrashPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    static int rev = -1;
    static std::vector<TrashItem> items;
    if (rev != a.st.rev()) { rev = a.st.rev(); items = a.st.trash(); }
    const float pad = 28;
    Rect hdr{r.x + pad, r.y + 18, r.w - 2 * pad, 36};
    pageHeader(a, hdr, tr(S::NavTrash), tr(S::TrashHint));
    if (!items.empty()) {
        float bw = buttonWidth(c, tr(S::EmptyTrash), Icon::Trash);
        if (button(c, makeId("tr-empty"), {hdr.r() - bw, hdr.y, bw, 36}, tr(S::EmptyTrash), Btn::Danger, Icon::Trash))
            a.showDialog(makeConfirmDialog(tr(S::EmptyTrash), tr(S::ConfirmEmptyTrash), tr(S::DeleteForever), [](App& app) { app.st.emptyTrash(); }));
    }
    Rect body{r.x + pad, hdr.b() + 36, std::min(r.w - 2 * pad, 900.0f), r.b() - hdr.b() - 42};
    if (items.empty()) { drawEmpty(a, body, Icon::Trash, tr(S::TrashEmpty), L""); return; }
    float off = c.scrollBegin(makeId("tr-scroll"), {body.x - 6, body.y, body.w + 12, body.h}, items.size() * 54.0f + 20);
    float y = body.y - off;
    for (auto& it : items) {
        Rect row{body.x - 6, y, body.w + 12, 48};
        bool o = c.mouseOver(row);
        if (o) g.fillRound(row, 8, night2);
        Icon ic = it.entity == Entity::Task ? Icon::Checklist : it.entity == Entity::Note ? Icon::Note : it.entity == Entity::Project ? Icon::Folder
                : it.entity == Entity::Connection ? Icon::Link : it.entity == Entity::Diary ? Icon::Book : Icon::Plan;
        g.icon(ic, {body.x + 6, y + 16, 16, 16}, snow3, 1.5f);
        g.text(it.title.empty() ? std::wstring(tr(S::Untitled)) : it.title, {body.x + 34, y + 4, body.w - 300, 22}, Font::Body, snow1);
        g.text(dateShort(localDateOfUtc(it.deletedAt)) + L" " + fromUtf8(localTimeOfUtc(it.deletedAt)), {body.x + 34, y + 26, 200, 18}, Font::Caption, snow3);
        Id id = makeId(it.id, makeId((int64_t)it.entity, makeId("tr-row")));
        float rw = buttonWidth(c, tr(S::Restore), Icon::Return);
        if (button(c, makeId(id, 1), {row.r() - rw - 150, y + 7, rw, 34}, tr(S::Restore), Btn::Secondary, Icon::Return)) {
            switch (it.entity) {
                case Entity::Task: a.st.restoreTask(it.id); break;
                case Entity::Note: a.st.restoreNote(it.id); break;
                case Entity::Project: a.st.restoreProject(it.id); break;
                case Entity::Plan: a.st.restorePlan(it.id); break;
                case Entity::Connection: a.st.restoreConnection(it.id); break;
                case Entity::Diary: a.st.restoreDiary(it.id); break;
                default: break;
            }
            a.showToast(tr(S::RestoredMsg));
        }
        if (button(c, makeId(id, 2), {row.r() - 142, y + 7, 134, 34}, tr(S::DeleteForever), Btn::Ghost)) {
            Entity e = it.entity;
            i64 eid = it.id;
            a.showDialog(makeConfirmDialog(tr(S::DeleteForever), it.title, tr(S::DeleteForever), [e, eid](App& app) { app.st.deleteForever(e, eid); }));
        }
        y += 54;
    }
    c.scrollEnd();
}

}  // namespace zn
