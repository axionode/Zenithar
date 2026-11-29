#include "services/backup.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <map>

#include "core/text.h"

namespace zn {

namespace {

constexpr u8 kMagic[4] = {'Z', 'N', 'B', 'K'};
constexpr uint16_t kFormat = 1;
constexpr size_t kChunk = 1 << 20;
constexpr const char* kAppVersion = "0.2.0";

enum RecType : uint16_t { RManifest = 1, RKey = 2, RWorkspace = 3, RWorkspaceWal = 4, RLocal = 5, REnd = 0xFFFF };

// ---------------------------------------------------------------- byte helpers
struct W {
    Bytes b;
    void u8_(u8 v) { b.push_back(v); }
    void u16_(uint16_t v) { for (int i = 0; i < 2; ++i) b.push_back(u8(v >> (8 * i))); }
    void u32_(u32 v) { for (int i = 0; i < 4; ++i) b.push_back(u8(v >> (8 * i))); }
    void u64_(uint64_t v) { for (int i = 0; i < 8; ++i) b.push_back(u8(v >> (8 * i))); }
    void raw(const void* p, size_t n) { auto* c = static_cast<const u8*>(p); b.insert(b.end(), c, c + n); }
};

struct R {
    const Bytes& b;
    size_t i = 0;
    bool bad = false;
    bool need(size_t n) { if (i + n > b.size()) { bad = true; return false; } return true; }
    u8 u8_() { return need(1) ? b[i++] : 0; }
    uint16_t u16_() { uint16_t v = 0; if (need(2)) for (int k = 0; k < 2; ++k) v |= uint16_t(b[i++]) << (8 * k); return v; }
    u32 u32_() { u32 v = 0; if (need(4)) for (int k = 0; k < 4; ++k) v |= u32(b[i++]) << (8 * k); return v; }
    uint64_t u64_() { uint64_t v = 0; if (need(8)) for (int k = 0; k < 8; ++k) v |= uint64_t(b[i++]) << (8 * k); return v; }
    Bytes take(size_t n) { if (!need(n)) return {}; Bytes o(b.begin() + i, b.begin() + i + n); i += n; return o; }
};

void be32(u8* p, u32 v) { p[0] = u8(v >> 24); p[1] = u8(v >> 16); p[2] = u8(v >> 8); p[3] = u8(v); }

std::string hex(const Bytes& b) { return crypto::toHex(b.data(), b.size()); }
Bytes unhex(const std::string& s) {
    Bytes o;
    auto nib = [](char c) -> int { return c >= '0' && c <= '9' ? c - '0' : (c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1); };
    for (size_t i = 0; i + 1 < s.size(); i += 2) {
        int a = nib(s[i]), b = nib(s[i + 1]);
        if (a < 0 || b < 0) return {};
        o.push_back(u8(a * 16 + b));
    }
    return o;
}

std::string esc(const std::string& v) {
    std::string o;
    for (char c : v) {
        if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else o += c;
    }
    return o;
}

std::string unesc(const std::string& v) {
    std::string o;
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] == '\\' && i + 1 < v.size()) {
            char n = v[++i];
            o += n == 'n' ? '\n' : (n == 'r' ? '\r' : n);
        } else {
            o += v[i];
        }
    }
    return o;
}

using KV = std::map<std::string, std::string>;

Bytes kvBytes(const std::vector<std::pair<std::string, std::string>>& kv) {
    std::string s;
    for (auto& [k, v] : kv) s += k + "=" + esc(v) + "\n";
    return Bytes(s.begin(), s.end());
}

KV parseKv(const Bytes& b) {
    KV m;
    std::string s(b.begin(), b.end());
    size_t pos = 0;
    while (pos < s.size()) {
        size_t nl = s.find('\n', pos);
        if (nl == std::string::npos) nl = s.size();
        std::string line = s.substr(pos, nl - pos);
        size_t eq = line.find('=');
        if (eq != std::string::npos) m[line.substr(0, eq)] = unesc(line.substr(eq + 1));
        pos = nl + 1;
    }
    return m;
}

