#pragma once
// Data folder, encryption key and PIN (ADR-0005, ADR-0014).
#include <string>

#include "crypto/crypto.h"
#include "services/store.h"
#include "storage/sqlite.h"

namespace zn {

struct DataLocation {
    std::wstring dir;        // ...\Zenithar Data
    bool portable = true;    // next to the exe
};

DataLocation resolveDataLocation();
std::wstring exeDirectory();
std::wstring exePath();
bool ensureDir(const std::wstring& dir);
bool fileExists(const std::wstring& path);
bool writeFileAtomic(const std::wstring& path, const Bytes& data);
bool readFile(const std::wstring& path, Bytes& out);
bool writeTextUtf8(const std::wstring& path, const std::wstring& text);   // no BOM, LF kept as is

class Vault {
public:
    Vault();
    ~Vault();
    Status init(const std::wstring& dirOverride = {});   // override: tests
    const DataLocation& location() const { return loc_; }
    std::wstring workspacePath() const { return loc_.dir + L"\\workspace.zndb"; }
    std::wstring backupsDir() const { return loc_.dir + L"\\Backups"; }
    std::wstring exportsDir() const { return loc_.dir + L"\\Exports"; }
    bool workspaceExists() const;

    // local.db key-value (per computer, not encrypted, never secrets in clear)
    std::string kv(const std::string& key, const std::string& def = {});
    std::string kvConst(const std::string& key) const;
    void setKv(const std::string& key, const std::string& value);
    Bytes kvBlob(const std::string& key);
    void setKvBlob(const std::string& key, const Bytes& v);

    bool hasPin();
    int throttleSeconds();
    static bool validPin(const std::wstring& pin);

    Status createWorkspace(Store& st, const std::wstring& ownerName);
    Status openWorkspace(Store& st, const std::wstring& pin);
    Status setPin(const std::wstring& pin);      // workspace must be open (key in memory)
    Status removePin();
    bool checkPin(const std::wstring& pin);
    void forgetKey();
    bool haveKey() const { return haveKey_; }
    const crypto::Key& key() const { return key_; }

    // used by backup import: install a raw key, wrapped by DPAPI or with an existing PIN wrap
    Status installKey(const crypto::Key& k, const Bytes& pinWrap, const Bytes& pinSalt, const crypto::KdfParams& kdf, bool keepPin);
    void pinWrap(Bytes& blob, Bytes& salt, crypto::KdfParams& kdf);

private:
    Status unwrapWithPin(const std::wstring& pin, crypto::Key& out);
    DataLocation loc_;
    Db local_;
    crypto::Key key_{};
    bool haveKey_ = false;
};

std::wstring errorText(Ec e);

}  // namespace zn
