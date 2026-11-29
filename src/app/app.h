#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/filter.h"
#include "core/holidays.h"
#include "core/i18n.h"
#include "core/text.h"
#include "services/backup.h"
#include "services/store.h"
#include "services/vault.h"
#include "ui/ui.h"

namespace zn {

using ui::Rect;
using ui::Color;
using ui::Font;
using ui::Align;
using ui::Id;
using ui::makeId;

class App;

// Drag payload kinds inside the window (ADR-0002).
enum DragKind { DragTask = 1, DragNote, DragProject, DragPlan, DragCheck, DragStatus, DragTag, DragPerson, DragView };

struct Dialog {
    virtual ~Dialog() = default;
    virtual float width() const { return 520; }
    virtual float height(App& a) const = 0;
    virtual void draw(App& a, ui::Ctx& c, const Rect& r) = 0;
    bool done = false;
};

enum class Page { Calendar = 0, Day, Task, Tasks, Notes, Projects, Project, Planning, Connection, People, Person, Journal, Settings, Trash, Diary };
struct Nav {
    Page page = Page::Calendar;
    i64 id = 0;
    Date date;
    int tab = 0;
    bool operator==(const Nav& o) const { return page == o.page && id == o.id && date == o.date && tab == o.tab; }
};

enum class Screen { FirstRun, Unlock, Main };

struct Toast {
    std::wstring text;
    bool undo = false, error = false;
    double until = 0;
    std::wstring actionLabel;
    std::function<void()> action;
};

// ADR-0013: every setting has a key and a default in one place.
struct Prefs {
    int lang = 0;
    int fdow = 0;
    int time24 = 1;
    int noProjectPersonal = 1;
    int openAt = 0;              // 0 current month, 1 last viewed, 2 today's page
    // home screen
    int leftWidget = 1;          // 0 hidden, 1 month ahead, 2 focus, 3 day notes, 4 no date
    int rightWidget = 2;
    int leftW = 300, rightW = 292;
    int leftCollapsed = 0, rightCollapsed = 0;
    int horizon = 30;
    int monthGroup = 0;          // 0 week, 1 project, 2 person, 3 day
    int focusSize = 10;
    int focusHorizon = 14;
    int focusOrder = 0;          // 0 importance-due-effort, 1 due-importance-effort, 2 effort-importance-due
    int overdueFirst = 1;
    int leftIgnoreFilter = 0, rightIgnoreFilter = 0;
    int keepFilter = 1;
    // calendar
    int calView = 0;             // 0 month, 1 week, 2 day
    int sixWeeks = 1;
    int weekNumbers = 0;
    int shadeWeekends = 1;
    int holidaysOff = 1;
    int completed = 1;           // 0 show, 1 dim, 2 hide
    int maxChips = 0;            // 0 auto
    int chipColor = 1, chipStatus = 1, chipTime = 1, chipAvatar = 1, chipImportance = 1, chipTags = 0;
    int shadeProject = 1;
    std::string holidays = "US,CZ";
    // brief card and task page
    int cardProject = 1, cardStatus = 1, cardImportance = 1, cardEffort = 1, cardDates = 1, cardPeople = 1, cardTags = 1,
        cardChecklist = 1, cardDesc = 1, cardNotes = 1;
    int blkDescription = 1, blkChecklist = 1, blkNotes = 1, blkPeople = 1, blkApproval = 1, blkPlan = 1, blkHistory = 1;
    // notes
    int noteCell = 1;            // 0 small, 1 medium, 2 large
    int noteRow = 110;
    int noteDefaultColor = -1;
    int noteFooter = 1, noteDates = 1;
    int noteSort = 0;
    int noteGrid = 1;
    // side menu
    int menuTasks = 1, menuNotes = 1, menuProjects = 1, menuPlanning = 1, menuPeople = 1, menuJournal = 1, menuDiary = 1;
    int compactMenu = 0;
    // look
    int density = 1;
    int uiScale = 100;
    int accent = 0;              // palette index
    int animations = 1;
    // security and data
    int autolockMin = 10;
    int hideCapture = 0;
    int autoBackup = 1;
    int exportReminder = 1;
    int todaySummary = 1;
    int statusAfterApproval = 0;
};

// Cached data for the visible calendar range; reloaded when the store revision or the range changes.
struct RangeCache {
    int rev = -1;
    Date from, to;
    std::string filterKey;
    std::vector<Task> tasks;
    std::vector<Holiday> holidays;
    std::unordered_map<int, int> noteCount;  // date key -> day notes
};

struct NoteGridState {
    i64 resizing = 0;
    int resizeW = 1, resizeH = 1;
    std::unordered_map<i64, Rect> shown;  // animated rects
};

class App {
public:
    bool init(HWND hwnd);
    void shutdown();
    void frame();
    void onActivity() { lastInput = ctx.time; }
    void onTimer();
    void onSessionLock();
    void afterOpen();          // workspace opened or replaced by an import
    float uiScale() const { return prefs.uiScale / 100.0f; }
    bool maximized = false;