long long num(const KV& m, const char* k) {
    auto it = m.find(k);
    return it == m.end() ? 0 : std::strtoll(it->second.c_str(), nullptr, 10);
}
std::string str(const KV& m, const char* k) {
    auto it = m.find(k);
    return it == m.end() ? std::string() : it->second;
}

void addRecord(W& w, uint16_t type, const std::string& name, const Bytes& data) {
    w.u16_(type);
    w.u32_((u32)name.size());
    w.raw(name.data(), name.size());
    w.u64_(data.size());
    w.raw(data.data(), data.size());
}

bool seal(const Bytes& plain, BackupMode mode, const std::wstring& password, Bytes& out) {
    W hdr;
    hdr.raw(kMagic, 4);
    hdr.u16_(kFormat);
    hdr.u8_((u8)mode);
    if (mode == BackupMode::Plain) {
        out = hdr.b;
        out.insert(out.end(), plain.begin(), plain.end());
        return true;
    }
    crypto::Key key{};
    if (mode == BackupMode::Password) {
        u8 salt[crypto::kSaltSize];
        crypto::randomBytes(salt, sizeof(salt));
        crypto::KdfParams kp{64 * 1024, 3, 2};
        std::string p = toUtf8(password);
        bool ok = crypto::argon2id(p.data(), p.size(), salt, sizeof(salt), kp, key);
        wipe(p.data(), p.size());
        if (!ok) return false;
        hdr.raw(salt, sizeof(salt));
        hdr.u32_(kp.memKiB);
        hdr.u32_(kp.passes);
        hdr.u32_(kp.lanes);
    } else {
        key = crypto::randomKey();
        Bytes raw(key.begin(), key.end()), blob;
        bool ok = crypto::dpapiProtect(raw, blob);
        wipe(raw.data(), raw.size());
        if (!ok) return false;
        hdr.u32_((u32)blob.size());
        hdr.raw(blob.data(), blob.size());
    }
    u8 prefix[8];
    crypto::randomBytes(prefix, 8);
    hdr.raw(prefix, 8);
    out = hdr.b;
    size_t nChunks = plain.empty() ? 1 : (plain.size() + kChunk - 1) / kChunk;
    Bytes ct;
    for (size_t c = 0; c < nChunks; ++c) {
        size_t off = c * kChunk, len = std::min(kChunk, plain.size() - std::min(off, plain.size()));
        u8 last = c + 1 == nChunks ? 1 : 0;
        u8 nonce[12];
        std::memcpy(nonce, prefix, 8);
        be32(nonce + 8, (u32)c);
        Bytes aad = hdr.b;
        aad.resize(aad.size() + 5);
        be32(aad.data() + hdr.b.size(), (u32)c);
        aad.back() = last;
        ct.resize(len);
        u8 tag[16];
        if (!crypto::aesGcmEncrypt(key, nonce, aad.data(), aad.size(), plain.data() + off, len, ct.data(), tag)) {
            wipe(key.data(), key.size());
            return false;
        }
        out.push_back(last);
        for (int k = 0; k < 4; ++k) out.push_back(u8(len >> (8 * k)));
        out.insert(out.end(), ct.begin(), ct.end());
        out.insert(out.end(), tag, tag + 16);
    }
    wipe(key.data(), key.size());
    return true;
}

