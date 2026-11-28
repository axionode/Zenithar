#include "core/holidays.h"

#include <algorithm>

namespace zn {

Date easterSunday(int y) {
    int a = y % 19, b = y / 100, c = y % 100, d = b / 4, e = b % 4, f = (b + 8) / 25, g = (b - f + 1) / 3;
    int h = (19 * a + b - d - g + 15) % 30, i = c / 4, k = c % 4, l = (32 + 2 * e + 2 * i - h - k) % 7;
    int m = (a + 11 * h + 22 * l) / 451;
    int month = (h + l - 7 * m + 114) / 31, day = ((h + l - 7 * m + 114) % 31) + 1;
    return {y, month, day};
}

namespace {

enum class K { Fixed, Nth, Last, Easter };
enum class Obs { None, US, GB, NextMonday };

struct Rule {
    const char* cc;
    K kind;
    int m, d;        // Fixed: month/day; Nth: month/weekday(0=Mon); Last: month/weekday; Easter: offset in d
    int n;           // Nth: occurrence 1..5
    int from, to;    // valid years
    Obs obs;
    const wchar_t* en;
    const wchar_t* ru;
};

const int Y0 = 1900, Y9 = 9999;

const Rule kRules[] = {
    // United States (5 U.S.C. 6103)
    {"US", K::Fixed, 1, 1, 0, Y0, Y9, Obs::US, L"New Year's Day", L"Новый год"},
    {"US", K::Nth, 1, 0, 3, 1986, Y9, Obs::None, L"Martin Luther King Jr. Day", L"День Мартина Лютера Кинга"},
    {"US", K::Nth, 2, 0, 3, Y0, Y9, Obs::None, L"Washington's Birthday", L"День президентов"},
    {"US", K::Last, 5, 0, 0, Y0, Y9, Obs::None, L"Memorial Day", L"День памяти павших"},
    {"US", K::Fixed, 6, 19, 0, 2021, Y9, Obs::US, L"Juneteenth", L"Джунтинс"},
    {"US", K::Fixed, 7, 4, 0, Y0, Y9, Obs::US, L"Independence Day", L"День независимости"},
    {"US", K::Nth, 9, 0, 1, Y0, Y9, Obs::None, L"Labor Day", L"День труда"},
    {"US", K::Nth, 10, 0, 2, Y0, Y9, Obs::None, L"Columbus Day", L"День Колумба"},
    {"US", K::Fixed, 11, 11, 0, Y0, Y9, Obs::US, L"Veterans Day", L"День ветеранов"},
    {"US", K::Nth, 11, 3, 4, Y0, Y9, Obs::None, L"Thanksgiving Day", L"День благодарения"},
    {"US", K::Fixed, 12, 25, 0, Y0, Y9, Obs::US, L"Christmas Day", L"Рождество"},
    // Czech Republic (zákon 245/2000 Sb.)
    {"CZ", K::Fixed, 1, 1, 0, Y0, Y9, Obs::None, L"New Year's Day", L"Новый год"},
    {"CZ", K::Easter, 0, -2, 0, 2016, Y9, Obs::None, L"Good Friday", L"Страстная пятница"},
    {"CZ", K::Easter, 0, 1, 0, Y0, Y9, Obs::None, L"Easter Monday", L"Пасхальный понедельник"},
    {"CZ", K::Fixed, 5, 1, 0, Y0, Y9, Obs::None, L"Labour Day", L"Праздник труда"},
    {"CZ", K::Fixed, 5, 8, 0, Y0, Y9, Obs::None, L"Liberation Day", L"День Победы"},
    {"CZ", K::Fixed, 7, 5, 0, Y0, Y9, Obs::None, L"Saints Cyril and Methodius Day", L"День Кирилла и Мефодия"},
    {"CZ", K::Fixed, 7, 6, 0, Y0, Y9, Obs::None, L"Jan Hus Day", L"День Яна Гуса"},
    {"CZ", K::Fixed, 9, 28, 0, Y0, Y9, Obs::None, L"Czech Statehood Day", L"День чешской государственности"},
    {"CZ", K::Fixed, 10, 28, 0, Y0, Y9, Obs::None, L"Independent Czechoslovak State Day", L"День образования Чехословакии"},
    {"CZ", K::Fixed, 11, 17, 0, Y0, Y9, Obs::None, L"Struggle for Freedom and Democracy Day", L"День борьбы за свободу и демократию"},
    {"CZ", K::Fixed, 12, 24, 0, Y0, Y9, Obs::None, L"Christmas Eve", L"Сочельник"},
    {"CZ", K::Fixed, 12, 25, 0, Y0, Y9, Obs::None, L"Christmas Day", L"Рождество"},
    {"CZ", K::Fixed, 12, 26, 0, Y0, Y9, Obs::None, L"St. Stephen's Day", L"День святого Штефана"},
    // Slovakia
    {"SK", K::Fixed, 1, 1, 0, Y0, Y9, Obs::None, L"Day of the Establishment of the Slovak Republic", L"День образования Словацкой Республики"},
    {"SK", K::Fixed, 1, 6, 0, Y0, Y9, Obs::None, L"Epiphany", L"Богоявление"},
    {"SK", K::Easter, 0, -2, 0, Y0, Y9, Obs::None, L"Good Friday", L"Страстная пятница"},
    {"SK", K::Easter, 0, 1, 0, Y0, Y9, Obs::None, L"Easter Monday", L"Пасхальный понедельник"},
    {"SK", K::Fixed, 5, 1, 0, Y0, Y9, Obs::None, L"Labour Day", L"Праздник труда"},
    {"SK", K::Fixed, 5, 8, 0, Y0, Y9, Obs::None, L"Day of Victory over Fascism", L"День победы над фашизмом"},
    {"SK", K::Fixed, 7, 5, 0, Y0, Y9, Obs::None, L"Saints Cyril and Methodius Day", L"День Кирилла и Мефодия"},
    {"SK", K::Fixed, 8, 29, 0, Y0, Y9, Obs::None, L"Slovak National Uprising Anniversary", L"Годовщина Словацкого национального восстания"},
    {"SK", K::Fixed, 9, 1, 0, Y0, Y9, Obs::None, L"Constitution Day", L"День Конституции"},
    {"SK", K::Fixed, 9, 15, 0, Y0, Y9, Obs::None, L"Our Lady of Seven Sorrows", L"День Девы Марии Семи Скорбей"},
    {"SK", K::Fixed, 10, 28, 0, Y0, Y9, Obs::None, L"Day of the Establishment of the Czechoslovak State", L"День образования Чехословакии"},
    {"SK", K::Fixed, 11, 1, 0, Y0, Y9, Obs::None, L"All Saints' Day", L"День всех святых"},
    {"SK", K::Fixed, 11, 17, 0, Y0, Y9, Obs::None, L"Struggle for Freedom and Democracy Day", L"День борьбы за свободу и демократию"},
    {"SK", K::Fixed, 12, 24, 0, Y0, Y9, Obs::None, L"Christmas Eve", L"Сочельник"},
    {"SK", K::Fixed, 12, 25, 0, Y0, Y9, Obs::None, L"Christmas Day", L"Рождество"},
    {"SK", K::Fixed, 12, 26, 0, Y0, Y9, Obs::None, L"St. Stephen's Day", L"День святого Штефана"},
    // Poland
    {"PL", K::Fixed, 1, 1, 0, Y0, Y9, Obs::None, L"New Year's Day", L"Новый год"},
    {"PL", K::Fixed, 1, 6, 0, 2011, Y9, Obs::None, L"Epiphany", L"Богоявление"},
    {"PL", K::Easter, 0, 0, 0, Y0, Y9, Obs::None, L"Easter Sunday", L"Пасха"},
    {"PL", K::Easter, 0, 1, 0, Y0, Y9, Obs::None, L"Easter Monday", L"Пасхальный понедельник"},
    {"PL", K::Fixed, 5, 1, 0, Y0, Y9, Obs::None, L"Labour Day", L"Праздник труда"},
    {"PL", K::Fixed, 5, 3, 0, Y0, Y9, Obs::None, L"Constitution Day", L"День Конституции 3 мая"},
    {"PL", K::Easter, 0, 49, 0, Y0, Y9, Obs::None, L"Pentecost", L"Троица"},
    {"PL", K::Easter, 0, 60, 0, Y0, Y9, Obs::None, L"Corpus Christi", L"Праздник Тела и Крови Христовых"},
    {"PL", K::Fixed, 8, 15, 0, Y0, Y9, Obs::None, L"Assumption Day", L"Успение Девы Марии"},
    {"PL", K::Fixed, 11, 1, 0, Y0, Y9, Obs::None, L"All Saints' Day", L"День всех святых"},
    {"PL", K::Fixed, 11, 11, 0, Y0, Y9, Obs::None, L"Independence Day", L"День независимости"},
    {"PL", K::Fixed, 12, 24, 0, 2025, Y9, Obs::None, L"Christmas Eve", L"Сочельник"},
    {"PL", K::Fixed, 12, 25, 0, Y0, Y9, Obs::None, L"Christmas Day", L"Рождество"},
    {"PL", K::Fixed, 12, 26, 0, Y0, Y9, Obs::None, L"Second Day of Christmas", L"Второй день Рождества"},
    // Germany (nationwide only)
    {"DE", K::Fixed, 1, 1, 0, Y0, Y9, Obs::None, L"New Year's Day", L"Новый год"},
    {"DE", K::Easter, 0, -2, 0, Y0, Y9, Obs::None, L"Good Friday", L"Страстная пятница"},
    {"DE", K::Easter, 0, 1, 0, Y0, Y9, Obs::None, L"Easter Monday", L"Пасхальный понедельник"},
    {"DE", K::Fixed, 5, 1, 0, Y0, Y9, Obs::None, L"Labour Day", L"День труда"},
    {"DE", K::Easter, 0, 39, 0, Y0, Y9, Obs::None, L"Ascension Day", L"Вознесение"},
    {"DE", K::Easter, 0, 50, 0, Y0, Y9, Obs::None, L"Whit Monday", L"Духов день"},
    {"DE", K::Fixed, 10, 3, 0, 1990, Y9, Obs::None, L"German Unity Day", L"День германского единства"},
    {"DE", K::Fixed, 12, 25, 0, Y0, Y9, Obs::None, L"Christmas Day", L"Рождество"},
    {"DE", K::Fixed, 12, 26, 0, Y0, Y9, Obs::None, L"Second Day of Christmas", L"Второй день Рождества"},
    // Austria
    {"AT", K::Fixed, 1, 1, 0, Y0, Y9, Obs::None, L"New Year's Day", L"Новый год"},
    {"AT", K::Fixed, 1, 6, 0, Y0, Y9, Obs::None, L"Epiphany", L"Богоявление"},
    {"AT", K::Easter, 0, 1, 0, Y0, Y9, Obs::None, L"Easter Monday", L"Пасхальный понедельник"},
    {"AT", K::Fixed, 5, 1, 0, Y0, Y9, Obs::None, L"State Holiday", L"Государственный праздник"},
    {"AT", K::Easter, 0, 39, 0, Y0, Y9, Obs::None, L"Ascension Day", L"Вознесение"},
    {"AT", K::Easter, 0, 50, 0, Y0, Y9, Obs::None, L"Whit Monday", L"Духов день"},
    {"AT", K::Easter, 0, 60, 0, Y0, Y9, Obs::None, L"Corpus Christi", L"Праздник Тела и Крови Христовых"},
    {"AT", K::Fixed, 8, 15, 0, Y0, Y9, Obs::None, L"Assumption Day", L"Успение Девы Марии"},
    {"AT", K::Fixed, 10, 26, 0, Y0, Y9, Obs::None, L"National Day", L"Национальный праздник"},
    {"AT", K::Fixed, 11, 1, 0, Y0, Y9, Obs::None, L"All Saints' Day", L"День всех святых"},
    {"AT", K::Fixed, 12, 8, 0, Y0, Y9, Obs::None, L"Immaculate Conception", L"Непорочное зачатие"},
    {"AT", K::Fixed, 12, 25, 0, Y0, Y9, Obs::None, L"Christmas Day", L"Рождество"},
    {"AT", K::Fixed, 12, 26, 0, Y0, Y9, Obs::None, L"St. Stephen's Day", L"День святого Стефана"},
    // Latvia
    {"LV", K::Fixed, 1, 1, 0, Y0, Y9, Obs::None, L"New Year's Day", L"Новый год"},
    {"LV", K::Easter, 0, -2, 0, Y0, Y9, Obs::None, L"Good Friday", L"Страстная пятница"},
    {"LV", K::Easter, 0, 0, 0, Y0, Y9, Obs::None, L"Easter Sunday", L"Пасха"},
    {"LV", K::Easter, 0, 1, 0, Y0, Y9, Obs::None, L"Easter Monday", L"Пасхальный понедельник"},
    {"LV", K::Fixed, 5, 1, 0, Y0, Y9, Obs::None, L"Labour Day", L"Праздник труда"},
    {"LV", K::Fixed, 5, 4, 0, Y0, Y9, Obs::NextMonday, L"Restoration of Independence Day", L"День восстановления независимости"},
    {"LV", K::Easter, 0, 49, 0, Y0, Y9, Obs::None, L"Pentecost", L"Троица"},
    {"LV", K::Fixed, 6, 23, 0, Y0, Y9, Obs::None, L"Midsummer Eve", L"Лиго"},
    {"LV", K::Fixed, 6, 24, 0, Y0, Y9, Obs::None, L"Midsummer Day", L"Янов день"},
    {"LV", K::Fixed, 11, 18, 0, Y0, Y9, Obs::NextMonday, L"Proclamation Day", L"День провозглашения Латвийской Республики"},
    {"LV", K::Fixed, 12, 24, 0, Y0, Y9, Obs::None, L"Christmas Eve", L"Сочельник"},
    {"LV", K::Fixed, 12, 25, 0, Y0, Y9, Obs::None, L"Christmas Day", L"Рождество"},
    {"LV", K::Fixed, 12, 26, 0, Y0, Y9, Obs::None, L"Second Day of Christmas", L"Второй день Рождества"},
    {"LV", K::Fixed, 12, 31, 0, Y0, Y9, Obs::None, L"New Year's Eve", L"Канун Нового года"},
    // United Kingdom (England and Wales bank holidays, without one-off changes)
    {"GB", K::Fixed, 1, 1, 0, Y0, Y9, Obs::GB, L"New Year's Day", L"Новый год"},
    {"GB", K::Easter, 0, -2, 0, Y0, Y9, Obs::None, L"Good Friday", L"Страстная пятница"},
    {"GB", K::Easter, 0, 1, 0, Y0, Y9, Obs::None, L"Easter Monday", L"Пасхальный понедельник"},
    {"GB", K::Nth, 5, 0, 1, Y0, Y9, Obs::None, L"Early May Bank Holiday", L"Майский банковский выходной"},
    {"GB", K::Last, 5, 0, 0, Y0, Y9, Obs::None, L"Spring Bank Holiday", L"Весенний банковский выходной"},
    {"GB", K::Last, 8, 0, 0, Y0, Y9, Obs::None, L"Summer Bank Holiday", L"Летний банковский выходной"},
    {"GB", K::Fixed, 12, 25, 0, Y0, Y9, Obs::GB, L"Christmas Day", L"Рождество"},
    {"GB", K::Fixed, 12, 26, 0, Y0, Y9, Obs::GB, L"Boxing Day", L"День подарков"},
    // France
    {"FR", K::Fixed, 1, 1, 0, Y0, Y9, Obs::None, L"New Year's Day", L"Новый год"},
    {"FR", K::Easter, 0, 1, 0, Y0, Y9, Obs::None, L"Easter Monday", L"Пасхальный понедельник"},
    {"FR", K::Fixed, 5, 1, 0, Y0, Y9, Obs::None, L"Labour Day", L"Праздник труда"},
    {"FR", K::Fixed, 5, 8, 0, Y0, Y9, Obs::None, L"Victory in Europe Day", L"День Победы"},
    {"FR", K::Easter, 0, 39, 0, Y0, Y9, Obs::None, L"Ascension Day", L"Вознесение"},
    {"FR", K::Easter, 0, 50, 0, Y0, Y9, Obs::None, L"Whit Monday", L"Духов день"},
    {"FR", K::Fixed, 7, 14, 0, Y0, Y9, Obs::None, L"Bastille Day", L"День взятия Бастилии"},
    {"FR", K::Fixed, 8, 15, 0, Y0, Y9, Obs::None, L"Assumption Day", L"Успение Девы Марии"},
    {"FR", K::Fixed, 11, 1, 0, Y0, Y9, Obs::None, L"All Saints' Day", L"День всех святых"},
    {"FR", K::Fixed, 11, 11, 0, Y0, Y9, Obs::None, L"Armistice Day", L"День перемирия"},
    {"FR", K::Fixed, 12, 25, 0, Y0, Y9, Obs::None, L"Christmas Day", L"Рождество"},
    // Italy
    {"IT", K::Fixed, 1, 1, 0, Y0, Y9, Obs::None, L"New Year's Day", L"Новый год"},
    {"IT", K::Fixed, 1, 6, 0, Y0, Y9, Obs::None, L"Epiphany", L"Богоявление"},
    {"IT", K::Easter, 0, 1, 0, Y0, Y9, Obs::None, L"Easter Monday", L"Пасхальный понедельник"},
    {"IT", K::Fixed, 4, 25, 0, Y0, Y9, Obs::None, L"Liberation Day", L"День освобождения"},
    {"IT", K::Fixed, 5, 1, 0, Y0, Y9, Obs::None, L"Labour Day", L"Праздник труда"},
    {"IT", K::Fixed, 6, 2, 0, Y0, Y9, Obs::None, L"Republic Day", L"День Республики"},
    {"IT", K::Fixed, 8, 15, 0, Y0, Y9, Obs::None, L"Assumption Day", L"Феррагосто"},
    {"IT", K::Fixed, 10, 4, 0, 2026, Y9, Obs::None, L"St. Francis of Assisi Day", L"День святого Франциска Ассизского"},
    {"IT", K::Fixed, 11, 1, 0, Y0, Y9, Obs::None, L"All Saints' Day", L"День всех святых"},
    {"IT", K::Fixed, 12, 8, 0, Y0, Y9, Obs::None, L"Immaculate Conception", L"Непорочное зачатие"},
    {"IT", K::Fixed, 12, 25, 0, Y0, Y9, Obs::None, L"Christmas Day", L"Рождество"},
    {"IT", K::Fixed, 12, 26, 0, Y0, Y9, Obs::None, L"St. Stephen's Day", L"День святого Стефана"},
    // Spain (nationwide only)
    {"ES", K::Fixed, 1, 1, 0, Y0, Y9, Obs::None, L"New Year's Day", L"Новый год"},
    {"ES", K::Fixed, 1, 6, 0, Y0, Y9, Obs::None, L"Epiphany", L"Богоявление"},
    {"ES", K::Easter, 0, -2, 0, Y0, Y9, Obs::None, L"Good Friday", L"Страстная пятница"},
    {"ES", K::Fixed, 5, 1, 0, Y0, Y9, Obs::None, L"Labour Day", L"Праздник труда"},
    {"ES", K::Fixed, 8, 15, 0, Y0, Y9, Obs::None, L"Assumption Day", L"Успение Девы Марии"},
    {"ES", K::Fixed, 10, 12, 0, Y0, Y9, Obs::None, L"National Day of Spain", L"Национальный праздник Испании"},
    {"ES", K::Fixed, 11, 1, 0, Y0, Y9, Obs::None, L"All Saints' Day", L"День всех святых"},
    {"ES", K::Fixed, 12, 6, 0, Y0, Y9, Obs::None, L"Constitution Day", L"День Конституции"},
    {"ES", K::Fixed, 12, 8, 0, Y0, Y9, Obs::None, L"Immaculate Conception", L"Непорочное зачатие"},
    {"ES", K::Fixed, 12, 25, 0, Y0, Y9, Obs::None, L"Christmas Day", L"Рождество"},
};

bool dayOffFor(const char* cc, int m, int d, int y) {
    std::string c = cc;
    if (c == "SK") {
        if (m == 9 && d == 1) return y < 2024;            // Constitution Day: working day since 2024
        if (m == 10 && d == 28) return false;            // commemorative, working day
        if (m == 11 && d == 17) return y < 2026;
        if ((m == 5 && d == 8) || (m == 9 && d == 15)) return y != 2026;  // working days in 2026 only
    }
    return true;
}

Date resolve(const Rule& r, int y) {
    switch (r.kind) {
        case K::Fixed: return {y, r.m, r.d};
        case K::Easter: return easterSunday(y).addDays(r.d);
        case K::Nth: {
            Date first{y, r.m, 1};
            int off = (r.d - first.weekday() + 7) % 7;
            Date dd = first.addDays(off + 7 * (r.n - 1));
            return dd.m == r.m ? dd : Date{};
        }
        case K::Last: {
            Date last{y, r.m, Date::daysInMonth(y, r.m)};
            int back = (last.weekday() - r.d + 7) % 7;
            return last.addDays(-back);
        }
    }
    return {};
}

}  // namespace

const std::vector<std::string>& holidayCountries() {
    static const std::vector<std::string> v = {"US", "CZ", "SK", "PL", "DE", "AT", "LV", "GB", "FR", "IT", "ES"};
    return v;
}

std::vector<Holiday> holidaysInRange(Date from, Date to, const std::vector<std::string>& countries) {
    std::vector<Holiday> out;
    if (!from.set() || !to.set()) return out;
    for (int y = from.y - 1; y <= to.y + 1; ++y) {
        for (const std::string& cc : countries) {
            std::vector<Holiday> yearList;
            for (const Rule& r : kRules) {
                if (cc != r.cc || y < r.from || y > r.to) continue;
                Date d = resolve(r, y);
                if (!d.set()) continue;
                Holiday h{d, d, cc, r.en, r.ru, dayOffFor(r.cc, d.m, d.d, y)};
                int wd = d.weekday();
                if (r.obs == Obs::US) {
                    if (wd == 5) h.observed = d.addDays(-1);
                    else if (wd == 6) h.observed = d.addDays(1);
                } else if (r.obs == Obs::NextMonday && wd >= 5) {
                    h.observed = d.addDays(7 - wd);
                }
                yearList.push_back(h);
            }
            // GB substitute days: a weekend holiday moves to the next weekday not already taken
            if (cc == "GB") {
                std::vector<Date> taken;
                for (auto& h : yearList) if (h.date.weekday() < 5) taken.push_back(h.date);
                std::sort(yearList.begin(), yearList.end(), [](const Holiday& a, const Holiday& b) { return a.date < b.date; });
                for (auto& h : yearList) {
                    if (h.date.weekday() < 5) continue;
                    Date s = h.date;
                    do { s = s.addDays(1); } while (s.weekday() >= 5 || std::find(taken.begin(), taken.end(), s) != taken.end());
                    h.observed = s;
                    taken.push_back(s);
                }
            }
            for (auto& h : yearList)
                if ((h.date >= from && h.date <= to) || (h.observed >= from && h.observed <= to)) out.push_back(h);
        }
    }
    std::sort(out.begin(), out.end(), [](const Holiday& a, const Holiday& b) {
        return a.date != b.date ? a.date < b.date : a.country < b.country;
    });
    return out;
}

}  // namespace zn
