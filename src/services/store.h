#pragma once
// The only path that changes data (ADR-0017). Every change: one transaction = data + journal + search index.
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "core/filter.h"
#include "core/model.h"
#include "storage/sqlite.h"

namespace zn {

struct TaskQuery {
    Date from, to;                 // range on [start..due]; both unset = any date
    bool openOnly = false;
    bool hideClosed = false;       // same as openOnly, kept for calendar settings
    bool onlyNoDate = false;
    bool withDate = false;
    bool overdue = false;          // only overdue (due < today, open)
    Date today;
    const Filter* filter = nullptr;
    std::vector<i64> connProjects;
    bool personalNoProject = true;
    i64 projectId = -1;            // -1 any
    i64 planItemId = 0;
    i64 personId = 0;              // any role
    int personRole = -1;
    int limit = 0;
    bool includeDeleted = false;
};

struct NoteQuery {
    std::vector<i64> projects, tasks, people, tags;
    bool projectsIncludeTasks = true;
    Date from, to;                 // note_date range
    bool noDate = false;
    int types = 0;                 // bits: 1 sticker, 2 task, 4 project, 8 day; 0 = all
    std::wstring text;
    int sort = 0;                  // 0 manual, 1 updated, 2 created, 3 date
    bool peopleViaTask = true;
};

struct ActivityQuery {
    i64 projectId = -1;            // -1 any
    i64 connectionId = 0;
    bool byEntity = false;
    Entity entity = Entity::Task;
    i64 entityId = 0;
    Date from, to;                 // local dates, inclusive
    i64 actorId = 0;
    bool keyOnly = false;
    int limit = 0;
    bool desc = true;
};

struct DiaryQuery {
    Date from, to;                 // inclusive, unset = open
    std::wstring text;             // case-insensitive, title and body
    bool favoritesOnly = false;
    int mood = -1;                 // -1 any
    bool newestFirst = true;
};

struct DiaryStats {
    int entries = 0, days = 0, words = 0, streak = 0;
    Date first, last;
};

struct SearchHit {
    std::string kind;              // task, note, project, plan, person, connection
    i64 ref = 0;
    std::wstring title, snippet;
};

struct TrashItem {
    Entity entity = Entity::Task;
    i64 id = 0;
    std::wstring title;
    std::string deletedAt;
};

struct ProjectStats {
    int total = 0, done = 0, active = 0, waiting = 0, overdue = 0, open = 0;
    Date nextDue;
};

class Store {
public:
    Status open(const std::wstring& path, const u8* key, bool create);
    void close();
    bool isOpen() const { return db_.isOpen(); }
    Db& db() { return db_; }
    int rev() const { return rev_; }
    void touch() { ++rev_; }
    void seed(const std::wstring& ownerName);
    bool integrityOk();

    // reference data (small tables, fully cached)
    std::vector<Person> people;
    std::vector<Project> projects;
    std::vector<Connection> connections;
    std::vector<TaskStatus> statuses;
    std::vector<Tag> tags;
    void loadRefs();
    const Person* person(i64 id) const;
    const Project* project(i64 id) const;
    const Connection* connection(i64 id) const;
    const TaskStatus* status(i64 id) const;
    const Tag* tag(i64 id) const;
    i64 meId() const { return me_; }
    i64 defaultStatusId() const;
    i64 firstStatus(StatusCat c) const;
    i64 afterApprovalStatusId();
    std::wstring personName(i64 id) const;
    std::wstring projectName(i64 id) const;
    std::wstring statusName(i64 id) const;
    std::vector<i64> connectionsOf(i64 projectId) const;
    std::vector<i64> linkedProjects(i64 projectId) const;   // other projects sharing a connection

    // settings (workspace)
    std::string setting(const std::string& key, const std::string& def = {});
    int settingInt(const std::string& key, int def);
    void setSetting(const std::string& key, const std::string& value);
    void setSettingInt(const std::string& key, int v) { setSetting(key, std::to_string(v)); }
    void resetSettings(const std::string& prefix);

    // tasks
    std::vector<Task> queryTasks(const TaskQuery& q);
    bool getTask(i64 id, Task& t);
    std::vector<TaskPerson> taskPeople(i64 taskId);
    std::vector<ChecklistItem> checklist(i64 taskId);
    std::vector<Approval> approvals(i64 taskId);
    i64 createTask(Task t, std::vector<TaskPerson> people, const std::vector<std::wstring>& checks = {});
    void saveTask(const Task& before, const Task& after);
    void setStatus(i64 taskId, i64 statusId, i64 actorId = 0);
    void reschedule(i64 taskId, Date start, Date due);
    i64 duplicateTask(i64 taskId, Date start, Date due);
    void setPeople(i64 taskId, const std::vector<TaskPerson>& people);
    void setTaskTags(i64 taskId, const std::vector<i64>& tagIds);
    i64 addCheck(i64 taskId, const std::wstring& title, i64 personId = 0, Date due = {});
    void saveCheck(const ChecklistItem& before, const ChecklistItem& after);
    void toggleCheck(i64 checkId);
    void deleteCheck(i64 checkId);
    void moveCheck(i64 checkId, double sort);
    void approve(i64 taskId, i64 personId, bool approved, const std::wstring& comment);
    void deleteTask(i64 taskId);
    void restoreTask(i64 taskId);
    void moveTaskSort(i64 taskId, double sort);

