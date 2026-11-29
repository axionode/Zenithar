#include "app/app.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <cmath>

namespace zn {

using namespace ui;
using namespace ui::theme;

// ---------------------------------------------------------------- prefs (ADR-0013)

namespace {
struct PrefKey { const char* key; int Prefs::*field; };
const PrefKey kPrefKeys[] = {
    {"general.fdow", &Prefs::fdow}, {"general.time24", &Prefs::time24}, {"general.no_project_personal", &Prefs::noProjectPersonal},
    {"general.open_at", &Prefs::openAt}, {"home.left_widget", &Prefs::leftWidget}, {"home.right_widget", &Prefs::rightWidget},
    {"home.left_w", &Prefs::leftW}, {"home.right_w", &Prefs::rightW}, {"home.left_collapsed", &Prefs::leftCollapsed},
    {"home.right_collapsed", &Prefs::rightCollapsed}, {"home.horizon", &Prefs::horizon}, {"home.month_group", &Prefs::monthGroup},
    {"home.focus_size", &Prefs::focusSize}, {"home.focus_horizon", &Prefs::focusHorizon}, {"home.focus_order", &Prefs::focusOrder},
    {"home.overdue_first", &Prefs::overdueFirst}, {"home.left_ignore_filter", &Prefs::leftIgnoreFilter},
    {"home.right_ignore_filter", &Prefs::rightIgnoreFilter}, {"home.keep_filter", &Prefs::keepFilter},
    {"calendar.view", &Prefs::calView}, {"calendar.six_weeks", &Prefs::sixWeeks}, {"calendar.week_numbers", &Prefs::weekNumbers},
    {"calendar.shade_weekends", &Prefs::shadeWeekends}, {"calendar.holidays_off", &Prefs::holidaysOff},
    {"calendar.completed", &Prefs::completed}, {"calendar.max_chips", &Prefs::maxChips}, {"calendar.chip.color", &Prefs::chipColor},
    {"calendar.chip.status", &Prefs::chipStatus}, {"calendar.chip.time", &Prefs::chipTime}, {"calendar.chip.avatar", &Prefs::chipAvatar},
    {"calendar.chip.importance", &Prefs::chipImportance}, {"calendar.chip.tags", &Prefs::chipTags},
    {"calendar.shade_project", &Prefs::shadeProject},
    {"card.project", &Prefs::cardProject}, {"card.status", &Prefs::cardStatus}, {"card.importance", &Prefs::cardImportance},
    {"card.effort", &Prefs::cardEffort}, {"card.dates", &Prefs::cardDates}, {"card.people", &Prefs::cardPeople},
    {"card.tags", &Prefs::cardTags}, {"card.checklist", &Prefs::cardChecklist}, {"card.desc", &Prefs::cardDesc},
    {"card.notes", &Prefs::cardNotes}, {"task.block.description", &Prefs::blkDescription}, {"task.block.checklist", &Prefs::blkChecklist},
    {"task.block.notes", &Prefs::blkNotes}, {"task.block.people", &Prefs::blkPeople}, {"task.block.approval", &Prefs::blkApproval},
    {"task.block.plan", &Prefs::blkPlan}, {"task.block.history", &Prefs::blkHistory},
    {"notes.cell", &Prefs::noteCell}, {"notes.row", &Prefs::noteRow}, {"notes.default_color", &Prefs::noteDefaultColor},
    {"notes.footer", &Prefs::noteFooter}, {"notes.dates", &Prefs::noteDates}, {"notes.sort", &Prefs::noteSort}, {"notes.grid", &Prefs::noteGrid},
    {"menu.tasks", &Prefs::menuTasks}, {"menu.notes", &Prefs::menuNotes}, {"menu.projects", &Prefs::menuProjects},
    {"menu.planning", &Prefs::menuPlanning}, {"menu.people", &Prefs::menuPeople}, {"menu.journal", &Prefs::menuJournal}, {"menu.diary", &Prefs::menuDiary},
    {"menu.compact", &Prefs::compactMenu}, {"look.density", &Prefs::density}, {"look.scale", &Prefs::uiScale},
    {"look.accent", &Prefs::accent}, {"look.animations", &Prefs::animations}, {"security.autolock", &Prefs::autolockMin},
    {"security.hide_capture", &Prefs::hideCapture}, {"data.auto_backup", &Prefs::autoBackup},
    {"data.export_reminder", &Prefs::exportReminder}, {"data.today_summary", &Prefs::todaySummary},
};
}  // namespace

void App::loadPrefs() {
    Prefs def;
    for (auto& k : kPrefKeys) prefs.*(k.field) = st.settingInt(k.key, def.*(k.field));
    prefs.holidays = st.setting("calendar.holidays", def.holidays);
    std::string l = st.setting("general.lang");
    if (!l.empty()) prefs.lang = l == "ru" ? 1 : 0;
    prefs.uiScale = std::clamp(prefs.uiScale, 90, 125);
    if (prefs.keepFilter) filter = Filter::fromJson(st.setting("home.filter", "{}"));
    applyLook();
}

void App::savePrefs() {
    if (!st.isOpen()) return;
    Prefs def;
    Tx tx(st.db());
    for (auto& k : kPrefKeys) {
        int v = prefs.*(k.field);
        if (v == def.*(k.field)) {
            Stmt s = st.db().prep("DELETE FROM setting WHERE key=?");
            s.bind(1, k.key).run();
        } else {
            Stmt s = st.db().prep("INSERT INTO setting(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
            s.bind(1, k.key).bind(2, std::to_string(v)).run();
        }
    }
    {
        Stmt s = st.db().prep("INSERT INTO setting(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
        s.bind(1, "calendar.holidays").bind(2, prefs.holidays).run();
    }
    {
        Stmt s = st.db().prep("INSERT INTO setting(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
        s.bind(1, "general.lang").bind(2, prefs.lang == 1 ? "ru" : "en").run();
    }
    if (prefs.keepFilter) {
        Stmt s = st.db().prep("INSERT INTO setting(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
        s.bind(1, "home.filter").bind(2, filter.toJson()).run();
    }
    tx.commit();
}

void App::applyLook() {
    setLang(prefs.lang == 1 ? Lang::Ru : Lang::En);
    look.accent = palette(prefs.accent);
    look.density = prefs.density;
    look.animations = prefs.animations != 0;
    ctx.firstDayOfWeek = prefs.fdow;
    UINT dpi = GetDpiForWindow(hwnd);
    gfx.setDpi((float)(dpi ? dpi : 96) * uiScale());
    SetWindowDisplayAffinity(hwnd, prefs.hideCapture ? 0x11 /*WDA_EXCLUDEFROMCAPTURE*/ : WDA_NONE);
}

std::vector<std::string> App::holidayList() const {
    std::vector<std::string> v;
    size_t a = 0;
    while (a < prefs.holidays.size()) {
        size_t e = prefs.holidays.find(',', a);
        if (e == std::string::npos) e = prefs.holidays.size();
        if (e > a) v.push_back(prefs.holidays.substr(a, e - a));
        a = e + 1;
    }
    return v;
}

std::vector<i64> App::connProjects() const {
    std::vector<i64> v;
    for (i64 cid : filter.connections)
        if (auto c = st.connection(cid)) v.insert(v.end(), c->projects.begin(), c->projects.end());
    return v;
}

FocusOptions App::focusOptions() const {
    FocusOptions o;
    switch (prefs.focusOrder) {
        case 1: o.order = {FocusKey::Due, FocusKey::Importance, FocusKey::Effort}; break;
        case 2: o.order = {FocusKey::Effort, FocusKey::Importance, FocusKey::Due}; break;
        default: break;
    }
    o.overdueFirst = prefs.overdueFirst != 0;
    return o;
}

// ---------------------------------------------------------------- lifecycle

static Lang systemLang() {
    LANGID id = GetUserDefaultUILanguage();
    WORD primary = PRIMARYLANGID(id);
    if (primary == LANG_RUSSIAN || primary == LANG_UKRAINIAN || primary == LANG_BELARUSIAN) return Lang::Ru;
    return Lang::En;
}

bool App::init(HWND h) {
    hwnd = h;
    ctx.hwnd = h;
    if (!gfx.init(h)) return false;
    UINT dpi = GetDpiForWindow(h);
    gfx.setDpi((float)(dpi ? dpi : 96));
    if (!vault.init()) return false;
    std::string lang = vault.kv("lang");
    prefs.lang = lang.empty() ? (systemLang() == Lang::Ru ? 1 : 0) : (lang == "ru" ? 1 : 0);
    setLang(prefs.lang == 1 ? Lang::Ru : Lang::En);
    today = Date::today();
    calAnchor = today;
    selectedDay = today;
    if (!vault.workspaceExists()) {
        screen = Screen::FirstRun;
        return true;
    }
    if (vault.hasPin()) {
        screen = Screen::Unlock;
        return true;
    }
    Status s = vault.openWorkspace(st, L"");
    if (!s) {
        MessageBoxW(h, errorText(s.code).c_str(), L"Zenithar", MB_ICONERROR);
        return false;
    }
    afterOpen();
    return true;
}

void App::afterOpen() {
    screen = Screen::Main;
    loadPrefs();
    st.generateRecurrences(today);
    st.purgeTrash(30);
    st.clearUndo();
    if (prefs.openAt == 1) {
        std::string last = st.setting("calendar.last_month");
        Date d = Date::parseIso(last);
        if (d.set()) calAnchor = d;
    }
    st.touch();   // every page cache keyed by the revision reloads
    if (st.migratedFrom) {
        st.migratedFrom = 0;
        bool copied = st.migrationCopied;
        deferred = [this, copied] { showToast(tr(copied ? S::DiaryUpgraded : S::DiaryUpgradedNoCopy)); toast.until = ctx.time + 8; };
    }
    if (unlockKeepsNav) {
        unlockKeepsNav = false;   // back to where the lock happened
    } else {
        nav = Nav{};
        if (prefs.openAt == 2) nav = Nav{Page::Day, 0, today, 0};
        backStack.clear();
        fwdStack.clear();
    }
    lastInput = ctx.time;
    // ADR-0020: summary of today and overdue at start
    if (prefs.todaySummary) {
        TaskQuery q;
        q.from = today;
        q.to = today;
        q.openOnly = true;
        int nToday = (int)st.queryTasks(q).size();
        TaskQuery o;
        o.overdue = true;
        o.today = today;
        o.withDate = true;
        int nOver = (int)st.queryTasks(o).size();
        if (nToday || nOver) {
            std::wstring s = std::wstring(tr(S::SummaryToday)) + L": " + countOf(nToday, S::TaskOne, S::TaskFew, S::TaskMany);
            if (nOver) s += L", " + std::wstring(tr(S::SummaryOverdue)) + L" " + std::to_wstring(nOver);
            showToast(s);
            toast.until = ctx.time + 6;
        }
    }
    if (prefs.exportReminder) {
        long long last = std::atoll(vault.kv("last_export", "0").c_str());
        long long created = std::atoll(vault.kv("created_at", "0").c_str());
        if (!created) vault.setKv("created_at", std::to_string(unixNow()));
        long long since = last ? last : created;
        if (since && unixNow() - since > 30LL * 86400) showToastAction(tr(S::ExportReminder), tr(S::Export), [this] { exportAll(); });
    }
}

void App::shutdown() {
    if (flushEdits) { auto f = std::move(flushEdits); flushEdits = nullptr; f(); }
    if (screen == Screen::Main && st.isOpen()) {
        st.setSetting("calendar.last_month", calAnchor.iso());
        savePrefs();
        if (prefs.autoBackup) autoBackup(vault, st);
    }
    st.close();
    vault.forgetKey();
    gfx.shutdown();
}

void App::onTimer() {
    if (screen != Screen::Main) return;
    if (Date::today() != today) { today = Date::today(); st.generateRecurrences(today); st.touch(); }
    if (vault.hasPin() && prefs.autolockMin > 0 && !dialog && ctx.time - lastInput > prefs.autolockMin * 60.0) lock();
}

void App::onSessionLock() {
    if (screen == Screen::Main && vault.hasPin()) lock();
}

void App::lock() {
    if (inFrame) { deferred = [this] { lock(); }; return; }
    if (!vault.hasPin()) return;
    if (flushEdits) { auto f = std::move(flushEdits); flushEdits = nullptr; f(); }
    savePrefs();
    dialog.reset();
    ctx.closePopup();
    briefTask = 0;
    searchOpen = false;
    st.close();
    vault.forgetKey();
    pin.clear();
    pinMsg.clear();
    unlockKeepsNav = true;
    screen = Screen::Unlock;
    toast = {};
}

// ---------------------------------------------------------------- navigation

void App::go(Nav n, bool push) {
    if (n == nav) return;
    if (flushEdits) { auto f = std::move(flushEdits); flushEdits = nullptr; f(); }
    if (push) {
        backStack.push_back(nav);
        if (backStack.size() > 100) backStack.erase(backStack.begin());
        fwdStack.clear();
    }
    nav = n;
    briefTask = 0;
    ctx.closePopup();
    ctx.focus = 0;
    if (n.page == Page::Task || n.page == Page::Project || n.page == Page::Person || n.page == Page::Connection) {
        std::pair<int, i64> key{(int)n.page, n.id};
        recent.erase(std::remove(recent.begin(), recent.end(), key), recent.end());
        recent.insert(recent.begin(), key);
        if (recent.size() > 8) recent.pop_back();
    }
}

void App::goBack() {
    if (backStack.empty()) return;
    if (flushEdits) { auto f = std::move(flushEdits); flushEdits = nullptr; f(); }
    fwdStack.push_back(nav);
    nav = backStack.back();
    backStack.pop_back();
    briefTask = 0;
    ctx.closePopup();
    ctx.focus = 0;
}

void App::goForward() {
    if (fwdStack.empty()) return;
    if (flushEdits) { auto f = std::move(flushEdits); flushEdits = nullptr; f(); }
    backStack.push_back(nav);
    nav = fwdStack.back();
    fwdStack.pop_back();
    briefTask = 0;
    ctx.closePopup();
}

void App::openTask(i64 id) { if (id > 0) go({Page::Task, id, {}, 0}); }
void App::openProject(i64 id, int tab) { go({Page::Project, id, {}, tab}); }
void App::openDay(Date d) { go({Page::Day, 0, d, 0}); }
void App::openPerson(i64 id) { go({Page::Person, id, {}, 0}); }
void App::openConnection(i64 id) { go({Page::Connection, id, {}, 0}); }

void App::openBrief(i64 taskId, const Rect& anchor) {
    briefTask = taskId;
    briefAnchor = anchor;
    briefOpenedAt = ctx.time;
    ctx.snap(makeId("brief-anim"), 0);
}

// ---------------------------------------------------------------- dialogs and toasts

void App::showDialog(std::unique_ptr<Dialog> d) {
    ctx.closePopup();
    briefTask = 0;
    dialog = std::move(d);
    dialogOpenedAt = ctx.time;
    ctx.snap(makeId("dialog-anim", 0), 0);
    ctx.focus = 0;
}

void App::showToast(const std::wstring& text, bool undoable, bool error) {
    toast = {};
    toast.text = text;
    toast.undo = undoable;
    toast.error = error;
    toast.until = ctx.time + (undoable ? 6.0 : 3.2);
    ctx.snap(makeId("toast-anim", 0), 0);
}

void App::showToastAction(const std::wstring& text, const std::wstring& label, std::function<void()> fn) {
    showToast(text);
    toast.actionLabel = label;
    toast.action = std::move(fn);
    toast.until = ctx.time + 8;
}

void App::doUndo() {
    if (!st.canUndo()) return;
    st.undo();
    showToast(tr(S::Undo));
}

void App::doRedo() {
    if (!st.canRedo()) return;
    st.redo();
}

void App::drawDialog() {
    if (!dialog) return;
    float W = gfx.widthDip(), H = gfx.heightDip();
    ctx.setLayer(20);
    float t = ctx.anim(makeId("dialog-anim", 0), 1.0f, 20);
    gfx.fill({0, 0, W, H}, scrim.withAlpha(scrim.a * t));
    float dw = std::min(dialog->width(), W - 32), dh = std::min(dialog->height(*this), H - 48);
    Rect r{std::round((W - dw) / 2), std::round((H - dh) / 2 + (1 - t) * 14), dw, dh};
    gfx.pushOpacity(t);
    gfx.shadow(r, radiusL, 34, 1.0f);
    gfx.fillRound(r, radiusL, night2);
    gfx.strokeRound(r, radiusL, hairlineStrong);
    dialog->draw(*this, ctx, r);
    gfx.popOpacity();
    if (dialog && dialog->done) { dialog.reset(); ctx.focus = 0; ctx.closePopup(); }
}

void App::drawToast() {
    if (toast.text.empty()) return;
    if (ctx.time > toast.until) { toast = {}; return; }
    ctx.setLayer(15);
    float t = ctx.anim(makeId("toast-anim", 0), 1.0f, 18);
    float W = gfx.widthDip(), H = gfx.heightDip();
    float tw = std::min(W - 200, gfx.measure(toast.text, Font::Body));
    std::wstring label = toast.undo ? std::wstring(tr(S::Undo)) : toast.actionLabel;
    float uw = label.empty() ? 0 : gfx.measure(label, Font::BodyStrong) + 36;
    float w = tw + 48 + uw, h = 46;
    Rect r{std::round((W - w) / 2), H - 28 - h + (1 - t) * 16, w, h};
    gfx.pushOpacity(t);
    gfx.shadow(r, 12, 20, 0.9f);
    gfx.fillRound(r, 12, night4);
    gfx.strokeRound(r, 12, hairlineStrong);
    gfx.icon(toast.error ? Icon::Info : Icon::Check, {r.x + 14, r.cy() - 9, 18, 18}, toast.error ? red : green);
    gfx.text(toast.text, {r.x + 40, r.y, tw + 4, h}, Font::Body, snow1);
    if (!label.empty()) {
        Rect ub{r.r() - uw - 6, r.y + 6, uw, h - 12};
        if (button(ctx, makeId("toast-btn"), ub, label, Btn::Ghost)) {
            if (toast.undo) doUndo();
            else if (toast.action) { auto fn = toast.action; toast = {}; fn(); }
            toast = {};
        }
    }
    gfx.popOpacity();
    ctx.repaint = true;
}

// ---------------------------------------------------------------- frame

void App::frame() {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    ctx.beginFrame((double)c.QuadPart / (double)f.QuadPart);
    inFrame = true;
    if (lastInput == 0) lastInput = ctx.time;
    if (!gfx.begin(night0)) { ctx.endFrame(); inFrame = false; return; }
    today = Date::today();
    hoverTaskId = hoverNext;
    hoverNext = 0;
    float W = gfx.widthDip(), H = gfx.heightDip();
    Rect body{0, titleBarH, W, H - titleBarH};
    Nav navBefore = nav;
    int revBefore = st.rev();
    bool dialogBefore = (bool)dialog;
    if (screen == Screen::Main && st.isOpen()) {
        handleShortcuts();
        handleTaskMenu();
        float sw = (prefs.compactMenu || W < 1000) ? sidebarCompactW : sidebarW;
        drawSidebar({0, body.y, sw, body.h});
        Rect page{sw, body.y, W - sw, body.h};
        drawPage(page);
        drawOverlays();
    } else if (screen == Screen::Unlock) {
        drawUnlock(body);
    } else {
        drawFirstRun(body);
    }
    drawToast();
    drawTitleBar({0, 0, W, titleBarH});
    if (searchOpen && screen == Screen::Main) drawSearch(*this);
    drawDialog();
    ctx.drawPopups();
    ctx.drawTooltip();
    // something changed mid-frame (navigation, data, a dialog): draw once more so nothing stays stale
    if (!(nav == navBefore) || st.rev() != revBefore || (bool)dialog != dialogBefore) ctx.repaint = true;
    ctx.endFrame();
    gfx.end();
    inFrame = false;
    if (deferred) {
        auto fn = std::move(deferred);
        deferred = nullptr;
        fn();
        ctx.repaint = true;
    }
}

void App::drawPage(const Rect& r) {
    ctx.setLayer(0);
    switch (nav.page) {
        case Page::Calendar: drawCalendarPage(*this, r); break;
        case Page::Day: drawDayPage(*this, r); break;
        case Page::Task: drawTaskPage(*this, r); break;
        case Page::Tasks: drawTasksPage(*this, r); break;
        case Page::Notes: drawNotesPage(*this, r); break;
        case Page::Projects: drawProjectsPage(*this, r); break;
        case Page::Project: drawProjectPage(*this, r); break;
        case Page::Planning: drawPlanningPage(*this, r); break;
        case Page::Connection: drawConnectionPage(*this, r); break;
        case Page::People: drawPeoplePage(*this, r); break;
        case Page::Person: drawPersonPage(*this, r); break;
        case Page::Journal: drawJournalPage(*this, r); break;
        case Page::Settings: drawSettingsPage(*this, r); break;
        case Page::Trash: drawTrashPage(*this, r); break;
        case Page::Diary: drawDiaryPage(*this, r); break;
    }
}

void App::drawOverlays() {
    ctx.overlayLayer(5);
    auto list = std::move(overlays);
    overlays.clear();
    for (auto& fn : list) fn();
    drawBrief();
    ctx.overlayLayer(0);
    drawDragGhost(*this);
}

// ---------------------------------------------------------------- title bar and sidebar

void App::drawTitleBar(const Rect& r) {
    float bw = 46;
    Rect closeR{r.r() - bw, r.y, bw, r.h}, maxR{closeR.x - bw, r.y, bw, r.h}, minR{maxR.x - bw, r.y, bw, r.h};
    auto winBtn = [&](const Rect& b, Icon ic, Id id, bool danger) -> bool {
        bool over = b.contains(ctx.in.mx, ctx.in.my) && !ctx.popupOpen();
        if (over && ctx.in.pressed) ctx.active = id;
        bool clicked = over && ctx.in.released && (ctx.active == id || b.contains(ctx.in.downX, ctx.in.downY));
        float h = ctx.anim(makeId(id, 1), over ? 1.0f : 0.0f, 24);
        if (h > 0.01f) gfx.fill(b, danger ? rgb(0xC42B1C, h) : night3.withAlpha(h));
        gfx.icon(ic, {b.cx() - 8, b.cy() - 8, 16, 16}, danger && h > 0.5f ? snow1 : snow2, 1.2f);
        ctx.captionExclusions.push_back(b);
        if (clicked) ctx.consumeMouse();
        return clicked;
    };
    if (winBtn(closeR, Icon::WinClose, makeId("win-close"), true)) PostMessageW(hwnd, WM_CLOSE, 0, 0);
    if (winBtn(maxR, maximized ? Icon::WinRestore : Icon::WinMax, makeId("win-max"), false))
        ShowWindow(hwnd, maximized ? SW_RESTORE : SW_MAXIMIZE);
    if (winBtn(minR, Icon::WinMin, makeId("win-min"), false)) ShowWindow(hwnd, SW_MINIMIZE);
    int keepLayer = ctx.layer;
    ctx.setLayer(dialog ? 20 : 0);
    float x = r.x + 16;
    // app mark
    gfx.icon(Icon::Sparkle, {x, r.cy() - 8, 16, 16}, look.accent, 1.6f);
    gfx.text(tr(S::AppName), {x + 24, r.y, 120, r.h}, Font::BodyStrong, snow1);
    x += 120;
    if (screen == Screen::Main && !dialog) {
        Rect bk{x, r.y + 7, 30, 30}, fw{x + 32, r.y + 7, 30, 30};
        if (iconButton(ctx, makeId("tb-back"), bk, Icon::ArrowLeft, backStack.empty() ? snow3.withAlpha(0.5f) : snow2, false, 16)) goBack();
        if (iconButton(ctx, makeId("tb-fwd"), fw, Icon::ArrowRight, fwdStack.empty() ? snow3.withAlpha(0.5f) : snow2, false, 16)) goForward();
        ctx.captionExclusions.push_back(bk);
        ctx.captionExclusions.push_back(fw);
        // search box (Ctrl+K)
        float sw = std::min(420.0f, minR.x - x - 220);
        if (sw > 160) {
            Rect sr{std::round((r.w - sw) / 2), r.y + 7, sw, 30};
            if (sr.x < fw.r() + 16) sr.x = fw.r() + 16;
            bool over = ctx.mouseOver(sr);
            if (over) ctx.cursor = Cursor::Hand;
            float h = ctx.anim(makeId("tb-search-h"), over ? 1.0f : 0.0f, 22);
            gfx.fillRound(sr, 8, mix(night2, night3, h));
            gfx.strokeRound(sr, 8, hairline);
            gfx.icon(Icon::Search, {sr.x + 10, sr.cy() - 7, 14, 14}, snow3);
            gfx.text(tr(S::SearchPh), {sr.x + 32, sr.y, sr.w - 90, sr.h}, Font::Caption, snow3);
            gfx.text(L"Ctrl+K", {sr.r() - 56, sr.y, 48, sr.h}, Font::Tiny, snow3, Align::Right);
            ctx.captionExclusions.push_back(sr);
            if (ctx.clicked(makeId("tb-search"), sr, over)) { searchOpen = true; searchText.clear(); ctx.requestFocus(makeId("search-field")); }
        }
        float rx = minR.x - 8;
        if (vault.hasPin()) {
            Rect lk{rx - 34, r.y + 6, 32, 32};
            if (iconButton(ctx, makeId("tb-lock"), lk, Icon::Lock, snow2, false, 16)) lock();
            ctx.tooltip(lk, std::wstring(tr(S::LockNow)) + L" (Ctrl+L)");
            ctx.captionExclusions.push_back(lk);
            rx = lk.x - 4;
        }
        Rect hk{rx - 34, r.y + 6, 32, 32};
        if (iconButton(ctx, makeId("tb-keys"), hk, Icon::Info, snow3, false, 16)) showDialog(makeKeysDialog());
        ctx.tooltip(hk, std::wstring(tr(S::KeysTitle)) + L" (F1)");
        ctx.captionExclusions.push_back(hk);
    }
    ctx.setLayer(keepLayer);
}

void App::drawSidebar(const Rect& r) {
    // panel with a border on top and right and a rounded top-right corner (radiusM, like cards);
    // the rounded rect overhangs left and bottom, the clip keeps only the top-right corner rounded
    Rect shape{r.x - radiusM, r.y, r.w + radiusM, r.h + radiusM};
    gfx.pushClip(r);
    gfx.fillRound(shape, radiusM, night1);
    gfx.strokeRound(shape, radiusM, hairline);
    gfx.popClip();
    bool compact = r.w < 100;
    struct Item { Page page; Icon icon; S label; int* visible; };
    Item items[] = {
        {Page::Calendar, Icon::Calendar, S::NavCalendar, nullptr},
        {Page::Tasks, Icon::Checklist, S::NavTasks, &prefs.menuTasks},
        {Page::Notes, Icon::Note, S::NavNotes, &prefs.menuNotes},
        {Page::Projects, Icon::Folder, S::NavProjects, &prefs.menuProjects},
        {Page::Planning, Icon::Plan, S::NavPlanning, &prefs.menuPlanning},
        {Page::People, Icon::Users, S::NavPeople, &prefs.menuPeople},
        {Page::Journal, Icon::History, S::NavJournal, &prefs.menuJournal},
        {Page::Diary, Icon::Book, S::NavDiary, &prefs.menuDiary},
    };
    auto activeFor = [&](Page p) {
        Page cur = nav.page;
        if (cur == Page::Day) cur = Page::Calendar;
        if (cur == Page::Project) cur = Page::Projects;
        if (cur == Page::Connection) cur = Page::Planning;
        if (cur == Page::Person) cur = Page::People;
        return cur == p;
    };
    float y = r.y + 14;
    auto drawItem = [&](Page p, Icon ic, S label, float yy) {
        Rect row{r.x + 8, yy, r.w - 16, 38};
        bool sel = activeFor(p);
        Id id = makeId((int64_t)p, makeId("nav"));
        if (hoverArea(ctx, id, row, 9, night3, sel, night3)) {
            Nav n{p, 0, {}, 0};
            if (p == Page::Calendar) n.date = {};
            go(n);
        }
        if (sel) gfx.fillRound({row.x, row.y + 9, 3, 20}, 1.5f, look.accent);
        Color fg = sel ? snow1 : snow2;
        if (compact) {
            gfx.icon(ic, {row.cx() - 9, row.cy() - 9, 18, 18}, sel ? look.accent : snow2);
            ctx.tooltip(row, tr(label));
        } else {
            gfx.icon(ic, {row.x + 14, row.cy() - 9, 18, 18}, sel ? look.accent : snow2);
            gfx.text(tr(label), {row.x + 44, row.y, row.w - 50, row.h}, sel ? Font::BodyStrong : Font::Body, fg);
        }
    };
    for (auto& it : items) {
        if (it.visible && !*it.visible) continue;
        drawItem(it.page, it.icon, it.label, y);
        y += 42;
    }
    // quick add
    y += 8;
    Rect qa{r.x + 8, y, r.w - 16, 38};
    if (compact) {
        if (iconButton(ctx, makeId("nav-add"), qa, Icon::Plus, look.accent, false, 18)) quickAdd(selectedDay.set() ? selectedDay : today, 0);
        ctx.tooltip(qa, std::wstring(tr(S::TaskNew)) + L" (Ctrl+N)");
    } else if (button(ctx, makeId("nav-add"), qa, tr(S::TaskNew), Btn::Subtle, Icon::Plus)) {
        quickAdd(selectedDay.set() ? selectedDay : today, 0);
    }
    drawItem(Page::Trash, Icon::Trash, S::NavTrash, r.b() - 92);
    drawItem(Page::Settings, Icon::Sliders, S::NavSettings, r.b() - 50);
}

// ---------------------------------------------------------------- keyboard

void App::handleShortcuts() {
    if (dialog || ctx.popupOpen() || searchOpen) return;
    bool ctrl = ctx.in.ctrl, shift = ctx.in.shift, alt = ctx.in.alt;
    if (ctrl && ctx.consumeKey('K')) { searchOpen = true; searchText.clear(); ctx.requestFocus(makeId("search-field")); return; }
    if (ctrl && shift && ctx.consumeKey('N')) { newNote(nav.page == Page::Task ? nav.id : 0, nav.page == Page::Project ? nav.id : 0, nav.page == Page::Day ? nav.date : Date{}); return; }
    if (ctrl && nav.page == Page::Diary && ctx.consumeKey('N')) { newDiaryEntry(today); return; }
    if (ctrl && ctx.consumeKey('N')) {
        Date d = nav.page == Page::Day ? nav.date : (selectedDay.set() ? selectedDay : today);
        quickAdd(d, nav.page == Page::Project ? nav.id : 0);
        return;
    }
    if (ctrl && ctx.consumeKey('L')) { lock(); return; }
    if (ctx.consumeKey(VK_F1)) { showDialog(makeKeysDialog()); return; }
    if (!ctx.focus) {
        if (ctrl && !shift && ctx.consumeKey('Z')) { doUndo(); return; }
        if ((ctrl && ctx.consumeKey('Y')) || (ctrl && shift && ctx.consumeKey('Z'))) { doRedo(); return; }
        if (nav.page != Page::Calendar && nav.page != Page::Day) {
            if (alt && ctx.consumeKey(VK_LEFT)) { goBack(); return; }
            if (alt && ctx.consumeKey(VK_RIGHT)) { goForward(); return; }
        }
        if (ctx.key(VK_ESCAPE) && briefTask) { ctx.consumeKey(VK_ESCAPE); briefTask = 0; return; }
        if (ctx.key(VK_ESCAPE) && nav.page != Page::Calendar && !backStack.empty()) { ctx.consumeKey(VK_ESCAPE); goBack(); return; }
    }
}

// ---------------------------------------------------------------- unlock and first run

void App::drawUnlock(const Rect& body) {
    int wait = vault.throttleSeconds();
    if (wait > 0) ctx.repaint = true;
    float cx = body.cx(), top = body.y + std::max(40.0f, body.h / 2 - 280);
    iconBadge(ctx, {cx - 32, top, 64, 64}, Icon::Lock, look.accent, 0.42f);
    gfx.text(tr(S::AppName), {body.x, top + 76, body.w, 30}, Font::Title, snow1, Align::Center);
    gfx.text(tr(S::EnterPin), {body.x, top + 108, body.w, 22}, Font::Small, snow3, Align::Center);
    if (wait == 0) {
        for (wchar_t ch : ctx.in.chars)
            if (ch >= L'0' && ch <= L'9' && pin.size() < 4) { pin += ch; pinMsg.clear(); }
        if (ctx.consumeKey(VK_BACK) && !pin.empty()) pin.pop_back();
    }
    float shake = 0;
    double since = ctx.time - shakeAt;
    if (since < 0.45) { shake = (float)(std::sin(since * 48) * 9 * (1 - since / 0.45)); ctx.repaint = true; }
    float dotsY = top + 158;
    for (int i = 0; i < 4; ++i) {
        float x = cx - 54 + i * 36 + shake;
        bool filled = i < (int)pin.size();
        float f = ctx.anim(makeId((int64_t)i, makeId("pin-dot")), filled ? 1.0f : 0.0f, 26);
        gfx.ring(x, dotsY, 7, snow3.withAlpha(1 - f), 1.5f);
        if (f > 0.01f) gfx.circle(x, dotsY, 7 * (0.6f + 0.4f * f), look.accent.withAlpha(f));
    }
    std::wstring msg = pinMsg;
    if (wait > 0) msg = std::wstring(tr(S::PinWait)) + L" " + std::to_wstring(wait) + L" " + tr(S::Seconds);
    if (!msg.empty()) gfx.text(msg, {body.x, dotsY + 22, body.w, 22}, Font::Small, red, Align::Center);
    float kw = 72, kh = 56, gap = 12;
    float kx = cx - (kw * 3 + gap * 2) / 2, ky = dotsY + 60;
    const wchar_t* keys[12] = {L"1", L"2", L"3", L"4", L"5", L"6", L"7", L"8", L"9", L"", L"0", L"<"};
    for (int i = 0; i < 12; ++i) {
        if (i == 9) continue;
        Rect k{kx + (i % 3) * (kw + gap), ky + (i / 3) * (kh + gap), kw, kh};
        Id id = makeId((int64_t)i, makeId("pin-key"));
        bool over = ctx.mouseOver(k) && wait == 0;
        if (over) ctx.cursor = Cursor::Hand;
        float h = ctx.anim(makeId(id, 1), over ? 1.0f : 0.0f, 22);
        gfx.fillRound(k, 14, mix(night2, night3, h));
        gfx.strokeRound(k, 14, hairline);
        if (i == 11) gfx.icon(Icon::ChevLeft, {k.cx() - 10, k.cy() - 10, 20, 20}, snow2);
        else gfx.text(keys[i], k, Font::PinDigit, wait ? snow3 : snow1, Align::Center);
        if (ctx.clicked(id, k, over)) {
            if (i == 11) { if (!pin.empty()) pin.pop_back(); }
            else if (pin.size() < 4) { pin += keys[i]; pinMsg.clear(); }
        }
    }
    if (pin.size() == 4 && wait == 0) {
        Status s = vault.openWorkspace(st, pin);
        pin.clear();
        if (s) { pinMsg.clear(); afterOpen(); }
        else { shakeAt = ctx.time; pinMsg = s.code == Ec::Throttled ? L"" : errorText(s.code); }
    }
}

void App::drawFirstRun(const Rect& body) {
    float w = std::min(520.0f, body.w - 48);
    float x = std::round(body.cx() - w / 2), y = body.y + std::max(40.0f, body.h / 2 - 250);
    iconBadge(ctx, {x, y, 56, 56}, Icon::Sparkle, look.accent, 0.46f);
    y += 76;
    gfx.text(tr(S::WelcomeTitle), {x, y, w, 34}, Font::Title, snow1);
    y += 38;
    gfx.textWrapped(tr(S::WelcomeHint), {x, y, w, 44}, Font::Body, snow2);
    y += 52;
    int li = segmented(ctx, makeId("fr-lang"), {x, y, 240, 36}, {L"English", L"Русский"}, prefs.lang);
    if (li != prefs.lang) { prefs.lang = li; setLang(li == 1 ? Lang::Ru : Lang::En); vault.setKv("lang", li == 1 ? "ru" : "en"); }
    y += 56;
    gfx.text(tr(S::YourName), {x, y, w, 22}, Font::BodyStrong, snow1);
    y += 28;
    FieldResult fr = textField(ctx, makeId("fr-name"), {x, y, w, fieldH}, firstName, tr(S::YourNamePh));
    if (ctx.focus == 0 && firstName.empty()) ctx.requestFocus(makeId("fr-name"));
    y += 60;
    bool ok = !trim(firstName).empty();
    auto start = [&](bool demo) {
        Status s = vault.createWorkspace(st, trim(firstName));
        if (!s) { showToast(errorText(s.code), false, true); return; }
        vault.setKv("lang", prefs.lang == 1 ? "ru" : "en");
        vault.setKv("created_at", std::to_string(unixNow()));
        st.setSetting("general.lang", prefs.lang == 1 ? "ru" : "en");
        if (demo) createDemo();
        afterOpen();
    };
    float bw = (w - 20) / 3;
    if (button(ctx, makeId("fr-empty"), {x, y, bw, buttonH + 4}, tr(S::StartEmpty), Btn::Primary, Icon::None, ok) || (fr.submitted && ok)) start(false);
    if (button(ctx, makeId("fr-demo"), {x + bw + 10, y, bw, buttonH + 4}, tr(S::StartDemo), Btn::Secondary, Icon::None, ok)) start(true);
    if (button(ctx, makeId("fr-import"), {x + 2 * (bw + 10), y, bw, buttonH + 4}, tr(S::ImportBackup), Btn::Ghost, Icon::Download)) importData();
}

// ---------------------------------------------------------------- shell helpers

static std::wstring pickFile(HWND hwnd, bool save, const std::wstring& defName, const wchar_t* filterName, const wchar_t* ext,
                             const std::wstring& folder) {
    std::wstring out;
    IFileDialog* dlg = nullptr;
    HRESULT hr = CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  save ? IID_IFileSaveDialog : IID_IFileOpenDialog, reinterpret_cast<void**>(&dlg));
    if (FAILED(hr) || !dlg) return out;
    std::wstring pattern = std::wstring(L"*.") + ext;
    COMDLG_FILTERSPEC spec[] = {{filterName, pattern.c_str()}};
    dlg->SetFileTypes(1, spec);
    dlg->SetDefaultExtension(ext);
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | (save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST));
    if (save) dlg->SetFileName(defName.c_str());
    if (!folder.empty()) {
        IShellItem* fi = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&fi))) && fi) {
            dlg->SetFolder(fi);
            fi->Release();
        }
    }
    if (SUCCEEDED(dlg->Show(hwnd))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item)) && item) {
            PWSTR p = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) { out = p; CoTaskMemFree(p); }
            item->Release();
        }
    }
    dlg->Release();
    return out;
}

