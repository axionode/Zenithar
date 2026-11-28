// Notes page: resizable grid with reflow, filters by task, people, project and day (ADR-0009).
#include <algorithm>
#include <cmath>

#include "app/app.h"
#include "core/journal.h"

namespace zn {

using namespace ui;
using namespace ui::theme;

namespace {

struct NotesState {
    NoteQuery q;
    int rev = -1;
    std::string key;
    std::vector<Note> notes;
    NoteGridState grid;
    bool list = false;
    bool loaded = false;
    Date day;
};
NotesState N_;

std::string queryKey(const NoteQuery& q) {
    std::string k;
    for (i64 v : q.projects) k += "p" + std::to_string(v);
    for (i64 v : q.tasks) k += "t" + std::to_string(v);
    for (i64 v : q.people) k += "u" + std::to_string(v);
    for (i64 v : q.tags) k += "g" + std::to_string(v);
    k += "|" + q.from.iso() + q.to.iso() + "|" + std::to_string(q.types) + "|" + std::to_string(q.sort) + "|" + toUtf8(q.text);
    return k;
}

void load(App& a) {
    N_.q.sort = a.prefs.noteSort;
    if (N_.day.set()) { N_.q.from = N_.day; N_.q.to = N_.day; }
    else { N_.q.from = {}; N_.q.to = {}; }
    std::string key = queryKey(N_.q);
    if (N_.rev == a.st.rev() && N_.key == key) return;
    N_.rev = a.st.rev();
    N_.key = key;
    N_.notes = a.st.queryNotes(N_.q);
    // pinned notes first, keeping the chosen order otherwise
    std::stable_sort(N_.notes.begin(), N_.notes.end(), [](const Note& x, const Note& y) { return x.pinned && !y.pinned; });
}

std::wstring contextOf(App& a, const Note& n) {
    std::wstring s;
    if (n.taskId) {
        Task t;
        if (a.st.getTask(n.taskId, t)) s = std::wstring(tr(S::MdForTask)) + L" «" + t.title + L"»";
    }
    if (n.projectId) {
        if (!s.empty()) s += L", ";
        s += std::wstring(tr(S::MdForProject)) + L" «" + a.st.projectName(n.projectId) + L"»";
    }
    if (n.date.set()) {
        if (!s.empty()) s += L", ";
        s += std::wstring(tr(S::MdForDay)) + L" " + dateNum(n.date);
    }
    return s;
}

void drawListView(App& a, const Rect& view) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    const float rowH = 64;
    float off = c.scrollBegin(makeId("notes-list"), view, N_.notes.size() * (rowH + 6) + 20);
    float y = view.y + 4 - off;
    for (auto& n : N_.notes) {
        Rect row{view.x + 4, y, view.w - 8, rowH};
        if (row.b() > view.y && row.y < view.b()) {
            Id id = makeId(n.id, makeId("nl-row"));
            bool over = c.mouseOver(row);
            g.fillRound(row, 10, over ? night3 : night2);
            if (n.color >= 0) g.fillRound({row.x, row.y + 10, 3, row.h - 20}, 1.5f, palette(n.color));
            std::wstring title = n.title.empty() ? firstLine(mdPlain(n.body), 80) : n.title;
            g.text(title, {row.x + 16, row.y + 8, row.w - 200, 22}, Font::BodyStrong, snow1);
            std::wstring snippet = n.title.empty() ? L"" : firstLine(mdPlain(n.body), 160);
            g.text(snippet, {row.x + 16, row.y + 32, row.w - 200, 20}, Font::Small, snow3);
            g.text(contextOf(a, n), {row.r() - 280, row.y + 8, 264, 22}, Font::Caption, snow2, Align::Right);
            g.text(dateShort(localDateOfUtc(n.updatedAt)), {row.r() - 180, row.y + 32, 164, 20}, Font::Caption, snow3, Align::Right);
            if (n.pinned) g.icon(Icon::Pin, {row.r() - 300, row.y + 12, 13, 13}, look.accent, 1.5f);
            if (over) c.cursor = Cursor::Hand;
            if (c.clicked(id, row, over)) a.editNote(n.id);
        }
        y += rowH + 6;
    }
    c.scrollEnd();
}

}  // namespace

void drawNotesPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    if (!N_.loaded) {
        N_.loaded = true;
        N_.list = a.st.settingInt("notes.list", 0) != 0;
    }
    load(a);
    const float pad = 28;
    Rect hdr{r.x + pad, r.y + 18, r.w - 2 * pad, 36};
    pageHeader(a, hdr, tr(S::NavNotes));
    g.text(std::to_wstring(N_.notes.size()), {hdr.x + g.measure(tr(S::NavNotes), Font::Title) + 12, hdr.y + 6, 80, 24}, Font::Subtitle, snow3);
    float bx = hdr.r();
    float bw = buttonWidth(c, tr(S::NoteNew), Icon::Plus);
    if (button(c, makeId("nt-new"), {bx - bw, hdr.y, bw, 36}, tr(S::NoteNew), Btn::Primary, Icon::Plus)) {
        // new notes take the binding of the active filter (ADR-0009)
        i64 pid = N_.q.projects.size() == 1 ? N_.q.projects[0] : 0;
        a.newNote(0, pid, N_.day);
    }
    bx -= bw + 8;
    float ew = buttonWidth(c, tr(S::ExportMd), Icon::FileMd);
    if (button(c, makeId("nt-export"), {bx - ew, hdr.y, ew, 36}, tr(S::ExportMd), Btn::Secondary, Icon::FileMd))
        a.exportNotesMd(N_.notes, tr(S::NavNotes));
    bx -= ew + 8;
    {
        Rect vr{bx - 84, hdr.y + 2, 84, 32};
        int sel = segmented(c, makeId("nt-view"), vr, {L"", L""}, N_.list ? 1 : 0, look.accent);
        g.icon(Icon::Grid, {vr.x + 21 - 8, vr.cy() - 8, 16, 16}, N_.list ? snow3 : night0);
        g.icon(Icon::List, {vr.x + 63 - 8, vr.cy() - 8, 16, 16}, N_.list ? night0 : snow3);
        c.tooltip({vr.x, vr.y, 42, 32}, tr(S::GridView));
        c.tooltip({vr.x + 42, vr.y, 42, 32}, tr(S::ListView));
        if ((sel == 1) != N_.list) { N_.list = sel == 1; a.st.setSettingInt("notes.list", N_.list); }
        bx = vr.x - 12;
    }
    // filters (ADR-0009): type, project, people, tags, day, text, sort
    float fy = hdr.b() + 14, x = r.x + pad, ph = 30;
    struct TypeDef { int bit; S label; Icon icon; };
    TypeDef types[] = {{1, S::TypeSticker, Icon::Note}, {2, S::TypeTask, Icon::Checklist}, {4, S::TypeProject, Icon::Folder}, {8, S::TypeDay, Icon::Calendar}};
    for (auto& td : types) {
        std::wstring label = tr(td.label);
        float w = pillWidth(a, label, td.icon);
        bool on = (N_.q.types & td.bit) != 0;
        if (pill(a, makeId((int64_t)td.bit, makeId("nt-type")), {x, fy, w, ph}, label, td.icon, on)) N_.q.types ^= td.bit;
        x += w + 6;
    }
    x += 10;
    static std::vector<i64> idsP, idsU, idsT;
    {
        Id id = makeId("nt-proj");
        float w = pillWidth(a, tr(S::FProjects), Icon::Folder, (int)N_.q.projects.size());
        Rect pr{x, fy, w, ph};
        if (pill(a, id, pr, tr(S::FProjects), Icon::Folder, !N_.q.projects.empty(), (int)N_.q.projects.size()))
            c.openMulti(id, pr, projectsDrop(a, N_.q.projects, idsP, false), false, 280);
        projectsDrop(a, N_.q.projects, idsP, false);
        if (takeMulti(a, id, idsP, N_.q.projects)) c.updateMultiItems(id, projectsDrop(a, N_.q.projects, idsP, false));
        x += w + 6;
    }
    {
        Id id = makeId("nt-people");
        float w = pillWidth(a, tr(S::FPeople), Icon::Users, (int)N_.q.people.size());
        Rect pr{x, fy, w, ph};
        if (pill(a, id, pr, tr(S::FPeople), Icon::Users, !N_.q.people.empty(), (int)N_.q.people.size()))
            c.openMulti(id, pr, peopleDrop(a, N_.q.people, idsU), false, 280);
        peopleDrop(a, N_.q.people, idsU);
        if (takeMulti(a, id, idsU, N_.q.people)) c.updateMultiItems(id, peopleDrop(a, N_.q.people, idsU));
        x += w + 6;
    }
    if (!a.st.tags.empty()) {
        Id id = makeId("nt-tags");
        float w = pillWidth(a, tr(S::FTags), Icon::Tag, (int)N_.q.tags.size());
        Rect pr{x, fy, w, ph};
        if (pill(a, id, pr, tr(S::FTags), Icon::Tag, !N_.q.tags.empty(), (int)N_.q.tags.size()))
            c.openMulti(id, pr, tagsDrop(a, N_.q.tags, idsT), false, 260);
        tagsDrop(a, N_.q.tags, idsT);
        if (takeMulti(a, id, idsT, N_.q.tags)) c.updateMultiItems(id, tagsDrop(a, N_.q.tags, idsT));
        x += w + 6;
    }
    {
        Id id = makeId("nt-day");
        std::wstring label = N_.day.set() ? dateShort(N_.day) : std::wstring(tr(S::DayPage));
        float w = pillWidth(a, label, Icon::Calendar) + (N_.day.set() ? 18 : 0);
        Rect pr{x, fy, w, ph};
        if (pill(a, id, pr, label, Icon::Calendar, N_.day.set())) {
            if (N_.day.set() && c.in.mx > pr.r() - 22) N_.day = {};
            else c.openCalendar(id, pr, N_.day.set() ? N_.day : a.today, a.prefs.fdow);
        }
        if (N_.day.set()) g.icon(Icon::Close, {pr.r() - 20, pr.cy() - 6, 12, 12}, snow2);
        Date d;
        if (c.takeDateResult(id, d)) N_.day = d;
        x += w + 6;
    }
    // sort and search on the right
    float sw = std::clamp(r.r() - pad - x - 200, 140.0f, 240.0f);
    {
        FieldOpts fo;
        fo.icon = Icon::Search;
        fo.font = Font::Small;
        textField(c, makeId("nt-text"), {r.r() - pad - sw, fy - 1, sw, 32}, N_.q.text, tr(S::Search), fo);
        std::vector<DropItem> items{{tr(S::SortManual)}, {tr(S::SortUpdated)}, {tr(S::SortCreated)}, {tr(S::SortDate)}};
        int sel = a.prefs.noteSort;
        Rect dr{r.r() - pad - sw - 168, fy - 1, 160, 32};
        if (dr.x > x && dropdown(c, makeId("nt-sort"), dr, items, sel)) { a.prefs.noteSort = sel; a.savePrefs(); }
    }
    bool anyFilter = N_.q.types || !N_.q.projects.empty() || !N_.q.people.empty() || !N_.q.tags.empty() || N_.day.set() || !N_.q.text.empty();
    // body
    float footH = 34;
    Rect body{r.x + pad - 6, fy + ph + 14, r.w - 2 * pad + 12, r.b() - fy - ph - 14 - footH};
    if (N_.notes.empty()) {
        drawEmpty(a, body, Icon::Note, tr(S::EmptyNotesTitle), anyFilter ? std::wstring(tr(S::FReset)) : std::wstring(tr(S::EmptyNotesHint)));
        if (anyFilter && button(c, makeId("nt-reset"), {body.cx() - 70, body.cy() + 90, 140, 34}, tr(S::FReset), Btn::Secondary, Icon::Close)) {
            N_.q = NoteQuery{};
            N_.day = {};
        }
    } else if (N_.list) {
        drawListView(a, body);
    } else {
        drawNoteGrid(a, body, N_.notes, N_.grid, makeId("notes-grid"), a.prefs.noteSort == 0);
    }
    // footer: totals by binding
    Rect foot{r.x + pad, r.b() - footH, r.w - 2 * pad, footH};
    g.fill({foot.x, foot.y, foot.w, 1}, hairline);
    int st = 0, tk = 0, pj = 0, dy = 0;
    for (auto& n : N_.notes) {
        if (n.taskId) ++tk;
        if (n.projectId) ++pj;
        if (n.date.set()) ++dy;
        if (!n.taskId && !n.projectId && !n.date.set()) ++st;
    }
    std::wstring ft = countOf((long long)N_.notes.size(), S::NoteOne, S::NoteFew, S::NoteMany) + L"   ·   " + tr(S::TypeSticker) + L" " + std::to_wstring(st) +
                      L"   " + tr(S::TypeTask) + L" " + std::to_wstring(tk) + L"   " + tr(S::TypeProject) + L" " + std::to_wstring(pj) + L"   " +
                      tr(S::TypeDay) + L" " + std::to_wstring(dy);
    g.text(ft, {foot.x, foot.y, foot.w, foot.h}, Font::Caption, snow3);
}

void App::exportNotesMd(const std::vector<Note>& notes, const std::wstring& title) {
    std::vector<MdNoteItem> items;
    for (auto& n : notes) {
        MdNoteItem it;
        it.date = n.date.set() ? n.date : localDateOfUtc(n.updatedAt);
        it.context = contextOf(*this, n);
        it.title = n.title;
        it.body = n.body;
        items.push_back(it);
    }
    std::wstring md = renderNotes(title, std::wstring(tr(S::MdExported)) + L" " + dateLong(today), items);
    std::wstring path = pickSave(L"Zenithar-notes-" + fromUtf8(today.iso()) + L".md", L"Markdown (*.md)", L"md");
    if (path.empty()) return;
    if (writeTextUtf8(path, md)) showToastAction(tr(S::ExportDone), tr(S::ShowInFolder), [this, path] { showInFolder(path); });
    else showToast(errorText(Ec::Io), false, true);
}

}  // namespace zn