    // recurrence (ADR-0020)
    bool getRecurrence(i64 id, Recurrence& r);
    i64 setRecurrence(i64 taskId, const RecRule& rule);   // creates or updates the rule from this task
    void clearRecurrence(i64 taskId, bool deleteFuture);
    void generateRecurrences(Date today, int horizonDays = 60);
    std::vector<Task> virtualRepeats(Date from, Date to, const TaskQuery& base);

    // notes
    std::vector<Note> queryNotes(const NoteQuery& q);
    bool getNote(i64 id, Note& n);
    i64 createNote(Note n);
    void saveNote(const Note& before, const Note& after);
    void setNoteGrid(i64 id, int w, int h);
    void moveNote(i64 id, double order);
    void toggleNoteCheck(i64 id, int srcLine);
    void deleteNote(i64 id);
    void restoreNote(i64 id);
    double noteOrderBefore(i64 beforeId);   // order value to insert before a note (0 = at the end)

    // projects
    i64 createProject(Project p, const std::vector<i64>& members = {});
    void saveProject(const Project& before, const Project& after);
    void deleteProject(i64 id);
    void restoreProject(i64 id);
    std::vector<std::pair<i64, std::wstring>> members(i64 projectId);
    void addMember(i64 projectId, i64 personId, const std::wstring& role = {});
    void removeMember(i64 projectId, i64 personId);
    void setMemberRole(i64 projectId, i64 personId, const std::wstring& role);
    ProjectStats projectStats(i64 projectId, Date today);
    void setProjectMap(i64 id, double x, double y, bool has);
    void moveProject(i64 id, double sort);

    // connections
    i64 createConnection(Connection c);
    void saveConnection(const Connection& before, const Connection& after);
    void deleteConnection(i64 id);
    void restoreConnection(i64 id);

    // strategic plan
    std::vector<PlanItem> planItems(i64 projectId, i64 connectionId);
    i64 createPlan(PlanItem p);
    void savePlan(const PlanItem& before, const PlanItem& after);
    void deletePlan(i64 id);
    void restorePlan(i64 id);
    void movePlan(i64 id, double sort, i64 parentId);
    i64 planToTask(i64 planId, Task t, std::vector<TaskPerson> people);

    // people
    i64 createPerson(Person p);
    void savePerson(const Person& before, const Person& after);
    bool personInUse(i64 id);
    void archivePerson(i64 id, bool archived);

    // statuses and tags (settings)
    i64 createStatus(TaskStatus s);
    void saveStatus(const TaskStatus& s);
    bool deleteStatus(i64 id);      // false if tasks use it
    void moveStatus(i64 id, double sort);
    i64 createTag(Tag t);
    void saveTag(const Tag& t);
    void deleteTag(i64 id);
    void mergeTag(i64 from, i64 into);
    void moveTag(i64 id, double sort);
    i64 findOrCreateTag(const std::wstring& name);

    // personal diary (ADR-0021)
    std::vector<DiaryEntry> diary(const DiaryQuery& q);
    bool getDiary(i64 id, DiaryEntry& e);
    i64 createDiary(DiaryEntry e);
    void saveDiary(const DiaryEntry& before, const DiaryEntry& after);
    void deleteDiary(i64 id);
    void restoreDiary(i64 id);
    std::vector<int> diaryDays(Date from, Date to);   // date keys with at least one entry
    DiaryStats diaryStats(Date today);

    // saved views
    std::vector<SavedView> views(int scope);
    i64 saveView(SavedView v);
    void deleteView(i64 id);

    // journal
    std::vector<Activity> activities(const ActivityQuery& q);
    int approvalsCount(i64 projectId, bool approved);

    // search
    std::vector<SearchHit> search(const std::wstring& text, int limit);

    // trash
    std::vector<TrashItem> trash();
    void purgeTrash(int days);
    void deleteForever(Entity e, i64 id);
    void emptyTrash();

    // undo (session only)
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void undo();
    void redo();
    void clearUndo() { undo_.clear(); redo_.clear(); }

    i64 actor = 0;  // who performs actions in the journal (owner by default)
    std::function<bool(int fromVersion)> beforeMigrate;   // called before a schema upgrade, e.g. to copy the file
    int migratedFrom = 0;              // schema version found before the last upgrade, 0 if none
    bool migrationCopied = false;      // beforeMigrate reported a successful copy

private:
    struct UndoEntry { std::function<void()> undo, redo; };
    void pushUndo(std::function<void()> u, std::function<void()> r);
    void log(Activity a, const std::string& coalesceKey = {});
    Activity taskActivity(const Task& t, Action a);
    void searchPut(const char* kind, i64 ref, const std::wstring& title, const std::wstring& body);
    void searchDel(const char* kind, i64 ref);
    void changed() { ++rev_; }
    void writeTaskRow(const Task& t);
    void writeTaskTags(i64 taskId, const std::vector<i64>& tags);
    void writeNoteLinks(const Note& n);
    std::wstring tagNames(const std::vector<i64>& ids) const;
    std::wstring dateText(Date d) const;
    void readTask(Stmt& s, Task& t);
    void addMemberRaw(i64 projectId, i64 personId, bool logIt);

    Db db_;
    int rev_ = 1;
    i64 me_ = 0;
    bool replaying_ = false;
    bool silent_ = false;   // generated repeats: no journal, no undo (ADR-0020)
    std::vector<UndoEntry> undo_, redo_;
};

std::wstring statusDefaultName(StatusCat c);

}  // namespace zn
