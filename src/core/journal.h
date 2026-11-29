#pragma once
// Human-readable journal sentences and Markdown export (ADR-0011). No Windows: tested on Linux.
#include <string>
#include <vector>

#include "core/model.h"

namespace zn {

std::wstring fieldLabel(const std::wstring& key);
std::wstring activityText(const Activity& a, bool markdown = false);   // "«Смета»: статус «В работе» → «На согласовании»"
bool isKeyEvent(Action a);

std::wstring mdEscape(std::wstring_view s, bool tableCell = false);

struct MdTaskRow { Date due; std::wstring title, status, responsible, executors; };
struct MdPlanRow { int level = 0; bool done = false; std::wstring title, meta; };
struct MdNoteItem { Date date; std::wstring context, title, body; };

struct ProjectLogData {
    std::wstring title;            // project name, or "all projects"
    bool allProjects = false;
    std::wstring owner, members, links, projectStatus;
    Date from, to;                 // not set = all time
    std::wstring exportedAt, appVersion;
    Date today;
    bool incSummary = true, incTasks = true, incJournal = true, incPlan = true, incNotes = false, incMembers = true;
    bool keyOnly = false;
    int tasksTotal = 0, tasksDone = 0, tasksActive = 0, tasksWaiting = 0, tasksOverdue = 0, approvals = 0, returns = 0;
    std::vector<MdTaskRow> tasks;
    std::vector<Activity> events;  // chronological
    std::vector<MdPlanRow> plan;
    std::vector<MdNoteItem> notes;
};

std::wstring renderProjectLog(const ProjectLogData& d);

// Diary export (ADR-0021): entries grouped by date, oldest first as given.
struct MdDiaryItem { Date date; std::wstring time, title, mood, body; bool favorite = false; };
std::wstring renderDiary(const std::wstring& title, const std::wstring& subtitle, const std::vector<MdDiaryItem>& items);
std::wstring renderNotes(const std::wstring& title, const std::wstring& subtitle, const std::vector<MdNoteItem>& notes);

}  // namespace zn