    HWND hwnd = nullptr;
    ui::Gfx gfx;
    ui::Ctx ctx{gfx};
    Vault vault;
    Store st;
    Prefs prefs;
    Filter filter;
    Screen screen = Screen::FirstRun;
    double lastInput = 0;
    Date today;

    // navigation
    Nav nav;
    std::vector<Nav> backStack, fwdStack;
    void go(Nav n, bool push = true);
    void goBack();
    void goForward();
    void openTask(i64 id);
    void openProject(i64 id, int tab = 0);
    void openDay(Date d);
    void openPerson(i64 id);
    void openConnection(i64 id);

    // dialogs, toasts, overlays
    std::unique_ptr<Dialog> dialog;
    double dialogOpenedAt = 0;
    void showDialog(std::unique_ptr<Dialog> d);
    Toast toast;
    void showToast(const std::wstring& text, bool undoable = false, bool error = false);
    void showToastAction(const std::wstring& text, const std::wstring& label, std::function<void()> fn);
    std::vector<std::function<void()>> overlays;  // drawn above the page (layer 5), e.g. the task brief card
    bool inFrame = false;
    std::function<void()> deferred;
    std::function<void()> flushEdits;   // pages with pending text edits save them before leaving

    // task brief card (level 2 of detail, ADR-0006)
    i64 briefTask = 0;
    Rect briefAnchor{};
    double briefOpenedAt = 0;
    void openBrief(i64 taskId, const Rect& anchor);

    // shared caches
    RangeCache cal;
    int planRev = -1;

    // UI state per page
    Date calAnchor;              // month or week shown
    Date selectedDay;
    i64 hoverTaskId = 0;         // task under the pointer last frame, highlighted everywhere
    i64 hoverNext = 0;
    float briefH = 320;
    std::wstring dragLabel;      // ghost shown while dragging
    Color dragColor{};
    i64 activeView = 0;
    std::wstring searchText;
    bool searchOpen = false;
    std::vector<std::pair<int, i64>> recent;  // (page, id) recently opened

    // prefs
    void loadPrefs();
    void savePrefs();
    void applyLook();
    std::vector<std::string> holidayList() const;
    std::vector<i64> connProjects() const;
    FocusOptions focusOptions() const;

    // actions used across screens
    void newTask(Date d, i64 projectId = 0, i64 planItemId = 0, const std::wstring& title = L"");
    void newNote(i64 taskId, i64 projectId, Date d);
    void editNote(i64 id);
    void setTaskStatus(i64 taskId, i64 statusId);
    void taskMenu(i64 taskId, float x, float y);
    void handleTaskMenu();
    void doUndo();
    void doRedo();
    void lock();
    void exportAll();
    void importData();
    void createShortcut(bool desktop);          // desktop or Start menu (user Programs folder)
    std::wstring shortcutPath(bool desktop) const;
    int shortcutState(bool desktop) const;      // 0 none, 1 points to this exe, 2 points elsewhere
    void openFolder(const std::wstring& dir);
    void showInFolder(const std::wstring& file);
    std::wstring pickSave(const std::wstring& defName, const wchar_t* filterName, const wchar_t* ext);
    std::wstring pickOpen(const wchar_t* filterName, const wchar_t* ext);
    void exportProjectMd(i64 projectId);
    void exportNotesMd(const std::vector<Note>& notes, const std::wstring& title);
    void exportIcs();
    void quickAdd(Date d, i64 projectId);
    void newDiaryEntry(Date d);
    void createDemo();
    void removeDemo();