Status unseal(const Bytes& file, const std::wstring& password, Bytes& plain, BackupMode* modeOut) {
    R r{file};
    Bytes magic = r.take(4);
    if (r.bad || std::memcmp(magic.data(), kMagic, 4) != 0) return Status::fail(Ec::Corrupt, "magic");
    uint16_t fmt = r.u16_();
    if (fmt > kFormat) return Status::fail(Ec::TooNew);
    BackupMode mode = (BackupMode)r.u8_();
    if (modeOut) *modeOut = mode;
    if (mode == BackupMode::Plain) {
        plain.assign(file.begin() + r.i, file.end());
        return {};
    }
    crypto::Key key{};
    if (mode == BackupMode::Password) {
        Bytes salt = r.take(crypto::kSaltSize);
        crypto::KdfParams kp;
        kp.memKiB = r.u32_();
        kp.passes = r.u32_();
        kp.lanes = r.u32_();
        if (r.bad || kp.memKiB > 1024 * 1024 || kp.passes > 16 || kp.lanes > 16 || kp.memKiB < 8 * kp.lanes)
            return Status::fail(Ec::Corrupt, "kdf");
        std::string p = toUtf8(password);
        bool ok = crypto::argon2id(p.data(), p.size(), salt.data(), salt.size(), kp, key);
        wipe(p.data(), p.size());
        if (!ok) return Status::fail(Ec::Crypto, "argon2");
    } else if (mode == BackupMode::Dpapi) {
        u32 n = r.u32_();
        Bytes blob = r.take(n), raw;
        if (r.bad || !crypto::dpapiUnprotect(blob, raw) || raw.size() != key.size()) return Status::fail(Ec::WrongPassword, "dpapi");
        std::copy(raw.begin(), raw.end(), key.begin());
        wipe(raw.data(), raw.size());
    } else {
        return Status::fail(Ec::Corrupt, "mode");
    }
    Bytes prefix = r.take(8);
    if (r.bad) return Status::fail(Ec::Corrupt, "header");
    Bytes hdr(file.begin(), file.begin() + r.i);
    plain.clear();
    bool sawLast = false;
    for (u32 c = 0; r.i < file.size(); ++c) {
        u8 last = r.u8_();
        u32 len = r.u32_();
        if (r.bad || len > kChunk) { wipe(key.data(), key.size()); return Status::fail(Ec::Corrupt, "chunk"); }
        Bytes ct = r.take(len), tag = r.take(16);
        if (r.bad) { wipe(key.data(), key.size()); return Status::fail(Ec::Corrupt, "truncated"); }
        u8 nonce[12];
        std::memcpy(nonce, prefix.data(), 8);
        be32(nonce + 8, c);
        Bytes aad = hdr;
        aad.resize(aad.size() + 5);
        be32(aad.data() + hdr.size(), c);
        aad.back() = last;
        size_t off = plain.size();
        plain.resize(off + len);
        if (!crypto::aesGcmDecrypt(key, nonce, aad.data(), aad.size(), ct.data(), len, tag.data(), plain.data() + off)) {
            wipe(key.data(), key.size());
            wipe(plain.data(), plain.size());
            plain.clear();
            return Status::fail(c == 0 && mode == BackupMode::Password ? Ec::WrongPassword : Ec::Corrupt, "gcm");
        }
        if (last) { sawLast = true; break; }
    }
    wipe(key.data(), key.size());
    if (!sawLast || r.i != file.size()) return Status::fail(Ec::Corrupt, "incomplete");
    return {};
}

struct Record {
    uint16_t type;
    std::string name;
    Bytes data;
};

Status parseRecords(const Bytes& plain, std::vector<Record>& out) {
    R r{plain};
    size_t lastStart = 0;
    while (r.i < plain.size()) {
        size_t start = r.i;
        Record rec;
        rec.type = r.u16_();
        u32 nl = r.u32_();
        Bytes nm = r.take(nl);
        uint64_t dl = r.u64_();
        if (r.bad || dl > plain.size()) return Status::fail(Ec::Corrupt, "record");
        rec.name.assign(nm.begin(), nm.end());
        rec.data = r.take((size_t)dl);
        if (r.bad) return Status::fail(Ec::Corrupt, "record data");
        if (rec.type == REnd) {
            crypto::Sha256 h;
            h.update(plain.data(), start);
            auto d = h.finish();
            if (rec.data.size() != 32 || std::memcmp(d.data(), rec.data.data(), 32) != 0) return Status::fail(Ec::Corrupt, "hash");
            lastStart = start;
            out.push_back(std::move(rec));
            return r.i == plain.size() ? Status{} : Status::fail(Ec::Corrupt, "trailing");
        }
        out.push_back(std::move(rec));
    }
    (void)lastStart;
    return Status::fail(Ec::Corrupt, "no end record");
}

