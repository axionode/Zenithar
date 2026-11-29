// Dialogs: quick add, note, project, person, link, confirm, approval, PIN, export/import, Markdown, ICS, repeat (ADR-0008..0020).
#include <algorithm>
#include <cmath>

#include "app/app.h"
#include "core/ics.h"
#include "core/journal.h"
#include "core/quickadd.h"
#include "core/recurrence.h"

namespace zn {

using namespace ui;
using namespace ui::theme;

namespace {

// common frame: title, close button; returns the content top
float frame(App& a, Dialog& d, const Rect& r, const std::wstring& title, Icon icon = Icon::None) {
    auto& c = a.ctx;
    float x = r.x + 24;
    if (icon != Icon::None) {
        iconBadge(c, {x, r.y + 20, 32, 32}, icon, look.accent, 0.5f);
        x += 44;
    }
    a.gfx.text(title, {x, r.y + 18, r.w - (x - r.x) - 60, 36}, Font::Subtitle, snow1);
    if (iconButton(c, makeId("dlg-close"), {r.r() - 46, r.y + 16, 32, 32}, Icon::Close, snow3, false, 15)) d.done = true;
    if (!c.popupOpen() && c.consumeKey(VK_ESCAPE)) d.done = true;
    return r.y + 66;
}

// footer: secondary on the left of primary; returns 1 primary, 2 secondary
int footer(App& a, const Rect& r, const std::wstring& primary, const std::wstring& secondary, bool enabled = true, Btn style = Btn::Primary) {
    auto& c = a.ctx;
    float pw = std::max(110.0f, buttonWidth(c, primary));
    float sw = std::max(100.0f, buttonWidth(c, secondary));
    float y = r.b() - 24 - buttonH;
    int res = 0;
    if (button(c, makeId("dlg-primary"), {r.r() - 24 - pw, y, pw, buttonH}, primary, style, Icon::None, enabled)) res = 1;
    if (!secondary.empty() && button(c, makeId("dlg-secondary"), {r.r() - 24 - pw - 10 - sw, y, sw, buttonH}, secondary, Btn::Ghost)) res = 2;
    return res;
}

float label(App& a, float x, float y, float w, const std::wstring& t) {
    a.gfx.text(t, {x, y, w, 20}, Font::Caption, snow3);
    return y + 22;
}

Person makePerson(App& a, const std::wstring& name) {
    Person p;
    p.name = name;
    p.initials = initialsOf(name);
    p.color = (int)((a.st.people.size() * 5 + 3) % 16);
    return p;
}

// ---------------------------------------------------------------- quick add (ADR-0008)

struct QuickAddDialog : Dialog {
    Date date;
    i64 projectId = 0, planItemId = 0;
    std::wstring text;
    int projSel = 0, respSel = 0;
    bool first = true;
    QuickAddDialog(Date d, i64 p, i64 plan, std::wstring t) : date(d), projectId(p), planItemId(plan), text(std::move(t)) {}
    float width() const override { return 640; }
    float height(App&) const override { return 352; }
    QuickAddCtx ctxFor(App& a) {
        QuickAddCtx q;
        q.today = a.today;
        for (auto& p : a.st.projects) if (!p.deleted && p.status != ProjectStatus::Archived) q.projects.push_back({p.id, p.key, p.name});
        for (auto& p : a.st.people) if (!p.archived) q.people.push_back({p.id, p.name});
        for (auto& t : a.st.tags) if (!t.archived) q.tags.push_back({t.id, t.name, t.importance});
        return q;
    }
    i64 create(App& a, const QuickAdd& qa) {
        Task t;
        t.title = qa.title.empty() ? trim(text) : qa.title;
        if (t.title.empty()) return 0;
        std::vector<i64> pids{0};
        for (auto& p : a.st.projects) if (!p.deleted && p.status != ProjectStatus::Archived) pids.push_back(p.id);
        t.projectId = qa.projectId ? qa.projectId : pids[std::clamp(projSel, 0, (int)pids.size() - 1)];
        t.due = qa.due.set() ? qa.due : date;
        t.start = qa.start;
        t.dueTime = qa.time;
        t.effort = qa.effort;
        t.planItemId = t.projectId == projectId ? planItemId : 0;
        std::vector<TaskPerson> people;
        i64 resp = qa.responsibleId;
        size_t newIdx = 0;
        if (!resp && qa.newResponsible && !qa.newPeople.empty()) { resp = a.st.createPerson(makePerson(a, qa.newPeople[0])); newIdx = 1; }
        if (!resp) {
            std::vector<i64> rids{0};
            for (auto& p : a.st.people) if (!p.archived) rids.push_back(p.id);
            resp = rids[std::clamp(respSel, 0, (int)rids.size() - 1)];
        }
        if (resp) people.push_back({resp, Role::Responsible, L""});
        for (i64 e : qa.executors) if (e != resp) people.push_back({e, Role::Executor, L""});
        for (size_t i = newIdx; i < qa.newPeople.size(); ++i) {
            i64 pid = a.st.createPerson(makePerson(a, qa.newPeople[i]));
            if (pid) people.push_back({pid, Role::Executor, L""});
        }
        t.tags = qa.tags;
        for (auto& nt : qa.newTags) { i64 tid = a.st.findOrCreateTag(nt); if (tid) t.tags.push_back(tid); }
        i64 id = planItemId && t.planItemId ? a.st.planToTask(planItemId, t, people) : a.st.createTask(t, people);
        if (id && !t.tags.empty() && planItemId && t.planItemId) a.st.setTaskTags(id, t.tags);
        if (id && qa.repeat) {
            if (!t.due.set()) { Task cur; if (a.st.getTask(id, cur)) { Task after = cur; after.due = a.today; a.st.saveTask(cur, after); } }
            a.st.setRecurrence(id, qa.rule);
        }
        return id;
    }
    void draw(App& a, Ctx& c, const Rect& r) override {
        auto& g = a.gfx;
        if (first) {
            first = false;
            int k = 1;
            for (auto& p : a.st.projects) if (!p.deleted && p.status != ProjectStatus::Archived) { if (p.id == projectId) projSel = k; ++k; }
            k = 1;
            for (auto& p : a.st.people) if (!p.archived) { if (p.id == a.st.meId()) respSel = k; ++k; }
            c.requestFocus(makeId("qa-text"));
        }
        float y = frame(a, *this, r, tr(S::TaskNew), Icon::Plus);
        float x = r.x + 24, w = r.w - 48;
        FieldOpts fo;
        fo.font = Font::Subtitle;
        fo.maxLen = 500;
        FieldResult fr = textField(c, makeId("qa-text"), {x, y, w, 46}, text, tr(S::QuickAddPh), fo);
        y += 56;
        QuickAdd qa = parseQuickAdd(text, ctxFor(a));
        // recognised tokens as chips
        float cx = x;
        auto chipFor = [&](const std::wstring& t, Color col, Icon ic) {
            float cw = std::min(chipWidth(c, t, ic), x + w - cx);
            if (cw < 40) return;
            chip(c, makeId(t, makeId((int64_t)cx, makeId("qa-chip"))), {cx, y, cw, 26}, t, col, ic);
            cx += cw + 6;
        };
        if (qa.projectId) chipFor(a.st.projectName(qa.projectId), a.projectColor(qa.projectId), Icon::Folder);
        if (qa.responsibleId) chipFor(a.st.personName(qa.responsibleId) + L" · " + tr(S::RespShort), a.personColor(qa.responsibleId), Icon::User);
        for (i64 e : qa.executors) if (e != qa.responsibleId) chipFor(a.st.personName(e), a.personColor(e), Icon::User);
        for (auto& np : qa.newPeople) chipFor(L"+ " + np, snow2, Icon::User);
        Date due = qa.due.set() ? qa.due : date;
        if (qa.start.set()) chipFor(dateShort(qa.start) + L" → " + dateShort(qa.due), look.accent, Icon::Calendar);
        else if (due.set()) chipFor(dateRelative(due, a.today) + L", " + weekdayShort(due.weekday()), qa.due.set() ? look.accent : snow2, Icon::Calendar);
        if (!qa.time.empty()) chipFor(a.timeText(qa.time), look.accent, Icon::Clock);
        for (i64 tid : qa.tags) if (auto tg = a.st.tag(tid)) chipFor(tg->name, palette(tg->color), tg->importance >= 3 ? Icon::Flag : Icon::Tag);
        for (auto& nt : qa.newTags) chipFor(L"+ " + nt, snow2, Icon::Tag);
        if (qa.effort) chipFor(a.effortName(qa.effort), snow2, Icon::Pulse);
        if (qa.repeat) chipFor(tr(S::Repeat), look.accent, Icon::Repeat);
        y += 40;
        // explicit fields for what the text does not say
        float fw = (w - 20) / 3;
        label(a, x, y, fw, tr(S::Project));
        label(a, x + fw + 10, y, fw, tr(S::DueDate));
        label(a, x + 2 * (fw + 10), y, fw, tr(S::RoleResponsible));
        y += 22;
        if (qa.projectId) { g.fillRound({x, y, fw, fieldH}, radiusS + 2, night1); g.text(a.st.projectName(qa.projectId), {x + 12, y, fw - 20, fieldH}, Font::Body, snow2); }
        else dropdown(c, makeId("qa-proj"), {x, y, fw, fieldH}, a.projectItems(true), projSel, tr(S::NoProject));
        Date d = date;
        if (qa.due.set()) {
            // the text already says when: show it instead of an editable field that would be ignored
            g.fillRound({x + fw + 10, y, fw, fieldH}, radiusS + 2, night1);
            g.icon(Icon::Calendar, {x + fw + 22, y + fieldH / 2 - 7, 14, 14}, snow3, 1.5f);
            g.text(qa.start.set() ? dateShort(qa.start) + L" → " + dateShort(qa.due) : dateRelative(qa.due, a.today), {x + fw + 44, y, fw - 50, fieldH}, Font::Body, snow2);
        } else if (dateField(c, makeId("qa-date"), {x + fw + 10, y, fw, fieldH}, d, a.prefs.fdow, tr(S::NoDate))) date = d;
        if (qa.responsibleId || qa.newResponsible) {
            g.fillRound({x + 2 * (fw + 10), y, fw, fieldH}, radiusS + 2, night1);
            g.text(qa.responsibleId ? a.st.personName(qa.responsibleId) : qa.newPeople.empty() ? L"" : qa.newPeople[0], {x + 2 * (fw + 10) + 12, y, fw - 20, fieldH}, Font::Body, snow2);
        } else dropdown(c, makeId("qa-resp"), {x + 2 * (fw + 10), y, fw, fieldH}, a.personItems(true), respSel, tr(S::NoResponsible));
        y += fieldH + 14;
        g.text(tr(S::QuickAddHint), {x, y, w, 20}, Font::Caption, snow3);
        bool ok = !trim(qa.title.empty() ? text : qa.title).empty();
        int res = footer(a, r, tr(S::Create), tr(S::Cancel), ok);
        bool submit = fr.submitted || res == 1;
        if (res == 2) done = true;
        if (submit && ok) {
            bool openAfter = c.in.ctrl;
            bool more = c.in.shift;
            i64 id = create(a, qa);
            if (id) {
                a.showToast(tr(S::Saved), true);
                if (more) { text.clear(); c.requestFocus(makeId("qa-text")); return; }
                done = true;
                if (openAfter) a.openTask(id);
            }
        }
    }
};

// ---------------------------------------------------------------- note editor (ADR-0009)

struct NoteDialog : Dialog {
    Note n, orig;
    bool isNew;
    bool first = true;
    std::vector<i64> taskIds;
    NoteDialog(Note note, bool nw) : n(std::move(note)), orig(n), isNew(nw) {}
    float width() const override { return 720; }
    float height(App& a) const override { return std::min(a.gfx.heightDip() - 60, 640.0f); }
    void draw(App& a, Ctx& c, const Rect& r) override {
        auto& g = a.gfx;
        if (first) { first = false; c.requestFocus(makeId(isNew ? "nd-body" : "nd-title")); }
        float y = frame(a, *this, r, isNew ? tr(S::NoteNew) : tr(S::Edit), Icon::Note);
        float x = r.x + 24, w = r.w - 48;
        FieldOpts fo;
        fo.font = Font::BodyStrong;
        textField(c, makeId("nd-title"), {x, y, w, 40}, n.title, tr(S::NoteTitlePh), fo);
        y += 48;
        float bodyH = r.b() - y - 24 - buttonH - 24 - 150;
        AreaOpts ao;
        ao.minH = std::max(120.0f, bodyH);
        ao.maxH = std::max(120.0f, bodyH);
        AreaResult ar = textArea(c, makeId("nd-body"), {x, y, w, 0}, n.body, tr(S::NoteBodyPh), ao);
        y += ar.height + 12;
        // bindings: project, task, day
        float fw = (w - 20) / 3;
        label(a, x, y, fw, tr(S::BindProject));
        label(a, x + fw + 10, y, fw, tr(S::BindTask));
        label(a, x + 2 * (fw + 10), y, fw, tr(S::BindDate));
        y += 22;
        {
            int sel = 0, k = 1;
            std::vector<i64> ids{0};
            for (auto& p : a.st.projects) if (!p.deleted && p.status != ProjectStatus::Archived) { if (p.id == n.projectId) sel = k; ids.push_back(p.id); ++k; }
            if (dropdown(c, makeId("nd-proj"), {x, y, fw, fieldH}, a.projectItems(true), sel, tr(S::NoProject))) n.projectId = ids[sel];
        }
        {
            // tasks of the chosen project (or recent open tasks)
            TaskQuery q;
            q.projectId = n.projectId ? n.projectId : -1;
            q.openOnly = true;
            q.limit = 200;
            auto tasks = a.st.queryTasks(q);
            Task cur;
            bool haveCur = n.taskId && a.st.getTask(n.taskId, cur);
            if (haveCur && std::none_of(tasks.begin(), tasks.end(), [&](const Task& t) { return t.id == cur.id; })) tasks.insert(tasks.begin(), cur);
            std::vector<DropItem> items{{tr(S::None), Icon::None, snow3}};
            taskIds = {0};
            int sel = 0;
            for (auto& t : tasks) {
                items.push_back({t.title, Icon::None, a.projectColor(t.projectId)});
                if (t.id == n.taskId) sel = (int)taskIds.size();
                taskIds.push_back(t.id);
            }
            if (dropdown(c, makeId("nd-task"), {x + fw + 10, y, fw, fieldH}, items, sel, tr(S::None))) {
                n.taskId = taskIds[sel];
                Task t;
                if (n.taskId && a.st.getTask(n.taskId, t) && !n.projectId) n.projectId = t.projectId;
            }
        }
        Date d = n.date;
        if (dateField(c, makeId("nd-date"), {x + 2 * (fw + 10), y, fw, fieldH}, d, a.prefs.fdow, tr(S::NoDate))) n.date = d;
        y += fieldH + 12;
        // people, tags, colour, pin
        static std::vector<i64> pIds, tIds;
        float px = x;
        Id pid = makeId("nd-people");
        std::wstring pl = n.people.empty() ? std::wstring(tr(S::PeopleLabel)) : std::wstring(tr(S::PeopleLabel)) + L" " + std::to_wstring(n.people.size());
        float pw = pillWidth(a, pl, Icon::Users);
        Rect pr{px, y, pw, 30};
        if (pill(a, pid, pr, pl, Icon::Users, !n.people.empty())) c.openMulti(pid, pr, peopleDrop(a, n.people, pIds), false, 260);
        peopleDrop(a, n.people, pIds);
        if (takeMulti(a, pid, pIds, n.people)) c.updateMultiItems(pid, peopleDrop(a, n.people, pIds));
        px += pw + 6;
        Id tid = makeId("nd-tags");
        std::wstring tl = n.tags.empty() ? std::wstring(tr(S::Tags)) : std::wstring(tr(S::Tags)) + L" " + std::to_wstring(n.tags.size());
        float tw = pillWidth(a, tl, Icon::Tag);
        Rect tr2{px, y, tw, 30};
        if (pill(a, tid, tr2, tl, Icon::Tag, !n.tags.empty())) c.openMulti(tid, tr2, tagsDrop(a, n.tags, tIds), true, 240);
        tagsDrop(a, n.tags, tIds);
        if (takeMulti(a, tid, tIds, n.tags)) c.updateMultiItems(tid, tagsDrop(a, n.tags, tIds));
        std::wstring created;
        if (c.takeMultiCreate(tid, created)) { i64 nt = a.st.findOrCreateTag(created); if (nt) { n.tags.push_back(nt); c.updateMultiItems(tid, tagsDrop(a, n.tags, tIds)); } }
        px += tw + 14;
        if (swatch(c, makeId("nd-col-none"), {px, y + 3, 24, 24}, night3, n.color < 0)) n.color = -1;
        px += 28;
        for (int k = 0; k < 16 && px + 26 < x + w - 110; ++k) {
            if (swatch(c, makeId((int64_t)k, makeId("nd-col")), {px, y + 3, 24, 24}, palette(k), n.color == k)) n.color = k;
            px += 28;
        }
        bool pin = n.pinned;
        float cw = g.measure(tr(S::Pin), Font::Body) + 30;
        if (checkbox(c, makeId("nd-pin"), {x + w - cw, y, cw, 30}, pin, tr(S::Pin), look.accent)) n.pinned = pin;
        // footer
        bool ok = !trim(n.title).empty() || !trim(n.body).empty();
        int res = footer(a, r, tr(S::Save), tr(S::Cancel), ok);
        if (!isNew) {
            if (button(c, makeId("nd-del"), {r.x + 24, r.b() - 24 - buttonH, 120, buttonH}, tr(S::Delete), Btn::Danger, Icon::Trash)) {
                a.st.deleteNote(n.id);
                a.showToast(tr(S::MovedToTrash), true);
                done = true;
                return;
            }
        }
        if (res == 2) done = true;
        if ((res == 1 || ar.submitted) && ok) {
            if (isNew) a.st.createNote(n);
            else a.st.saveNote(orig, n);
            done = true;
        }
    }
};

// ---------------------------------------------------------------- project

const Icon kProjectIcons[] = {Icon::Folder, Icon::Briefcase, Icon::Building, Icon::Hammer, Icon::Truck, Icon::Laptop, Icon::Heart, Icon::Book,
                              Icon::Globe, Icon::Megaphone, Icon::Film, Icon::Music, Icon::Leaf, Icon::Sparkle, Icon::Coins, Icon::Cart,
                              Icon::Plane, Icon::Wrench, Icon::Box, Icon::Phone, Icon::Bolt, Icon::Camera, Icon::Home, Icon::Target,
                              Icon::Star, Icon::Feather, Icon::Pulse, Icon::Users};

struct ProjectDialog : Dialog {
    Project p, orig;
    bool isNew;
    bool keyTouched = false;
    std::vector<i64> members;
    bool first = true;
    ProjectDialog(const Project* e) : isNew(!e) {
        if (e) { p = *e; orig = *e; keyTouched = true; }
    }
    float width() const override { return 640; }
    float height(App& a) const override { return std::min(a.gfx.heightDip() - 60, 700.0f); }
    void draw(App& a, Ctx& c, const Rect& r) override {
        auto& g = a.gfx;
        if (first) {
            first = false;
            if (isNew) {
                p.color = (int)((a.st.projects.size() * 3 + 1) % 16);
                p.ownerId = a.st.meId();
            } else for (auto& m : a.st.members(p.id)) members.push_back(m.first);
            c.requestFocus(makeId("pd-name"));
        }
        float y = frame(a, *this, r, isNew ? tr(S::ProjectNew) : tr(S::Edit), p.icon);
        float x = r.x + 24, w = r.w - 48;
        Rect view{x - 4, y, w + 8, r.b() - y - 24 - buttonH - 16};
        static float h = 600;
        float off = c.scrollBegin(makeId("pd-scroll"), view, h);
        y -= off;
        float y0 = y;
        y = label(a, x, y, w, tr(S::Name));
        std::wstring before = p.name;
        textField(c, makeId("pd-name"), {x, y, w - 130, fieldH}, p.name, tr(S::ProjectNamePh));
        if (!keyTouched && p.name != before) {
            // key from initials of the name, up to 4 letters
            std::wstring k = upper(initialsOf(p.name));
            if (k.size() < 2) { k = upper(trim(p.name)).substr(0, 3); }
            p.key = k.substr(0, 4);
        }
        FieldOpts ko;
        ko.maxLen = 6;
        if (textField(c, makeId("pd-key"), {x + w - 120, y, 120, fieldH}, p.key, tr(S::KeyLabel), ko).changed) keyTouched = true;
        y += fieldH + 14;
        y = label(a, x, y, w, tr(S::Color));
        float sx = x;
        for (int k = 0; k < 16; ++k) {
            if (swatch(c, makeId((int64_t)k, makeId("pd-col")), {sx, y, 26, 26}, palette(k), p.color == k)) p.color = k;
            sx += 32;
        }
        y += 38;
        y = label(a, x, y, w, tr(S::IconLabel));
        sx = x;
        float sy = y;
        for (Icon ic : kProjectIcons) {
            if (sx + 34 > x + w) { sx = x; sy += 38; }
            Rect ir{sx, sy, 34, 34};
            if (iconButton(c, makeId((int64_t)ic, makeId("pd-icon")), ir, ic, p.icon == ic ? palette(p.color) : snow3, p.icon == ic, 18)) p.icon = ic;
            sx += 38;
        }
        y = sy + 46;
        bool pers = p.personal;
        if (toggle(c, makeId("pd-pers"), {x, y + 3, 44, 24}, pers)) p.personal = pers;
        g.text(tr(S::PersonalProject), {x + 56, y, w - 56, 30}, Font::Body, snow1);
        y += 42;
        float fw = (w - 20) / 3;
        label(a, x, y, fw, tr(S::Owner));
        label(a, x + fw + 10, y, fw, tr(S::StartDate));
        label(a, x + 2 * (fw + 10), y, fw, tr(S::TargetDate));
        y += 22;
        {
            int sel = 0, k = 1;
            std::vector<i64> ids{0};
            for (auto& pe : a.st.people) if (!pe.archived) { if (pe.id == p.ownerId) sel = k; ids.push_back(pe.id); ++k; }
            if (dropdown(c, makeId("pd-owner"), {x, y, fw, fieldH}, a.personItems(true), sel)) p.ownerId = ids[sel];
        }
        dateField(c, makeId("pd-start"), {x + fw + 10, y, fw, fieldH}, p.start, a.prefs.fdow, L"—");
        dateField(c, makeId("pd-target"), {x + 2 * (fw + 10), y, fw, fieldH}, p.target, a.prefs.fdow, L"—");
        y += fieldH + 14;
        if (!isNew) {
            y = label(a, x, y, w, tr(S::SetStatus));
            int st = (int)p.status;
            st = segmented(c, makeId("pd-status"), {x, y, std::min(w, 480.0f), 34},
                           {projectStatusName(ProjectStatus::Active), projectStatusName(ProjectStatus::Paused), projectStatusName(ProjectStatus::Completed),
                            projectStatusName(ProjectStatus::Archived)},
                           st, look.accent);
            p.status = (ProjectStatus)st;
            y += 46;
        } else {
            static std::vector<i64> ids;
            Id mid = makeId("pd-members");
            std::wstring ml = std::wstring(tr(S::TabMembers)) + (members.empty() ? L"" : L" " + std::to_wstring(members.size()));
            float mw = pillWidth(a, ml, Icon::Users);
            Rect mr{x, y, mw, 30};
            if (pill(a, mid, mr, ml, Icon::Users, !members.empty())) c.openMulti(mid, mr, peopleDrop(a, members, ids), true, 260);
            peopleDrop(a, members, ids);
            if (takeMulti(a, mid, ids, members)) c.updateMultiItems(mid, peopleDrop(a, members, ids));
            std::wstring created;
            if (c.takeMultiCreate(mid, created)) {
                i64 pid = a.st.createPerson(makePerson(a, created));
                if (pid) { members.push_back(pid); c.updateMultiItems(mid, peopleDrop(a, members, ids)); }
            }
            float ax = x + mw + 10;
            for (i64 m : members) { avatar(c, ax + 11, y + 15, 11, a.personInitials(m), a.personColor(m)); ax += 26; if (ax > x + w - 20) break; }
            y += 44;
        }
        y = label(a, x, y, w, tr(S::Description));
        AreaOpts ao;
        ao.minH = 90;
        y += textArea(c, makeId("pd-desc"), {x, y, w, 0}, p.description, tr(S::DescriptionPh), ao).height + 10;
        float nh = y - y0 + 10;
        if (std::fabs(nh - h) > 1) { h = nh; c.repaint = true; }
        c.scrollEnd();
        bool ok = !trim(p.name).empty();
        int res = footer(a, r, isNew ? tr(S::Create) : tr(S::Save), tr(S::Cancel), ok);
        if (res == 2) done = true;
        if (res == 1 && ok) {
            p.name = trim(p.name);
            p.key = upper(trim(p.key));
            if (isNew) {
                i64 id = a.st.createProject(p, members);
                done = true;
                if (id) a.openProject(id);
            } else {
                a.st.saveProject(orig, p);
                done = true;
            }
        }
    }
};

// ---------------------------------------------------------------- person

struct PersonDialog : Dialog {
    Person p, orig;
    bool isNew;
    bool initialsTouched = false;
    bool first = true;
    PersonDialog(const Person* e) : isNew(!e) {
        if (e) { p = *e; orig = *e; initialsTouched = true; }
    }
    float width() const override { return 560; }
    float height(App&) const override { return 560; }
    void draw(App& a, Ctx& c, const Rect& r) override {
        if (first) { first = false; if (isNew) p.color = (int)((a.st.people.size() * 5 + 3) % 16); c.requestFocus(makeId("prd-name")); }
        float y = frame(a, *this, r, isNew ? tr(S::PersonNew) : tr(S::Edit), Icon::User);
        float x = r.x + 24, w = r.w - 48;
        avatar(c, x + 24, y + 30, 24, p.initials.empty() ? L"?" : p.initials, palette(p.color));
        float fx = x + 64, fw = w - 64;
        y = label(a, fx, y, fw, tr(S::Name));
        std::wstring before = p.name;
        textField(c, makeId("prd-name"), {fx, y, fw - 90, fieldH}, p.name, tr(S::PersonNamePh));
        if (!initialsTouched && before != p.name) p.initials = initialsOf(p.name);
        FieldOpts io;
        io.maxLen = 3;
        if (textField(c, makeId("prd-ini"), {fx + fw - 80, y, 80, fieldH}, p.initials, L"АБ", io).changed) initialsTouched = true;
        y += fieldH + 12;
        y = label(a, x, y, w, tr(S::TitleLabel));
        textField(c, makeId("prd-title"), {x, y, w, fieldH}, p.title, tr(S::TitlePh));
        y += fieldH + 12;
        float sx = x;
        for (int k = 0; k < 16; ++k) {
            if (swatch(c, makeId((int64_t)k, makeId("prd-col")), {sx, y, 24, 24}, palette(k), p.color == k)) p.color = k;
            sx += 30;
        }
        y += 36;
        y = label(a, x, y, w, tr(S::Contacts));
        AreaOpts ao;
        ao.minH = 60;
        ao.maxH = 90;
        y += textArea(c, makeId("prd-contacts"), {x, y, w, 0}, p.contacts, tr(S::ContactsPh), ao).height + 10;
        y = label(a, x, y, w, tr(S::NoteLabel));
        y += textArea(c, makeId("prd-note"), {x, y, w, 0}, p.note, L"", ao).height + 10;
        bool ok = !trim(p.name).empty();
        int res = footer(a, r, isNew ? tr(S::Create) : tr(S::Save), tr(S::Cancel), ok);
        if (res == 2) done = true;
        if (res == 1 && ok) {
            p.name = trim(p.name);
            if (p.initials.empty()) p.initials = initialsOf(p.name);
            if (isNew) a.st.createPerson(p);
            else a.st.savePerson(orig, p);
            done = true;
        }
    }
};

// ---------------------------------------------------------------- link between projects (ADR-0010)

struct ConnectionDialog : Dialog {
    Connection cn, orig;
    bool isNew;
    bool first = true;
    ConnectionDialog(const Connection* e, i64 withProject, i64 withProject2) : isNew(!e) {
        if (e) { cn = *e; orig = *e; return; }
        if (withProject) cn.projects.push_back(withProject);
        if (withProject2 && withProject2 != withProject) cn.projects.push_back(withProject2);
    }
    float width() const override { return 580; }
    float height(App&) const override { return 520; }
    void draw(App& a, Ctx& c, const Rect& r) override {
        auto& g = a.gfx;
        if (first) { first = false; if (isNew) cn.color = (int)((a.st.connections.size() * 3 + 8) % 16); c.requestFocus(makeId("cd-name")); }
        float y = frame(a, *this, r, isNew ? tr(S::LinkNew) : tr(S::Edit), Icon::Link);
        float x = r.x + 24, w = r.w - 48;
        y = label(a, x, y, w, tr(S::Name));
        textField(c, makeId("cd-name"), {x, y, w, fieldH}, cn.name, tr(S::LinkNamePh));
        y += fieldH + 12;
        y = label(a, x, y, w, tr(S::Description));
        AreaOpts ao;
        ao.minH = 70;
        ao.maxH = 120;
        y += textArea(c, makeId("cd-desc"), {x, y, w, 0}, cn.description, tr(S::LinkDescPh), ao).height + 12;
        float sx = x;
        for (int k = 0; k < 16; ++k) {
            if (swatch(c, makeId((int64_t)k, makeId("cd-col")), {sx, y, 24, 24}, palette(k), cn.color == k)) cn.color = k;
            sx += 30;
        }
        y += 38;
        y = label(a, x, y, w, tr(S::NavProjects));
        static std::vector<i64> ids;
        Id pid = makeId("cd-projects");
        Rect ab{x, y, 32, 30};
        if (iconButton(c, pid, ab, Icon::Plus, look.accent, false, 16)) c.openMulti(pid, ab, projectsDrop(a, cn.projects, ids, false), false, 280);
        projectsDrop(a, cn.projects, ids, false);
        if (takeMulti(a, pid, ids, cn.projects)) c.updateMultiItems(pid, projectsDrop(a, cn.projects, ids, false));
        float px = x + 40, py = y;
        for (size_t i = 0; i < cn.projects.size(); ++i) {
            i64 p = cn.projects[i];
            std::wstring n = a.st.projectName(p);
            float cw = chipWidth(c, n, Icon::None, true);
            if (px + cw > x + w) { px = x + 40; py += 32; }
            if (chip(c, makeId(p, makeId("cd-p")), {px, py + 2, cw, 26}, n, a.projectColor(p), Icon::None, true) == 2) {
                cn.projects.erase(cn.projects.begin() + i);
                break;
            }
            px += cw + 6;
        }
        y = py + 40;
        bool ok = !trim(cn.name).empty() && cn.projects.size() >= 2;
        if (cn.projects.size() < 2) g.text(tr(S::LinkNeedsTwo), {x, y, w, 20}, Font::Caption, snow3);
        int res = footer(a, r, isNew ? tr(S::Create) : tr(S::Save), tr(S::Cancel), ok);
        if (res == 2) done = true;
        if (res == 1 && ok) {
            cn.name = trim(cn.name);
            if (isNew) {
                i64 id = a.st.createConnection(cn);
                done = true;
                if (id) a.openConnection(id);
            } else {
                a.st.saveConnection(orig, cn);
                done = true;
            }
        }
    }
};

// ---------------------------------------------------------------- confirm, text

struct ConfirmDialog : Dialog {
    std::wstring title, text, action;
    std::function<void(App&)> fn;
    bool danger;
    ConfirmDialog(std::wstring t, std::wstring x, std::wstring ac, std::function<void(App&)> f, bool d)
        : title(std::move(t)), text(std::move(x)), action(std::move(ac)), fn(std::move(f)), danger(d) {}
    float width() const override { return 480; }
    float height(App& a) const override { return 170 + std::min(200.0f, a.gfx.wrappedHeight(text, Font::Body, 432)); }
    void draw(App& a, Ctx& c, const Rect& r) override {
        float y = frame(a, *this, r, title, danger ? Icon::Trash : Icon::Info);
        float th = a.gfx.wrappedHeight(text, Font::Body, r.w - 48);
        a.gfx.textWrapped(text, {r.x + 24, y, r.w - 48, std::min(th + 2, 200.0f)}, Font::Body, snow2);
        int res = footer(a, r, action, tr(S::Cancel), true, danger ? Btn::Danger : Btn::Primary);
        if (c.consumeKey(VK_RETURN)) res = 1;
        if (res == 2) done = true;
        if (res == 1) { done = true; fn(a); }
    }
};

struct TextDialog : Dialog {
    std::wstring title, ph, text;
    std::function<void(App&, const std::wstring&)> fn;
    bool first = true;
    TextDialog(std::wstring t, std::wstring p, std::wstring i, std::function<void(App&, const std::wstring&)> f)
        : title(std::move(t)), ph(std::move(p)), text(std::move(i)), fn(std::move(f)) {}
    float width() const override { return 460; }
    float height(App&) const override { return 210; }
    void draw(App& a, Ctx& c, const Rect& r) override {
        if (first) { first = false; c.requestFocus(makeId("td-text")); }
        float y = frame(a, *this, r, title);
        FieldResult fr = textField(c, makeId("td-text"), {r.x + 24, y, r.w - 48, fieldH}, text, ph);
        bool ok = !trim(text).empty();
        int res = footer(a, r, tr(S::Ok), tr(S::Cancel), ok);
        if (res == 2) done = true;
        if ((res == 1 || fr.submitted) && ok) { done = true; fn(a, trim(text)); }
    }
};

// ---------------------------------------------------------------- approval and "done by" (ADR-0008)

struct ApproveDialog : Dialog {
    i64 taskId;
    bool approveIt;
    int personSel = -1;
    std::wstring comment;
    std::vector<i64> ids;
    ApproveDialog(i64 t, bool ap) : taskId(t), approveIt(ap) {}
    float width() const override { return 520; }
    float height(App&) const override { return 380; }
    void draw(App& a, Ctx& c, const Rect& r) override {
        if (personSel < 0) {
            // approvers of the task first, then me
            ids.clear();
            for (auto& p : a.st.taskPeople(taskId)) if (p.role == Role::Approver) ids.push_back(p.personId);
            if (std::find(ids.begin(), ids.end(), a.st.meId()) == ids.end()) ids.push_back(a.st.meId());
            for (auto& p : a.st.people) if (!p.archived && std::find(ids.begin(), ids.end(), p.id) == ids.end()) ids.push_back(p.id);
            personSel = 0;
            c.requestFocus(makeId("ad-comment"));
        }
        float y = frame(a, *this, r, approveIt ? tr(S::Approve) : tr(S::ReturnForWork), approveIt ? Icon::Approve : Icon::Return);
        float x = r.x + 24, w = r.w - 48;
        Task t;
        a.st.getTask(taskId, t);
        a.gfx.text(t.title, {x, y, w, 22}, Font::BodyStrong, snow1);
        y += 32;
        y = label(a, x, y, w, tr(S::Who));
        std::vector<DropItem> items;
        for (i64 id : ids) { const Person* p = a.st.person(id); DropItem d{p ? p->name : L"?", Icon::None, a.personColor(id)}; d.initials = a.personInitials(id); items.push_back(d); }
        dropdown(c, makeId("ad-who"), {x, y, w, fieldH}, items, personSel);
        y += fieldH + 12;
        y = label(a, x, y, w, tr(S::CommentPh));
        AreaOpts ao;
        ao.minH = 80;
        ao.maxH = 120;
        AreaResult ar = textArea(c, makeId("ad-comment"), {x, y, w, 0}, comment, approveIt ? L"" : tr(S::CommentRequired), ao);
        bool ok = approveIt || !trim(comment).empty();
        int res = footer(a, r, approveIt ? tr(S::Approve) : tr(S::ReturnForWork), tr(S::Cancel), ok);
        if (res == 2) done = true;
        if ((res == 1 || ar.submitted) && ok) {
            i64 pid = ids[std::clamp(personSel, 0, (int)ids.size() - 1)];
            a.st.approve(taskId, pid, approveIt, trim(comment));
            a.showToast(approveIt ? tr(S::ApprovedMsg) : tr(S::ReturnedMsg), true);
            done = true;
        }
    }
};

struct DoneByDialog : Dialog {
    i64 taskId, statusId;
    int sel = -1;
    std::vector<i64> ids;
    DoneByDialog(i64 t, i64 s) : taskId(t), statusId(s) {}
    float width() const override { return 480; }
    float height(App&) const override { return 300; }
    void draw(App& a, Ctx& c, const Rect& r) override {
        Task t;
        if (!a.st.getTask(taskId, t)) { done = true; return; }
        if (sel < 0) {
            ids.clear();
            if (t.responsibleId) ids.push_back(t.responsibleId);
            for (i64 e : t.executors) if (std::find(ids.begin(), ids.end(), e) == ids.end()) ids.push_back(e);
            if (std::find(ids.begin(), ids.end(), a.st.meId()) == ids.end()) ids.push_back(a.st.meId());
            for (auto& p : a.st.people) if (!p.archived && std::find(ids.begin(), ids.end(), p.id) == ids.end()) ids.push_back(p.id);
            sel = 0;
        }
        // one person only: nothing to ask
        if (ids.size() == 1) { a.st.setStatus(taskId, statusId, ids[0]); done = true; return; }
        float y = frame(a, *this, r, tr(S::DoneBy), Icon::Check);
        float x = r.x + 24, w = r.w - 48;
        a.gfx.text(t.title, {x, y, w, 22}, Font::BodyStrong, snow1);
        y += 32;
        std::vector<DropItem> items;
        for (i64 id : ids) { DropItem d{a.st.personName(id), Icon::None, a.personColor(id)}; d.initials = a.personInitials(id); items.push_back(d); }
        dropdown(c, makeId("db-who"), {x, y, w, fieldH}, items, sel);
        y += fieldH + 12;
        if (t.checkTotal > t.checkDone) {
            a.gfx.icon(Icon::Info, {x, y + 2, 16, 16}, yellow, 1.6f);
            a.gfx.text(std::wstring(tr(S::ChecklistIncomplete)) + L": " + std::to_wstring(t.checkDone) + L"/" + std::to_wstring(t.checkTotal),
                       {x + 24, y, w - 24, 20}, Font::Small, yellow);
        }
        int res = footer(a, r, tr(S::Done), tr(S::Cancel));
        if (c.consumeKey(VK_RETURN)) res = 1;
        if (res == 2) done = true;
        if (res == 1) {
            a.st.setStatus(taskId, statusId, ids[std::clamp(sel, 0, (int)ids.size() - 1)]);
            done = true;
        }
    }
};

// ---------------------------------------------------------------- PIN (ADR-0014)

struct PinDialog : Dialog {
    PinMode mode;
    std::wstring cur, p1, p2, err;
    bool first = true;
    explicit PinDialog(PinMode m) : mode(m) {}
    float width() const override { return 440; }
    float height(App&) const override { return mode == PinMode::Change ? 400 : mode == PinMode::Set ? 330 : 250; }
    void draw(App& a, Ctx& c, const Rect& r) override {
        if (first) { first = false; c.requestFocus(makeId(mode == PinMode::Set ? "pin-1" : "pin-cur")); }
        S title = mode == PinMode::Set ? S::SetPin : mode == PinMode::Change ? S::ChangePin : S::RemovePin;
        float y = frame(a, *this, r, tr(title), Icon::Lock);
        float x = r.x + 24, w = r.w - 48;
        FieldOpts fo;
        fo.password = true;
        fo.digitsOnly = true;
        fo.maxLen = 4;
        fo.font = Font::Subtitle;
        FieldResult last{};
        if (mode != PinMode::Set) {
            y = label(a, x, y, w, tr(S::PinCurrent));
            last = textField(c, makeId("pin-cur"), {x, y, 160, 44}, cur, L"••••", fo);
            y += 56;
        }
        if (mode != PinMode::Remove) {
            y = label(a, x, y, w, tr(S::PinNew));
            last = textField(c, makeId("pin-1"), {x, y, 160, 44}, p1, L"••••", fo);
            y += 56;
            y = label(a, x, y, w, tr(S::PinRepeat));
            last = textField(c, makeId("pin-2"), {x, y, 160, 44}, p2, L"••••", fo);
            y += 52;
        }
        if (!err.empty()) a.gfx.text(err, {x, y, w, 20}, Font::Small, red);
        else if (mode == PinMode::Set) a.gfx.text(tr(S::PinHint), {x, y, w, 20}, Font::Caption, snow3);
        bool ok = mode == PinMode::Remove ? cur.size() == 4 : (p1.size() == 4 && p2.size() == 4 && (mode == PinMode::Set || cur.size() == 4));
        int res = footer(a, r, tr(mode == PinMode::Remove ? S::RemovePin : S::Save), tr(S::Cancel), ok, mode == PinMode::Remove ? Btn::Danger : Btn::Primary);
        if (res == 2) done = true;
        if ((res == 1 || last.submitted) && ok) {
            if (mode != PinMode::Set && !a.vault.checkPin(cur)) { err = errorText(Ec::WrongPin); cur.clear(); return; }
            if (mode != PinMode::Remove && p1 != p2) { err = tr(S::PinMismatch); p2.clear(); return; }
            Status s = mode == PinMode::Remove ? a.vault.removePin() : a.vault.setPin(p1);
            if (!s) { err = errorText(s.code); return; }
            a.showToast(tr(mode == PinMode::Remove ? S::PinRemovedMsg : S::PinSetMsg));
            done = true;
        }
    }
};

// ---------------------------------------------------------------- export and import (ADR-0016)

struct ExportDialog : Dialog {
    std::wstring pass, pass2;
    int mode = 0;   // 0 password, 1 no password
    std::wstring err;
    float width() const override { return 540; }
    float height(App&) const override { return 400; }
    void draw(App& a, Ctx& c, const Rect& r) override {
        float y = frame(a, *this, r, tr(S::ExportTitle), Icon::Upload);
        float x = r.x + 24, w = r.w - 48;
        float th = a.gfx.wrappedHeight(tr(S::ExportHint), Font::Body, w);
        a.gfx.textWrapped(tr(S::ExportHint), {x, y, w, th + 2}, Font::Body, snow2);
        y += th + 16;
        mode = segmented(c, makeId("ex-mode"), {x, y, 320, 34}, {tr(S::BackupPassword), tr(S::PinOff)}, mode, look.accent);
        y += 48;
        if (mode == 0) {
            FieldOpts fo;
            fo.password = true;
            textField(c, makeId("ex-pass"), {x, y, w, fieldH}, pass, tr(S::BackupPasswordPh), fo);
            y += fieldH + 8;
            textField(c, makeId("ex-pass2"), {x, y, w, fieldH}, pass2, tr(S::PinRepeat), fo);
            y += fieldH + 10;
        } else {
            a.gfx.icon(Icon::Info, {x, y + 2, 16, 16}, yellow, 1.6f);
            a.gfx.textWrapped(tr(S::NoPasswordWarn), {x + 24, y, w - 24, 40}, Font::Small, yellow);
            y += 44;
        }
        if (!err.empty()) a.gfx.text(err, {x, y, w, 20}, Font::Small, red);
        bool ok = mode == 1 || (!pass.empty() && pass == pass2);
        int res = footer(a, r, tr(S::Export), tr(S::Cancel), ok);
        if (res == 2) done = true;
        if (res == 1 && ok) {
            std::wstring path = a.pickSave(L"Zenithar-" + fromUtf8(a.today.iso()) + L".znbackup", L"Zenithar backup (*.znbackup)", L"znbackup");
            if (path.empty()) return;
            Status s = exportBackup(a.vault, a.st, path, mode == 0 ? BackupMode::Password : BackupMode::Plain, pass);
            if (!s) { err = errorText(s.code); return; }
            wipe(pass.data(), pass.size() * sizeof(wchar_t));
            wipe(pass2.data(), pass2.size() * sizeof(wchar_t));
            done = true;
            a.showToastAction(tr(S::ExportOk), tr(S::ShowInFolder), [&a, path] { a.showInFolder(path); });
        }
    }
};

struct ImportDialog : Dialog {
    std::wstring path, pass, err;
    BackupMode mode;
    BackupPreview pv;
    bool havePreview = false, resetPin = false;
    ImportDialog(std::wstring p, BackupMode m) : path(std::move(p)), mode(m) {}
    float width() const override { return 560; }
    float height(App&) const override { return 430; }
    void draw(App& a, Ctx& c, const Rect& r) override {
        float y = frame(a, *this, r, tr(S::ImportTitle), Icon::Download);
        float x = r.x + 24, w = r.w - 48;
        size_t k = path.find_last_of(L"\\/");
        a.gfx.text(k == std::wstring::npos ? path : path.substr(k + 1), {x, y, w, 22}, Font::BodyStrong, snow1);
        y += 30;
        if (!havePreview && mode != BackupMode::Password) {
            auto p = readBackupPreview(a.vault, path, L"");
            if (p) { pv = p.value; havePreview = true; } else err = errorText(p.status.code);
        }
        if (mode == BackupMode::Password && !havePreview) {
            FieldOpts fo;
            fo.password = true;
            FieldResult fr = textField(c, makeId("im-pass"), {x, y, w - 130, fieldH}, pass, tr(S::PasswordPh), fo);
            if (button(c, makeId("im-check"), {x + w - 120, y, 120, fieldH}, tr(S::Continue), Btn::Secondary) || fr.submitted) {
                auto p = readBackupPreview(a.vault, path, pass);
                if (p) { pv = p.value; havePreview = true; err.clear(); } else err = errorText(p.status.code);
            }
            y += fieldH + 12;
        }
        if (havePreview) {
            std::wstring when = pv.created ? dateLong(Date::fromDays((int)(pv.created / 86400))) : L"";
            a.gfx.text(std::wstring(tr(S::BackupFrom)) + L" " + when + L" · Zenithar " + fromUtf8(pv.appVersion), {x, y, w, 20}, Font::Small, snow2);
            y += 24;
            std::wstring counts = countOf(pv.projects, S::ProjectOne, S::ProjectFew, S::ProjectMany) + L" · " + countOf(pv.tasks, S::TaskOne, S::TaskFew, S::TaskMany) +
                                  L" · " + countOf(pv.notes, S::NoteOne, S::NoteFew, S::NoteMany) + L" · " + tr(S::PeopleLabel) + L" " + std::to_wstring(pv.people);
            if (pv.diary) counts += L" · " + countOf(pv.diary, S::DiaryEntryOne, S::DiaryEntryFew, S::DiaryEntryMany);
            a.gfx.text(counts, {x, y, w, 20}, Font::Small, snow1);
            y += 34;
            if (pv.hasPin) {
                bool rp = resetPin;
                float cw = a.gfx.measure(tr(S::ResetPinOnImport), Font::Body) + 30;
                if (checkbox(c, makeId("im-rp"), {x, y, cw, 30}, rp, tr(S::ResetPinOnImport), look.accent)) resetPin = rp;
                y += 38;
            }
            a.gfx.icon(Icon::Info, {x, y + 2, 16, 16}, yellow, 1.6f);
            a.gfx.textWrapped(tr(S::ImportReplaceWarn), {x + 24, y, w - 24, 40}, Font::Small, yellow);
            y += 44;
        }
        if (!err.empty()) a.gfx.text(err, {x, y, w, 20}, Font::Small, red);
        int res = footer(a, r, tr(S::Import), tr(S::Cancel), havePreview, Btn::Danger);
        if (res == 2) done = true;
        if (res == 1 && havePreview) {
            Status s = importBackup(a.vault, a.st, path, pass, resetPin);
            wipe(pass.data(), pass.size() * sizeof(wchar_t));
            if (!s) { err = errorText(s.code); return; }
            done = true;
            a.deferred = [&a] {
                if (a.vault.hasPin() && !a.st.isOpen()) { a.screen = Screen::Unlock; return; }
                a.afterOpen();
                a.showToast(tr(S::ImportOk));
            };
        }
    }
};

// ---------------------------------------------------------------- Markdown journal export (ADR-0011)

struct MdExportDialog : Dialog {
    i64 projectId;
    int period = 0;
    bool keyOnly = false;
    bool inc[6] = {true, true, true, true, false, true};
    Date from, to;
    explicit MdExportDialog(i64 p) : projectId(p) {}
    float width() const override { return 560; }
    float height(App&) const override { return 520; }
    void draw(App& a, Ctx& c, const Rect& r) override {
        std::wstring title = projectId ? a.st.projectName(projectId) : std::wstring(tr(S::MdAllLog));
        float y = frame(a, *this, r, std::wstring(tr(S::ExportMd)) + L": " + title, Icon::FileMd);
        float x = r.x + 24, w = r.w - 48;
        y = label(a, x, y, w, tr(S::MdPeriod));
        period = segmented(c, makeId("md-period"), {x, y, w, 34}, {tr(S::AllTime), tr(S::ThisMonth), tr(S::LastMonth), tr(S::Last7Days)}, period, look.accent);
        y += 46;
        y = label(a, x, y, w, tr(S::MdSections));
        S names[] = {S::MdIncludeSummary, S::MdIncludeTasks, S::MdIncludeJournal, S::MdIncludePlan, S::MdIncludeNotes, S::MdIncludeMembers};
        for (int k = 0; k < 6; ++k) {
            if (!projectId && (k == 3 || k == 5)) continue;
            checkbox(c, makeId((int64_t)k, makeId("md-inc")), {x + (k % 2) * (w / 2), y + (k / 2) * 34, w / 2 - 10, 30}, inc[k], tr(names[k]), look.accent);
        }
        y += 3 * 34 + 12;
        y = label(a, x, y, w, tr(S::MdDetail));
        int ko = keyOnly ? 1 : 0;
        ko = segmented(c, makeId("md-detail"), {x, y, 360, 34}, {tr(S::MdAllEvents), tr(S::MdKeyEvents)}, ko, look.accent);
        keyOnly = ko == 1;
        int res = footer(a, r, tr(S::Export), tr(S::Cancel));
        if (res == 2) done = true;
        if (res == 1) {
            ProjectLogData d;
            d.allProjects = projectId == 0;
            d.title = title;
            d.today = a.today;
            d.exportedAt = dateLong(a.today) + L" " + fromUtf8(localTimeOfUtc(utcNowIso()));
            d.appVersion = fromUtf8(kAppVersion);
            d.incSummary = inc[0];
            d.incTasks = inc[1];
            d.incJournal = inc[2];
            d.incPlan = inc[3] && projectId;
            d.incNotes = inc[4];
            d.incMembers = inc[5] && projectId;
            d.keyOnly = keyOnly;
            if (period == 1) { d.from = a.today.firstOfMonth(); d.to = a.today; }
            else if (period == 2) { d.from = a.today.firstOfMonth().addMonths(-1); d.to = a.today.firstOfMonth().addDays(-1); }
            else if (period == 3) { d.from = a.today.addDays(-6); d.to = a.today; }
            if (const Project* p = a.st.project(projectId)) {
                d.owner = a.st.personName(p->ownerId);
                d.projectStatus = projectStatusName(p->status);
                for (auto& m : a.st.members(projectId)) d.members += (d.members.empty() ? L"" : L", ") + a.st.personName(m.first) + (m.second.empty() ? L"" : L" (" + m.second + L")");
                for (i64 lp : a.st.linkedProjects(projectId)) d.links += (d.links.empty() ? L"" : L", ") + a.st.projectName(lp);
            }
            TaskQuery q;
            q.projectId = projectId ? projectId : -1;
            auto tasks = a.st.queryTasks(q);
            for (auto& t : tasks) {
                ++d.tasksTotal;
                if (t.cat == StatusCat::Done) ++d.tasksDone;
                if (t.cat == StatusCat::Active || t.cat == StatusCat::Review) ++d.tasksActive;
                if (t.cat == StatusCat::Waiting) ++d.tasksWaiting;
                if (t.overdue(a.today)) ++d.tasksOverdue;
                if (t.closed()) continue;
                MdTaskRow row;
                row.due = t.due;
                row.title = t.title;
                row.status = a.st.statusName(t.statusId);
                row.responsible = a.st.personName(t.responsibleId);
                for (i64 e : t.executors) row.executors += (row.executors.empty() ? L"" : L", ") + a.st.personName(e);
                d.tasks.push_back(row);
            }
            d.approvals = a.st.approvalsCount(projectId ? projectId : -1, true);
            d.returns = a.st.approvalsCount(projectId ? projectId : -1, false);
            ActivityQuery aq;
            aq.projectId = projectId ? projectId : -1;
            aq.from = d.from;
            aq.to = d.to;
            aq.keyOnly = keyOnly;
            aq.desc = false;
            d.events = a.st.activities(aq);
            if (d.incPlan) {
                for (auto& it : a.st.planItems(projectId, 0)) {
                    MdPlanRow pr;
                    pr.level = it.parentId ? 1 : 0;
                    pr.done = it.status == PlanStatus::Done;
                    pr.title = it.title;
                    pr.meta = planStatusName(it.status);
                    if (it.horizon != Horizon::None) pr.meta += L", " + horizonName(it.horizon);
                    if (it.target.set()) pr.meta += L", " + dateNum(it.target);
                    d.plan.push_back(pr);
                }
            }
            if (d.incNotes) {
                NoteQuery nq;
                if (projectId) nq.projects = {projectId};
                for (auto& n : a.st.queryNotes(nq)) {
                    MdNoteItem it;
                    it.date = n.date.set() ? n.date : localDateOfUtc(n.updatedAt);
                    it.title = n.title;
                    it.body = n.body;
                    if (n.taskId) { Task t; if (a.st.getTask(n.taskId, t)) it.context = std::wstring(tr(S::MdForTask)) + L" «" + t.title + L"»"; }
                    d.notes.push_back(it);
                }
            }
            std::wstring md = renderProjectLog(d);
            std::wstring safe = title;
            for (auto& ch : safe) if (wcschr(L"\\/:*?\"<>|", ch)) ch = L'_';
            std::wstring path = a.pickSave(safe + L" " + fromUtf8(a.today.iso()) + L".md", L"Markdown (*.md)", L"md");
            if (path.empty()) return;
            done = true;
            if (writeTextUtf8(path, md)) a.showToastAction(tr(S::ExportDone), tr(S::ShowInFolder), [&a, path] { a.showInFolder(path); });
            else a.showToast(errorText(Ec::Io), false, true);
        }
    }
};

// ---------------------------------------------------------------- ICS export (ADR-0016)

struct IcsDialog : Dialog {
    int scope = 0, range = 1;
    bool includeDone = false, milestones = true;
    float width() const override { return 540; }
    float height(App&) const override { return 430; }
    void draw(App& a, Ctx& c, const Rect& r) override {
        float y = frame(a, *this, r, tr(S::IcsExport), Icon::Calendar);
        float x = r.x + 24, w = r.w - 48;
        y = label(a, x, y, w, tr(S::IcsScope));
        scope = segmented(c, makeId("ics-scope"), {x, y, 360, 34}, {tr(S::IcsCurrentFilter), tr(S::IcsEverything)}, scope, look.accent);
        y += 46;
        range = segmented(c, makeId("ics-range"), {x, y, w, 34}, {tr(S::Days30), tr(S::Days90), tr(S::Days365)}, range, look.accent);
        y += 48;
        float cw = a.gfx.measure(tr(S::IcsIncludeDone), Font::Body) + 30;
        checkbox(c, makeId("ics-done"), {x, y, cw, 30}, includeDone, tr(S::IcsIncludeDone), look.accent);
        y += 36;
        cw = a.gfx.measure(tr(S::IcsMilestones), Font::Body) + 30;
        checkbox(c, makeId("ics-ms"), {x, y, cw, 30}, milestones, tr(S::IcsMilestones), look.accent);
        y += 42;
        a.gfx.textWrapped(tr(S::IcsGoogleHint), {x, y, w, 40}, Font::Caption, snow3);
        int res = footer(a, r, tr(S::Export), tr(S::Cancel));
        if (res == 2) done = true;
        if (res == 1) {
            int days = range == 0 ? 30 : range == 1 ? 90 : 365;
            TaskQuery q;
            q.from = a.today.addDays(-30);
            q.to = a.today.addDays(days);
            q.openOnly = !includeDone;
            if (scope == 0) { q.filter = &a.filter; q.connProjects = a.connProjects(); }
            q.personalNoProject = a.prefs.noProjectPersonal != 0;
            std::vector<IcsEvent> ev;
            for (auto& t : a.st.queryTasks(q)) {
                if (!t.due.set()) continue;
                if (t.milestone && !milestones) continue;
                IcsEvent e;
                e.uid = uuidHex(t.uuid) + "@zenithar";
                e.start = t.start.set() ? t.start : t.due;
                e.end = t.due;
                e.time = toUtf8(t.dueTime);
                std::wstring sum = t.title;
                if (t.milestone) sum = std::wstring(tr(S::IcsMilestonePrefix)) + L" " + sum;
                if (t.projectId) sum = L"[" + a.st.projectName(t.projectId) + L"] " + sum;
                e.summary = toUtf8(sum);
                std::wstring desc = t.description;
                if (t.responsibleId) desc = std::wstring(tr(S::RoleResponsible)) + L": " + a.st.personName(t.responsibleId) + (desc.empty() ? L"" : L"\n\n" + desc);
                e.description = toUtf8(desc);
                e.categories = toUtf8(a.st.projectName(t.projectId));
                ev.push_back(e);
            }
            std::string iso = utcNowIso();   // 2026-11-28T13:05:00.123Z -> 20261128T130500Z
            std::string stamp;
            for (char ch : iso.substr(0, 19)) if (ch != '-' && ch != ':') stamp += ch;
            stamp += "Z";
            std::string ics = icsCalendar(ev, stamp);
            std::wstring path = a.pickSave(L"Zenithar-" + fromUtf8(a.today.iso()) + L".ics", L"iCalendar (*.ics)", L"ics");
            if (path.empty()) return;
            done = true;
            Bytes b(ics.begin(), ics.end());
            if (writeFileAtomic(path, b)) a.showToastAction(tr(S::ExportDone) + std::wstring(L": ") + countOf((long long)ev.size(), S::EventOne, S::EventFew, S::EventMany),
                                                            tr(S::ShowInFolder), [&a, path] { a.showInFolder(path); });
            else a.showToast(errorText(Ec::Io), false, true);
        }
    }
};

// ---------------------------------------------------------------- repeat (ADR-0020)

struct RepeatDialog : Dialog {
    i64 taskId;
    RecRule rule;
    bool has = false, loaded = false, deleteFuture = true;
    int intervalSel = 0, monthMode = 0;
    explicit RepeatDialog(i64 t) : taskId(t) {}
    float width() const override { return 560; }
    float height(App&) const override { return 470; }
    void draw(App& a, Ctx& c, const Rect& r) override {
        Task t;
        if (!a.st.getTask(taskId, t)) { done = true; return; }
        if (!loaded) {
            loaded = true;
            Recurrence rec;
            if (t.recurrenceId && a.st.getRecurrence(t.recurrenceId, rec)) { rule = rec.rule; has = true; }
            else {
                Date base = t.due.set() ? t.due : a.today;
                rule.freq = Freq::Week;
                rule.weekdays = 1u << base.weekday();
            }
            intervalSel = std::clamp(rule.interval, 1, 4) - 1;
            monthMode = rule.monthDay == -1 ? 1 : 0;
        }
        float y = frame(a, *this, r, tr(S::Repeat), Icon::Repeat);
        float x = r.x + 24, w = r.w - 48;
        a.gfx.text(t.title, {x, y, w, 22}, Font::BodyStrong, snow1);
        y += 32;
        int f = (int)rule.freq;
        f = segmented(c, makeId("rp-freq"), {x, y, w, 34}, {tr(S::FreqDay), tr(S::FreqWeek), tr(S::FreqMonth), tr(S::FreqYear)}, f, look.accent);
        rule.freq = (Freq)f;
        y += 46;
        a.gfx.text(tr(S::RepeatEvery), {x, y, 120, 34}, Font::Small, snow3);
        intervalSel = segmented(c, makeId("rp-int"), {x + 120, y, 220, 34}, {L"1", L"2", L"3", L"4"}, intervalSel, look.accent);
        rule.interval = intervalSel + 1;
        y += 46;
        Date base = t.due.set() ? t.due : a.today;
        if (rule.freq == Freq::Week) {
            for (int i = 0; i < 7; ++i) {
                int wd = (a.prefs.fdow + i) % 7;
                bool on = (rule.weekdays >> wd) & 1u;
                Rect b{x + i * 52.0f, y, 46, 34};
                if (chip(c, makeId((int64_t)wd, makeId("rp-wd")), b, weekdayShort(wd), on ? look.accent : snow3, Icon::None, false, on) == 1) rule.weekdays ^= 1u << wd;
            }
            if (!rule.weekdays) rule.weekdays = 1u << base.weekday();
            y += 46;
            if (button(c, makeId("rp-workdays"), {x, y, buttonWidth(c, tr(S::FreqWeekdays)), 32}, tr(S::FreqWeekdays), Btn::Ghost)) rule.weekdays = 0x1F;
            y += 42;
        } else if (rule.freq == Freq::Month) {
            monthMode = segmented(c, makeId("rp-mm"), {x, y, w, 34}, {std::to_wstring(base.d) + L" " + tr(S::DayShort), tr(S::LastDayOfMonth)}, monthMode, look.accent);
            rule.monthDay = monthMode == 1 ? -1 : base.d;
            rule.nth = 0;
            y += 88;
        } else {
            y += 42;
        }
        a.gfx.text(tr(S::RepeatUntil), {x, y, 120, 36}, Font::Small, snow3);
        dateField(c, makeId("rp-until"), {x + 120, y, 220, 36}, rule.until, a.prefs.fdow, tr(S::Never));
        y += 48;
        // preview of the next dates
        auto next = recOccurrences(rule, base, a.today, a.today.addDays(400), 5);
        std::wstring pv;
        for (auto& d : next) pv += (pv.empty() ? L"" : L", ") + dateShort(d);
        a.gfx.text(pv, {x, y, w, 20}, Font::Caption, snow2);
        if (has && button(c, makeId("rp-clear"), {r.x + 24, r.b() - 24 - buttonH, buttonWidth(c, tr(S::NoRepeat)), buttonH}, tr(S::NoRepeat), Btn::Danger)) {
            a.st.clearRecurrence(taskId, deleteFuture);
            done = true;
            return;
        }
        int res = footer(a, r, tr(S::Save), tr(S::Cancel));
        if (res == 2) done = true;
        if (res == 1) {
            if (!t.due.set()) a.st.reschedule(taskId, {}, a.today);
            a.st.setRecurrence(taskId, rule);
            a.st.generateRecurrences(a.today);
            done = true;
        }
    }
};

// ---------------------------------------------------------------- keys

struct KeysDialog : Dialog {
    float width() const override { return 520; }
    float height(App&) const override { return 640; }
    void draw(App& a, Ctx&, const Rect& r) override {
        float y = frame(a, *this, r, tr(S::KeysTitle), Icon::Key);
        struct K { const wchar_t* k; S s; };
        static const K keys[] = {
            {L"Ctrl+N", S::KeyNewTask}, {L"Ctrl+Shift+N", S::KeyNewNote}, {L"Ctrl+K", S::KeySearch}, {L"Ctrl+Z", S::KeyUndo},
            {L"Ctrl+Y", S::KeyRedo}, {L"T", S::KeyToday}, {L"M / W / D", S::KeyViews}, {L"← → / PgUp PgDn", S::KeyPrevNext},
            {L"Alt+← / Esc", S::KeyBack}, {L"Ctrl+1…9", S::KeyViewsSaved}, {L"Ctrl+L", S::KeyLock}, {L"F1", S::KeyHelp},
            {L"Ctrl+N", S::KeyDiaryNew}, {L"Ctrl+F", S::KeyDiarySearch},
        };
        float x = r.x + 24, w = r.w - 48;
        for (auto& k : keys) {
            float kw = a.gfx.measure(k.k, Font::Mono) + 20;
            a.gfx.fillRound({x, y + 2, kw, 26}, 6, night3);
            a.gfx.text(k.k, {x, y + 2, kw, 26}, Font::Mono, snow1, Align::Center);
            a.gfx.text(tr(k.s), {x + 190, y, w - 190, 30}, Font::Body, snow2);
            y += 36;
        }
    }
};

}  // namespace

// ---------------------------------------------------------------- factories

std::unique_ptr<Dialog> makeQuickAddDialog(App&, Date d, i64 projectId, i64 planItemId, const std::wstring& title) {
    return std::make_unique<QuickAddDialog>(d, projectId, planItemId, title);
}
std::unique_ptr<Dialog> makeNoteDialog(App&, const Note& n, bool isNew) { return std::make_unique<NoteDialog>(n, isNew); }
std::unique_ptr<Dialog> makeProjectDialog(App&, const Project* edit) { return std::make_unique<ProjectDialog>(edit); }
std::unique_ptr<Dialog> makePersonDialog(App&, const Person* edit) { return std::make_unique<PersonDialog>(edit); }
std::unique_ptr<Dialog> makeConnectionDialog(App&, const Connection* edit, i64 withProject, i64 withProject2) {
    return std::make_unique<ConnectionDialog>(edit, withProject, withProject2);
}
std::unique_ptr<Dialog> makeConfirmDialog(const std::wstring& title, const std::wstring& text, const std::wstring& action,
                                          std::function<void(App&)> onConfirm, bool danger) {
    return std::make_unique<ConfirmDialog>(title, text, action, std::move(onConfirm), danger);
}
std::unique_ptr<Dialog> makeApproveDialog(App&, i64 taskId, bool approve) { return std::make_unique<ApproveDialog>(taskId, approve); }
std::unique_ptr<Dialog> makeDoneByDialog(App&, i64 taskId, i64 statusId) { return std::make_unique<DoneByDialog>(taskId, statusId); }
std::unique_ptr<Dialog> makePinDialog(App&, PinMode mode) { return std::make_unique<PinDialog>(mode); }
std::unique_ptr<Dialog> makeExportDialog(App&) { return std::make_unique<ExportDialog>(); }
std::unique_ptr<Dialog> makeImportDialog(App&, const std::wstring& path, BackupMode mode) { return std::make_unique<ImportDialog>(path, mode); }
std::unique_ptr<Dialog> makeMdExportDialog(App&, i64 projectId) { return std::make_unique<MdExportDialog>(projectId); }
std::unique_ptr<Dialog> makeIcsDialog(App&) { return std::make_unique<IcsDialog>(); }
std::unique_ptr<Dialog> makeRepeatDialog(App&, i64 taskId) { return std::make_unique<RepeatDialog>(taskId); }
std::unique_ptr<Dialog> makeTextDialog(const std::wstring& title, const std::wstring& placeholder, const std::wstring& initial,
                                       std::function<void(App&, const std::wstring&)> onOk) {
    return std::make_unique<TextDialog>(title, placeholder, initial, std::move(onOk));
}
std::unique_ptr<Dialog> makeKeysDialog() { return std::make_unique<KeysDialog>(); }

void App::exportIcs() { showDialog(makeIcsDialog(*this)); }

// ---------------------------------------------------------------- demo workspace (ADR-0020)

void App::createDemo() {
    Store& s = st;
    i64 me = s.meId();
    auto person = [&](S name, S title, int color) {
        Person p;
        p.name = tr(name);
        p.initials = initialsOf(p.name);
        p.title = tr(title);
        p.color = color;
        return s.createPerson(p);
    };
    i64 ivan = person(S::DemoPerson1, S::DemoTitle1, 5);
    i64 anna = person(S::DemoPerson2, S::DemoTitle2, 8);
    Project build;
    build.name = tr(S::DemoProjectBuild);
    build.key = L"REN";
    build.color = 10;
    build.icon = Icon::Hammer;
    build.ownerId = me;
    build.start = today.addDays(-10);
    build.target = today.addDays(45);
    build.description = lang() == Lang::Ru ? L"Ремонт квартиры для клиента.\n\n- [x] Замеры\n- [ ] Смета\n- [ ] Закупка" : L"Apartment renovation for a client.\n\n- [x] Measurements\n- [ ] Estimate\n- [ ] Purchasing";
    i64 pb = s.createProject(build, {me, ivan, anna});
    Project blog;
    blog.name = tr(S::DemoProjectBlog);
    blog.key = L"BLG";
    blog.color = 8;
    blog.icon = Icon::Camera;
    blog.ownerId = me;
    blog.personal = true;
    i64 pg = s.createProject(blog, {me, anna});
    Connection cn;
    cn.name = tr(S::DemoLinkName);
    cn.description = tr(S::DemoLinkDesc);
    cn.color = 1;
    cn.projects = {pb, pg};
    i64 cid = s.createConnection(cn);
    i64 critical = 0, important = 0;
    for (auto& t : s.tags) { if (t.importance == 4 && !critical) critical = t.id; if (t.importance == 3 && !important) important = t.id; }
    auto task = [&](S title, i64 project, Date start, Date due, i64 resp, std::vector<i64> execs, int effort, std::vector<i64> tags, StatusCat cat) {
        Task t;
        t.title = tr(title);
        t.projectId = project;
        t.start = start;
        t.due = due;
        t.effort = effort;
        t.tags = tags;
        t.statusId = s.firstStatus(cat);
        std::vector<TaskPerson> people;
        if (resp) people.push_back({resp, Role::Responsible, L""});
        for (i64 e : execs) people.push_back({e, Role::Executor, L""});
        return s.createTask(t, people);
    };
    i64 t1 = task(S::DemoTask1, pb, {}, today.addDays(1), me, {ivan}, 2, {critical}, StatusCat::Active);
    s.addCheck(t1, lang() == Lang::Ru ? L"Замеры комнат" : L"Measure rooms");
    s.addCheck(t1, lang() == Lang::Ru ? L"Цены на материалы" : L"Material prices");
    s.addCheck(t1, lang() == Lang::Ru ? L"Согласовать с клиентом" : L"Agree with the client");
    task(S::DemoTask2, pb, today.addDays(3), today.addDays(6), ivan, {}, 3, {important}, StatusCat::Todo);
    task(S::DemoTask3, pg, {}, today.addDays(8), anna, {me}, 2, {}, StatusCat::Todo);
    i64 t4 = task(S::DemoTask4, pb, {}, weekStart(today, prefs.fdow).addDays(7), me, {ivan, anna}, 1, {}, StatusCat::Todo);
    RecRule rr;
    rr.freq = Freq::Week;
    rr.weekdays = 1u << 0;
    s.setRecurrence(t4, rr);
    task(S::DemoTask5, pg, {}, today.addDays(12), anna, {}, 1, {}, StatusCat::Todo);
    task(S::DemoTask2, pb, {}, today.addDays(-2), ivan, {}, 2, {}, StatusCat::Waiting);
    Note n1;
    n1.body = tr(S::DemoNote1);
    n1.date = today;
    n1.color = 6;
    s.createNote(n1);
    Note n2;
    n2.title = lang() == Lang::Ru ? L"Ролик" : L"Video";
    n2.body = tr(S::DemoNote2);
    n2.projectId = pg;
    n2.gw = 2;
    n2.gh = 2;
    s.createNote(n2);
    Note n3;
    n3.body = lang() == Lang::Ru ? L"Стикер: идеи на выходные" : L"Sticker: weekend ideas";
    n3.color = 13;
    s.createNote(n3);
    PlanItem p1;
    p1.projectId = pb;
    p1.title = tr(S::DemoPlan1);
    p1.horizon = Horizon::Quarter;
    p1.status = PlanStatus::Planned;
    s.createPlan(p1);
    PlanItem p2;
    p2.projectId = pb;
    p2.title = tr(S::DemoPlan2);
    p2.horizon = Horizon::Year;
    p2.status = PlanStatus::Idea;
    s.createPlan(p2);
    PlanItem p3;
    p3.connectionId = cid;
    p3.title = tr(S::DemoSynergy);
    p3.horizon = Horizon::Month;
    p3.status = PlanStatus::InWork;
    s.createPlan(p3);
    std::string ids = std::to_string(pb) + "," + std::to_string(pg) + "," + std::to_string(ivan) + "," + std::to_string(anna) + "," + std::to_string(cid);
    s.setSetting("demo.ids", ids);
    s.setSettingInt("demo.present", 1);
    s.clearUndo();
}

void App::removeDemo() {
    std::string ids = st.setting("demo.ids");
    std::vector<i64> v;
    size_t a = 0;
    while (a < ids.size()) {
        size_t e = ids.find(',', a);
        if (e == std::string::npos) e = ids.size();
        v.push_back(std::atoll(ids.substr(a, e - a).c_str()));
        a = e + 1;
    }
    if (v.size() >= 5) {
        st.deleteConnection(v[4]);
        st.deleteForever(Entity::Connection, v[4]);
        for (int k = 0; k < 2; ++k) { st.deleteProject(v[k]); st.deleteForever(Entity::Project, v[k]); }
        for (int k = 2; k < 4; ++k) if (!st.personInUse(v[k])) st.archivePerson(v[k], true);
    }
    // the demo notes without a project
    NoteQuery q;
    for (auto& n : st.queryNotes(q)) {
        if (n.projectId || n.taskId) continue;
        if (n.body == tr(S::DemoNote1) || n.body == (lang() == Lang::Ru ? L"Стикер: идеи на выходные" : L"Sticker: weekend ideas")) {
            st.deleteNote(n.id);
            st.deleteForever(Entity::Note, n.id);
        }
    }
    st.setSettingInt("demo.present", 0);
    st.clearUndo();
    showToast(tr(S::DemoRemoved));
}

}  // namespace zn
