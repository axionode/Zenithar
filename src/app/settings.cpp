// Settings: 13 sections, everything that can be customised (ADR-0013). Every change applies at once.
#include <algorithm>
#include <cmath>

#include "app/app.h"

namespace zn {

using namespace ui;
using namespace ui::theme;

namespace {

struct Ctl {
    App& a;
    float x, w, y;
    bool dirty = false;
};

// label on the left, control on the right; returns the control rect
Rect row(Ctl& s, const std::wstring& label, float h = 36, const std::wstring& hint = L"") {
    float lw = std::min(300.0f, s.w * 0.42f);
    s.a.gfx.text(label, {s.x, s.y, lw - 12, hint.empty() ? h : 22}, Font::Body, snow1);
    if (!hint.empty()) s.a.gfx.textWrapped(hint, {s.x, s.y + 22, lw - 12, 34}, Font::Caption, snow3);
    Rect r{s.x + lw, s.y, s.w - lw, h};
    s.y += std::max(h, hint.empty() ? 0.0f : 52.0f) + 12;
    return r;
}

void header(Ctl& s, const std::wstring& t) {
    if (s.y > 30) s.y += 10;
    sectionLabel(s.a.ctx, {s.x, s.y, s.w, 20}, t);
    s.y += 30;
}

bool toggleRow(Ctl& s, const char* id, const std::wstring& label, int& v, const std::wstring& hint = L"") {
    Rect r = row(s, label, 30, hint);
    bool b = v != 0;
    if (toggle(s.a.ctx, makeId(id), {r.x, r.y + 3, 44, 24}, b)) { v = b; s.dirty = true; return true; }
    return false;
}

bool segRow(Ctl& s, const char* id, const std::wstring& label, int& v, const std::vector<std::wstring>& items, float maxW = 420) {
    Rect r = row(s, label, 34);
    float w = std::min(maxW, r.w);
    int nv = segmented(s.a.ctx, makeId(id), {r.x, r.y, w, 34}, items, v, look.accent);
    if (nv != v) { v = nv; s.dirty = true; return true; }
    return false;
}

// segmented control over specific values
bool valuesRow(Ctl& s, const char* id, const std::wstring& label, int& v, const std::vector<int>& values, const std::vector<std::wstring>& names, float maxW = 420) {
    int idx = 0;
    for (size_t i = 0; i < values.size(); ++i) if (values[i] == v) idx = (int)i;
    int old = idx;
    if (segRow(s, id, label, idx, names, maxW) && idx != old) { v = values[idx]; return true; }
    return false;
}

std::vector<DropItem> widgetItems() {
    return {{tr(S::HiddenW), Icon::EyeOff}, {tr(S::PanelMonthAhead), Icon::List}, {tr(S::PanelFocus), Icon::Target},
            {tr(S::PanelDayNotes), Icon::Note}, {tr(S::PanelNoDate), Icon::Inbox}};
}

// ---------------------------------------------------------------- sections

void secGeneral(Ctl& s) {
    App& a = s.a;
    auto& c = a.ctx;
    int lang = a.prefs.lang;
    if (segRow(s, "set-lang", tr(S::Language), lang, {L"English", L"Русский"}, 260)) {
        a.prefs.lang = lang;
        a.vault.setKv("lang", lang == 1 ? "ru" : "en");
        a.applyLook();
    }
    {
        Rect r = row(s, tr(S::MyName));
        static std::wstring name;
        static bool editing = false;
        const Person* me = a.st.person(a.st.meId());
        if (!editing && me) name = me->name;
        FieldResult fr = textField(c, makeId("set-name"), {r.x, r.y, std::min(r.w, 320.0f), 36}, name, tr(S::YourNamePh));
        if (fr.focused) editing = true;
        if ((fr.blurred || fr.submitted) && me) {
            editing = false;
            std::wstring n = trim(name);
            if (!n.empty() && n != me->name) {
                Person after = *me;
                after.name = n;
                after.initials = initialsOf(n);
                a.st.savePerson(*me, after);
            }
        }
    }
    toggleRow(s, "set-24", tr(S::Time24), a.prefs.time24);
    int fd = a.prefs.fdow == 6 ? 1 : 0;
    if (segRow(s, "set-fdow", tr(S::FirstDayOfWeek), fd, {tr(S::Monday), tr(S::Sunday)}, 300)) a.prefs.fdow = fd ? 6 : 0;
    toggleRow(s, "set-nopp", tr(S::NoProjectPersonal), a.prefs.noProjectPersonal);
    segRow(s, "set-open", tr(S::OpenAtStart), a.prefs.openAt, {tr(S::OpenToday), tr(S::OpenLast), tr(S::OpenDayPage)}, 480);
}

void secHome(Ctl& s) {
    App& a = s.a;
    auto& c = a.ctx;
    {
        Rect r = row(s, tr(S::LeftPanel));
        int v = a.prefs.leftWidget;
        if (dropdown(c, makeId("set-lw"), {r.x, r.y, std::min(r.w, 260.0f), 36}, widgetItems(), v)) { a.prefs.leftWidget = v; s.dirty = true; }
    }
    {
        Rect r = row(s, tr(S::RightPanel));
        int v = a.prefs.rightWidget;
        if (dropdown(c, makeId("set-rw"), {r.x, r.y, std::min(r.w, 260.0f), 36}, widgetItems(), v)) { a.prefs.rightWidget = v; s.dirty = true; }
    }
    valuesRow(s, "set-hor", tr(S::HorizonDays), a.prefs.horizon, {14, 30, 60, 90}, {L"14", L"30", L"60", L"90"}, 280);
    {
        int v = a.prefs.monthGroup;
        if (segRow(s, "set-mg", tr(S::Grouping), v, {tr(S::ByWeek), tr(S::ByProject), tr(S::ByPerson), tr(S::ByDay)}, 520)) a.prefs.monthGroup = v;
    }
    valuesRow(s, "set-fs", tr(S::FocusSize), a.prefs.focusSize, {5, 10, 15, 20}, {L"5", L"10", L"15", L"20"}, 280);
    valuesRow(s, "set-fh", tr(S::PanelFocus) + std::wstring(L": ") + tr(S::HorizonDays), a.prefs.focusHorizon, {7, 14, 30}, {L"7", L"14", L"30"}, 220);
    segRow(s, "set-fo", tr(S::FocusOrder), a.prefs.focusOrder,
           {std::wstring(tr(S::FocusImportance)), std::wstring(tr(S::FocusDue)), std::wstring(tr(S::FocusEffort))}, 420);
    toggleRow(s, "set-of", tr(S::OverdueFirst), a.prefs.overdueFirst);
    toggleRow(s, "set-kf", tr(S::KeepFilter), a.prefs.keepFilter);
    Rect r = row(s, L"");
    if (button(c, makeId("set-rwid"), {r.x, r.y, buttonWidth(c, tr(S::ResetWidths)), 34}, tr(S::ResetWidths), Btn::Secondary)) {
        a.prefs.leftW = 300;
        a.prefs.rightW = 292;
        a.prefs.leftCollapsed = a.prefs.rightCollapsed = 0;
        s.dirty = true;
    }
}

void secCalendar(Ctl& s) {
    App& a = s.a;
    auto& c = a.ctx;
    segRow(s, "set-cv", tr(S::DefaultView), a.prefs.calView, {tr(S::ViewMonth), tr(S::ViewWeek), tr(S::ViewDay)}, 360);
    toggleRow(s, "set-6w", tr(S::SixWeeks), a.prefs.sixWeeks);
    toggleRow(s, "set-wn", tr(S::WeekNumbers), a.prefs.weekNumbers);
    toggleRow(s, "set-sw", tr(S::ShadeWeekends), a.prefs.shadeWeekends);
    segRow(s, "set-comp", tr(S::CompletedTasks), a.prefs.completed, {tr(S::CompShow), tr(S::CompDim), tr(S::CompHide)}, 360);
    valuesRow(s, "set-mc", tr(S::MaxChips), a.prefs.maxChips, {0, 2, 3, 4, 5, 6}, {tr(S::AutoLabel), L"2", L"3", L"4", L"5", L"6"}, 360);
    toggleRow(s, "set-spd", tr(S::ShadeProjectDates), a.prefs.shadeProject);
    header(s, tr(S::Holidays));
    {
        // country toggles (ADR-0007): USA and Europe
        auto list = a.holidayList();
        float x = s.x, y = s.y;
        for (auto& code : holidayCountries()) {
            bool on = std::find(list.begin(), list.end(), code) != list.end();
            std::wstring w = fromUtf8(code);
            float cw = chipWidth(c, w) + 6;
            if (x + cw > s.x + s.w) { x = s.x; y += 34; }
            if (chip(c, makeId(w, makeId("set-hol")), {x, y, cw, 28}, w, on ? look.accent : snow3, Icon::None, false, on) == 1) {
                if (on) list.erase(std::remove(list.begin(), list.end(), code), list.end());
                else list.push_back(code);
                std::string joined;
                for (auto& l : list) joined += (joined.empty() ? "" : ",") + l;
                a.prefs.holidays = joined;
                a.cal.rev = -1;
                s.dirty = true;
            }
            x += cw + 6;
        }
        s.y = y + 44;
    }
    toggleRow(s, "set-hdo", tr(S::HolidaysDayOff), a.prefs.holidaysOff);
    header(s, tr(S::ChipContents));
    toggleRow(s, "set-cc", tr(S::ChipProjectColor), a.prefs.chipColor);
    toggleRow(s, "set-cs", tr(S::ChipStatus), a.prefs.chipStatus);
    toggleRow(s, "set-ct", tr(S::ChipTime), a.prefs.chipTime);
    toggleRow(s, "set-ca", tr(S::ChipAvatar), a.prefs.chipAvatar);
    toggleRow(s, "set-ci", tr(S::ChipImportance), a.prefs.chipImportance);
    toggleRow(s, "set-cg", tr(S::ChipTags), a.prefs.chipTags);
}

void secCards(Ctl& s) {
    App& a = s.a;
    header(s, tr(S::CardFields));
    toggleRow(s, "set-k1", tr(S::Project), a.prefs.cardProject);
    toggleRow(s, "set-k2", tr(S::SetStatus), a.prefs.cardStatus);
    toggleRow(s, "set-k3", tr(S::ImportanceLevel), a.prefs.cardImportance);
    toggleRow(s, "set-k4", tr(S::SetEffort), a.prefs.cardEffort);
    toggleRow(s, "set-k5", tr(S::DueDate), a.prefs.cardDates);
    toggleRow(s, "set-k6", tr(S::Participants), a.prefs.cardPeople);
    toggleRow(s, "set-k7", tr(S::Tags), a.prefs.cardTags);
    toggleRow(s, "set-k8", tr(S::Checklist), a.prefs.cardChecklist);
    toggleRow(s, "set-k9", tr(S::Description), a.prefs.cardDesc);
    toggleRow(s, "set-k10", tr(S::Notes), a.prefs.cardNotes);
    header(s, tr(S::TaskBlocks));
    toggleRow(s, "set-b1", tr(S::Description), a.prefs.blkDescription);
    toggleRow(s, "set-b2", tr(S::Checklist), a.prefs.blkChecklist);
    toggleRow(s, "set-b3", tr(S::Notes), a.prefs.blkNotes);
    toggleRow(s, "set-b4", tr(S::Participants), a.prefs.blkPeople);
    toggleRow(s, "set-b5", tr(S::Approval), a.prefs.blkApproval);
    toggleRow(s, "set-b6", tr(S::PlanLink), a.prefs.blkPlan);
    toggleRow(s, "set-b7", tr(S::History), a.prefs.blkHistory);
}

void colorPick(App& a, Id id, const Rect& r, int& color, std::function<void(int)> onPick) {
    auto& c = a.ctx;
    if (swatch(c, id, r, palette(color), false)) {
        std::vector<DropItem> items;
        for (int k = 0; k < 16; ++k) items.push_back({L"", Icon::None, palette(k)});
        c.openList(id, r, items, color, 120);
    }
    int pick = -1;
    if (c.takeListResult(id, pick)) onPick(pick);
}

void secStatuses(Ctl& s) {
    App& a = s.a;
    auto& c = a.ctx;
    auto& g = a.gfx;
    static std::wstring buf;
    static i64 bufFor = 0;
    std::vector<std::wstring> cats;
    for (int k = 0; k < 6; ++k) cats.push_back(catName((StatusCat)k));
    std::vector<DropItem> catItems;
    for (auto& cn : cats) catItems.push_back({cn});
    for (size_t i = 0; i < a.st.statuses.size(); ++i) {
        TaskStatus st = a.st.statuses[i];
        Id id = makeId(st.id, makeId("set-st"));
        float y = s.y;
        statusGlyph(c, s.x + 10, y + 18, 7, (int)st.cat, palette(st.color));
        colorPick(a, makeId(id, 1), {s.x + 26, y + 6, 24, 24}, st.color, [&a, st](int col) { TaskStatus n = st; n.color = col; a.st.saveStatus(n); });
        std::wstring local = st.name;
        std::wstring& text = bufFor == st.id ? buf : local;
        FieldResult fr = textField(c, makeId(id, 2), {s.x + 60, y, 220, 36}, text, L"");
        if (fr.focused && bufFor != st.id) { bufFor = st.id; buf = st.name; }
        if ((fr.blurred || fr.submitted) && bufFor == st.id) {
            if (!trim(buf).empty() && trim(buf) != st.name) { TaskStatus n = st; n.name = trim(buf); a.st.saveStatus(n); }
            bufFor = 0;
        }
        int cat = (int)st.cat;
        if (dropdown(c, makeId(id, 3), {s.x + 290, y, 170, 36}, catItems, cat)) { TaskStatus n = st; n.cat = (StatusCat)cat; a.st.saveStatus(n); }
        bool def = st.isDefault;
        float dw = g.measure(tr(S::DefaultForNew), Font::Body) + 30;
        if (s.w > 700 && checkbox(c, makeId(id, 4), {s.x + 474, y, dw, 36}, def, tr(S::DefaultForNew), look.accent) && def) {
            for (auto& o : a.st.statuses) if (o.isDefault && o.id != st.id) { TaskStatus n = o; n.isDefault = false; a.st.saveStatus(n); }
            TaskStatus n = st;
            n.isDefault = true;
            a.st.saveStatus(n);
        }
        float rx = s.x + s.w;
        if (iconButton(c, makeId(id, 5), {rx - 32, y + 3, 30, 30}, Icon::Trash, snow3, false, 14)) {
            if (!a.st.deleteStatus(st.id)) a.showToast(tr(S::StatusInUse), false, true);
        }
        if (i > 0 && iconButton(c, makeId(id, 6), {rx - 64, y + 3, 30, 30}, Icon::ArrowUp, snow3, false, 14))
            a.st.moveStatus(st.id, a.st.statuses[i - 1].sort - 0.5);
        s.y += 44;
    }
    if (button(c, makeId("set-st-add"), {s.x, s.y, buttonWidth(c, tr(S::AddStatus), Icon::Plus), 34}, tr(S::AddStatus), Btn::Secondary, Icon::Plus)) {
        TaskStatus n;
        n.name = tr(S::Untitled);
        n.cat = StatusCat::Active;
        n.color = (int)(a.st.statuses.size() * 3 % 16);
        a.st.createStatus(n);
    }
    s.y += 54;
    {
        Rect r = row(s, tr(S::AfterApproval), 36);
        std::vector<DropItem> items{{tr(S::None)}};
        std::vector<i64> ids{0};
        int sel = 0;
        i64 cur = std::atoll(a.st.setting("status.after_approval", "0").c_str());
        for (auto& st : a.st.statuses) {
            items.push_back({st.name, Icon::None, palette(st.color)});
            if (st.id == cur) sel = (int)ids.size();
            ids.push_back(st.id);
        }
        if (dropdown(c, makeId("set-aa"), {r.x, r.y, std::min(r.w, 260.0f), 36}, items, sel)) a.st.setSetting("status.after_approval", std::to_string(ids[sel]));
    }
}

void secEffort(Ctl& s) {
    App& a = s.a;
    auto& c = a.ctx;
    static std::wstring bufs[5];
    static bool editing[5] = {};
    for (int e = 1; e <= 4; ++e) {
        Rect r = row(s, std::to_wstring(e));
        effortBars(c, r.x, r.cy(), e, snow2);
        if (!editing[e]) bufs[e] = a.effortName(e);
        FieldResult fr = textField(c, makeId((int64_t)e, makeId("set-eff")), {r.x + 30, r.y, std::min(r.w - 30, 260.0f), 36}, bufs[e], L"");
        if (fr.focused) editing[e] = true;
        if (fr.blurred || fr.submitted) {
            editing[e] = false;
            a.st.setSetting("effort.name." + std::to_string(e), toUtf8(trim(bufs[e])));
        }
    }
}

void secTags(Ctl& s) {
    App& a = s.a;
    auto& c = a.ctx;
    static std::wstring buf, newTag;
    static i64 bufFor = 0;
    std::vector<DropItem> levels{{a.importanceName(0)}, {a.importanceName(1)}, {a.importanceName(3)}, {a.importanceName(4)}};
    static const int levelVal[] = {0, 1, 3, 4};
    for (size_t i = 0; i < a.st.tags.size(); ++i) {
        Tag t = a.st.tags[i];
        Id id = makeId(t.id, makeId("set-tag"));
        float y = s.y;
        colorPick(a, makeId(id, 1), {s.x, y + 6, 24, 24}, t.color, [&a, t](int col) { Tag n = t; n.color = col; a.st.saveTag(n); });
        std::wstring local = t.name;
        std::wstring& text = bufFor == t.id ? buf : local;
        FieldResult fr = textField(c, makeId(id, 2), {s.x + 34, y, 220, 36}, text, L"");
        if (fr.focused && bufFor != t.id) { bufFor = t.id; buf = t.name; }
        if ((fr.blurred || fr.submitted) && bufFor == t.id) {
            if (!trim(buf).empty() && trim(buf) != t.name) { Tag n = t; n.name = trim(buf); a.st.saveTag(n); }
            bufFor = 0;
        }
        int sel = 0;
        for (int k = 0; k < 4; ++k) if (levelVal[k] == t.importance) sel = k;
        if (dropdown(c, makeId(id, 3), {s.x + 264, y, 170, 36}, levels, sel)) { Tag n = t; n.importance = levelVal[sel]; a.st.saveTag(n); a.cal.rev = -1; }
        if (t.importance >= 3) importanceFlag(c, s.x + 450, y + 18, 11, palette(t.color));
        float rx = s.x + s.w;
        if (iconButton(c, makeId(id, 4), {rx - 32, y + 3, 30, 30}, Icon::Trash, snow3, false, 14)) {
            i64 tid = t.id;
            a.showDialog(makeConfirmDialog(tr(S::ConfirmDelete), t.name, tr(S::Delete), [tid](App& app) { app.st.deleteTag(tid); }));
        }
        // merge into another tag
        Id mid = makeId(id, 5);
        Rect mr{rx - 64, y + 3, 30, 30};
        if (a.st.tags.size() > 1 && iconButton(c, mid, mr, Icon::Columns, snow3, false, 14)) {
            std::vector<DropItem> others;
            for (auto& o : a.st.tags) others.push_back({o.id == t.id ? L"—" : o.name, Icon::None, palette(o.color)});
            c.openList(mid, mr, others, -1, 220);
        }
        c.tooltip(mr, tr(S::MergeInto));
        int pick = -1;
        if (c.takeListResult(mid, pick) && pick >= 0 && pick < (int)a.st.tags.size() && a.st.tags[pick].id != t.id) {
            a.st.mergeTag(t.id, a.st.tags[pick].id);
            a.showToast(tr(S::TagMerged));
        }
        s.y += 44;
    }
    FieldOpts fo;
    fo.icon = Icon::Plus;
    FieldResult fr = textField(c, makeId("set-tag-new"), {s.x, s.y, 300, 36}, newTag, tr(S::AddTag), fo);
    if (fr.submitted && !trim(newTag).empty()) {
        a.st.findOrCreateTag(trim(newTag));
        newTag.clear();
    }
    s.y += 50;
}

void secNotes(Ctl& s) {
    App& a = s.a;
    auto& c = a.ctx;
    segRow(s, "set-nc", tr(S::CellSize), a.prefs.noteCell, {tr(S::SizeSmall), tr(S::SizeMedium), tr(S::SizeLarge)}, 380);
    valuesRow(s, "set-nr", tr(S::Size), a.prefs.noteRow, {90, 110, 140, 170}, {L"90", L"110", L"140", L"170"}, 300);
    {
        Rect r = row(s, tr(S::Color));
        float x = r.x;
        if (swatch(c, makeId("set-ndc-none"), {x, r.y + 6, 24, 24}, night3, a.prefs.noteDefaultColor < 0)) { a.prefs.noteDefaultColor = -1; s.dirty = true; }
        x += 30;
        for (int k = 0; k < 16 && x + 26 < r.r(); ++k) {
            if (swatch(c, makeId((int64_t)k, makeId("set-ndc")), {x, r.y + 6, 24, 24}, palette(k), a.prefs.noteDefaultColor == k)) {
                a.prefs.noteDefaultColor = k;
                s.dirty = true;
            }
            x += 30;
        }
    }
    toggleRow(s, "set-nf", tr(S::FooterShow), a.prefs.noteFooter);
    toggleRow(s, "set-nd", tr(S::FooterDates), a.prefs.noteDates);
}

void secMenu(Ctl& s) {
    App& a = s.a;
    header(s, tr(S::MenuItems));
    toggleRow(s, "set-m1", tr(S::NavTasks), a.prefs.menuTasks);
    toggleRow(s, "set-m2", tr(S::NavNotes), a.prefs.menuNotes);
    toggleRow(s, "set-m3", tr(S::NavProjects), a.prefs.menuProjects);
    toggleRow(s, "set-m4", tr(S::NavPlanning), a.prefs.menuPlanning);
    toggleRow(s, "set-m5", tr(S::NavPeople), a.prefs.menuPeople);
    toggleRow(s, "set-m6", tr(S::NavJournal), a.prefs.menuJournal);
    toggleRow(s, "set-m7", tr(S::NavDiary), a.prefs.menuDiary);
    s.y += 10;
    toggleRow(s, "set-mc2", tr(S::CompactMenu), a.prefs.compactMenu);
}

void secLook(Ctl& s) {
    App& a = s.a;
    auto& c = a.ctx;
    if (segRow(s, "set-den", tr(S::Density), a.prefs.density, {tr(S::DensCompact), tr(S::DensNormal), tr(S::DensRoomy)}, 380)) a.applyLook();
    if (valuesRow(s, "set-sc", tr(S::UiScale), a.prefs.uiScale, {90, 100, 110, 125}, {L"90%", L"100%", L"110%", L"125%"}, 340)) a.applyLook();
    {
        Rect r = row(s, tr(S::Accent), 30);
        float x = r.x;
        for (int k = 0; k < 16 && x + 26 < r.r(); ++k) {
            if (swatch(c, makeId((int64_t)k, makeId("set-acc")), {x, r.y + 3, 24, 24}, palette(k), a.prefs.accent == k)) {
                a.prefs.accent = k;
                a.applyLook();
                s.dirty = true;
            }
            x += 30;
        }
    }
    int an = a.prefs.animations ? 0 : 1;
    if (segRow(s, "set-anim", tr(S::Animations), an, {tr(S::AnimOn), tr(S::AnimOff)}, 260)) { a.prefs.animations = an == 0; a.applyLook(); }
}

void secSecurity(Ctl& s) {
    App& a = s.a;
    auto& c = a.ctx;
    bool has = a.vault.hasPin();
    {
        Rect r = row(s, tr(S::PinOnStart), 36, tr(S::PinHint));
        float x = r.x;
        a.gfx.text(has ? tr(S::PinOn) : tr(S::PinOff), {x, r.y, 120, 36}, Font::BodyStrong, has ? green : snow3);
        x += 130;
        if (!has) {
            if (button(c, makeId("set-pin"), {x, r.y, buttonWidth(c, tr(S::SetPin), Icon::Lock), 36}, tr(S::SetPin), Btn::Primary, Icon::Lock))
                a.showDialog(makePinDialog(a, PinMode::Set));
        } else {
            float w1 = buttonWidth(c, tr(S::ChangePin));
            if (button(c, makeId("set-pin-ch"), {x, r.y, w1, 36}, tr(S::ChangePin), Btn::Secondary)) a.showDialog(makePinDialog(a, PinMode::Change));
            if (button(c, makeId("set-pin-rm"), {x + w1 + 8, r.y, buttonWidth(c, tr(S::RemovePin)), 36}, tr(S::RemovePin), Btn::Ghost))
                a.showDialog(makePinDialog(a, PinMode::Remove));
        }
    }
    if (has) {
        std::wstring m = std::wstring(L" ") + tr(S::Minutes);
        valuesRow(s, "set-al", tr(S::AutoLock), a.prefs.autolockMin, {0, 5, 10, 15, 30, 60},
                  {tr(S::Never), L"5" + m, L"10" + m, L"15" + m, L"30" + m, L"60" + m}, 520);
        Rect r = row(s, L"");
        if (button(c, makeId("set-lock"), {r.x, r.y, buttonWidth(c, tr(S::LockNow), Icon::Lock), 34}, tr(S::LockNow), Btn::Secondary, Icon::Lock)) a.lock();
    }
    if (toggleRow(s, "set-cap", tr(S::HideFromCapture), a.prefs.hideCapture)) a.applyLook();
}

void secData(Ctl& s) {
    App& a = s.a;
    auto& c = a.ctx;
    auto& g = a.gfx;
    {
        Rect r = row(s, tr(S::DataFolder), 56);
        const auto& loc = a.vault.location();
        g.text(loc.portable ? tr(S::PortableLoc) : tr(S::ProfileLoc), {r.x, r.y, r.w, 20}, Font::Small, snow2);
        g.text(loc.dir, {r.x, r.y + 20, r.w - 150, 20}, Font::Mono, snow3);
        if (button(c, makeId("set-open"), {r.r() - 140, r.y + 4, 140, 34}, tr(S::OpenFolder), Btn::Secondary, Icon::Folder)) a.openFolder(loc.dir);
    }
    {
        Rect r = row(s, tr(S::ExportAll), 36, tr(S::ExportHint));
        float w1 = buttonWidth(c, tr(S::Export), Icon::Upload);
        if (button(c, makeId("set-exp"), {r.x, r.y, w1, 36}, tr(S::Export), Btn::Primary, Icon::Upload)) a.exportAll();
        float w2 = buttonWidth(c, tr(S::Import), Icon::Download);
        if (button(c, makeId("set-imp"), {r.x + w1 + 8, r.y, w2, 36}, tr(S::Import), Btn::Secondary, Icon::Download)) a.importData();
    }
    {
        Rect r = row(s, tr(S::IcsExport), 36, tr(S::IcsGoogleHint));
        if (button(c, makeId("set-ics"), {r.x, r.y, buttonWidth(c, tr(S::IcsExport), Icon::Calendar), 36}, tr(S::IcsExport), Btn::Secondary, Icon::Calendar))
            a.exportIcs();
    }
    toggleRow(s, "set-ab", tr(S::AutoBackups), a.prefs.autoBackup);
    {
        Rect r = row(s, L"");
        if (button(c, makeId("set-bk"), {r.x, r.y, buttonWidth(c, tr(S::OpenFolder), Icon::Folder), 34}, tr(S::OpenFolder), Btn::Ghost, Icon::Folder))
            a.openFolder(a.vault.backupsDir());
    }
    toggleRow(s, "set-er", tr(S::BackupReminder), a.prefs.exportReminder);
    toggleRow(s, "set-ts", tr(S::TodaySummary), a.prefs.todaySummary);
    {
        Rect r = row(s, tr(S::CheckIntegrity));
        if (button(c, makeId("set-int"), {r.x, r.y, buttonWidth(c, tr(S::CheckIntegrity), Icon::Shield), 36}, tr(S::CheckIntegrity), Btn::Secondary, Icon::Shield)) {
            bool ok = a.st.integrityOk();
            a.showToast(ok ? tr(S::IntegrityOk) : tr(S::IntegrityBad), false, !ok);
        }
    }
    // shortcuts: one row each, always visible; the state is re-read every few seconds
    {
        static int state[2] = {0, 0};
        static double checkedAt = -10;
        if (c.time - checkedAt > 3) { state[0] = a.shortcutState(true); state[1] = a.shortcutState(false); checkedAt = c.time; }
        for (int k = 0; k < 2; ++k) {
            bool desktop = k == 0;
            Rect r = desktop ? row(s, tr(S::ShortcutDesktop)) : row(s, tr(S::ShortcutStart), 36, tr(S::ShortcutStartHint));
            int st = state[k];
            std::wstring label = st ? tr(S::ShortcutUpdate) : tr(S::Create);
            Icon ic = desktop ? Icon::Monitor : Icon::Grid;
            float bw = buttonWidth(c, label, ic);
            if (button(c, makeId((int64_t)k, makeId("set-sc")), {r.x, r.y, bw, 36}, label, st == 2 ? Btn::Primary : Btn::Secondary, ic)) {
                a.createShortcut(desktop);
                checkedAt = -10;
            }
            if (st) {
                Color col = st == 1 ? green : yellow;
                g.icon(st == 1 ? Icon::Check : Icon::Info, {r.x + bw + 14, r.cy() - 8, 16, 16}, col, 1.8f);
                g.text(st == 1 ? tr(S::ShortcutExists) : tr(S::ShortcutStale), {r.x + bw + 38, r.y, r.w - bw - 38, 36}, Font::Small, col);
            }
        }
    }
    if (a.st.settingInt("demo.present", 0)) {
        Rect r = row(s, tr(S::DemoRemove));
        if (button(c, makeId("set-demo"), {r.x, r.y, buttonWidth(c, tr(S::DemoRemove), Icon::Trash), 36}, tr(S::DemoRemove), Btn::Danger, Icon::Trash))
            a.removeDemo();
    }
    {
        Rect r = row(s, tr(S::TrashLabel));
        if (button(c, makeId("set-trash"), {r.x, r.y, buttonWidth(c, tr(S::NavTrash), Icon::Trash), 36}, tr(S::NavTrash), Btn::Ghost, Icon::Trash))
            a.go({Page::Trash, 0, {}, 0});
    }
    g.text(std::wstring(L"Zenithar ") + fromUtf8(kAppVersion), {s.x, s.y + 10, s.w, 20}, Font::Caption, snow3);
    s.y += 40;
}

struct KeyDef { const wchar_t* keys; S label; };
const KeyDef kKeys[] = {
    {L"Ctrl+N", S::KeyNewTask}, {L"Ctrl+Shift+N", S::KeyNewNote}, {L"Ctrl+K", S::KeySearch}, {L"Ctrl+Z", S::KeyUndo},
    {L"Ctrl+Y", S::KeyRedo},    {L"T", S::KeyToday},            {L"M / W / D", S::KeyViews}, {L"← → / PgUp PgDn", S::KeyPrevNext},
    {L"Alt+← / Esc", S::KeyBack}, {L"Ctrl+1…9", S::KeyViewsSaved}, {L"Ctrl+L", S::KeyLock}, {L"F1", S::KeyHelp}, {L"Ctrl+N", S::KeyDiaryNew}, {L"Ctrl+F", S::KeyDiarySearch},
};

void secKeys(Ctl& s) {
    for (auto& k : kKeys) {
        Rect r = row(s, tr(k.label), 30);
        float w = s.a.gfx.measure(k.keys, Font::Mono) + 20;
        s.a.gfx.fillRound({r.x, r.y + 2, w, 26}, 6, night3);
        s.a.gfx.text(k.keys, {r.x, r.y + 2, w, 26}, Font::Mono, snow1, Align::Center);
    }
}

}  // namespace

void drawSettingsPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    struct Sec { S label; Icon icon; void (*fn)(Ctl&); const char* prefix; };
    static const Sec secs[] = {
        {S::SetGeneral, Icon::Sliders, secGeneral, "general."}, {S::SetHome, Icon::Home, secHome, "home."},
        {S::SetCalendar, Icon::Calendar, secCalendar, "calendar."}, {S::SetCards, Icon::Columns, secCards, "card."},
        {S::SetStatuses, Icon::Target, secStatuses, nullptr},     {S::SetEffort, Icon::Pulse, secEffort, "effort."},
        {S::SetTags, Icon::Tag, secTags, nullptr},                {S::SetNotes, Icon::Note, secNotes, "notes."},
        {S::SetMenu, Icon::List, secMenu, "menu."},               {S::SetLook, Icon::Sparkle, secLook, "look."},
        {S::SetSecurity, Icon::Shield, secSecurity, nullptr},     {S::SetData, Icon::Archive, secData, nullptr},
        {S::SetKeys, Icon::Key, secKeys, nullptr},
    };
    int& sec = a.nav.tab;
    sec = std::clamp(sec, 0, 12);
    const float pad = 28;
    Rect nav{r.x + 16, r.y + 18, 230, r.h - 36};
    pageHeader(a, {r.x + pad, r.y + 18, 300, 36}, tr(S::NavSettings));
    float y = nav.y + 54;
    for (int k = 0; k < 13; ++k) {
        Rect it{nav.x, y, nav.w, 36};
        bool sel = sec == k;
        if (hoverArea(c, makeId((int64_t)k, makeId("set-nav")), it, 8, night2, sel, night3)) sec = k;
        g.icon(secs[k].icon, {it.x + 12, it.cy() - 8, 16, 16}, sel ? look.accent : snow3, 1.6f);
        g.text(tr(secs[k].label), {it.x + 38, it.y, it.w - 44, it.h}, sel ? Font::BodyStrong : Font::Body, sel ? snow1 : snow2);
        y += 38;
    }
    Rect body{nav.r() + 30, r.y + 18, std::min(r.w - nav.w - 76, 820.0f), r.h - 30};
    g.text(tr(secs[sec].label), {body.x, body.y, body.w - 200, 36}, Font::Title, snow1);
    if (secs[sec].prefix) {
        float rw = buttonWidth(c, tr(S::ResetSection));
        if (button(c, makeId("set-reset"), {body.r() - rw, body.y, rw, 34}, tr(S::ResetSection), Btn::Ghost)) {
            std::string prefix = secs[sec].prefix;
            a.st.resetSettings(prefix);
            if (prefix == "card.") a.st.resetSettings("task.block.");
            a.loadPrefs();
            a.cal.rev = -1;
        }
    }
    static float h = 800;
    Rect view{body.x - 6, body.y + 50, body.w + 12, body.h - 50};
    float off = c.scrollBegin(makeId((int64_t)sec, makeId("set-scroll")), view, h);
    Ctl s{a, body.x, body.w, view.y + 6 - off};
    float y0 = s.y;
    secs[sec].fn(s);
    float nh = s.y - y0 + 40;
    if (std::fabs(nh - h) > 1) { h = nh; c.repaint = true; }
    c.scrollEnd();
    if (s.dirty) {
        a.savePrefs();
        a.cal.rev = -1;
    }
}

}  // namespace zn
