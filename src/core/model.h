#pragma once
// Domain model (ADR-0004). Plain structs, no Windows, no SQLite.
#include <string>
#include <vector>

#include "core/base.h"
#include "core/date.h"

namespace zn {

enum class Icon : int {
    None = 0,
    // interface
    Plus, Minus, Close, Check, ChevLeft, ChevRight, ChevDown, ChevUp, ChevsLeft, ChevsRight, Search, Lock, Unlock,
    Sliders, Grid, List, Tag, Calendar, Trash, Pencil, Eye, EyeOff, Upload, Download, ArrowUp, ArrowDown, ArrowLeft,
    ArrowRight, Dots, WinMin, WinMax, WinRestore, WinClose, Shield, Info, Folder, Key, Clock, Archive, Monitor,
    Note, Flag, Diamond, Link, History, Filter, Grip, Resize, Approve, Return, Pin, Columns, Checklist, Plan,
    FileMd, Graph, Inbox, Copy, Repeat, Star, Users, User, Home, Target, Briefcase, Building, Hammer, Truck, Laptop,
    Heart, Book, Globe, Megaphone, Film, Music, Leaf, Sparkle, Coins, Cart, Plane, Wrench, Box, Phone, Bolt, Camera,
    Pulse, Feather,
    Count
};

enum class StatusCat : int { Todo = 0, Active, Waiting, Review, Done, Cancelled };
inline bool isClosed(StatusCat c) { return c == StatusCat::Done || c == StatusCat::Cancelled; }

enum class Role : int { Responsible = 0, Executor, Approver, Observer };
enum class ProjectStatus : int { Active = 0, Paused, Completed, Archived };
enum class PlanStatus : int { Idea = 0, Planned, InWork, Done, Dropped };
enum class Horizon : int { None = 0, Month, Quarter, Year, Someday };

// Journal (ADR-0011)
enum class Entity : int { Task = 0, Project, Plan, Note, Connection, Person, Settings, Diary };
enum class Action : int {
    Created = 0, Updated, Status, Rescheduled, Assigned, Unassigned, CheckAdded, CheckDone, NoteAdded, Approved,
    Returned, Completed, Reopened, Deleted, Restored, MemberAdded, MemberRemoved, Linked, Unlinked, Archived,
    ToTask, Undone, CheckUndone, Renamed, RecurrenceSet
};

struct Person {
    i64 id = 0;
    std::string uuid;
    std::wstring name, initials, title, contacts, note;
    int color = 0;
    bool isMe = false, archived = false;
};

struct Project {
    i64 id = 0;
    std::string uuid;
    std::wstring name, key, description;
    int color = 0;
    Icon icon = Icon::Folder;
    ProjectStatus status = ProjectStatus::Active;
    bool personal = false;
    Date start, target;
    i64 ownerId = 0;
    double mapX = 0, mapY = 0;
    bool hasMap = false;
    double sort = 0;
    bool deleted = false;
};

struct Connection {
    i64 id = 0;
    std::string uuid;
    std::wstring name, description;
    int color = 0;
    bool archived = false, deleted = false;
    std::vector<i64> projects;
};

struct TaskStatus {
    i64 id = 0;
    std::string uuid;
    std::wstring name;
    int color = 0;
    StatusCat cat = StatusCat::Todo;
    double sort = 0;
    bool isDefault = false, archived = false;
};

struct Tag {
    i64 id = 0;
    std::string uuid;
    std::wstring name;
    int color = 0;
    int importance = 0;  // 0 none, 1 low, 3 high, 4 critical (ADR-0004)
    double sort = 0;
    bool archived = false;
};

struct PlanItem {
    i64 id = 0;
    std::string uuid;
    i64 projectId = 0, connectionId = 0, parentId = 0;
    std::wstring title, body;
    PlanStatus status = PlanStatus::Idea;
    Horizon horizon = Horizon::None;
    Date target;
    double sort = 0;
    int tasksDone = 0, tasksTotal = 0;  // computed
};

struct TaskPerson {
    i64 personId = 0;
    Role role = Role::Executor;
    std::wstring assignment;
    double sort = 0;
};

struct ChecklistItem {
    i64 id = 0, taskId = 0;
    std::wstring title;
    bool done = false;
    i64 personId = 0;
    Date due;
    double sort = 0;
};

struct Task {
    i64 id = 0;
    std::string uuid;
    i64 projectId = 0;
    std::wstring title, description;
    i64 statusId = 0;
    int effort = 0;
    Date start, due;
    std::wstring dueTime;  // "HH:MM" or empty
    bool milestone = false;
    std::wstring waitingFor;
    i64 planItemId = 0, recurrenceId = 0;
    double sort = 0;
    std::string completedAt, createdAt, updatedAt;
    bool deleted = false;
    // joined for display
    StatusCat cat = StatusCat::Todo;
    i64 responsibleId = 0;
    int importance = 2;
    int checkDone = 0, checkTotal = 0, notes = 0;
    std::vector<i64> tags;
    std::vector<i64> executors;
    bool virtualRepeat = false;  // future repeat drawn dashed, not stored (ADR-0020)

