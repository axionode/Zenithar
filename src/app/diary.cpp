// Personal diary (ADR-0021): entries by date, reading timeline, calendar, period, mood and favorites filters,
// search, statistics, "on this day", Markdown export. Independent of projects, tasks and people.
#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>

#include "app/app.h"
#include "core/journal.h"

namespace zn {

using namespace ui;
using namespace ui::theme;

namespace {

Color moodColor(int m) {
    switch (m) {
        case 1: return red;
        case 2: return orange;
        case 3: return yellow;
        case 4: return green;
        case 5: return frost;
    }
    return snow3;
}
std::wstring moodName(int m) {
    static const S n[] = {S::MoodNone, S::Mood1, S::Mood2, S::Mood3, S::Mood4, S::Mood5};
    return tr(n[std::clamp(m, 0, 5)]);
}

// "09:15" when written on that day, otherwise nothing (the date header already says when)
std::wstring entryTime(const DiaryEntry& e) {
    if (e.createdAt.empty()) return L"";
    if (localDateOfUtc(e.createdAt) != e.date) return L"";
    return fromUtf8(localTimeOfUtc(e.createdAt));
}

int words(const std::wstring& s) {
    int n = 0;
    bool in = false;
    for (wchar_t c : s) {
        bool w = c != L' ' && c != L'\n' && c != L'\t' && c != L'\r';
        if (w && !in) ++n;
        in = w;
    }
    return n;
}

// ---------------------------------------------------------------- editor

struct DiaryDialog : Dialog {
    DiaryEntry e, orig;
    bool isNew;
    bool first = true;
    bool confirmClose = false;
    DiaryDialog(DiaryEntry entry, bool nw) : e(std::move(entry)), orig(e), isNew(nw) {}
    float width() const override { return 860; }
    float height(App& a) const override { return std::max(420.0f, std::min(a.gfx.heightDip() - 60, 760.0f)); }
    bool dirty() const {
        return e.date != orig.date || e.title != orig.title || e.body != orig.body || e.mood != orig.mood || e.favorite != orig.favorite;
    }
    bool empty() const { return trim(e.title).empty() && trim(e.body).empty(); }
    bool save(App& a) {
        if (empty()) return false;
        if (isNew) {
            i64 id = a.st.createDiary(e);
            if (!id) { a.showToast(errorText(Ec::Io), false, true); return false; }
            a.st.getDiary(id, e);
            isNew = false;
        } else if (dirty()) {
            a.st.saveDiary(orig, e);
        }
        orig = e;
        return true;
    }
    void draw(App& a, Ctx& c, const Rect& r) override {
        auto& g = a.gfx;
        if (first) { first = false; c.requestFocus(makeId("dy-body")); }
        // Ctrl+Enter saves and closes from anywhere in the dialog, Ctrl+S saves and keeps writing
        bool ctrlEnter = !confirmClose && c.in.ctrl && c.consumeKey(VK_RETURN);
        bool ctrlS = !confirmClose && c.in.ctrl && c.consumeKey('S');
        float x = r.x + 24, w = r.w - 48;
        // header: icon, title, close
        iconBadge(c, {x, r.y + 20, 32, 32}, Icon::Book, look.accent, 0.5f);
        g.text(isNew ? tr(S::DiaryNew) : tr(S::DiaryEntryTitle), {x + 44, r.y + 18, w - 120, 36}, Font::Subtitle, snow1);
        bool wantClose = false;
        if (iconButton(c, makeId("dy-close"), {r.r() - 46, r.y + 16, 32, 32}, Icon::Close, snow3, false, 15)) wantClose = true;
        if (!c.popupOpen() && c.consumeKey(VK_ESCAPE)) {
            if (confirmClose) confirmClose = false;   // Esc on the question means "keep editing"
            else wantClose = true;
        }
        float y = r.y + 66;
        // date, mood, favorite
        Date d = e.date;
        if (dateField(c, makeId("dy-date"), {x, y, 180, fieldH}, d, a.prefs.fdow, L"", false) && d.set()) e.date = d;
        g.text(weekdayLong(e.date.weekday()), {x + 190, y, 100, fieldH}, Font::Small, snow3);
        Rect star{r.r() - 24 - 34, y + 2, 34, 34};
        float mx = x + 296;
        for (int m = 1; m <= 5; ++m) {
            std::wstring name = moodName(m);
            float cw = chipWidth(c, name) + 2;
            if (mx + cw > star.x - 6) break;
            if (chip(c, makeId((int64_t)m, makeId("dy-mood")), {mx, y + 6, cw, 26}, name, moodColor(m), Icon::None, false, e.mood == m) == 1)
                e.mood = e.mood == m ? 0 : m;
            mx += cw + 6;
        }
        if (iconButton(c, makeId("dy-fav"), star, Icon::Star, e.favorite ? yellow : snow3, e.favorite, 18)) e.favorite = !e.favorite;
        c.tooltip(star, tr(S::DiaryFavorite));
        y += fieldH + 12;
        FieldOpts fo;
        fo.font = Font::Subtitle;
        fo.maxLen = 300;
        textField(c, makeId("dy-title"), {x, y, w, 44}, e.title, tr(S::DiaryTitlePh), fo);
        y += 54;
        float bodyH = r.b() - y - 24 - buttonH - 18;
        AreaOpts ao;
        ao.minH = std::max(120.0f, bodyH);
        ao.maxH = ao.minH;
        ao.pad = 14;
        AreaResult ar = textArea(c, makeId("dy-body"), {x, y, w, 0}, e.body, tr(S::DiaryBodyPh), ao);
        // footer
        float fy = r.b() - 24 - buttonH;
        if (confirmClose) {
            Rect bar{x, fy - 6, w, buttonH + 12};
            g.fillRound(bar, 10, mix(night3, yellow, 0.10f));
            g.icon(Icon::Info, {bar.x + 14, bar.cy() - 8, 16, 16}, yellow, 1.6f);
            g.text(tr(S::DiaryUnsaved), {bar.x + 40, bar.y, w - 420, bar.h}, Font::Small, snow1);
            float bx = bar.r() - 6;
            float w1 = buttonWidth(c, tr(S::Save)), w2 = buttonWidth(c, tr(S::DontSave)), w3 = buttonWidth(c, tr(S::KeepEditing));
            if (button(c, makeId("dy-c-save"), {bx - w1, fy, w1, buttonH}, tr(S::Save), Btn::Primary)) { if (save(a)) done = true; }
            bx -= w1 + 8;
            if (button(c, makeId("dy-c-drop"), {bx - w2, fy, w2, buttonH}, tr(S::DontSave), Btn::Danger)) done = true;
            bx -= w2 + 8;
            if (button(c, makeId("dy-c-keep"), {bx - w3, fy, w3, buttonH}, tr(S::KeepEditing), Btn::Ghost)) confirmClose = false;
            return;
        }
        int n = words(e.title) + words(e.body);
        g.text(countOf(n, S::WordOne, S::WordFew, S::WordMany) + L"   ·   Ctrl+S, Ctrl+Enter", {x, fy, 360, buttonH}, Font::Caption, snow3);
        float pw = std::max(120.0f, buttonWidth(c, tr(S::Save)));
        float cw = std::max(100.0f, buttonWidth(c, tr(S::Close)));
        bool canSave = !empty();
        bool saveClose = button(c, makeId("dy-save"), {r.r() - 24 - pw, fy, pw, buttonH}, tr(S::Save), Btn::Primary, Icon::None, canSave);
        if (button(c, makeId("dy-closebtn"), {r.r() - 24 - pw - 10 - cw, fy, cw, buttonH}, tr(S::Close), Btn::Ghost)) wantClose = true;
        if (!isNew) {
            float dw = buttonWidth(c, tr(S::Delete), Icon::Trash);
            if (button(c, makeId("dy-del"), {r.r() - 24 - pw - 10 - cw - 10 - dw, fy, dw, buttonH}, tr(S::Delete), Btn::Danger, Icon::Trash)) {
                a.st.deleteDiary(e.id);
                a.showToast(tr(S::MovedToTrash), true);
                done = true;
                return;
            }
        }
        // Ctrl+S saves and keeps writing, Ctrl+Enter saves and closes
        if (ctrlS && canSave) { if (save(a)) a.showToast(tr(S::Saved)); }
        if ((saveClose || ar.submitted || ctrlEnter) && canSave) { if (save(a)) done = true; }
        if (wantClose) {
            if (dirty() && !empty()) confirmClose = true;
            else done = true;
        }
    }
};

// ---------------------------------------------------------------- page state

struct DiaryState {
    int rev = -1;
    std::vector<DiaryEntry> all;          // newest first
    std::set<int> days;
    DiaryStats stats;
    std::string key;
    std::vector<const DiaryEntry*> shown;
    int period = 0;                       // 0 all, 1 week, 2 month, 3 year, 4 range, 5 one day
    Date from, to, day;
    std::wstring text;
    bool favorites = false;
    int mood = -1;
    bool newestFirst = true;
    Date month;                           // mini calendar month
    std::unordered_map<i64, std::pair<std::string, float>> heights;   // id -> (updatedAt|width, height)
    float contentH = 600;
};
DiaryState D_;

void reload(App& a) {
    if (D_.rev == a.st.rev()) return;
    D_.rev = a.st.rev();
    DiaryQuery q;
    D_.all = a.st.diary(q);
    D_.days.clear();
    for (auto& e : D_.all) D_.days.insert(e.date.key());
    D_.stats = a.st.diaryStats(a.today);
    D_.key.clear();
}

void range(App& a, Date& f, Date& t) {
    f = {};
    t = {};
    switch (D_.period) {
        case 1: f = weekStart(a.today, a.prefs.fdow); t = f.addDays(6); break;
        case 2: f = a.today.firstOfMonth(); t = f.addMonths(1).addDays(-1); break;
        case 3: f = {a.today.y, 1, 1}; t = {a.today.y, 12, 31}; break;
        case 4: f = D_.from; t = D_.to; break;
        case 5: f = D_.day; t = D_.day; break;
    }
}

void filter(App& a) {
    Date f, t;
    range(a, f, t);
    std::string key = f.iso() + "|" + t.iso() + "|" + toUtf8(D_.text) + "|" + std::to_string(D_.favorites) + "|" + std::to_string(D_.mood) + "|" +
                      std::to_string(D_.newestFirst) + "|" + std::to_string(D_.rev);
    if (key == D_.key) return;
    D_.key = key;
    D_.shown.clear();
    std::wstring needle = trim(D_.text);
    for (auto& e : D_.all) {
        if (f.set() && e.date < f) continue;
        if (t.set() && e.date > t) continue;
        if (D_.favorites && !e.favorite) continue;
        if (D_.mood >= 0 && e.mood != D_.mood) continue;
        if (!needle.empty() && !containsCI(e.title, needle) && !containsCI(e.body, needle)) continue;
        D_.shown.push_back(&e);
    }
    if (!D_.newestFirst) std::reverse(D_.shown.begin(), D_.shown.end());
}

void openEditor(App& a, const DiaryEntry* e, Date d) {
    if (e) { a.showDialog(std::make_unique<DiaryDialog>(*e, false)); return; }
    DiaryEntry n;
    n.date = d.set() ? d : a.today;
    a.showDialog(std::make_unique<DiaryDialog>(n, true));
}

void exportMd(App& a) {
    std::vector<MdDiaryItem> items;
    std::vector<const DiaryEntry*> list = D_.shown;
    std::stable_sort(list.begin(), list.end(), [](const DiaryEntry* x, const DiaryEntry* y) {
        if (x->date != y->date) return x->date < y->date;
        return x->createdAt < y->createdAt;
    });
    for (auto* e : list) {
        MdDiaryItem it;
        it.date = e->date;
        it.time = entryTime(*e);
        it.title = e->title;
        it.mood = e->mood ? std::wstring(tr(S::DiaryMood)) + L": " + moodName(e->mood) : L"";
        it.body = e->body;
        it.favorite = e->favorite;
        items.push_back(it);
    }
    std::wstring sub = std::wstring(tr(S::MdExported)) + L" " + dateLong(a.today) + L" · " +
                       countOf((long long)items.size(), S::DiaryEntryOne, S::DiaryEntryFew, S::DiaryEntryMany);
    if (!items.empty()) sub += L" · " + dateLong(items.front().date) + L" … " + dateLong(items.back().date);
    std::wstring md = renderDiary(tr(S::DiaryExportTitle), sub, items);
    std::wstring path = a.pickSave(std::wstring(tr(S::DiaryExportTitle)) + L" " + fromUtf8(a.today.iso()) + L".md", L"Markdown (*.md)", L"md");
    if (path.empty()) return;
    if (writeTextUtf8(path, md)) a.showToastAction(tr(S::ExportDone), tr(S::ShowInFolder), [&a, path] { a.showInFolder(path); });
    else a.showToast(errorText(Ec::Io), false, true);
}

// ---------------------------------------------------------------- left column

float drawMiniCalendar(App& a, float x, float y, float w) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    if (!D_.month.set()) D_.month = a.today.firstOfMonth();
    Rect box{x, y, w, 0};
    float cell = std::floor((w - 20) / 7);
    float h = 44 + 22 + cell * 6 + 10;
    box.h = h;
    card(c, box, night2);
    g.text(monthName(D_.month.m, true) + L" " + std::to_wstring(D_.month.y), {x + 14, y + 8, w - 90, 28}, Font::BodyStrong, snow1);
    if (iconButton(c, makeId("dy-mprev"), {box.r() - 66, y + 8, 28, 28}, Icon::ChevLeft, snow2, false, 15)) D_.month = D_.month.addMonths(-1);
    if (iconButton(c, makeId("dy-mnext"), {box.r() - 36, y + 8, 28, 28}, Icon::ChevRight, snow2, false, 15)) D_.month = D_.month.addMonths(1);
    float gx = x + 10, gy = y + 44;
    for (int i = 0; i < 7; ++i) {
        int wd = (a.prefs.fdow + i) % 7;
        g.text(weekdayShort(wd), {gx + i * cell, gy, cell, 20}, Font::Tiny, snow3, Align::Center);
    }
    gy += 22;
    Date start = weekStart(D_.month, a.prefs.fdow);
    for (int k = 0; k < 42; ++k) {
        Date d = start.addDays(k);
        Rect cr{gx + (k % 7) * cell, gy + (k / 7) * cell, cell, cell};
        bool inMonth = d.m == D_.month.m;
        bool has = D_.days.count(d.key()) > 0;
        bool sel = D_.period == 5 && D_.day == d;
        bool over = c.mouseOver(cr);
        float rad = cell * 0.42f;
        if (sel) g.circle(cr.cx(), cr.cy(), rad, look.accent);
        else if (has) g.circle(cr.cx(), cr.cy(), rad, look.accent.withAlpha(inMonth ? 0.22f : 0.10f));
        else if (over) g.circle(cr.cx(), cr.cy(), rad, night4);
        if (d == a.today && !sel) g.ring(cr.cx(), cr.cy(), rad, look.accent, 1.4f);
        Color tc = sel ? night0 : inMonth ? (has ? snow1 : snow2) : snow3.withAlpha(0.6f);
        g.text(std::to_wstring(d.d), cr, has || sel ? Font::DayStrong : Font::Day, tc, Align::Center);
        if (over) {
            c.cursor = Cursor::Hand;
            if (c.in.pressed && c.in.dbl) { c.consumeMouse(); openEditor(a, nullptr, d); continue; }
            if (c.clicked(makeId(d.key(), makeId("dy-mday")), cr, true)) {
                if (sel) D_.period = 0;
                else { D_.period = 5; D_.day = d; }
                c.scrollTo(makeId("dy-scroll"), 0);
            }
            c.tooltip(cr, has ? dateLong(d) : std::wstring(tr(S::DiaryAddForDay)) + L": " + dateShort(d));
        }
    }
    return h;
}

float drawLeft(App& a, const Rect& col) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    float x = col.x, w = col.w, y = col.y;
    y += drawMiniCalendar(a, x, y, w) + 18;
    // period
    sectionLabel(c, {x, y, w, 20}, tr(S::PeriodLabel));
    y += 26;
    std::wstring labels[] = {tr(S::AllTime), tr(S::GroupThisWeek), tr(S::ThisMonth), tr(S::ThisYear), tr(S::CustomRange)};
    for (int k = 0; k < 5; ++k) {
        Rect it{x, y, w, 32};
        bool sel = D_.period == k;
        if (hoverArea(c, makeId((int64_t)k, makeId("dy-per")), it, 8, night2, sel, night3)) {
            D_.period = k;
            if (k == 4 && !D_.from.set()) { D_.from = a.today.addMonths(-1); D_.to = a.today; }
            c.scrollTo(makeId("dy-scroll"), 0);
        }
        if (sel) g.fillRound({it.x, it.y + 8, 3, 16}, 1.5f, look.accent);
        g.text(labels[k], {it.x + 14, it.y, it.w - 20, it.h}, sel ? Font::BodyStrong : Font::Body, sel ? snow1 : snow2);
        y += 34;
    }
    if (D_.period == 5 && D_.day.set()) {
        Rect it{x, y, w, 32};
        g.fillRound(it, 8, night3);
        g.fillRound({it.x, it.y + 8, 3, 16}, 1.5f, look.accent);
        g.text(dateLong(D_.day), {it.x + 14, it.y, it.w - 50, it.h}, Font::BodyStrong, snow1);
        if (iconButton(c, makeId("dy-dayx"), {it.r() - 30, it.y + 3, 26, 26}, Icon::Close, snow3, false, 13)) D_.period = 0;
        y += 34;
    }
    if (D_.period == 4) {
        float fw = (w - 8) / 2;
        g.text(tr(S::PeriodFrom), {x, y, fw, 18}, Font::Caption, snow3);
        g.text(tr(S::PeriodTo), {x + fw + 8, y, fw, 18}, Font::Caption, snow3);
        y += 20;
        Date f = D_.from, t = D_.to;
        if (dateField(c, makeId("dy-from"), {x, y, fw, 34}, f, a.prefs.fdow, L"—")) { D_.from = f; if (f.set() && D_.to.set() && D_.to < f) D_.to = f; }
        if (dateField(c, makeId("dy-to"), {x + fw + 8, y, fw, 34}, t, a.prefs.fdow, L"—")) { D_.to = t; if (t.set() && D_.from.set() && D_.from > t) D_.from = t; }
        y += 44;
    }
    y += 10;
    // favorites, mood, order
    bool fav = D_.favorites;
    if (checkbox(c, makeId("dy-favs"), {x, y, w, 30}, fav, tr(S::DiaryFavorites), look.accent)) D_.favorites = fav;
    y += 38;
    sectionLabel(c, {x, y, w, 20}, tr(S::DiaryMood));
    y += 26;
    float mx = x;
    for (int m = 0; m <= 5; ++m) {
        std::wstring name = m == 0 ? std::wstring(tr(S::All)) : moodName(m);
        float cw = chipWidth(c, name) + 2;
        if (mx + cw > x + w) { mx = x; y += 32; }
        bool sel = m == 0 ? D_.mood < 0 : D_.mood == m;
        if (chip(c, makeId((int64_t)m, makeId("dy-fmood")), {mx, y, cw, 26}, name, m ? moodColor(m) : Color{0, 0, 0, 0}, Icon::None, false, sel) == 1)
            D_.mood = m == 0 ? -1 : (D_.mood == m ? -1 : m);
        mx += cw + 6;
    }
    y += 40;
    int ord = D_.newestFirst ? 0 : 1;
    int no = segmented(c, makeId("dy-order"), {x, y, w, 32}, {tr(S::DiaryNewestFirst), tr(S::DiaryOldestFirst)}, ord, look.accent);
    if (no != ord) D_.newestFirst = no == 0;
    y += 50;
    // statistics
    {
        const DiaryStats& s = D_.stats;
        Rect box{x, y, w, 150};
        card(c, box, night2);
        sectionLabel(c, {x + 14, y + 12, w - 28, 20}, tr(S::DiaryStats));
        float cw = (w - 28) / 2;
        auto stat = [&](float sx, float sy, int v, S label, Color col) {
            g.text(std::to_wstring(v), {sx, sy, cw, 28}, Font::Subtitle, col);
            g.text(tr(label), {sx, sy + 26, cw, 18}, Font::Caption, snow3);
        };
        stat(x + 14, y + 38, s.entries, S::DiaryEntries, snow1);
        stat(x + 14 + cw, y + 38, s.days, S::DiaryDaysWritten, snow1);
        stat(x + 14, y + 90, s.streak, S::DiaryStreak, s.streak ? look.accent : snow3);
        stat(x + 14 + cw, y + 90, s.words, S::DiaryWords, snow1);
        y += box.h + 8;
        if (s.first.set()) {
            g.text(std::wstring(tr(S::DiarySince)) + L" " + dateLong(s.first), {x + 2, y, w, 18}, Font::Caption, snow3);
            y += 26;
        }
    }
    // on this day in earlier years
    std::vector<const DiaryEntry*> memories;
    for (auto& e : D_.all) if (e.date.m == a.today.m && e.date.d == a.today.d && e.date.y < a.today.y) memories.push_back(&e);
    if (!memories.empty()) {
        y += 10;
        sectionLabel(c, {x, y, w, 20}, tr(S::DiaryOnThisDay));
        y += 26;
        for (auto* e : memories) {
            Rect it{x, y, w, 52};
            bool o = c.mouseOver(it);
            g.fillRound(it, 10, o ? night3 : night2);
            int years = a.today.y - e->date.y;
            g.text(countOf(years, S::YearOne, S::YearFew, S::YearMany) + L" " + tr(S::DiaryAgo) + L" · " + std::to_wstring(e->date.y),
                   {it.x + 12, it.y + 6, it.w - 24, 18}, Font::Caption, look.accent);
            std::wstring t = e->title.empty() ? firstLine(mdPlain(e->body), 60) : e->title;
            g.text(t, {it.x + 12, it.y + 25, it.w - 24, 20}, Font::Small, snow1);
            if (o) c.cursor = Cursor::Hand;
            if (o && c.clicked(makeId(e->id, makeId("dy-mem")), it, true)) openEditor(a, e, {});
            y += 58;
        }
    }
    return y - col.y + 20;
}