std::wstring App::pickSave(const std::wstring& defName, const wchar_t* filterName, const wchar_t* ext) {
    std::wstring folder = fromUtf8(vault.kv(std::string("last_dir_") + toUtf8(ext)));
    if (folder.empty()) folder = vault.exportsDir();
    std::wstring p = pickFile(hwnd, true, defName, filterName, ext, folder);
    ctx.in = {};
    if (!p.empty()) {
        size_t k = p.find_last_of(L"\\/");
        if (k != std::wstring::npos) vault.setKv(std::string("last_dir_") + toUtf8(ext), toUtf8(p.substr(0, k)));
    }
    return p;
}

std::wstring App::pickOpen(const wchar_t* filterName, const wchar_t* ext) {
    std::wstring p = pickFile(hwnd, false, L"", filterName, ext, {});
    ctx.in = {};
    return p;
}

void App::exportAll() { showDialog(makeExportDialog(*this)); }

void App::importData() {
    std::wstring path = pickOpen(L"Zenithar backup (*.znbackup)", L"znbackup");
    if (path.empty()) return;
    auto m = backupMode(path);
    if (!m) { showToast(errorText(m.status.code), false, true); return; }
    showDialog(makeImportDialog(*this, path, m.value));
}

std::wstring App::shortcutPath(bool desktop) const {
    // Desktop, or the user's Start menu Programs folder (no admin rights needed)
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(desktop ? FOLDERID_Desktop : FOLDERID_Programs, 0, nullptr, &folder))) return {};
    std::wstring lnk = std::wstring(folder) + L"\\Zenithar.lnk";
    CoTaskMemFree(folder);
    return lnk;
}