    bool closed() const { return isClosed(cat); }
    bool overdue(const Date& today) const { return due.set() && due < today && !closed(); }
    Date first() const { return start.set() ? start : due; }
};

struct Approval {
    i64 id = 0, taskId = 0, personId = 0;
    int decision = 0;  // 0 approved, 1 returned
    std::wstring comment;
    std::string createdAt;
};

struct Note {
    i64 id = 0;
    std::string uuid;
    std::wstring title, body;
    int color = -1;
    i64 taskId = 0, projectId = 0;
    Date date;
    bool pinned = false;
    int gw = 1, gh = 2;
    double order = 0;
    std::string createdAt, updatedAt;
    bool deleted = false;
    std::vector<i64> people, tags;
};

struct Change {
    std::wstring field, oldV, newV;
};

struct Activity {
    i64 id = 0;
    std::string ts;
    Date localDate;
    i64 projectId = 0, connectionId = 0;
    Entity entity = Entity::Task;
    i64 entityId = 0;
    std::string entityUuid;
    std::wstring entityTitle;
    Action action = Action::Updated;
    i64 actorId = 0;
    std::wstring actorName, responsibleName, executors;
    std::vector<Change> changes;
    std::wstring comment;
};

// Recurrence rule (ADR-0020)
enum class Freq : int { Day = 0, Week, Month, Year };
struct RecRule {
    Freq freq = Freq::Week;
    int interval = 1;
    unsigned weekdays = 0;   // bit i = weekday i (0 = Monday), for Freq::Week
    int monthDay = 0;        // 1..31, -1 = last day; for Freq::Month (0 = use nth weekday)
    int nth = 0;             // 1..4, -1 = last; with nthWeekday
    int nthWeekday = 0;
    Date until;
    int count = 0;           // 0 = unlimited
};

struct Recurrence {
    i64 id = 0;
    std::string uuid;
    RecRule rule;
    Date start;
    Date generatedUntil;
    // template
    i64 projectId = 0;
    std::wstring title, description;
    int effort = 0;
    std::wstring dueTime;
    std::vector<TaskPerson> people;
    std::vector<i64> tags;
    std::vector<std::wstring> checklist;
};

// Personal diary of the owner (ADR-0021): not linked to anything, not written to the journal.
struct DiaryEntry {
    i64 id = 0;
    std::string uuid;
    Date date;
    std::wstring title, body;
    int mood = 0;            // 0 none, 1 hard ... 5 great
    bool favorite = false;
    std::string createdAt, updatedAt;
    bool deleted = false;
};

struct SavedView {
    i64 id = 0;
    std::string uuid;
    std::wstring name;
    int scope = 0;
    std::string payload;
    double sort = 0;
};

std::string newUuidBytes();       // 16 raw bytes, UUIDv7 layout
std::string uuidHex(const std::string& raw);

}  // namespace zn