Status loadPlain(const std::wstring& path, const std::wstring& password, std::vector<Record>& recs, BackupMode* mode) {
    Bytes file, plain;
    if (!readFile(path, file)) return Status::fail(Ec::Io, "read");
    Status st = unseal(file, password, plain, mode);
    if (!st) return st;
    st = parseRecords(plain, recs);
    wipe(plain.data(), plain.size());
    return st;
}

bool writeSealed(const std::wstring& path, Bytes& plain, BackupMode mode, const std::wstring& password) {
    Bytes out;
    bool ok = seal(plain, mode, password, out);
    wipe(plain.data(), plain.size());
    return ok && writeFileAtomic(path, out);
}


Bytes buildPlain(Vault& v, Store& st, BackupPreview* counts) {
    W w;
    auto count = [&](const char* sql) {
        Stmt s = st.db().prep(sql);
        return s.step() ? (int)s.i(0) : 0;
    };
    int projects = count("SELECT COUNT(*) FROM project WHERE deleted_at IS NULL");
    int tasks = count("SELECT COUNT(*) FROM task WHERE deleted_at IS NULL");
    int notes = count("SELECT COUNT(*) FROM note WHERE deleted_at IS NULL");
    int people = count("SELECT COUNT(*) FROM person");
    int diary = count("SELECT COUNT(*) FROM diary_entry WHERE deleted_at IS NULL");
    if (counts) { counts->projects = projects; counts->tasks = tasks; counts->notes = notes; counts->people = people; counts->diary = diary; }
    addRecord(w, RManifest, "manifest",
              kvBytes({{"format", std::to_string(kFormat)}, {"app", kAppVersion}, {"created", std::to_string(unixNow())},
                       {"projects", std::to_string(projects)}, {"tasks", std::to_string(tasks)},
                       {"notes", std::to_string(notes)}, {"people", std::to_string(people)}, {"diary", std::to_string(diary)}}));
    Bytes wrap, salt;
    crypto::KdfParams kdf;
    v.pinWrap(wrap, salt, kdf);
    std::vector<std::pair<std::string, std::string>> kv = {
        {"dek", crypto::toHex(v.key().data(), v.key().size())}, {"pin", wrap.empty() ? "0" : "1"},
        {"wrap", hex(wrap)}, {"salt", hex(salt)}, {"kdf_m", std::to_string(kdf.memKiB)},
        {"kdf_t", std::to_string(kdf.passes)}, {"kdf_p", std::to_string(kdf.lanes)}};
    Bytes keyRec = kvBytes(kv);
    addRecord(w, RKey, "key", keyRec);
    wipe(keyRec.data(), keyRec.size());
    wipe(kv[0].second.data(), kv[0].second.size());
    st.db().exec("PRAGMA wal_checkpoint(TRUNCATE)");
    Bytes file, wal;
    readFile(v.workspacePath(), file);
    addRecord(w, RWorkspace, "workspace", file);
    if (readFile(v.workspacePath() + L"-wal", wal) && !wal.empty()) addRecord(w, RWorkspaceWal, "workspace-wal", wal);
    crypto::Sha256 h;
    h.update(w.b.data(), w.b.size());
    auto digest = h.finish();
    addRecord(w, REnd, "end", Bytes(digest.begin(), digest.end()));
    return std::move(w.b);
}

}  // namespace

