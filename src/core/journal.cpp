#include "core/journal.h"

#include "core/date.h"
#include "core/i18n.h"
#include "core/markdown.h"
#include "core/text.h"

namespace zn {

std::wstring fieldLabel(const std::wstring& k) {
    static const std::pair<const wchar_t*, S> map[] = {
        {L"title", S::FieldTitle}, {L"description", S::FieldDescription}, {L"due", S::FieldDue}, {L"start", S::FieldStart},
        {L"time", S::FieldTime}, {L"effort", S::FieldEffort}, {L"project", S::FieldProject}, {L"tags", S::FieldTags},
        {L"milestone", S::FieldMilestone}, {L"waiting", S::FieldWaiting}, {L"status", S::ActStatus}, {L"body", S::FieldBody},
        {L"binding", S::FieldBinding}, {L"horizon", S::FieldHorizon}, {L"name", S::FieldName}, {L"key", S::FieldKey},
        {L"owner", S::FieldOwner}, {L"target", S::FieldTarget}, {L"personal", S::FieldPersonal}, {L"role", S::FieldRole},
        {L"assignment", S::FieldAssignment}, {L"color", S::FieldColor}, {L"contacts", S::FieldContacts},
        {L"planstatus", S::FieldPlanStatus},
    };
    for (auto& [key, s] : map) if (k == key) return tr(s);
    return k;
}

static std::wstring q(const std::wstring& s) { return L"«" + s + L"»"; }

static std::wstring changeText(const Change& c) {
    std::wstring f = fieldLabel(c.field);
    if (c.field == L"description" || c.field == L"body") return f;  // long text: field name only
    if (c.oldV.empty()) return f + L" " + q(c.newV);
    if (c.newV.empty()) return f + L" " + q(c.oldV) + L" → " + tr(S::None);
    return f + L" " + q(c.oldV) + L" → " + q(c.newV);
}

bool isKeyEvent(Action a) {
    switch (a) {
        case Action::Created: case Action::Status: case Action::Rescheduled: case Action::Approved: case Action::Returned:
        case Action::Completed: case Action::Reopened: case Action::Deleted: case Action::ToTask:
            return true;
        default: return false;
    }
}

std::wstring activityText(const Activity& a, bool md) {
    std::wstring phrase;
    const Change* c0 = a.changes.empty() ? nullptr : &a.changes[0];
    auto first = [&]() { return c0 ? c0->newV : std::wstring(); };
    switch (a.action) {
        case Action::Created: {
            S s = S::ActTaskCreated;
            switch (a.entity) {
                case Entity::Project: s = S::ActProjectCreated; break;
                case Entity::Plan: s = S::ActPlanCreated; break;
                case Entity::Note: s = S::ActNoteCreated; break;
                case Entity::Connection: s = S::ActConnCreated; break;
                case Entity::Person: s = S::ActPersonCreated; break;
                default: break;
            }
            phrase = tr(s);
            break;
        }
        case Action::Updated: {
            for (size_t i = 0; i < a.changes.size(); ++i) {
                if (i) phrase += L"; ";
                phrase += changeText(a.changes[i]);
            }
            break;
        }
        case Action::Status:
            phrase = std::wstring(tr(S::ActStatus)) + (c0 ? L" " + q(c0->oldV) + L" → " + q(c0->newV) : L"");
            break;
        case Action::Rescheduled:
            phrase = std::wstring(tr(S::ActRescheduledFrom)) + L" " + (c0 && !c0->oldV.empty() ? c0->oldV : tr(S::NoDate)) +
                     L" " + tr(S::ActRescheduledTo) + L" " + (c0 && !c0->newV.empty() ? c0->newV : tr(S::NoDate));
            break;
        case Action::Assigned:
        case Action::Unassigned:
            phrase = std::wstring(tr(a.action == Action::Assigned ? S::ActAssigned : S::ActUnassigned)) + L" " +
                     (c0 ? c0->oldV + L" (" + c0->newV + L")" : L"");
            break;
        case Action::CheckAdded: phrase = std::wstring(tr(S::ActCheckAdded)) + L" " + q(first()); break;
        case Action::CheckDone: phrase = std::wstring(tr(S::ActCheckDone)) + L" " + q(first()); break;
        case Action::CheckUndone: phrase = std::wstring(tr(S::ActCheckUndone)) + L" " + q(first()); break;
        case Action::NoteAdded: phrase = std::wstring(tr(S::ActNoteAdded)) + (first().empty() ? L"" : L" " + q(first())); break;
        case Action::Approved: phrase = md ? L"**" + std::wstring(tr(S::ActApproved)) + L"**" : tr(S::ActApproved); break;
        case Action::Returned: phrase = tr(S::ActReturned); break;
        case Action::Completed: phrase = tr(S::ActCompleted); break;
        case Action::Reopened: phrase = tr(S::ActReopened); break;
        case Action::Deleted: phrase = tr(S::ActDeleted); break;
        case Action::Restored: phrase = tr(S::ActRestored); break;
        case Action::MemberAdded: phrase = std::wstring(tr(S::ActMemberAdded)) + L" " + first(); break;
        case Action::MemberRemoved: phrase = std::wstring(tr(S::ActMemberRemoved)) + L" " + first(); break;
        case Action::Linked: phrase = std::wstring(tr(S::ActLinked)) + L" " + first(); break;
        case Action::Unlinked: phrase = std::wstring(tr(S::ActUnlinked)) + L" " + first(); break;
        case Action::Archived: phrase = tr(S::ActArchived); break;
        case Action::ToTask: phrase = tr(S::ActToTask); break;
        case Action::Undone: phrase = std::wstring(tr(S::ActUndone)) + (first().empty() ? L"" : L": " + first()); break;
        case Action::Renamed: phrase = std::wstring(tr(S::ActRenamed)) + (c0 ? L" " + q(c0->oldV) + L" → " + q(c0->newV) : L""); break;
        case Action::RecurrenceSet: phrase = tr(S::ActRecurrence); break;
    }
    std::wstring title = md ? mdEscape(a.entityTitle) : a.entityTitle;
    return q(title) + L": " + phrase;
}

std::wstring mdEscape(std::wstring_view s, bool table) {
    std::wstring o;
    for (size_t i = 0; i < s.size(); ++i) {
        wchar_t c = s[i];
        if (c == L'\r') continue;
        if (c == L'\n') { o += table ? L" " : L"\n"; continue; }
        if (c == L'|' && table) { o += L"\\|"; continue; }
        if (c == L'*' || c == L'_' || c == L'`' || c == L'[' || c == L']' || c == L'\\') { o += L'\\'; o += c; continue; }
        if ((c == L'#' || c == L'>') && (i == 0 || s[i - 1] == L'\n')) { o += L'\\'; o += c; continue; }
        o += c;
    }
    return o;
}

static std::wstring periodText(const ProjectLogData& d) {
    if (!d.from.set() && !d.to.set()) return tr(S::AllTime);
    return dateNum(d.from) + L" - " + dateNum(d.to);
}

std::wstring renderProjectLog(const ProjectLogData& d) {
    std::wstring o;
    o += L"# " + mdEscape(d.title) + L": " + (d.allProjects ? tr(S::MdAllLog) : tr(S::MdProjectLog)) + L"\n\n";
    o += L"| | |\n|---|---|\n";
    o += L"| " + std::wstring(tr(S::MdPeriod)) + L" | " + periodText(d) + L" |\n";
    if (!d.allProjects) {
        if (!d.owner.empty()) o += L"| " + std::wstring(tr(S::MdOwner)) + L" | " + mdEscape(d.owner, true) + L" |\n";
        if (d.incMembers && !d.members.empty()) o += L"| " + std::wstring(tr(S::MdMembers)) + L" | " + mdEscape(d.members, true) + L" |\n";
        if (!d.links.empty()) o += L"| " + std::wstring(tr(S::MdLinks)) + L" | " + mdEscape(d.links, true) + L" |\n";
        if (!d.projectStatus.empty()) o += L"| " + std::wstring(tr(S::MdStatusLabel)) + L" | " + mdEscape(d.projectStatus, true) + L" |\n";
    }
    o += L"| " + std::wstring(tr(S::MdExported)) + L" | " + d.exportedAt + L", Zenithar " + d.appVersion + L" |\n\n";

    if (d.incSummary) {
        o += L"## " + std::wstring(tr(S::MdSummary)) + L"\n";
        o += L"- " + std::wstring(tr(S::MdTasksCount)) + L": " + std::to_wstring(d.tasksTotal) + L", " + tr(S::MdDoneCount) + L" " +
             std::to_wstring(d.tasksDone) + L", " + tr(S::MdInWork) + L" " + std::to_wstring(d.tasksActive) + L", " +
             tr(S::MdWaitingC) + L" " + std::to_wstring(d.tasksWaiting) + L", " + tr(S::MdOverdueC) + L" " +
             std::to_wstring(d.tasksOverdue) + L"\n";
        o += L"- " + std::wstring(tr(S::MdApprovals)) + L": " + std::to_wstring(d.approvals) + L", " + tr(S::MdReturns) + L": " +
             std::to_wstring(d.returns) + L"\n\n";
    }
    if (d.incTasks && !d.tasks.empty()) {
        o += L"## " + std::wstring(tr(S::MdTasksOn)) + L" " + dateNum(d.today) + L"\n";
        o += L"| " + std::wstring(tr(S::MdDue)) + L" | " + tr(S::MdTask) + L" | " + tr(S::MdStatus) + L" | " + tr(S::MdResp) +
             L" | " + tr(S::MdExecs) + L" |\n|---|---|---|---|---|\n";
        for (auto& t : d.tasks)
            o += L"| " + (t.due.set() ? dateNum(t.due) : std::wstring(L" ")) + L" | " + mdEscape(t.title, true) + L" | " +
                 mdEscape(t.status, true) + L" | " + mdEscape(t.responsible, true) + L" | " + mdEscape(t.executors, true) + L" |\n";
        o += L"\n";
    }
    if (d.incJournal) {
        o += L"## " + std::wstring(tr(S::MdJournal)) + L"\n";
        Date cur;
        bool any = false;
        for (auto& a : d.events) {
            if (d.keyOnly && !isKeyEvent(a.action)) continue;
            if (!(a.localDate == cur)) {
                cur = a.localDate;
                o += L"\n### " + dateHeading(cur) + L"\n";
            }
            any = true;
            std::wstring line = L"- " + fromUtf8(localTimeOfUtc(a.ts)) + L" · " + activityText(a, true) + L".";
            if (!a.actorName.empty()) {
                S who = a.action == Action::Approved ? S::MdApprovedBy : S::MdDidBy;
                line += L" " + std::wstring(tr(who)) + L": " + mdEscape(a.actorName) + L".";
            }
            if (!a.responsibleName.empty()) line += L" " + std::wstring(tr(S::MdRespBy)) + L": " + mdEscape(a.responsibleName) + L".";
            if (!a.comment.empty()) line += L" " + std::wstring(tr(S::MdComment)) + L": «" + mdEscape(a.comment, true) + L"».";
            o += line + L"\n";
        }
        if (!any) o += std::wstring(tr(S::JournalEmpty)) + L"\n";
        o += L"\n";
    }
    if (d.incPlan && !d.plan.empty()) {
        o += L"## " + std::wstring(tr(S::MdPlan)) + L"\n";
        for (auto& p : d.plan)
            o += std::wstring(p.level * 2, L' ') + L"- [" + (p.done ? L"x" : L" ") + L"] " + mdEscape(p.title) +
                 (p.meta.empty() ? L"" : L" (" + p.meta + L")") + L"\n";
        o += L"\n";
    }
    if (d.incNotes && !d.notes.empty()) {
        o += L"## " + std::wstring(tr(S::MdNotes)) + L"\n";
        for (auto& n : d.notes) {
            o += L"\n### " + (n.date.set() ? dateNum(n.date) : std::wstring()) + (n.context.empty() ? L"" : L" · " + n.context) +
                 (n.title.empty() ? L"" : L" · " + mdEscape(n.title)) + L"\n";
            o += n.body + L"\n";
        }
    }
    return o;
}

std::wstring renderNotes(const std::wstring& title, const std::wstring& subtitle, const std::vector<MdNoteItem>& notes) {
    std::wstring o = L"# " + mdEscape(title) + L"\n\n";
    if (!subtitle.empty()) o += subtitle + L"\n\n";
    for (auto& n : notes) {
        o += L"## " + (n.title.empty() ? firstLine(mdPlain(n.body), 60) : mdEscape(n.title)) + L"\n";
        std::wstring meta = (n.date.set() ? dateNum(n.date) : std::wstring());
        if (!n.context.empty()) meta += (meta.empty() ? L"" : L" · ") + n.context;
        if (!meta.empty()) o += L"_" + meta + L"_\n\n";
        o += n.body + L"\n\n";
    }
    return o;
}

std::wstring renderDiary(const std::wstring& title, const std::wstring& subtitle, const std::vector<MdDiaryItem>& items) {
    std::wstring o = L"# " + mdEscape(title) + L"\n\n";
    if (!subtitle.empty()) o += subtitle + L"\n\n";
    Date last;
    for (auto& e : items) {
        if (e.date != last) {
            last = e.date;
            o += L"## " + dateHeading(e.date) + L"\n\n";
        }
        std::wstring head;
        if (!e.time.empty()) head = e.time;
        if (!e.title.empty()) head += (head.empty() ? L"" : L" · ") + mdEscape(e.title);
        if (e.favorite) head += L" ★";
        if (!head.empty()) o += L"### " + head + L"\n\n";
        if (!e.mood.empty()) o += L"_" + e.mood + L"_\n\n";
        std::wstring body = e.body;
        while (!body.empty() && (body.back() == L'\n' || body.back() == L' ')) body.pop_back();
        if (!body.empty()) o += body + L"\n\n";
    }
    return o;
}

}  // namespace zn
