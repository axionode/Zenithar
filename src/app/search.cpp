// Ctrl+K: one search over tasks, notes, projects, plan items, people and links, plus "go to date" (ADR-0019).
#include <algorithm>
#include <cmath>

#include "app/app.h"

namespace zn {

using namespace ui;
using namespace ui::theme;

namespace {

// "30.11", "30.11.2026", "2026-11-30", "11/30" (EN)
Date parseDateQuery(const std::wstring& s, Date today) {
    std::wstring t = trim(s);
    Date iso = Date::parseIso(toUtf8(t));
    if (iso.set()) return iso;
    int parts[3] = {0, 0, 0}, n = 0, cur = 0, digits = 0;
    wchar_t sep = 0;
    for (wchar_t ch : t) {
        if (ch >= L'0' && ch <= L'9') { cur = cur * 10 + (ch - L'0'); ++digits; }
        else if ((ch == L'.' || ch == L'/') && digits && n < 2) { if (!sep) sep = ch; parts[n++] = cur; cur = 0; digits = 0; }
        else return {};
    }
    if (!digits || n < 1) return {};
    parts[n++] = cur;
    int d = parts[0], m = parts[1], y = n == 3 ? parts[2] : today.y;
    if (sep == L'/') std::swap(d, m);
    if (y < 100) y += 2000;
    Date r{y, m, d};
    return r.valid() ? r : Date{};
}

struct Hit {
    int kind;  // 0 task, 1 note, 2 project, 3 plan, 4 person, 5 link, 6 date, 7 recent
    i64 ref;
    std::wstring title, snippet;
    Date date;
};

}  // namespace

void drawSearch(App& a) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    static int sel = 0;
    static std::wstring lastQuery = L"\x1";
    static std::vector<Hit> hits;
    c.setLayer(18);
    float W = g.widthDip(), H = g.heightDip();
    g.fill({0, 0, W, H}, scrim.withAlpha(0.45f));
    float w = std::min(680.0f, W - 40);
    Rect box{std::round((W - w) / 2), 72, w, std::min(560.0f, H - 120)};
    if ((c.in.pressed && !box.contains(c.in.mx, c.in.my)) || c.consumeKey(VK_ESCAPE)) {
        a.searchOpen = false;
        c.consumeMouse();
        c.focus = 0;
        return;
    }
    if (a.searchText != lastQuery) {
        lastQuery = a.searchText;
        sel = 0;
        hits.clear();
        std::wstring q = trim(a.searchText);
        if (q.empty()) {
            for (auto& [page, id] : a.recent) {
                Hit h{7, id, L"", L"", {}};
                if (page == (int)Page::Task) { Task t; if (!a.st.getTask(id, t)) continue; h.kind = 0; h.title = t.title; h.snippet = projectLabel(a, t.projectId); }
                else if (page == (int)Page::Project) { if (!a.st.project(id)) continue; h.kind = 2; h.title = a.st.projectName(id); }
                else if (page == (int)Page::Person) { if (!a.st.person(id)) continue; h.kind = 4; h.title = a.st.personName(id); }
                else if (page == (int)Page::Connection) { auto cn = a.st.connection(id); if (!cn) continue; h.kind = 5; h.title = cn->name; }
                hits.push_back(h);
            }
        } else {
            Date d = parseDateQuery(q, a.today);
            if (d.set()) hits.push_back({6, 0, std::wstring(tr(S::SrGoToDate)) + L": " + dateLong(d), weekdayLong(d.weekday()), d});
            for (auto& sh : a.st.search(q, 40)) {
                int kind = sh.kind == "task" ? 0 : sh.kind == "note" ? 1 : sh.kind == "project" ? 2 : sh.kind == "plan" ? 3 : sh.kind == "person" ? 4 : 5;
                Hit h{kind, sh.ref, sh.title, sh.snippet, {}};
                if (kind == 0) {
                    Task t;
                    if (a.st.getTask(sh.ref, t)) {
                        std::wstring meta = projectLabel(a, t.projectId);
                        if (t.due.set()) meta += L" · " + a.dueText(t);
                        if (t.closed()) meta += L" · " + a.st.statusName(t.statusId);
                        h.snippet = meta + (sh.snippet.empty() ? L"" : L" · " + sh.snippet);
                    }
                }
                hits.push_back(h);
            }
            std::stable_sort(hits.begin(), hits.end(), [](const Hit& x, const Hit& y) {
                static const int rank[] = {1, 4, 2, 5, 3, 6, 0, 7};
                return rank[x.kind] < rank[y.kind];
            });
        }
    }
    g.shadow(box, radiusL, 34, 1.0f);
    g.fillRound(box, radiusL, night2);
    g.strokeRound(box, radiusL, hairlineStrong);
    c.block(box);
    FieldOpts fo;
    fo.icon = Icon::Search;
    fo.font = Font::Subtitle;
    fo.flat = true;
    Id fid = makeId("search-field");
    if (c.focus != fid) c.requestFocus(fid);
    FieldResult fr = textField(c, fid, {box.x + 12, box.y + 10, box.w - 24, 46}, a.searchText, tr(S::SearchPh), fo);
    g.fill({box.x, box.y + 64, box.w, 1}, hairline);
    if (c.consumeKey(VK_DOWN)) sel = std::min(sel + 1, (int)hits.size() - 1);
    if (c.consumeKey(VK_UP)) sel = std::max(sel - 1, 0);
    auto open = [&](const Hit& h) {
        a.searchOpen = false;
        c.focus = 0;
        switch (h.kind) {
            case 0: a.openTask(h.ref); break;
            case 1: a.editNote(h.ref); break;
            case 2: a.openProject(h.ref); break;
            case 3: {
                // plan items open their project (or link) on the plan tab
                Stmt s = a.st.db().prep("SELECT project_id, connection_id FROM plan_item WHERE id=?");
                s.bind(1, h.ref);
                if (s.step()) {
                    if (s.i(0)) a.openProject(s.i(0), 2);
                    else a.openConnection(s.i(1));
                }
                break;
            }
            case 4: a.openPerson(h.ref); break;
            case 5: a.openConnection(h.ref); break;
            case 6:
                a.calAnchor = h.date;
                a.selectedDay = h.date;
                a.openDay(h.date);
                break;
        }
    };
    Rect list{box.x + 8, box.y + 72, box.w - 16, box.h - 80};
    if (hits.empty()) {
        g.text(trim(a.searchText).empty() ? L"" : std::wstring(tr(S::SrNothing)), {list.x + 12, list.y + 10, list.w, 24}, Font::Small, snow3);
    }
    static const S groupNames[] = {S::SrTasks, S::SrNotes, S::SrProjects, S::SrPlan, S::SrPeople, S::SrLinks, S::SrGoToDate, S::SrRecent};
    static const Icon icons[] = {Icon::Checklist, Icon::Note, Icon::Folder, Icon::Plan, Icon::User, Icon::Link, Icon::Calendar, Icon::Clock};
    float contentH = 0;
    int lastKind = -1;
    bool recentMode = trim(a.searchText).empty();
    for (auto& h : hits) { if (h.kind != lastKind && !recentMode) contentH += 28; lastKind = h.kind; contentH += 44; }
    if (recentMode && !hits.empty()) contentH += 28;
    float off = c.scrollBegin(makeId("search-scroll"), list, contentH + 8);
    float y = list.y - off;
    lastKind = -1;
    if (recentMode && !hits.empty()) { sectionLabel(c, {list.x + 12, y + 6, list.w, 20}, tr(S::SrRecent)); y += 28; }
    for (size_t i = 0; i < hits.size(); ++i) {
        const Hit& h = hits[i];
        if (!recentMode && h.kind != lastKind) {
            sectionLabel(c, {list.x + 12, y + 6, list.w, 20}, tr(groupNames[h.kind]));
            y += 28;
        }
        lastKind = h.kind;
        Rect row{list.x, y, list.w, 42};
        bool o = c.mouseOver(row);
        if (o && (c.in.mx != 0)) { /* hover selects */ }
        bool isSel = (int)i == sel;
        if (isSel || o) g.fillRound(row, 8, isSel ? night3 : night3.withAlpha(0.6f));
        Color ic = snow2;
        if (h.kind == 2) ic = a.projectColor(h.ref);
        g.icon(icons[h.kind], {row.x + 12, row.cy() - 8, 16, 16}, ic, 1.6f);
        g.text(h.title, {row.x + 40, row.y + 2, row.w - 52, 22}, Font::Body, snow1);
        if (!h.snippet.empty()) g.text(h.snippet, {row.x + 40, row.y + 22, row.w - 52, 18}, Font::Caption, snow3);
        if (o) c.cursor = Cursor::Hand;
        if (o && c.clicked(makeId((int64_t)i, makeId("search-row")), row, true)) { open(h); c.scrollEnd(); return; }
        y += 44;
    }
    c.scrollEnd();
    if ((fr.submitted || c.consumeKey(VK_RETURN)) && sel >= 0 && sel < (int)hits.size()) open(hits[sel]);
}

}  // namespace zn