Status exportBackup(Vault& v, Store& st, const std::wstring& path, BackupMode mode, const std::wstring& password) {
    if (!v.haveKey() || !st.isOpen()) return Status::fail(Ec::NotFound);
    Bytes plain = buildPlain(v, st, nullptr);
    if (!writeSealed(path, plain, mode, password)) return Status::fail(Ec::Io, "write");
    if (mode != BackupMode::Dpapi) v.setKv("last_export", std::to_string(unixNow()));
    return {};
}

Result<BackupMode> backupMode(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return Result<BackupMode>::fail(Ec::Io);
    u8 hdr[7] = {};
    DWORD got = 0;
    ReadFile(h, hdr, 7, &got, nullptr);
    CloseHandle(h);
    if (got < 7 || std::memcmp(hdr, kMagic, 4) != 0) return Result<BackupMode>::fail(Ec::Corrupt);
    if ((hdr[4] | (hdr[5] << 8)) > kFormat) return Result<BackupMode>::fail(Ec::TooNew);
    return Result<BackupMode>::of((BackupMode)hdr[6]);
}

Result<BackupPreview> readBackupPreview(Vault&, const std::wstring& path, const std::wstring& password) {
    std::vector<Record> recs;
    BackupPreview pv;
    Status st = loadPlain(path, password, recs, &pv.mode);
    if (!st) return Result<BackupPreview>::fail(st.code, st.detail);
    bool haveFile = false, haveKey = false;
    for (auto& r : recs) {
        if (r.type == RManifest) {
            KV m = parseKv(r.data);
            if (num(m, "format") > kFormat) return Result<BackupPreview>::fail(Ec::TooNew);
            pv.created = num(m, "created");
            pv.appVersion = str(m, "app");
            pv.projects = (int)num(m, "projects");
            pv.tasks = (int)num(m, "tasks");
            pv.notes = (int)num(m, "notes");
            pv.people = (int)num(m, "people");
            pv.diary = (int)num(m, "diary");   // 0 in backups made before the diary existed
        } else if (r.type == RKey) {
            KV m = parseKv(r.data);
            haveKey = unhex(str(m, "dek")).size() == crypto::kKeySize;
            pv.hasPin = str(m, "pin") == "1";
            wipe(r.data.data(), r.data.size());
        } else if (r.type == RWorkspace) {
            haveFile = !r.data.empty();
        }
    }
    if (!haveFile || !haveKey) return Result<BackupPreview>::fail(Ec::Corrupt, "incomplete");
    return Result<BackupPreview>::of(pv);
}