int App::shortcutState(bool desktop) const {
    std::wstring lnk = shortcutPath(desktop);
    if (lnk.empty() || !fileExists(lnk)) return 0;
    int state = 1;
    IShellLinkW* sl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&sl)))) return state;
    IPersistFile* pf = nullptr;
    if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pf)))) {
        if (SUCCEEDED(pf->Load(lnk.c_str(), STGM_READ))) {
            wchar_t target[MAX_PATH] = {};
            if (SUCCEEDED(sl->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH)) && lstrcmpiW(target, exePath().c_str()) != 0) state = 2;
        }
        pf->Release();
    }
    sl->Release();
    return state;
}

void App::createShortcut(bool desktop) {
    std::wstring lnk = shortcutPath(desktop);
    if (lnk.empty()) { showToast(errorText(Ec::Io), false, true); return; }
    IShellLinkW* sl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&sl)))) {
        showToast(errorText(Ec::Io), false, true);
        return;
    }
    std::wstring exe = exePath();
    sl->SetPath(exe.c_str());
    sl->SetWorkingDirectory(exeDirectory().c_str());
    sl->SetIconLocation(exe.c_str(), 0);
    sl->SetDescription(L"Zenithar");
    IPersistFile* pf = nullptr;
    bool ok = false;
    if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pf)))) {
        ok = SUCCEEDED(pf->Save(lnk.c_str(), TRUE));
        pf->Release();
    }
    sl->Release();
    // the Start menu picks the new entry up right away; nudge Explorer for the desktop icon
    if (ok) SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, lnk.c_str(), nullptr);
    if (!ok) showToast(errorText(Ec::Io), false, true);
    else showToast(desktop ? tr(S::ShortcutCreated) : tr(S::ShortcutStartCreated));
}

