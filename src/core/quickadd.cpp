#include "core/quickadd.h"

#include <algorithm>
#include <cwctype>

#include "core/text.h"

namespace zn {

namespace {

struct Word { std::wstring s; int start, len; bool used = false; };

bool isDigits(std::wstring_view s) {
    if (s.empty()) return false;
    for (wchar_t c : s) if (c < L'0' || c > L'9') return false;
    return true;
}

std::wstring noSpaces(std::wstring_view s) {
    std::wstring r;
    for (wchar_t c : s) if (c != L' ' && c != L'-' && c != L'_') r += c;
    return lower(r);
}

bool parseDayMonth(std::wstring_view w, Date today, Date& out) {
    size_t sep = w.find_first_of(L"./");
    if (sep == std::wstring_view::npos) return false;
    std::wstring_view a = w.substr(0, sep), rest = w.substr(sep + 1);
    size_t sep2 = rest.find_first_of(L"./");
    std::wstring_view b = sep2 == std::wstring_view::npos ? rest : rest.substr(0, sep2);
    std::wstring_view c = sep2 == std::wstring_view::npos ? std::wstring_view() : rest.substr(sep2 + 1);
    if (!isDigits(a) || !isDigits(b) || (!c.empty() && !isDigits(c)) || a.size() > 2 || b.size() > 2) return false;
    int d = std::stoi(std::wstring(a)), m = std::stoi(std::wstring(b));
    int y = today.y;
    bool explicitYear = false;
    if (!c.empty()) { y = std::stoi(std::wstring(c)); if (y < 100) y += 2000; explicitYear = true; }
    Date r{y, m, d};
    if (!r.valid()) return false;
    if (!explicitYear && r < today) r.y += 1;
    if (!r.valid()) return false;
    out = r;
    return true;
}

bool parseTime(std::wstring_view w, std::wstring& out) {
    int h = -1, m = 0;
    size_t colon = w.find(L':');
    if (colon != std::wstring_view::npos) {
        std::wstring_view a = w.substr(0, colon), b = w.substr(colon + 1);
        if (!isDigits(a) || !isDigits(b) || a.size() > 2 || b.size() != 2) return false;
        h = std::stoi(std::wstring(a));
        m = std::stoi(std::wstring(b));
    } else {
        if (!isDigits(w) || w.size() > 2) return false;
        h = std::stoi(std::wstring(w));
    }
    if (h < 0 || h > 23 || m < 0 || m > 59) return false;
    out = pad2(h) + L":" + pad2(m);
    return true;
}

}  // namespace

int weekdayFromWord(std::wstring_view w0) {
    std::wstring w = lower(w0);
    static const wchar_t* names[7][6] = {
        {L"пн", L"пон", L"понедельник", L"mon", L"monday", nullptr},
        {L"вт", L"вторник", L"tue", L"tues", L"tuesday", nullptr},
        {L"ср", L"среда", L"среду", L"wed", L"wednesday", nullptr},
        {L"чт", L"четверг", L"thu", L"thurs", L"thursday", nullptr},
        {L"пт", L"пятница", L"пятницу", L"fri", L"friday", nullptr},
        {L"сб", L"суббота", L"субботу", L"sat", L"saturday", nullptr},
        {L"вс", L"воскресенье", L"sun", L"sunday", nullptr, nullptr},
    };
    for (int d = 0; d < 7; ++d)
        for (int k = 0; k < 6 && names[d][k]; ++k)
            if (w == names[d][k]) return d;
    return -1;
}

QuickAdd parseQuickAdd(std::wstring_view text, const QuickAddCtx& ctx) {
    QuickAdd q;
    std::vector<Word> words;
    for (size_t i = 0; i < text.size();) {
        while (i < text.size() && iswspace(text[i])) ++i;
        size_t a = i;
        while (i < text.size() && !iswspace(text[i])) ++i;
        if (i > a) words.push_back({std::wstring(text.substr(a, i - a)), (int)a, (int)(i - a)});
    }
    Date today = ctx.today;
    auto token = [&](QaChip k, size_t from, size_t to, i64 id = 0) {
        QaToken t;
        t.kind = k;
        t.start = words[from].start;
        t.len = words[to].start + words[to].len - t.start;
        t.text = std::wstring(text.substr(t.start, t.len));
        t.id = id;
        for (size_t j = from; j <= to; ++j) words[j].used = true;
        q.tokens.push_back(t);
    };
    bool responsibleSet = false;
    for (size_t i = 0; i < words.size(); ++i) {
        if (words[i].used) continue;
        const std::wstring& w = words[i].s;
        std::wstring lw = lower(w);
        std::wstring next = i + 1 < words.size() ? lower(words[i + 1].s) : L"";
        // repeat
        bool every = lw == L"каждый" || lw == L"каждую" || lw == L"каждое" || lw == L"каждые" || lw == L"every";
        if (every && i + 1 < words.size()) {
            RecRule r;
            size_t end = i + 1;
            int wd = weekdayFromWord(next);
            bool ok = true;
            if (wd >= 0) { r.freq = Freq::Week; r.weekdays = 1u << wd; }
            else if (next == L"день" || next == L"day") r.freq = Freq::Day;
            else if (next == L"неделю" || next == L"week") r.freq = Freq::Week;
            else if (next == L"месяц" || next == L"month") r.freq = Freq::Month;
            else if (next == L"год" || next == L"year") r.freq = Freq::Year;
            else if (next == L"будний" || next == L"weekday") { r.freq = Freq::Week; r.weekdays = 0x1F; }
            else if (isDigits(next) && i + 2 < words.size() && (lower(words[i + 2].s) == L"число" || lower(words[i + 2].s) == L"day")) {
                r.freq = Freq::Month;
                r.monthDay = std::clamp(std::stoi(next), 1, 31);
                end = i + 2;
            } else ok = false;
            if (ok) {
                q.repeat = true;
                q.rule = r;
                token(QaChip::Repeat, i, end);
                continue;
            }
        }
        if (lw == L"ежедневно" || lw == L"daily") { q.repeat = true; q.rule = {}; q.rule.freq = Freq::Day; token(QaChip::Repeat, i, i); continue; }
        if (lw == L"еженедельно" || lw == L"weekly") { q.repeat = true; q.rule = {}; q.rule.freq = Freq::Week; token(QaChip::Repeat, i, i); continue; }
        if (lw == L"ежемесячно" || lw == L"monthly") { q.repeat = true; q.rule = {}; q.rule.freq = Freq::Month; token(QaChip::Repeat, i, i); continue; }
        if (lw == L"по" && (next == L"будням")) { q.repeat = true; q.rule = {}; q.rule.freq = Freq::Week; q.rule.weekdays = 0x1F; token(QaChip::Repeat, i, i + 1); continue; }
        // project
        if (w.size() > 1 && w[0] == L'#') {
            std::wstring key = noSpaces(w.substr(1));
            const QaProject* best = nullptr;
            int score = 0;
            for (auto& p : ctx.projects) {
                std::wstring pk = noSpaces(p.key), pn = noSpaces(p.name);
                int s = 0;
                if (!pk.empty() && pk == key) s = 4;
                else if (pn == key) s = 3;
                else if (!pk.empty() && pk.rfind(key, 0) == 0) s = 2;
                else if (pn.rfind(key, 0) == 0) s = 1;
                else if (key.size() >= 3 && pn.find(key) != std::wstring::npos) s = 0;
                if (s == 0 && !(key.size() >= 3 && pn.find(key) != std::wstring::npos)) continue;
                if (s == 0) s = 1;  // substring match ranks with prefix of the name
                if (s > score) { score = s; best = &p; }
            }
            if (best) { q.projectId = best->id; token(QaChip::Project, i, i, best->id); continue; }
        }
        // person
        if (w.size() > 1 && w[0] == L'@') {
            std::wstring key = lower(w.substr(1));
            const QaPerson* best = nullptr;
            for (auto& p : ctx.people) {
                std::wstring pn = lower(p.name);
                if (pn.rfind(key, 0) == 0 || noSpaces(p.name).rfind(key, 0) == 0) { best = &p; break; }
                size_t sp = pn.find(L' ');
                if (sp != std::wstring::npos && pn.substr(sp + 1).rfind(key, 0) == 0) { best = &p; break; }
            }
            if (best) {
                if (!responsibleSet) { q.responsibleId = best->id; responsibleSet = true; }
                else if (best->id != q.responsibleId) q.executors.push_back(best->id);
                token(QaChip::Person, i, i, best->id);
            } else {
                if (!responsibleSet) { q.newResponsible = true; responsibleSet = true; }
                q.newPeople.push_back(w.substr(1));
                token(QaChip::NewPerson, i, i);
            }
            continue;
        }
        // importance shortcut
        if (w == L"!" || w == L"!!") {
            int want = w == L"!" ? 3 : 4;
            for (auto& t : ctx.tags)
                if (t.importance == want) {
                    if (std::find(q.tags.begin(), q.tags.end(), t.id) == q.tags.end()) q.tags.push_back(t.id);
                    token(QaChip::Tag, i, i, t.id);
                    break;
                }
            continue;
        }
        // tag (+word), not "+3д"
        if (w.size() > 1 && w[0] == L'+' && !iswdigit(w[1])) {
            std::wstring name = w.substr(1);
            const QaTag* found = nullptr;
            for (auto& t : ctx.tags) if (equalsCI(t.name, name)) { found = &t; break; }
            if (found) {
                if (std::find(q.tags.begin(), q.tags.end(), found->id) == q.tags.end()) q.tags.push_back(found->id);
                token(QaChip::Tag, i, i, found->id);
            } else {
                q.newTags.push_back(name);
                token(QaChip::NewTag, i, i);
            }
            continue;
        }
        // effort
        if (w.size() == 2 && w[0] == L'~' && w[1] >= L'1' && w[1] <= L'4') { q.effort = w[1] - L'0'; token(QaChip::Effort, i, i); continue; }
        // dates
        if (lw == L"сегодня" || lw == L"today") { q.due = today; token(QaChip::Date, i, i); continue; }
        if (lw == L"завтра" || lw == L"tomorrow") { q.due = today.addDays(1); token(QaChip::Date, i, i); continue; }
        if (lw == L"послезавтра") { q.due = today.addDays(2); token(QaChip::Date, i, i); continue; }
        int wd = weekdayFromWord(lw);
        if (wd >= 0) {
            int diff = (wd - today.weekday() + 7) % 7;
            if (diff == 0) diff = 7;
            q.due = today.addDays(diff);
            token(QaChip::Date, i, i);
            continue;
        }
        if (w.size() >= 3 && w[0] == L'+' && iswdigit(w[1])) {
            size_t k = 1;
            while (k < w.size() && iswdigit(w[k])) ++k;
            int n = std::stoi(w.substr(1, k - 1));
            std::wstring unit = lower(w.substr(k));
            Date d;
            if (unit == L"д" || unit == L"дн" || unit == L"d") d = today.addDays(n);
            else if (unit == L"н" || unit == L"нед" || unit == L"w") d = today.addDays(7 * n);
            else if (unit == L"м" || unit == L"мес" || unit == L"m") d = today.addMonths(n);
            if (d.set()) { q.due = d; token(QaChip::Date, i, i); continue; }
        }
        {
            size_t dash = w.find(L'-');
            Date a, b;
            if (dash != std::wstring::npos && parseDayMonth(w.substr(0, dash), today, a) && parseDayMonth(w.substr(dash + 1), today, b)) {
                if (b < a) b.y += 1;
                q.start = a;
                q.due = b;
                token(QaChip::Range, i, i);
                continue;
            }
            if (parseDayMonth(w, today, a)) { q.due = a; token(QaChip::Date, i, i); continue; }
        }
        // time
        if ((lw == L"в" || lw == L"at") && i + 1 < words.size()) {
            std::wstring t;
            if (parseTime(words[i + 1].s, t)) { q.time = t; token(QaChip::Time, i, i + 1); continue; }
        }
        if (w.find(L':') != std::wstring::npos) {
            std::wstring t;
            if (parseTime(w, t)) { q.time = t; token(QaChip::Time, i, i); continue; }
        }
    }
    // title from remaining words
    for (auto& w : words) {
        if (w.used) continue;
        if (!q.title.empty()) q.title += L' ';
        q.title += w.s;
    }
    if (q.repeat) {
        if (q.rule.freq == Freq::Week && q.rule.weekdays == 0) q.rule.weekdays = 1u << (q.due.set() ? q.due : today).weekday();
        if (!q.due.set()) {
            Date from = today;
            // first occurrence from today
            for (int k = 0; k < 400; ++k) {
                Date d = from.addDays(k);
                bool hit = false;
                switch (q.rule.freq) {
                    case Freq::Day: hit = true; break;
                    case Freq::Week: hit = (q.rule.weekdays >> d.weekday()) & 1; break;
                    case Freq::Month: hit = q.rule.monthDay > 0 ? d.d == std::min(q.rule.monthDay, Date::daysInMonth(d.y, d.m)) : d == from; break;
                    case Freq::Year: hit = d == from; break;
                }
                if (hit) { q.due = d; break; }
            }
        }
    }
    if (q.time.size() && !q.due.set()) q.due = today;
    return q;
}

}  // namespace zn