Status importBackup(Vault& v, Store& st, const std::wstring& path, const std::wstring& password, bool resetPin) {
    std::vector<Record> recs;
    Status ls = loadPlain(path, password, recs, nullptr);
    if (!ls) return ls;
    Bytes file, wal, dekRaw, wrap, salt;
    crypto::KdfParams kdf;
    bool hadPin = false;
    for (auto& r : recs) {
        if (r.type == RWorkspace) file = std::move(r.data);
        else if (r.type == RWorkspaceWal) wal = std::move(r.data);
        else if (r.type == RKey) {
            KV m = parseKv(r.data);
            dekRaw = unhex(str(m, "dek"));
            hadPin = str(m, "pin") == "1";
            wrap = unhex(str(m, "wrap"));
            salt = unhex(str(m, "salt"));
            kdf.memKiB = (u32)num(m, "kdf_m");
            kdf.passes = (u32)num(m, "kdf_t");
            kdf.lanes = (u32)num(m, "kdf_p");
            wipe(r.data.data(), r.data.size());
            if (m.count("dek")) wipe(m["dek"].data(), m["dek"].size());
        }
    }
    if (file.empty() || dekRaw.size() != crypto::kKeySize) return Status::fail(Ec::Corrupt, "incomplete");
    crypto::Key k{};
    std::copy(dekRaw.begin(), dekRaw.end(), k.begin());
    wipe(dekRaw.data(), dekRaw.size());
    // verify the snapshot opens before touching current data
    std::wstring test = v.location().dir + L"\\import-check.zndb";
    if (!writeFileAtomic(test, file)) { wipe(k.data(), k.size()); return Status::fail(Ec::Io); }
    if (!wal.empty()) writeFileAtomic(test + L"-wal", wal);
    {
        Store probe;
        Status ps = probe.open(test, k.data(), false);
        probe.close();
        DeleteFileW(test.c_str());
        DeleteFileW((test + L"-wal").c_str());
        DeleteFileW((test + L"-shm").c_str());
        if (!ps) { wipe(k.data(), k.size()); return Status::fail(Ec::Corrupt, "verify"); }
    }
    if (st.isOpen() && v.haveKey()) {
        Status ab = autoBackup(v, st, L"Zenithar-before-import");
        if (!ab) { wipe(k.data(), k.size()); return ab; }  // never destroy data without a safety copy
    }
    st.close();
    std::wstring p = v.workspacePath();
    DeleteFileW((p + L"-shm").c_str());
    if (!writeFileAtomic(p, file)) { wipe(k.data(), k.size()); return Status::fail(Ec::Io); }
    if (!wal.empty()) writeFileAtomic(p + L"-wal", wal);
    else DeleteFileW((p + L"-wal").c_str());
    Status is = v.installKey(k, wrap, salt, kdf, hadPin && !resetPin);
    if (!is) { wipe(k.data(), k.size()); return is; }
    st.beforeMigrate = nullptr;   // a safety copy of the current data was written above
    Status os = st.open(p, k.data(), false);
    wipe(k.data(), k.size());
    return os;
}

Status autoBackup(Vault& v, Store& st, const wchar_t* prefix) {
    if (!v.haveKey() || !st.isOpen()) return {};
    ensureDir(v.backupsDir());
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[96];
    swprintf(name, 96, L"%ls-%04d%02d%02d-%02d%02d%02d.znbackup", prefix, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    Bytes plain = buildPlain(v, st, nullptr);
    if (!writeSealed(v.backupsDir() + L"\\" + name, plain, BackupMode::Dpapi, L"")) return Status::fail(Ec::Io, "auto");
    v.setKv("last_auto_backup", std::to_string(unixNow()));
    // rotation (ADR-0016): newest per day for 7 days, per week for 4 weeks, per month for 12 months
    std::vector<std::wstring> found;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((v.backupsDir() + L"\\Zenithar-auto-*.znbackup").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { found.push_back(fd.cFileName); } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(found.rbegin(), found.rend());  // newest first (names sort by time)
    std::map<std::wstring, bool> keep;
    std::vector<std::wstring> days, weeks, months;
    for (auto& f : found) {
        std::wstring stamp = f.substr(14, 8);  // YYYYMMDD
        if (stamp.size() < 8) continue;
        int y = std::stoi(stamp.substr(0, 4)), m = std::stoi(stamp.substr(4, 2)), d = std::stoi(stamp.substr(6, 2));
        Date dt{y, m, d};
        std::wstring day = stamp, week = std::to_wstring(y) + L"-" + std::to_wstring(weekStart(dt, 0).days()), month = stamp.substr(0, 6);
        if (days.size() < 7 && std::find(days.begin(), days.end(), day) == days.end()) { days.push_back(day); keep[f] = true; }
        else if (weeks.size() < 4 && std::find(weeks.begin(), weeks.end(), week) == weeks.end()) { weeks.push_back(week); keep[f] = true; }
        else if (months.size() < 12 && std::find(months.begin(), months.end(), month) == months.end()) { months.push_back(month); keep[f] = true; }
    }
    for (auto& f : found) if (!keep[f]) DeleteFileW((v.backupsDir() + L"\\" + f).c_str());
    return {};
}

}  // namespace zn