// ---------------------------------------------------------------- timeline

float entryHeight(App& a, const DiaryEntry& e, float w) {
    std::string key = e.updatedAt + "|" + std::to_string((int)w);
    auto it = D_.heights.find(e.id);
    if (it != D_.heights.end() && it->second.first == key) return it->second.second;
    float h = 16 + 26;   // padding and header line
    if (!e.title.empty()) h += std::min(a.gfx.wrappedHeight(e.title, Font::Subtitle, w - 32), 60.0f) + 4;
    if (!e.body.empty()) h += drawMarkdown(a.ctx, 0, {0, 0, w - 32, 0}, e.body, snow1, nullptr, true) + 6;
    h += 14;
    D_.heights[e.id] = {key, h};
    return h;
}

void drawEntry(App& a, const Rect& r, const DiaryEntry& e) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    Id id = makeId(e.id, makeId("dy-entry"));
    bool over = c.mouseOver(r);
    float hv = c.anim(makeId(id, 1), over ? 1.0f : 0.0f, 20);
    g.fillRound(r, radiusM, mix(night2, night3, hv * 0.4f));
    g.strokeRound(r, radiusM, hairline);
    if (e.mood) g.fillRound({r.x, r.y + 14, 3, r.h - 28}, 1.5f, moodColor(e.mood));
    float x = r.x + 16, w = r.w - 32, y = r.y + 14;
    // header: time, mood, favorite, actions
    float hx = x;
    std::wstring tm = entryTime(e);
    if (!tm.empty()) {
        g.icon(Icon::Clock, {hx, y + 3, 13, 13}, snow3, 1.4f);
        g.text(tm, {hx + 18, y, 60, 20}, Font::Caption, snow3);
        hx += 18 + g.measure(tm, Font::Caption) + 14;
    } else if (!e.createdAt.empty()) {
        std::wstring wr = dateShort(localDateOfUtc(e.createdAt));
        g.icon(Icon::Pencil, {hx, y + 3, 13, 13}, snow3, 1.4f);
        g.text(wr, {hx + 18, y, 120, 20}, Font::Caption, snow3);
        hx += 18 + g.measure(wr, Font::Caption) + 14;
    }
    if (e.mood) {
        g.circle(hx + 4, y + 10, 4, moodColor(e.mood));
        g.text(moodName(e.mood), {hx + 14, y, 120, 20}, Font::Caption, snow2);
    }
    float rx = r.r() - 12;
    Rect star{rx - 28, y - 4, 28, 28};
    bool starOver = c.mouseOver(star);
    if (e.favorite || over) {
        if (iconButton(c, makeId(id, 2), star, Icon::Star, e.favorite ? yellow : snow3, false, 15)) {
            DiaryEntry after = e;
            after.favorite = !e.favorite;
            a.st.saveDiary(e, after);
        }
        c.tooltip(star, tr(S::DiaryFavorite));
    }
    rx -= 32;
    bool delOver = false;
    if (over) {
        Rect del{rx - 28, y - 4, 28, 28};
        delOver = c.mouseOver(del);
        if (iconButton(c, makeId(id, 3), del, Icon::Trash, snow3, false, 14)) {
            a.st.deleteDiary(e.id);
            a.showToast(tr(S::MovedToTrash), true);
            return;
        }
    }
    y += 26;
    if (!e.title.empty()) {
        float th = std::min(g.wrappedHeight(e.title, Font::Subtitle, w), 60.0f);
        c.pushClip({x, y, w, th + 2});
        g.textWrapped(e.title, {x, y, w, th + 2}, Font::Subtitle, snow1);
        c.popClip();
        y += th + 4;
    }
    int toggled = -1;
    if (!e.body.empty()) drawMarkdown(c, makeId(id, 4), {x, y, w, 0}, e.body, snow1, &toggled);
    if (toggled >= 0) {
        DiaryEntry after = e;
        after.body = mdToggleCheck(e.body, toggled);
        a.st.saveDiary(e, after);
        return;
    }
    if (over && !starOver && !delOver) {
        c.cursor = Cursor::Hand;
        if (c.clicked(id, r, true)) openEditor(a, &e, {});
    }
}

}  // namespace

