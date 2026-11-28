// Windows-only tests (ADR-0019): key wrapping with DPAPI and PIN, backup roundtrip. Run natively or under Wine.
#ifdef _WIN32
#include <windows.h>

#include <string>

#include "core/text.h"
#include "runner.h"
#include "services/backup.h"
#include "services/vault.h"

using namespace zn;

static std::wstring freshDir(const wchar_t* name) {
    wchar_t buf[512];
    GetTempPathW(512, buf);
    std::wstring d = std::wstring(buf) + name + L"-" + std::to_wstring(GetTickCount64());
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

static int liveProjects(Store& st) {
    int n = 0;
    for (auto& p : st.projects) if (!p.deleted) ++n;
    return n;
}

TEST(vault_create_reopen_dpapi) {
    std::wstring dir = freshDir(L"zn-vault");
    {
        Vault v;
        CHECK(v.init(dir).ok());
        CHECK(!v.workspaceExists());
        Store st;
        CHECK(v.createWorkspace(st, L"Тест").ok());
        CHECK(v.workspaceExists());
        Project p;
        p.name = L"Проект";
        CHECK(st.createProject(p) > 0);
        st.close();
        v.forgetKey();
    }
    Vault v2;
    CHECK(v2.init(dir).ok());
    CHECK(!v2.hasPin());
    Store st2;
    CHECK(v2.openWorkspace(st2, L"").ok());
    CHECK(liveProjects(st2) == 1);
    CHECK(st2.personName(st2.meId()) == L"Тест");
    st2.close();
}

TEST(vault_pin_wrap_and_throttle) {
    std::wstring dir = freshDir(L"zn-pin");
    {
        Vault v;
        v.init(dir);
        Store st;
        CHECK(v.createWorkspace(st, L"Me").ok());
        CHECK(!Vault::validPin(L"12a4"));
        CHECK(Vault::validPin(L"1234"));
        CHECK(v.setPin(L"1234").ok());
        CHECK(v.hasPin());
        CHECK(v.checkPin(L"1234"));
        CHECK(!v.checkPin(L"4321"));
        st.close();
        v.forgetKey();
    }
    Vault v2;
    v2.init(dir);
    CHECK(v2.hasPin());
    Store st;
    Status bad = v2.openWorkspace(st, L"0000");
    CHECK(!bad.ok());
    CHECK(bad.code == Ec::WrongPin);
    CHECK(!st.isOpen());
    CHECK(v2.openWorkspace(st, L"1234").ok());
    CHECK(st.isOpen());
    CHECK(v2.removePin().ok());
    CHECK(!v2.hasPin());
    st.close();
    v2.forgetKey();
    Vault v3;
    v3.init(dir);
    Store st3;
    CHECK(v3.openWorkspace(st3, L"").ok());
    st3.close();
}

TEST(backup_password_roundtrip) {
    std::wstring dir = freshDir(L"zn-backup");
    Vault v;
    v.init(dir);
    Store st;
    CHECK(v.createWorkspace(st, L"Me").ok());
    Project p;
    p.name = L"Один";
    st.createProject(p);
    std::wstring path = dir + L"\\one.znbackup";
    CHECK(exportBackup(v, st, path, BackupMode::Password, L"секрет").ok());
    auto mode = backupMode(path);
    CHECK(mode.ok() && mode.value == BackupMode::Password);
    CHECK(!readBackupPreview(v, path, L"wrong").ok());
    auto pv = readBackupPreview(v, path, L"секрет");
    CHECK(pv.ok());
    CHECK(pv.value.projects == 1);
    p.name = L"Два";
    st.createProject(p);
    CHECK(liveProjects(st) == 2);
    CHECK(importBackup(v, st, path, L"секрет", false).ok());
    CHECK(st.isOpen());
    CHECK(liveProjects(st) == 1);
    // plain backup and a safety copy in Backups
    std::wstring plain = dir + L"\\plain.znbackup";
    CHECK(exportBackup(v, st, plain, BackupMode::Plain, L"").ok());
    auto pm = backupMode(plain);
    CHECK(pm.ok() && pm.value == BackupMode::Plain);
    CHECK(importBackup(v, st, plain, L"", false).ok());
    CHECK(liveProjects(st) == 1);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((v.backupsDir() + L"\\*.znbackup").c_str(), &fd);
    CHECK(h != INVALID_HANDLE_VALUE);
    if (h != INVALID_HANDLE_VALUE) FindClose(h);
    CHECK(autoBackup(v, st).ok());
    st.close();
}
#endif