    // lookups and formatting
    Color projectColor(i64 projectId) const;
    Color statusColor(i64 statusId) const;
    Color personColor(i64 personId) const;
    std::wstring personInitials(i64 personId) const;
    Color importanceColor(int level) const;
    std::wstring importanceName(int level) const;
    std::wstring effortName(int e) const;
    std::wstring roleName(Role r) const;
    std::wstring timeText(const std::wstring& hhmm) const;
    std::wstring dueText(const Task& t) const;
    bool isPersonalTask(const Task& t) const;
    std::vector<ui::DropItem> projectItems(bool withNone) const;
    std::vector<ui::DropItem> statusItems() const;
    std::vector<ui::DropItem> personItems(bool withNone) const;

    // pending task-menu state
    i64 menuTaskId = 0;

    // PIN screen
    std::wstring pin, pinMsg;
    bool unlockKeepsNav = false;
    double shakeAt = -10;
    // first run
    std::wstring firstName;

private:
    void drawTitleBar(const Rect& r);
    void drawSidebar(const Rect& r);
    void drawPage(const Rect& r);
    void drawToast();
    void drawDialog();
    void drawOverlays();
    void drawUnlock(const Rect& r);
    void drawFirstRun(const Rect& r);
    void handleShortcuts();
    void drawBrief();
};

// ---------------------------------------------------------------- screens (one file each)
void drawCalendarPage(App& a, const Rect& r);
void drawDayPage(App& a, const Rect& r);
void drawTaskPage(App& a, const Rect& r);
void drawTasksPage(App& a, const Rect& r);
void drawNotesPage(App& a, const Rect& r);
void drawProjectsPage(App& a, const Rect& r);
void drawProjectPage(App& a, const Rect& r);
void drawPlanningPage(App& a, const Rect& r);
void drawConnectionPage(App& a, const Rect& r);
void drawPeoplePage(App& a, const Rect& r);
void drawPersonPage(App& a, const Rect& r);
void drawJournalPage(App& a, const Rect& r);
void drawSettingsPage(App& a, const Rect& r);
void drawTrashPage(App& a, const Rect& r);
void drawDiaryPage(App& a, const Rect& r);
void drawSearch(App& a);

// ---------------------------------------------------------------- shared components (common.cpp)
void drawEmpty(App& a, const Rect& r, Icon icon, const std::wstring& title, const std::wstring& hint);
void pageHeader(App& a, const Rect& r, const std::wstring& title, const std::wstring& subtitle = L"");
// Filter bar used by calendar and tasks pages; returns the height used.
float drawFilterBar(App& a, const Rect& r, Filter& f, bool withViews, int viewScope);
// One task row (side panels, lists). Returns true when clicked (opens brief); double click opens the page.
void drawTaskRow(App& a, const Rect& r, const Task& t, Id id, bool showDate, bool showProject = true, const std::wstring& reason = L"");
void drawTaskChip(App& a, const Rect& r, const Task& t, Id id, bool dimmed);
// click opens the brief card, double click the page, right click the menu, drag reschedules
void taskInteractions(App& a, const Rect& r, const Task& t, Id id, bool over);
void drawPersonChipLine(App& a, float x, float cy, i64 personId, const std::wstring& extra = L"");
// Note grid with resize and reorder (ADR-0009); returns content height.
float drawNoteGrid(App& a, const Rect& view, std::vector<Note>& notes, NoteGridState& gs, Id gridId, bool allowReorder);
float noteCardHeightForText(App& a, const Note& n, float w);
void drawProjectDot(App& a, float cx, float cy, i64 projectId, float r = 4);
std::wstring projectLabel(App& a, i64 projectId);
void drawHistory(App& a, const Rect& r, const std::vector<Activity>& acts, float& y, bool withDate);
std::wstring activityLine(App& a, const Activity& x);
// Plan editor list used by project and connection pages; returns content height.
float drawPlanList(App& a, const Rect& r, i64 projectId, i64 connectionId, float scrollOff);
// Map of connections (graph)
void drawLinksMap(App& a, const Rect& r);

// Multi-select popups: applies toggles taken from the popup owned by id; returns true when sel changed.
bool takeMulti(App& a, Id id, const std::vector<i64>& ids, std::vector<i64>& sel);
bool takeMultiInt(App& a, Id id, const std::vector<int>& ids, std::vector<int>& sel);
std::vector<ui::DropItem> peopleDrop(App& a, const std::vector<i64>& checked, std::vector<i64>& ids, bool withArchived = false);
std::vector<ui::DropItem> projectsDrop(App& a, const std::vector<i64>& checked, std::vector<i64>& ids, bool withNone);
std::vector<ui::DropItem> tagsDrop(App& a, const std::vector<i64>& checked, std::vector<i64>& ids);
// Small pill button used in toolbars; returns true when clicked.
bool pill(App& a, Id id, const Rect& r, const std::wstring& text, Icon icon, bool active, int count = 0);
float pillWidth(App& a, const std::wstring& text, Icon icon, int count = 0);
// Task data loaded for the brief card and the task page.
void drawDragGhost(App& a);
void toggleTaskDone(App& a, const Task& t);
std::wstring statusLabel(App& a, const Task& t);
std::vector<Note> notesFor(App& a, i64 taskId, i64 projectId, Date day);
void drawNoteMini(App& a, const Rect& r, const Note& n, Id id);
float noteMiniHeight(App& a, const Note& n, float w);
Icon projectIcon(App& a, i64 projectId);
std::wstring planStatusName(PlanStatus s);
std::wstring horizonName(Horizon h);
std::wstring projectStatusName(ProjectStatus s);
Color planStatusColor(PlanStatus s);
std::wstring catName(StatusCat c);

// ---------------------------------------------------------------- dialogs (dialogs.cpp)
std::unique_ptr<Dialog> makeQuickAddDialog(App& a, Date d, i64 projectId, i64 planItemId, const std::wstring& title);
std::unique_ptr<Dialog> makeNoteDialog(App& a, const Note& n, bool isNew);
std::unique_ptr<Dialog> makeProjectDialog(App& a, const Project* edit);
std::unique_ptr<Dialog> makePersonDialog(App& a, const Person* edit);
std::unique_ptr<Dialog> makeConnectionDialog(App& a, const Connection* edit, i64 withProject, i64 withProject2 = 0);
std::unique_ptr<Dialog> makeConfirmDialog(const std::wstring& title, const std::wstring& text, const std::wstring& action,
                                          std::function<void(App&)> onConfirm, bool danger = true);
std::unique_ptr<Dialog> makeApproveDialog(App& a, i64 taskId, bool approve);
std::unique_ptr<Dialog> makeDoneByDialog(App& a, i64 taskId, i64 statusId);
enum class PinMode { Set, Change, Remove };
std::unique_ptr<Dialog> makePinDialog(App& a, PinMode mode);
std::unique_ptr<Dialog> makeExportDialog(App& a);
std::unique_ptr<Dialog> makeImportDialog(App& a, const std::wstring& path, BackupMode mode);
std::unique_ptr<Dialog> makeMdExportDialog(App& a, i64 projectId);
std::unique_ptr<Dialog> makeIcsDialog(App& a);
std::unique_ptr<Dialog> makeRepeatDialog(App& a, i64 taskId);
std::unique_ptr<Dialog> makeTextDialog(const std::wstring& title, const std::wstring& placeholder, const std::wstring& initial,
                                       std::function<void(App&, const std::wstring&)> onOk);
std::unique_ptr<Dialog> makeKeysDialog();

constexpr const char* kAppVersion = "0.2.0";

}  // namespace zn