void App::newDiaryEntry(Date d) { openEditor(*this, nullptr, d); }

void drawDiaryPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    reload(a);
    filter(a);
    if (!c.focus && !a.dialog && !c.popupOpen() && c.in.ctrl && c.consumeKey('F')) c.requestFocus(makeId("dy-search"));
    const float pad = 28;
    Rect hdr{r.x + pad, r.y + 18, r.w - 2 * pad, 36};
    pageHeader(a, hdr, tr(S::NavDiary));
    g.text(std::to_wstring(D_.stats.entries), {hdr.x + g.measure(tr(S::NavDiary), Font::Title) + 12, hdr.y + 6, 80, 24}, Font::Subtitle, snow3);
    float bx = hdr.r();
    float nw = buttonWidth(c, tr(S::DiaryNew), Icon::Plus);
    Date newDate = D_.period == 5 && D_.day.set() ? D_.day : a.today;
    if (button(c, makeId("dy-new"), {bx - nw, hdr.y, nw, 36}, tr(S::DiaryNew), Btn::Primary, Icon::Plus)) openEditor(a, nullptr, newDate);
    c.tooltip({bx - nw, hdr.y, nw, 36}, L"Ctrl+N");
    bx -= nw + 8;
    float ew = buttonWidth(c, tr(S::ExportMd), Icon::FileMd);
    if (!D_.all.empty() && button(c, makeId("dy-export"), {bx - ew, hdr.y, ew, 36}, tr(S::ExportMd), Btn::Secondary, Icon::FileMd)) exportMd(a);
    Rect body{r.x + pad, hdr.b() + 18, r.w - 2 * pad, r.b() - hdr.b() - 22};
    bool withLeft = body.w > 820;
    float leftW = withLeft ? 290.0f : 0.0f;
    // left column with its own scroll
    if (withLeft) {
        static float lh = 900;
        Rect lv{body.x - 4, body.y, leftW + 8, body.h};
        float off = c.scrollBegin(makeId("dy-left"), lv, lh);
        float nh = drawLeft(a, {body.x, body.y - off, leftW - 10, 0});   // room for the scroll bar
        if (std::fabs(nh - lh) > 1) { lh = nh; c.repaint = true; }
        c.scrollEnd();
    }
    Rect main{body.x + leftW + (withLeft ? 28.0f : 0.0f), body.y, body.w - leftW - (withLeft ? 28.0f : 0.0f), body.h};
    // search and result count
    FieldOpts fo;
    fo.icon = Icon::Search;
    bool filtered = D_.period != 0 || D_.favorites || D_.mood >= 0 || !trim(D_.text).empty();
    float sw = std::max(200.0f, std::min(520.0f, main.w - (filtered ? 300.0f : 0.0f)));
    textField(c, makeId("dy-search"), {main.x, main.y, sw, 38}, D_.text, tr(S::DiarySearchPh), fo);
    if (filtered) {
        std::wstring cnt = countOf((long long)D_.shown.size(), S::DiaryEntryOne, S::DiaryEntryFew, S::DiaryEntryMany);
        g.text(cnt, {main.x + sw + 14, main.y, 200, 38}, Font::Small, snow3);
        float rw = buttonWidth(c, tr(S::FReset), Icon::Close);
        if (main.w - sw > 120 + rw &&
            button(c, makeId("dy-reset"), {main.r() - rw, main.y + 1, rw, 36}, tr(S::FReset), Btn::Ghost, Icon::Close)) {
            D_.period = 0;
            D_.favorites = false;
            D_.mood = -1;
            D_.text.clear();
        }
    }
    Rect list{main.x - 6, main.y + 52, main.w + 12, main.h - 52};
    if (D_.all.empty()) {
        drawEmpty(a, list, Icon::Book, tr(S::DiaryEmptyTitle), tr(S::DiaryEmptyHint));
        float w = buttonWidth(c, tr(S::DiaryWriteToday), Icon::Pencil);
        if (button(c, makeId("dy-first"), {list.cx() - w / 2, list.cy() + 110, w, 38}, tr(S::DiaryWriteToday), Btn::Primary, Icon::Pencil))
            openEditor(a, nullptr, a.today);
        return;
    }
    if (D_.shown.empty()) {
        drawEmpty(a, list, Icon::Search, tr(S::DiaryNothing), L"");
        return;
    }
    // timeline: month headings, a date badge, the day's entries as cards (reading width capped)
    float readW = std::min(list.w - 12, 900.0f);
    float badgeW = 74;
    float cardW = readW - badgeW - 12;
    float off = c.scrollBegin(makeId("dy-scroll"), list, D_.contentH);
    float y = list.y + 4 - off, y0 = y;
    float x = list.x + 6;
    int lastMonth = 0;
    size_t i = 0;
    while (i < D_.shown.size()) {
        Date d = D_.shown[i]->date;
        size_t j = i;
        while (j < D_.shown.size() && D_.shown[j]->date == d) ++j;
        int mk = d.y * 100 + d.m;
        if (mk != lastMonth) {
            lastMonth = mk;
            if (y > y0) y += 14;
            sectionLabel(c, {x, y, readW, 22}, monthName(d.m, true) + L" " + std::to_wstring(d.y));
            g.fill({x, y + 26, readW, 1}, hairline);
            y += 38;
        }
        float groupTop = y;
        float gh = 0;
        for (size_t k = i; k < j; ++k) gh += entryHeight(a, *D_.shown[k], cardW) + 10;
        bool visible = groupTop + gh > list.y - 40 && groupTop < list.b() + 40;
        if (visible) {
            // date badge
            bool isToday = d == a.today;
            Color dc = isToday ? look.accent : snow1;
            g.text(std::to_wstring(d.d), {x, y - 2, badgeW, 40}, Font::Big, dc, Align::Center);
            g.text(weekdayShort(d.weekday()), {x, y + 38, badgeW, 18}, Font::Label, isToday ? look.accent : snow3, Align::Center);
            if (d.y != a.today.y) g.text(std::to_wstring(d.y), {x, y + 56, badgeW, 16}, Font::Tiny, snow3, Align::Center);
            Rect br{x, y - 4, badgeW, 78};
            if (c.mouseOver(br)) {
                c.cursor = Cursor::Hand;
                c.tooltip(br, dateHeading(d) + L"\n" + tr(S::DiaryAddForDay));
                if (c.clicked(makeId(d.key(), makeId("dy-badge")), br, true)) openEditor(a, nullptr, d);
            }
        }
        for (size_t k = i; k < j; ++k) {
            const DiaryEntry& e = *D_.shown[k];
            float h = entryHeight(a, e, cardW);
            Rect cr{x + badgeW + 12, y, cardW, h};
            if (cr.b() > list.y - 20 && cr.y < list.b() + 20) drawEntry(a, cr, e);
            y += h + 10;
        }
        y = std::max(y, groupTop + 86);
        y += 6;
        i = j;
    }
    float nh = y - y0 + 40;
    if (std::fabs(nh - D_.contentH) > 1) { D_.contentH = nh; c.repaint = true; }
    c.scrollEnd();
}

}  // namespace zn