// ADR-0015: only local folders, never URLs.
void App::openFolder(const std::wstring& dir) { ShellExecuteW(hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void App::showInFolder(const std::wstring& file) {
    std::wstring args = L"/select,\"" + file + L"\"";
    ShellExecuteW(hwnd, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}

// ---------------------------------------------------------------- lookups

Color App::projectColor(i64 id) const {
    const Project* p = st.project(id);
    return p ? palette(p->color) : snow3;
}
Color App::statusColor(i64 id) const {
    const TaskStatus* s = st.status(id);
    return s ? palette(s->color) : snow3;
}
Color App::personColor(i64 id) const {
    const Person* p = st.person(id);
    return p ? palette(p->color) : snow3;
}
std::wstring App::personInitials(i64 id) const {
    const Person* p = st.person(id);
    return p ? p->initials : L"?";
}
Color App::importanceColor(int level) const {
    // colour of the most important tag of that level, falling back to the defaults (ADR-0003)
    for (auto& t : st.tags) if (t.importance == level && !t.archived) return palette(t.color);
    return level >= 4 ? red : level == 3 ? orange : snow3;
}
std::wstring App::importanceName(int level) const {
    static const S n[] = {S::Imp0, S::Imp1, S::Imp2, S::Imp3, S::Imp4};
    return tr(n[std::clamp(level, 0, 4)]);
}
std::wstring App::effortName(int e) const {
    static const S n[] = {S::Eff0, S::Eff1, S::Eff2, S::Eff3, S::Eff4};
    std::string custom = const_cast<Store&>(st).setting("effort.name." + std::to_string(e));
    if (!custom.empty()) return fromUtf8(custom);
    return tr(n[std::clamp(e, 0, 4)]);
}
std::wstring App::roleName(Role r) const {
    switch (r) {
        case Role::Responsible: return tr(S::RoleResponsible);
        case Role::Executor: return tr(S::RoleExecutor);
        case Role::Approver: return tr(S::RoleApprover);
        case Role::Observer: return tr(S::RoleObserver);
    }
    return {};
}
std::wstring App::timeText(const std::wstring& hhmm) const {
    if (hhmm.size() != 5 || prefs.time24) return hhmm;
    int h = (hhmm[0] - L'0') * 10 + (hhmm[1] - L'0');
    std::wstring ampm = h >= 12 ? L" PM" : L" AM";
    h = h % 12;
    if (h == 0) h = 12;
    return std::to_wstring(h) + hhmm.substr(2) + ampm;
}
std::wstring App::dueText(const Task& t) const {
    if (!t.due.set()) return tr(S::NoDate);
    std::wstring s = t.start.set() ? dateShort(t.start) + L" → " + dateShort(t.due) : dateRelative(t.due, today);
    if (!t.dueTime.empty()) s += L", " + timeText(t.dueTime);
    return s;
}
bool App::isPersonalTask(const Task& t) const {
    const Project* p = st.project(t.projectId);
    return p ? p->personal : prefs.noProjectPersonal != 0;
}

std::vector<DropItem> App::projectItems(bool withNone) const {
    std::vector<DropItem> v;
    if (withNone) v.push_back({tr(S::NoProject), Icon::None, snow3});
    for (auto& p : st.projects)
        if (!p.deleted && p.status != ProjectStatus::Archived) v.push_back({p.name, Icon::None, palette(p.color), p.key});
    return v;
}
std::vector<DropItem> App::statusItems() const {
    std::vector<DropItem> v;
    for (auto& s : st.statuses) if (!s.archived) v.push_back({s.name, Icon::None, palette(s.color)});
    return v;
}
std::vector<DropItem> App::personItems(bool withNone) const {
    std::vector<DropItem> v;
    if (withNone) v.push_back({tr(S::NoResponsible), Icon::None, snow3});
    for (auto& p : st.people)
        if (!p.archived) { DropItem d{p.name, Icon::None, palette(p.color), p.title}; d.initials = p.initials; v.push_back(d); }
    return v;
}

// ---------------------------------------------------------------- shared actions

void App::quickAdd(Date d, i64 projectId) { showDialog(makeQuickAddDialog(*this, d, projectId, 0, L"")); }
void App::newTask(Date d, i64 projectId, i64 planItemId, const std::wstring& title) {
    showDialog(makeQuickAddDialog(*this, d, projectId, planItemId, title));
}

void App::newNote(i64 taskId, i64 projectId, Date d) {
    Note n;
    n.taskId = taskId;
    n.projectId = projectId;
    n.date = d;
    n.color = prefs.noteDefaultColor;
    if (!taskId && !projectId && !d.set() && nav.page == Page::Notes) {
        // the notes filter decides the binding of a new note (ADR-0009)
    }
    showDialog(makeNoteDialog(*this, n, true));
}

void App::editNote(i64 id) {
    Note n;
    if (st.getNote(id, n)) showDialog(makeNoteDialog(*this, n, false));
}

void App::setTaskStatus(i64 taskId, i64 statusId) {
    Task t;
    if (!st.getTask(taskId, t) || t.statusId == statusId) return;
    const TaskStatus* ns = st.status(statusId);
    if (!ns) return;
    if (ns->cat == StatusCat::Done && t.cat != StatusCat::Done) {
        // ADR-0008: the journal records who actually did it (responsible by default)
        showDialog(makeDoneByDialog(*this, taskId, statusId));
        return;
    }
    st.setStatus(taskId, statusId);
}

enum MenuCmd { CmdStatus = 100, CmdTagToggle = 200, CmdResp = 300, CmdRespNone = 399, CmdToday = 401, CmdTomorrow, CmdNextMonday,
               CmdInWeek, CmdPickDate, CmdNoDate, CmdDuplicate = 500, CmdOpen, CmdNote, CmdMilestone, CmdDelete, CmdRepeat };

void App::taskMenu(i64 taskId, float x, float y) {
    Task t;
    if (taskId <= 0 || !st.getTask(taskId, t)) return;
    menuTaskId = taskId;
    std::vector<MenuItem> items;
    MenuItem open{tr(S::Open), CmdOpen, Icon::ArrowRight};
    open.hint = L"Enter";
    items.push_back(open);
    MenuItem stat{tr(S::SetStatus), 0, Icon::Target};
    int i = 0;
    for (auto& s : st.statuses) {
        if (!s.archived) {
            MenuItem m{s.name, CmdStatus + i, Icon::None, palette(s.color)};
            m.checked = s.id == t.statusId;
            stat.sub.push_back(m);
        }
        ++i;
    }
    items.push_back(stat);
    MenuItem tg{tr(S::Tags), 0, Icon::Tag};
    i = 0;
    for (auto& g : st.tags) {
        if (!g.archived) {
            MenuItem m{g.name, CmdTagToggle + i, g.importance >= 3 ? Icon::Flag : Icon::None, palette(g.color)};
            m.checked = std::find(t.tags.begin(), t.tags.end(), g.id) != t.tags.end();
            tg.sub.push_back(m);
        }
        ++i;
    }
    items.push_back(tg);
    MenuItem resp{tr(S::RoleResponsible), 0, Icon::User};
    resp.sub.push_back({tr(S::NoResponsible), CmdRespNone});
    i = 0;
    for (auto& p : st.people) {
        if (!p.archived) {
            MenuItem m{p.name, CmdResp + i, Icon::None, palette(p.color)};
            m.checked = p.id == t.responsibleId;
            resp.sub.push_back(m);
        }
        if (++i >= 98) break;
    }
    items.push_back(resp);
    MenuItem re{tr(S::Reschedule), 0, Icon::Calendar};
    re.sub = {{tr(S::Today), CmdToday}, {tr(S::Tomorrow), CmdTomorrow}, {tr(S::NextMonday), CmdNextMonday},
              {tr(S::InAWeek), CmdInWeek}, {tr(S::PickDate), CmdPickDate}, MenuItem::sep(), {tr(S::ClearDate), CmdNoDate}};
    items.push_back(re);
    items.push_back(MenuItem::sep());
    items.push_back({tr(S::AddNote), CmdNote, Icon::Note});
    items.push_back({tr(S::Repeat), CmdRepeat, Icon::Repeat});
    items.push_back({t.milestone ? tr(S::UnmakeMilestone) : tr(S::MakeMilestone), CmdMilestone, Icon::Diamond});
    items.push_back({tr(S::Duplicate), CmdDuplicate, Icon::Copy});
    items.push_back(MenuItem::sep());
    MenuItem del{tr(S::ToTrash), CmdDelete, Icon::Trash, red};
    items.push_back(del);
    ctx.openMenu(makeId("task-menu"), x, y, std::move(items));
}

void App::handleTaskMenu() {
    Date picked;
    if (ctx.takeDateResult(makeId("task-menu-date"), picked) && menuTaskId) {
        Task t;
        if (st.getTask(menuTaskId, t)) {
            int len = t.start.set() ? t.due.days() - t.start.days() : 0;
            st.reschedule(menuTaskId, len ? picked.addDays(-len) : Date{}, picked);
        }
        return;
    }
    int cmd = 0;
    if (!ctx.takeMenuResult(makeId("task-menu"), cmd) || !menuTaskId) return;
    i64 id = menuTaskId;
    Task t;
    if (!st.getTask(id, t)) return;
    auto moveTo = [&](Date d) {
        int len = t.start.set() && t.due.set() ? t.due.days() - t.start.days() : 0;
        st.reschedule(id, len ? d.addDays(-len) : Date{}, d);
    };
    if (cmd >= CmdStatus && cmd < CmdStatus + 100) {
        int idx = cmd - CmdStatus;
        if (idx < (int)st.statuses.size()) setTaskStatus(id, st.statuses[idx].id);
    } else if (cmd >= CmdTagToggle && cmd < CmdTagToggle + 100) {
        int idx = cmd - CmdTagToggle;
        if (idx < (int)st.tags.size()) {
            std::vector<i64> tags = t.tags;
            i64 tid = st.tags[idx].id;
            auto it = std::find(tags.begin(), tags.end(), tid);
            if (it != tags.end()) tags.erase(it);
            else tags.push_back(tid);
            st.setTaskTags(id, tags);
        }
    } else if ((cmd >= CmdResp && cmd < CmdResp + 99) || cmd == CmdRespNone) {
        auto people = st.taskPeople(id);
        people.erase(std::remove_if(people.begin(), people.end(), [](const TaskPerson& p) { return p.role == Role::Responsible; }), people.end());
        if (cmd != CmdRespNone) {
            int idx = cmd - CmdResp;
            if (idx < (int)st.people.size()) people.insert(people.begin(), {st.people[idx].id, Role::Responsible, L""});
        }
        st.setPeople(id, people);
    } else {
        switch (cmd) {
            case CmdToday: moveTo(today); break;
            case CmdTomorrow: moveTo(today.addDays(1)); break;
            case CmdNextMonday: moveTo(today.addDays(7 - today.weekday())); break;
            case CmdInWeek: moveTo((t.due.set() ? t.due : today).addDays(7)); break;
            case CmdPickDate: ctx.openCalendar(makeId("task-menu-date"), {ctx.in.mx, ctx.in.my, 1, 1}, t.due.set() ? t.due : today, prefs.fdow); break;
            case CmdNoDate: st.reschedule(id, {}, {}); break;
            case CmdDuplicate: {
                i64 nid = st.duplicateTask(id, t.start, t.due);
                if (nid) showToast(tr(S::Duplicate), true);
                break;
            }
            case CmdOpen: openTask(id); break;
            case CmdNote: newNote(id, t.projectId, {}); break;
            case CmdRepeat: showDialog(makeRepeatDialog(*this, id)); break;
            case CmdMilestone: {
                Task n = t;
                n.milestone = !t.milestone;
                st.saveTask(t, n);
                break;
            }
            case CmdDelete:
                st.deleteTask(id);
                showToast(tr(S::MovedToTrash), true);
                if (nav.page == Page::Task && nav.id == id) goBack();
                break;
            default: break;
        }
    }
    briefTask = 0;
}

}  // namespace zn
