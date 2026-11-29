#include "services/vault.h"

#include <windows.h>
#include <shlobj.h>

#include <cstdio>

#include "core/i18n.h"
#include "core/text.h"
#include "storage/schema.h"

namespace zn {

// ---------------------------------------------------------------- files and folders

std::wstring exePath() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    return std::wstring(buf, n);
}

std::wstring exeDirectory() {
    std::wstring p = exePath();
    size_t k = p.find_last_of(L"\\/");
    return k == std::wstring::npos ? L"." : p.substr(0, k);
}

bool ensureDir(const std::wstring& dir) {
    if (CreateDirectoryW(dir.c_str(), nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

bool fileExists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

static bool canWriteIn(const std::wstring& dir) {
    if (!ensureDir(dir)) return false;
    std::wstring probe = dir + L"\\.write-test";
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

DataLocation resolveDataLocation() {
    DataLocation loc;
    std::wstring portable = exeDirectory() + L"\\Zenithar Data";
    if (canWriteIn(portable)) {
        loc.dir = portable;
        return loc;
    }
    PWSTR local = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
        loc.dir = std::wstring(local) + L"\\Zenithar";
        CoTaskMemFree(local);
    } else {
        loc.dir = portable;
    }
    ensureDir(loc.dir);
    loc.portable = false;
    return loc;
}

bool writeFileAtomic(const std::wstring& path, const Bytes& data) {
    std::wstring tmp = path + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    size_t off = 0;
    bool ok = true;
    while (off < data.size() && ok) {
        DWORD chunk = (DWORD)std::min<size_t>(data.size() - off, 1 << 24), done = 0;
        ok = WriteFile(h, data.data() + off, chunk, &done, nullptr) && done == chunk;
        off += done;
    }
    ok = ok && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok) { DeleteFileW(tmp.c_str()); return false; }
    return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

bool readFile(const std::wstring& path, Bytes& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    GetFileSizeEx(h, &sz);
    out.resize((size_t)sz.QuadPart);
    size_t off = 0;
    bool ok = true;
    while (off < out.size() && ok) {
        DWORD chunk = (DWORD)std::min<size_t>(out.size() - off, 1 << 24), done = 0;
        ok = ReadFile(h, out.data() + off, chunk, &done, nullptr) && done == chunk;
        off += done;
    }
    CloseHandle(h);
    return ok;
}

bool writeTextUtf8(const std::wstring& path, const std::wstring& text) {
    std::string s = toUtf8(text);
    return writeFileAtomic(path, Bytes(s.begin(), s.end()));
}

std::wstring errorText(Ec e) {
    switch (e) {
        case Ec::Ok: return {};
        case Ec::Io: return tr(S::ErrIo);
        case Ec::Corrupt: return tr(S::ErrCorrupt);
        case Ec::WrongPin: return tr(S::ErrWrongPin);
        case Ec::Throttled: return tr(S::ErrThrottled);
        case Ec::WrongPassword: return tr(S::ErrWrongPassword);
        case Ec::TooNew: return tr(S::ErrTooNew);
        case Ec::NotFound: return tr(S::ErrNotFound);
        case Ec::Invalid: return tr(S::ErrInvalid);
        case Ec::Crypto: return tr(S::ErrCrypto);
    }
    return {};
}

// ---------------------------------------------------------------- vault

static Bytes keyAad() {
    std::string s = "zenithar-workspace-key-v1";
    return Bytes(s.begin(), s.end());
}

Vault::Vault() { crypto::lockMemory(key_.data(), key_.size()); }
Vault::~Vault() {
    forgetKey();
    crypto::unlockMemory(key_.data(), key_.size());
    local_.close();
}

Status Vault::init(const std::wstring& dirOverride) {
    if (dirOverride.empty()) loc_ = resolveDataLocation();
    else { loc_.dir = dirOverride; loc_.portable = false; }
    if (!ensureDir(loc_.dir)) return Status::fail(Ec::Io, "data dir");
    ensureDir(backupsDir());
    ensureDir(exportsDir());
    Status st = local_.open(loc_.dir + L"\\local.db", nullptr, true);
    if (!st) return st;
    local_.exec(kLocalSchema);
    return {};
}

bool Vault::workspaceExists() const { return fileExists(workspacePath()) && !kvConst("wrap.mode").empty(); }

std::string Vault::kv(const std::string& key, const std::string& def) {
    Stmt s = local_.prep("SELECT value FROM kv WHERE key=?");
    s.bind(1, key);
    if (!s.step()) return def;
    return s.utf8(0);
}

std::string Vault::kvConst(const std::string& key) const { return const_cast<Vault*>(this)->kv(key); }

void Vault::setKv(const std::string& key, const std::string& value) {
    Stmt s = local_.prep("INSERT INTO kv(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    s.bind(1, key).bind(2, value).run();
}

Bytes Vault::kvBlob(const std::string& key) {
    Stmt s = local_.prep("SELECT value FROM kv WHERE key=?");
    s.bind(1, key);
    return s.step() ? s.blob(0) : Bytes();
}

void Vault::setKvBlob(const std::string& key, const Bytes& v) {
    Stmt s = local_.prep("INSERT INTO kv(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    s.bind(1, key).bindBlob(2, v.data(), v.size()).run();
}

bool Vault::hasPin() { return kv("wrap.mode") == "pin"; }

int Vault::throttleSeconds() {
    long long until = std::atoll(kv("pin.until", "0").c_str());
    long long left = until - unixNow();
    return left > 0 ? (int)left : 0;
}

bool Vault::validPin(const std::wstring& pin) {
    if (pin.size() != 4) return false;
    for (wchar_t c : pin) if (c < L'0' || c > L'9') return false;
    return true;
}

void Vault::forgetKey() {
    wipe(key_.data(), key_.size());
    haveKey_ = false;
}

Status Vault::createWorkspace(Store& st, const std::wstring& ownerName) {
    crypto::Key dek = crypto::randomKey();
    Bytes raw(dek.begin(), dek.end()), blob;
    bool ok = crypto::dpapiProtect(raw, blob);
    wipe(raw.data(), raw.size());
    if (!ok) { wipe(dek.data(), dek.size()); return Status::fail(Ec::Crypto, "dpapi"); }
    DeleteFileW(workspacePath().c_str());
    DeleteFileW((workspacePath() + L"-wal").c_str());
    DeleteFileW((workspacePath() + L"-shm").c_str());
    Status s = st.open(workspacePath(), dek.data(), true);
    if (!s) { wipe(dek.data(), dek.size()); return s; }
    st.seed(ownerName);
    setKv("wrap.mode", "dpapi");
    setKvBlob("wrap.blob", blob);
    key_ = dek;
    haveKey_ = true;
    wipe(dek.data(), dek.size());
    return {};
}

Status Vault::unwrapWithPin(const std::wstring& pin, crypto::Key& out) {
    if (!validPin(pin)) return Status::fail(Ec::WrongPin);
    Bytes salt = kvBlob("wrap.salt");
    crypto::KdfParams kp;
    std::string kdf = kv("wrap.kdf");
    if (!kdf.empty()) std::sscanf(kdf.c_str(), "%u,%u,%u", &kp.memKiB, &kp.passes, &kp.lanes);
    std::string p = toUtf8(pin);
    crypto::Key kek{};
    crypto::lockMemory(kek.data(), kek.size());
    bool ok = crypto::argon2id(p.data(), p.size(), salt.data(), salt.size(), kp, kek);
    wipe(p.data(), p.size());
    bool unwrapped = ok && crypto::unwrapKey(kek, kvBlob("wrap.blob"), keyAad(), out);
    wipe(kek.data(), kek.size());
    crypto::unlockMemory(kek.data(), kek.size());
    if (!ok) return Status::fail(Ec::Crypto, "argon2");
    return unwrapped ? Status{} : Status::fail(Ec::WrongPin);
}

Status Vault::openWorkspace(Store& st, const std::wstring& pin) {
    crypto::Key k{};
    if (hasPin()) {
        if (throttleSeconds() > 0) return Status::fail(Ec::Throttled);
        Status s = unwrapWithPin(pin, k);
        if (s.code == Ec::WrongPin) {
            // ADR-0014: 5 wrong -> 30 s, then every 3 more: 2 min, then 5 min
            int fails = std::atoi(kv("pin.fails", "0").c_str()) + 1;
            long long until = 0;
            if (fails >= 5) {
                int extra = fails - 5;
                int secs = extra == 0 ? 30 : (extra % 3 != 0 ? 0 : (extra / 3 == 1 ? 120 : 300));
                if (secs) until = unixNow() + secs;
            }
            setKv("pin.fails", std::to_string(fails));
            setKv("pin.until", std::to_string(until));
            return until ? Status::fail(Ec::Throttled) : s;
        }
        if (!s) return s;
        setKv("pin.fails", "0");
        setKv("pin.until", "0");
    } else {
        Bytes raw;
        if (!crypto::dpapiUnprotect(kvBlob("wrap.blob"), raw) || raw.size() != k.size()) {
            wipe(raw.data(), raw.size());
            return Status::fail(Ec::Crypto, "dpapi");
        }
        std::copy(raw.begin(), raw.end(), k.begin());
        wipe(raw.data(), raw.size());
    }
    // schema upgrades keep a copy of the encrypted file in Backups first (ADR-0021); same key, restorable by renaming
    // read with shared access like the backup export does: SQLite keeps the file open for writing
    st.beforeMigrate = [this](int from) {
        std::wstring dst = backupsDir() + L"\\workspace-v" + std::to_wstring(from) + L"-before-upgrade-" + fromUtf8(Date::today().iso()) + L".zndb";
        Bytes data;
        bool ok = readFile(workspacePath(), data) && !data.empty() && writeFileAtomic(dst, data);
        if (!data.empty()) wipe(data.data(), data.size());
        return ok;
    };
    Status os = st.open(workspacePath(), k.data(), false);
    if (!os) { wipe(k.data(), k.size()); return os; }
    key_ = k;
    haveKey_ = true;
    wipe(k.data(), k.size());
    return {};
}

bool Vault::checkPin(const std::wstring& pin) {
    if (!hasPin()) return true;
    crypto::Key k{};
    bool ok = unwrapWithPin(pin, k).ok();
    wipe(k.data(), k.size());
    return ok;
}

Status Vault::setPin(const std::wstring& pin) {
    if (!haveKey_) return Status::fail(Ec::NotFound);
    if (!validPin(pin)) return Status::fail(Ec::Invalid);
    Bytes salt(crypto::kSaltSize);
    crypto::randomBytes(salt.data(), salt.size());
    crypto::KdfParams kp;
    std::string p = toUtf8(pin);
    crypto::Key kek{};
    bool ok = crypto::argon2id(p.data(), p.size(), salt.data(), salt.size(), kp, kek);
    wipe(p.data(), p.size());
    if (!ok) return Status::fail(Ec::Crypto, "argon2");
    Bytes wrapped = crypto::wrapKey(kek, key_, keyAad());
    wipe(kek.data(), kek.size());
    if (wrapped.empty()) return Status::fail(Ec::Crypto, "wrap");
    setKvBlob("wrap.blob", wrapped);
    setKvBlob("wrap.salt", salt);
    setKv("wrap.kdf", std::to_string(kp.memKiB) + "," + std::to_string(kp.passes) + "," + std::to_string(kp.lanes));
    setKv("wrap.mode", "pin");
    setKv("pin.fails", "0");
    setKv("pin.until", "0");
    return {};
}

Status Vault::removePin() {
    if (!haveKey_) return Status::fail(Ec::NotFound);
    Bytes raw(key_.begin(), key_.end()), blob;
    bool ok = crypto::dpapiProtect(raw, blob);
    wipe(raw.data(), raw.size());
    if (!ok) return Status::fail(Ec::Crypto, "dpapi");
    setKvBlob("wrap.blob", blob);
    setKv("wrap.mode", "dpapi");
    return {};
}

void Vault::pinWrap(Bytes& blob, Bytes& salt, crypto::KdfParams& kdf) {
    blob.clear();
    salt.clear();
    if (!hasPin()) return;
    blob = kvBlob("wrap.blob");
    salt = kvBlob("wrap.salt");
    std::string k = kv("wrap.kdf");
    if (!k.empty()) std::sscanf(k.c_str(), "%u,%u,%u", &kdf.memKiB, &kdf.passes, &kdf.lanes);
}

Status Vault::installKey(const crypto::Key& k, const Bytes& wrap, const Bytes& salt, const crypto::KdfParams& kdf, bool keepPin) {
    if (keepPin && !wrap.empty() && !salt.empty()) {
        setKvBlob("wrap.blob", wrap);
        setKvBlob("wrap.salt", salt);
        setKv("wrap.kdf", std::to_string(kdf.memKiB) + "," + std::to_string(kdf.passes) + "," + std::to_string(kdf.lanes));
        setKv("wrap.mode", "pin");
    } else {
        Bytes raw(k.begin(), k.end()), blob;
        bool ok = crypto::dpapiProtect(raw, blob);
        wipe(raw.data(), raw.size());
        if (!ok) return Status::fail(Ec::Crypto, "dpapi");
        setKvBlob("wrap.blob", blob);
        setKv("wrap.mode", "dpapi");
    }
    setKv("pin.fails", "0");
    setKv("pin.until", "0");
    key_ = k;
    haveKey_ = true;
    return {};
}

}  // namespace zn
