#pragma once
// Quick add with parsing (ADR-0008): "Смета #JPB @Иван завтра ! +клиент каждый пн".
#include <string>
#include <string_view>
#include <vector>

#include "core/model.h"

namespace zn {

struct QaProject { i64 id = 0; std::wstring key, name; };
struct QaPerson { i64 id = 0; std::wstring name; };
struct QaTag { i64 id = 0; std::wstring name; int importance = 0; };

struct QuickAddCtx {
    Date today;
    std::vector<QaProject> projects;
    std::vector<QaPerson> people;
    std::vector<QaTag> tags;
};

enum class QaChip { Project, Person, NewPerson, Tag, NewTag, Date, Range, Time, Effort, Repeat };

struct QaToken {
    QaChip kind = QaChip::Date;
    std::wstring text;   // the source text of the token
    int start = 0, len = 0;
    i64 id = 0;
};

struct QuickAdd {
    std::wstring title;
    i64 projectId = 0, responsibleId = 0;
    std::vector<i64> executors, tags;
    std::vector<std::wstring> newTags, newPeople;
    bool newResponsible = false;  // newPeople[0] becomes the responsible person
    int effort = 0;
    Date due, start;
    std::wstring time;
    bool repeat = false;
    RecRule rule;
    std::vector<QaToken> tokens;
};

QuickAdd parseQuickAdd(std::wstring_view text, const QuickAddCtx& ctx);
int weekdayFromWord(std::wstring_view w);  // -1 if not a weekday name (ru/en)

}  // namespace zn
