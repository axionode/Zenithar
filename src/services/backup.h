#pragma once
// ADR-0016: one .znbackup with the whole workspace (encrypted file + key) and all settings.
#include <string>

#include "services/vault.h"

namespace zn {

enum class BackupMode : u8 { Plain = 0, Password = 1, Dpapi = 2 };

struct BackupPreview {
    BackupMode mode = BackupMode::Plain;
    i64 created = 0;
    std::string appVersion;
    int projects = 0, tasks = 0, notes = 0, people = 0, diary = 0;
    bool hasPin = false;
};

Status exportBackup(Vault& v, Store& st, const std::wstring& path, BackupMode mode, const std::wstring& password);
Result<BackupMode> backupMode(const std::wstring& path);
Result<BackupPreview> readBackupPreview(Vault& v, const std::wstring& path, const std::wstring& password);
// Replaces everything. A safety copy of the current data is written to Backups first.
Status importBackup(Vault& v, Store& st, const std::wstring& path, const std::wstring& password, bool resetPin);
// On exit and once a day: DPAPI-protected, rotation 7 daily, 4 weekly, 12 monthly.
Status autoBackup(Vault& v, Store& st, const wchar_t* prefix = L"Zenithar-auto");

}  // namespace zn
