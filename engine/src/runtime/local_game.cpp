#include "local_game.h"
#include "game_module.h"
#include "../gba/sha1.h"

#include <recomp_persistence/sha256.hpp>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace fs = std::filesystem;

namespace gbarecomp {
namespace {

using Bytes = std::vector<std::uint8_t>;

std::string sha256(const Bytes& b) { return retro::runner::sha256_hex(b.data(), b.size()); }

bool read_file(const fs::path& path, Bytes* out, std::uint64_t most = 64u << 20) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec || size > most) return false;
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out->resize(static_cast<std::size_t>(size));
    f.read(reinterpret_cast<char*>(out->data()), static_cast<std::streamsize>(size));
    return static_cast<std::uint64_t>(f.gcount()) == size;
}

bool write_file(const fs::path& path, const void* data, std::size_t size) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    f.close();
    return !f.fail();
}

std::string read_text(const fs::path& path) {
    Bytes b;
    if (!read_file(path, &b)) return {};
    return std::string(b.begin(), b.end());
}

fs::path path_of(const std::string& utf8) { return fs::u8path(utf8); }

std::string utf8_name(const fs::path& path) {
    const auto u = path.filename().u8string();
    return std::string(u.begin(), u.end());
}

// ---- a patch inside a .zip ----------------------------------------------------
std::uint32_t le(const Bytes& b, std::size_t at, int n) {
    std::uint32_t v = 0;
    for (int i = 0; i < n && at + i < b.size(); ++i) v |= std::uint32_t(b[at + i]) << (8 * i);
    return v;
}

// Raw deflate (RFC 1951). Every index is checked: the file is a download.
class Inflate {
public:
    Inflate(const std::uint8_t* in, std::size_t size, std::size_t want) : in_(in), size_(size), want_(want) {}
    bool run(Bytes* out) {
        out->clear();
        out->reserve(want_);
        for (bool last = false; !last;) {
            last = bits(1) != 0;
            const int kind = int(bits(2));
            if (!ok_) return false;
            if (kind == 0) {
                held_ = 0; left_ = 0;
                if (at_ + 4 > size_) return false;
                const std::size_t n = in_[at_] | in_[at_ + 1] << 8;
                at_ += 4;
                if (at_ + n > size_ || out->size() + n > want_) return false;
                out->insert(out->end(), in_ + at_, in_ + at_ + n);
                at_ += n;
            } else if (kind == 1 || kind == 2) {
                Table a, b;
                if (!(kind == 1 ? fixed(&a, &b) : dynamic(&a, &b)) || !codes(a, b, out)) return false;
            } else return false;
        }
        return out->size() == want_;
    }
private:
    struct Table { std::uint16_t count[16]{}, symbol[320]{}; };
    std::uint32_t bits(int n) {
        while (left_ < n) {
            if (at_ >= size_) { ok_ = false; return 0; }
            held_ |= std::uint32_t(in_[at_++]) << left_;
            left_ += 8;
        }
        const std::uint32_t v = held_ & ((1u << n) - 1);
        held_ >>= n; left_ -= n;
        return v;
    }
    static bool build(Table* t, const std::uint8_t* length, int n) {
        std::uint16_t start[16]{};
        for (int i = 0; i < n; ++i) ++t->count[length[i]];
        int room = 1;
        for (int l = 1; l < 16; ++l) { room = room * 2 - t->count[l]; if (room < 0) return false; }
        for (int l = 1; l < 15; ++l) start[l + 1] = std::uint16_t(start[l] + t->count[l]);
        for (int i = 0; i < n; ++i) if (length[i]) t->symbol[start[length[i]]++] = std::uint16_t(i);
        return true;
    }
    int decode(const Table& t) {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; ++l) {
            code |= int(bits(1));
            if (!ok_) return -1;
            const int n = t.count[l];
            if (code - n < first) return t.symbol[index + (code - first)];
            index += n; first = (first + n) << 1; code <<= 1;
        }
        return -1;
    }
    static bool fixed(Table* a, Table* b) {
        std::uint8_t l[288], d[30];
        for (int i = 0; i < 288; ++i) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        std::fill(d, d + 30, std::uint8_t(5));
        return build(a, l, 288) && build(b, d, 30);
    }
    bool dynamic(Table* a, Table* b) {
        static const std::uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int nl = int(bits(5)) + 257, nd = int(bits(5)) + 1, nc = int(bits(4)) + 4;
        if (!ok_ || nl > 286 || nd > 30) return false;
        std::uint8_t l[320]{};
        for (int i = 0; i < nc; ++i) l[order[i]] = std::uint8_t(bits(3));
        Table c;
        if (!ok_ || !build(&c, l, 19)) return false;
        std::fill(l, l + 320, std::uint8_t(0));
        for (int i = 0; i < nl + nd;) {
            const int s = decode(c);
            if (s < 0) return false;
            if (s < 16) { l[i++] = std::uint8_t(s); continue; }
            if (s == 16 && i == 0) return false;
            const std::uint8_t v = s == 16 ? l[i - 1] : std::uint8_t(0);
            int n = s == 16 ? 3 + int(bits(2)) : s == 17 ? 3 + int(bits(3)) : 11 + int(bits(7));
            if (!ok_ || i + n > nl + nd) return false;
            while (n--) l[i++] = v;
        }
        return l[256] && build(a, l, nl) && build(b, l + nl, nd);
    }
    bool codes(const Table& a, const Table& b, Bytes* out) {
        static const std::uint16_t len[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
        static const std::uint8_t lenx[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
        static const std::uint16_t dist[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
        static const std::uint8_t distx[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
        for (;;) {
            int s = decode(a);
            if (s < 0) return false;
            if (s == 256) return true;
            if (s < 256) { if (out->size() >= want_) return false; out->push_back(std::uint8_t(s)); continue; }
            if ((s -= 257) >= 29) return false;
            std::size_t n = len[s] + bits(lenx[s]);
            const int d = decode(b);
            if (d < 0 || d >= 30) return false;
            const std::size_t back = dist[d] + bits(distx[d]);
            if (!ok_ || back > out->size() || out->size() + n > want_) return false;
            while (n--) out->push_back((*out)[out->size() - back]);
        }
    }
    const std::uint8_t* in_;
    std::size_t size_, want_, at_ = 0;
    std::uint32_t held_ = 0;
    int left_ = 0;
    bool ok_ = true;
};

// The entry of a .zip with exactly this size and SHA-256.
bool find_in_zip(const Bytes& z, std::uint64_t size, const std::string& digest, Bytes* out) {
    if (z.size() < 22) return false;
    std::size_t end = z.size() - 22;
    while (le(z, end, 4) != 0x06054B50) { if (!end || z.size() - end > 70000) return false; --end; }
    std::size_t at = le(z, end + 16, 4);
    for (std::uint32_t i = le(z, end + 10, 2); i && at + 46 <= z.size() && le(z, at, 4) == 0x02014B50; --i) {
        const std::uint32_t method = le(z, at + 10, 2), packed = le(z, at + 20, 4), full = le(z, at + 24, 4);
        const std::size_t local = le(z, at + 42, 4);
        at += 46 + le(z, at + 28, 2) + le(z, at + 30, 2) + le(z, at + 32, 2);
        if (full != size || local + 30 > z.size() || le(z, local, 4) != 0x04034B50) continue;
        const std::size_t data = local + 30 + le(z, local + 26, 2) + le(z, local + 28, 2);
        if (data > z.size() || packed > z.size() - data) continue;
        Bytes b;
        if (method == 0 && packed == full) b.assign(z.begin() + std::ptrdiff_t(data), z.begin() + std::ptrdiff_t(data + full));
        else if (method != 8 || !Inflate(z.data() + data, packed, full).run(&b)) continue;
        if (sha256(b) == digest) { *out = std::move(b); return true; }
    }
    return false;
}

// Points the configuration at the image that will be translated.
std::string config_for(const std::string& text, std::size_t size, const std::string& sha1) {
    std::istringstream in(text);
    std::string out, line, section;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line[0] == '[') section = line;
        if (section == "[program]" && line.rfind("size", 0) == 0) {
            char value[40];
            std::snprintf(value, sizeof value, "size = 0x%08llX", static_cast<unsigned long long>(size));
            line = value;
        }
        if (section == "[identity]" && line.rfind("sha1", 0) == 0) line = "sha1 = \"" + sha1 + "\"";
        out += line + "\n";
    }
    return out;
}

constexpr int kParts = 128;

}  // namespace

#if defined(_WIN32)
namespace {

std::uint64_t now_ms() { return GetTickCount64(); }

fs::path program_directory() {
    std::wstring p(32768, L'\0');
    const DWORD n = GetModuleFileNameW(nullptr, p.data(), DWORD(p.size()));
    p.resize(n);
    return fs::path(p).parent_path();
}

// Runs one program hidden, inside `job`, with an environment of its own: the
// player's PATH and variables cannot change what is built. `output` gets the
// last part of what it wrote. Paths on the command line are relative to `cwd`,
// so a folder name with any letter or space works with every tool.
int run_program(const fs::path& exe, const std::wstring& arguments, const fs::path& cwd, HANDLE job, std::string* output) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    // Only these handles: programs started at the same time must not hold each other's.
    HANDLE pass[2] = {wr, nul};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<char> room(size);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nul;
    si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = wr;
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
    const bool listed = InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size) &&
        UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, pass, sizeof pass, nullptr, nullptr);
    std::wstring environment;
    for (const wchar_t* name : {L"SystemRoot", L"SystemDrive"}) {
        wchar_t value[MAX_PATH];
        const DWORD n = GetEnvironmentVariableW(name, value, MAX_PATH);
        if (n && n < MAX_PATH) environment += std::wstring(name) + L"=" + value + L'\0';
    }
    environment += std::wstring(L"TEMP=.") + L'\0' + L"TMP=." + L'\0' + L"LC_ALL=C" + L'\0' + L'\0';
    std::wstring command = L"\"" + exe.wstring() + L"\" " + arguments;
    PROCESS_INFORMATION pi{};
    const BOOL made = listed && CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS | EXTENDED_STARTUPINFO_PRESENT,
        environment.data(), cwd.c_str(), &si.StartupInfo, &pi);
    const DWORD why = GetLastError();
    if (si.lpAttributeList && listed) DeleteProcThreadAttributeList(si.lpAttributeList);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!made) {
        CloseHandle(rd);
        if (output) *output = "could not start " + utf8_name(exe) + " (Windows error " + std::to_string(why) + ")\n";
        return -1;
    }
    AssignProcessToJobObject(job, pi.hProcess);     // dies with the launcher
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    char block[4096];
    for (DWORD n = 0; ReadFile(rd, block, sizeof block, &n, nullptr) && n;)
        if (output) {
            output->append(block, n);
            if (output->size() > 24000) output->erase(0, output->size() - 16000);
        }
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return int(code);
}

class Log {
public:
    explicit Log(const fs::path& path) : file_(path, std::ios::binary | std::ios::trunc), start_(now_ms()) {}
    void say(const char* format, ...) {
        char text[1024];
        va_list a;
        va_start(a, format);
        std::vsnprintf(text, sizeof text, format, a);
        va_end(a);
        raw(std::string(text) + "\n");
    }
    void raw(const std::string& text) {
        std::lock_guard guard(lock_);
        char at[32];
        std::snprintf(at, sizeof at, "[%6.1f s] ", double(now_ms() - start_) / 1000.0);
        file_ << at << text;
        file_.flush();
    }
private:
    std::mutex lock_;
    std::ofstream file_;
    std::uint64_t start_;
};

struct Task { std::string source, object; bool cart; std::uint64_t weight; };

struct Stop { LocalGameError error; };

}  // namespace

LocalGame::LocalGame(const LocalGameSpec& spec) : spec_(spec), program_dir_(program_directory()), root_(program_dir_ / "local") {
    compiler_id_ = read_text(program_dir_ / "compiler" / "version.txt");
    read_mod();
    refresh();
}

LocalGame::~LocalGame() { cancel(); wait(); }

void LocalGame::read_mod() {
    std::error_code ec;
    std::istringstream text(read_text(root_ / "mod-choice.txt"));
    std::string line;
    status_.mod_present = spec_.mod_sha256 && fs::file_size(root_ / "mod.patch", ec) == spec_.mod_size && !ec;
    status_.mod_enabled = status_.mod_present;
    while (std::getline(text, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "enabled=0") status_.mod_enabled = false;
        if (line.rfind("file=", 0) == 0) status_.mod_file = line.substr(5);
    }
}

bool LocalGame::write_mod() {
    const std::string text = "file=" + status_.mod_file + "\nenabled=" + (status_.mod_enabled ? "1" : "0") + "\n";
    return write_file(root_ / "mod-choice.txt", text.data(), text.size());
}

Bytes LocalGame::patch() const {
    Bytes b;
    if (!read_file(root_ / "mod.patch", &b) || sha256(b) != spec_.mod_sha256) b.clear();
    return b;
}

bool LocalGame::with_mod() const { std::lock_guard guard(lock_); return status_.mod_enabled; }

std::string LocalGame::key(bool mod) const {
    const std::string text = std::string("local-game/1\n") + spec_.build_id + "\n" + compiler_id_ + "\n" +
        (mod ? spec_.mod_image_sha1 : spec_.rom_sha1) + "\n" + spec_.bios_sha256 + "\n" + std::to_string(GBARECOMP_GAME_MODULE_ABI);
    return retro::runner::sha256_hex(text.data(), text.size());
}

bool LocalGame::current(bool mod) const {
    const std::string name = mod ? "mod" : "original";
    std::istringstream text(read_text(root_ / (name + ".txt")));
    std::string made_from;
    std::uint64_t size = 0;
    text >> made_from >> size;
    std::error_code ec;
    return size && made_from == key(mod) && fs::file_size(root_ / (name + ".dll"), ec) == size && !ec;
}

void LocalGame::refresh() {
    status_.original_ready = current(false);
    status_.mod_ready = spec_.mod_sha256 && current(true);
    if (status_.state != LocalGameState::Running && status_.state != LocalGameState::Failed)
        status_.state = (status_.mod_enabled ? status_.mod_ready : status_.original_ready) ? LocalGameState::Ready : LocalGameState::Needed;
}

bool LocalGame::ready() { return status().state == LocalGameState::Ready; }

LocalGameStatus LocalGame::status() {
    std::lock_guard guard(lock_);
    LocalGameStatus s = status_;
    if (s.state == LocalGameState::Running) {
        s.seconds = int((now_ms() - started_) / 1000);
        if (s.step == LocalGameStep::Compile)
            s.progress = 0.04f + 0.94f * float(double(done_.load()) / double(std::max<std::uint64_t>(1, total_.load())));
        if (s.progress > 0.10f) s.seconds_left = int(float(s.seconds) * (1.0f - s.progress) / s.progress);
    }
    return s;
}

LocalModResult LocalGame::choose_mod(const std::string& path) {
    if (!spec_.mod_sha256) return LocalModResult::Other;
    Bytes b;
    const fs::path file = path_of(path);
    if (!read_file(file, &b, 256u << 20) || b.empty()) return LocalModResult::Unreadable;
    if (b.size() != spec_.mod_size || sha256(b) != spec_.mod_sha256) {
        Bytes inside;
        if (b.size() > 4 && b[0] == 'P' && b[1] == 'K') {
            if (!find_in_zip(b, spec_.mod_size, spec_.mod_sha256, &inside)) return LocalModResult::Other;
            b = std::move(inside);
        } else if (b.size() > 6 && (!std::memcmp(b.data(), "7z\xBC\xAF", 4) || !std::memcmp(b.data(), "Rar!", 4))) {
            return LocalModResult::Archive;
        } else return LocalModResult::Other;
    }
    std::error_code ec;
    fs::create_directories(root_, ec);
    const fs::path fresh = root_ / "mod.patch.new";
    if (!write_file(fresh, b.data(), b.size())) { fs::remove(fresh, ec); return LocalModResult::Folder; }
    fs::rename(fresh, root_ / "mod.patch", ec);
    if (ec) return LocalModResult::Folder;
    std::lock_guard guard(lock_);
    status_.mod_present = status_.mod_enabled = true;
    status_.mod_file = utf8_name(file);
    if (status_.state == LocalGameState::Failed) status_.state = LocalGameState::Needed;
    if (!write_mod()) return LocalModResult::Folder;
    refresh();
    return LocalModResult::Ok;
}

void LocalGame::enable_mod(bool on) {
    std::lock_guard guard(lock_);
    if (status_.state == LocalGameState::Running || !status_.mod_present) return;
    status_.mod_enabled = on;
    if (status_.state == LocalGameState::Failed) status_.state = LocalGameState::Needed;
    write_mod();
    refresh();
}

void LocalGame::remove_mod() {
    std::lock_guard guard(lock_);
    if (status_.state == LocalGameState::Running) return;
    std::error_code ec;                      // only this program's own copy
    fs::remove(root_ / "mod.patch", ec);
    fs::remove(root_ / "mod-choice.txt", ec);
    status_.mod_present = status_.mod_enabled = false;
    status_.mod_file.clear();
    if (status_.state == LocalGameState::Failed) status_.state = LocalGameState::Needed;
    refresh();
}

bool LocalGame::start(const std::string& rom, const std::string& bios) {
    wait();
    std::lock_guard guard(lock_);
    stop_ = false;
    done_ = 0;
    total_ = 1;
    status_.state = LocalGameState::Running;
    status_.step = LocalGameStep::Check;
    status_.error = LocalGameError::None;
    status_.progress = 0;
    status_.parts = status_.parts_done = 0;
    started_ = now_ms();
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    job_ = CreateJobObjectW(nullptr, nullptr);
    SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limit, sizeof limit);
    try { worker_ = std::thread(&LocalGame::run, this, rom, bios, status_.mod_enabled); }
    catch (const std::system_error&) {
        CloseHandle(job_); job_ = nullptr;
        status_.state = LocalGameState::Failed; status_.error = LocalGameError::Memory;
        return false;
    }
    return true;
}

void LocalGame::cancel() {
    stop_ = true;
    std::lock_guard guard(lock_);
    if (job_) TerminateJobObject(job_, 99);
}

void LocalGame::wait() {
    if (!worker_.joinable()) return;
    worker_.join();
    std::lock_guard guard(lock_);
    if (job_) { CloseHandle(job_); job_ = nullptr; }
}

void LocalGame::run(std::string rom_path, std::string bios_path, bool mod) {
    std::error_code ec;
    fs::create_directories(root_, ec);
    Log log(log_path());
    const fs::path work = root_ / "work", tools = program_dir_ / "compiler";
    HANDLE only = INVALID_HANDLE_VALUE;
    const auto step = [&](LocalGameStep s, float progress) {
        if (stop_) throw Stop{LocalGameError::Cancelled};
        std::lock_guard guard(lock_);
        status_.step = s; status_.progress = progress;
    };
    LocalGameError error = LocalGameError::None;
    try {
        log.say("Preparo do jogo neste PC / Preparing the game on this PC");
        log.say("Variante / Variant: %s", mod ? "ROM + Mod" : "ROM original / original ROM");
        if (ec) throw Stop{LocalGameError::Folder};
        // One preparation at a time in this folder.
        only = CreateFileW((root_ / "work.lock").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (only == INVALID_HANDLE_VALUE)
            throw Stop{GetLastError() == ERROR_SHARING_VIOLATION ? LocalGameError::InUse : LocalGameError::Folder};

        log.say("1. Conferindo os arquivos / Checking the files");
        Bytes rom, bios;
        if (!read_file(path_of(rom_path), &rom) || rom.size() != spec_.rom_size || sha256(rom) != spec_.rom_sha256) {
            log.say("   A ROM limpa nao confere / The clean ROM does not match"); throw Stop{LocalGameError::Files};
        }
        if (!read_file(path_of(bios_path), &bios) || sha256(bios) != spec_.bios_sha256) {
            log.say("   A BIOS limpa nao confere / The clean BIOS does not match"); throw Stop{LocalGameError::Files};
        }
        if (mod) {
            const Bytes p = patch();
            std::string why;
            if (p.empty() || !spec_.apply_mod || !spec_.apply_mod(rom, p, &why)) {
                log.say("   O arquivo do Mod nao confere / The Mod file does not match %s", why.c_str()); throw Stop{LocalGameError::Files};
            }
        }
        const std::string image_sha1 = gba::sha1(rom.data(), rom.size()).hex();
        if (image_sha1 != (mod ? spec_.mod_image_sha1 : spec_.rom_sha1)) throw Stop{LocalGameError::Files};
        const std::string config = read_text(program_dir_ / spec_.config);
        for (const char* name : {"gba_recompile.exe", "cc1plus.exe", "as.exe", "ld.exe", "gba_bios.toml", "libengine.dll.a", "engine/src/runtime/game_module_glue.cpp"})
            if (!fs::exists(tools / name, ec)) {
                log.say("   Falta um arquivo do programa / A program file is missing: compiler/%s", name); throw Stop{LocalGameError::Tools};
            }
        if (config.empty()) { log.say("   Falta / Missing: %s", spec_.config); throw Stop{LocalGameError::Tools}; }
        const auto space = fs::space(root_, ec);
        if (!ec && space.available < (1500ull << 20)) {
            log.say("   Espaco livre insuficiente / Not enough free space: %llu MB", static_cast<unsigned long long>(space.available >> 20));
            throw Stop{LocalGameError::Disk};
        }

        step(LocalGameStep::Translate, 0.01f);
        log.say("2. Recompilando a ROM e a BIOS para C++ / Recompiling the ROM and the BIOS to C++");
        fs::remove_all(work, ec);
        for (const char* folder : {"o", "cart", "bios"}) fs::create_directories(work / folder, ec);
        const std::string fixed = config_for(config, rom.size(), image_sha1);
        if (ec || !write_file(work / "game.toml", fixed.data(), fixed.size()) || !write_file(work / "image.gba", rom.data(), rom.size()) ||
            !write_file(work / "bios.bin", bios.data(), bios.size())) throw Stop{LocalGameError::Folder};
        Bytes().swap(rom);
        std::string text;
        for (const wchar_t* arguments : {L"--bios bios.bin --config ../../compiler/gba_bios.toml --out bios --max-functions 4096",
                                         L"--rom image.gba --config game.toml --out cart --max-functions 65536 --codegen-shards 128"}) {
            text.clear();
            if (const int code = run_program(tools / "gba_recompile.exe", arguments, work, job_, &text)) {
                if (stop_) throw Stop{LocalGameError::Cancelled};
                log.say("   O recompilador parou com o codigo %d / The recompiler stopped with code %d", code, code);
                log.raw(text); throw Stop{LocalGameError::Translate};
            }
            // The last lines count the functions: useful in a report.
            for (int lines = 0; !text.empty() && lines < 4; ++lines) {
                const auto cut = text.find_last_of('\n', text.size() - 2);
                log.raw("   " + text.substr(cut == std::string::npos ? 0 : cut + 1));
                text.resize(cut == std::string::npos ? 0 : cut + 1);
            }
            step(LocalGameStep::Translate, 0.02f);
        }

        for (const char* made : {"cart/dispatch_table.cpp", "bios/bios_recompiled.cpp", "bios/bios_dispatch_table.cpp"})
            if (!fs::exists(work / made, ec)) throw Stop{LocalGameError::Folder};
        // Biggest first: the long ones do not end up alone at the end.
        std::vector<Task> tasks{{"../../compiler/engine/src/runtime/game_module_glue.cpp", "glue", false, 20000}};
        for (const char* folder : {"cart", "bios"})
            for (const auto& f : fs::directory_iterator(work / folder))
                if (f.path().extension() == ".cpp")
                    tasks.push_back({std::string(folder) + "/" + f.path().filename().string(), f.path().stem().string(), folder[0] == 'c',
                                     // tables are data: about a sixth of the work of code of the same size
                                     f.file_size() / (f.path().stem() == "dispatch_table" ? 6 : 1) + 20000});
        std::sort(tasks.begin(), tasks.end(), [](const Task& a, const Task& b) { return a.weight > b.weight; });
        std::uint64_t all = 0;
        for (const auto& t : tasks) all += t.weight;
        done_ = 0; total_ = all;
        MEMORYSTATUSEX memory{};
        memory.dwLength = sizeof memory;
        GlobalMemoryStatusEx(&memory);
        // Each compiler takes up to about 500 MB. Keep some for everything else.
        const int cores = int(std::max(1u, std::thread::hardware_concurrency()));
        const std::uint64_t free_mb = memory.ullAvailPhys >> 20;
        int jobs = int(std::clamp<std::uint64_t>(free_mb > 900 ? (free_mb - 900) / 420 : 1, 1, 64));
        jobs = std::min(jobs, cores);
        if (const char* v = std::getenv("GBARECOMP_PREPARE_JOBS")) jobs = std::clamp(std::atoi(v), 1, 64);
        { std::lock_guard guard(lock_); status_.parts = int(tasks.size()); }
        step(LocalGameStep::Compile, 0.04f);
        log.say("3. Compilando %d partes, %d por vez (%d nucleos, %llu MB livres) / Compiling %d parts, %d at a time (%d cores, %llu MB free)",
                int(tasks.size()), jobs, cores, static_cast<unsigned long long>(free_mb), int(tasks.size()), jobs, cores, static_cast<unsigned long long>(free_mb));

        const std::string made_from = key(mod);
        const auto compile = [&](const Task& t, std::string* said) {
            std::string a = t.source + " -quiet -mtune=generic -march=x86-64 -O2 -std=gnu++20 -DNDEBUG -DGBARECOMP_GAME_MODULE_CODE=1"
                " -fno-ident -fno-threadsafe-statics -nostdinc -isystem ../../compiler/include/c++ -isystem ../../compiler/include/c++/target"
                " -isystem ../../compiler/include/gcc -isystem ../../compiler/include -I ../../compiler/engine/src/armv4t -I ../../compiler/engine/src/gba -I ../../compiler/engine/src/runtime -I cart -I bios -o o/" + t.object + ".s";
            if (t.cart) a += " -DGBARECOMP_FAST_MEMORY=1";
            if (t.object == "glue") a += " \"-DGBARECOMP_GAME_MODULE_KEY=\\\"" + made_from + "\\\"\"";
            int code = run_program(tools / "cc1plus.exe", std::wstring(a.begin(), a.end()), work, job_, said);
            std::error_code ignored;
            if (!code) {
                a = "-o o/" + t.object + ".o o/" + t.object + ".s";
                code = run_program(tools / "as.exe", std::wstring(a.begin(), a.end()), work, job_, said);
            }
            fs::remove(work / "o" / (t.object + ".s"), ignored);
            // Only what was made here: the glue file belongs to the program.
            if (!code && t.source.rfind("..", 0) != 0) fs::remove(work / t.source, ignored);
            return code;
        };
        std::atomic<std::size_t> next{0};
        std::mutex again_lock;
        std::vector<Task> again;
        const auto finished = [&](const Task& t) {
            done_ += t.weight;
            std::lock_guard guard(lock_);
            ++status_.parts_done;
        };
        std::vector<std::thread> pool;
        const auto work_on = [&] {
            for (std::size_t i; !stop_ && (i = next++) < tasks.size();) {
                std::string said;
                if (const int code = compile(tasks[i], &said)) {
                    if (stop_) return;
                    log.say("   %s: codigo / code %d", tasks[i].object.c_str(), code);
                    log.raw(said + "\n");
                    std::lock_guard guard(again_lock);
                    again.push_back(tasks[i]);
                    if (again.size() > 8) return;           // not bad luck
                } else finished(tasks[i]);
            }
        };
        for (int i = 1; i < jobs; ++i) {
            try { pool.emplace_back(work_on); } catch (const std::system_error&) { break; }
        }
        work_on();
        for (auto& t : pool) t.join();
        if (stop_) throw Stop{LocalGameError::Cancelled};
        // A PC short of memory: what failed goes once more, one by one.
        if (again.size() > 8) throw Stop{LocalGameError::Compile};
        for (const auto& t : again) {
            std::string said;
            log.say("   Tentando de novo / Trying again: %s", t.object.c_str());
            if (compile(t, &said)) {
                if (stop_) throw Stop{LocalGameError::Cancelled};
                log.raw(said + "\n");
                throw Stop{said.find("memory") != std::string::npos ? LocalGameError::Memory : LocalGameError::Compile};
            }
            finished(t);
        }

        step(LocalGameStep::Link, 0.98f);
        log.say("4. Montando o jogo / Putting the game together");
        std::string objects;
        std::sort(tasks.begin(), tasks.end(), [](const Task& a, const Task& b) { return a.object < b.object; });
        for (const auto& t : tasks) objects += "o/" + t.object + ".o\n";
        const std::string name = mod ? "mod" : "original";
        text.clear();
        if (!write_file(work / "objects.txt", objects.data(), objects.size())) throw Stop{LocalGameError::Folder};
        if (const int code = run_program(tools / "ld.exe",
                L"-m i386pep --shared -Bdynamic -e 0 --enable-auto-image-base --dynamicbase --high-entropy-va --nxcompat -s -o game.dll @objects.txt ../../compiler/libengine.dll.a",
                work, job_, &text)) {
            if (stop_) throw Stop{LocalGameError::Cancelled};
            log.say("   codigo / code %d", code); log.raw(text + "\n");
            throw Stop{LocalGameError::Link};
        }
        const auto size = fs::file_size(work / "game.dll", ec);
        const std::string stamp = made_from + " " + std::to_string(size) + "\n";
        fs::remove(root_ / (name + ".txt"), ec);
        fs::rename(work / "game.dll", root_ / (name + ".dll"), ec);
        if (ec) { log.say("   %s.dll: %s", name.c_str(), ec.message().c_str()); throw Stop{LocalGameError::InUse}; }
        if (!write_file(root_ / (name + ".txt"), stamp.data(), stamp.size())) throw Stop{LocalGameError::Folder};
        log.say("5. Pronto / Done");
    } catch (const Stop& stop) {
        error = stop.error;
    } catch (const std::bad_alloc&) {
        error = LocalGameError::Memory;
    } catch (const std::exception& e) {
        log.say("   %s", e.what());
        error = LocalGameError::Folder;
    }
    fs::remove_all(work, ec);                // nothing made from the images stays, but the library
    if (only != INVALID_HANDLE_VALUE) CloseHandle(only);
    if (error == LocalGameError::Cancelled) log.say("Cancelado / Cancelled");
    else if (error != LocalGameError::None) log.say("Nao deu certo (erro %d) / It did not work (error %d)", int(error), int(error));
    std::lock_guard guard(lock_);
    status_.seconds = int((now_ms() - started_) / 1000);
    status_.error = error;
    status_.step = LocalGameStep::Done;
    status_.state = error == LocalGameError::None || error == LocalGameError::Cancelled ? LocalGameState::Needed : LocalGameState::Failed;
    refresh();
}

void LocalGame::show_log() const { ShellExecuteW(nullptr, L"open", log_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

bool LocalGame::transform(Bytes& rom, std::string* error) {
    if (!with_mod()) return true;
    const Bytes p = patch();
    if (p.empty()) { *error = "the Mod file kept in the local folder is missing or damaged"; return false; }
    return spec_.apply_mod(rom, p, error);
}

bool LocalGame::load(std::string* error) {
    if (loaded_) return true;
    const bool mod = with_mod();
    if (!current(mod)) {
        *error = "the game has not been prepared on this PC yet: open the launcher and press PREPARE";
        return false;
    }
    const HMODULE library = LoadLibraryExW((root_ / (mod ? "mod.dll" : "original.dll")).c_str(), nullptr, 0);
    if (!library) { *error = "could not open the prepared game (Windows error " + std::to_string(GetLastError()) + ")"; return false; }
    const auto entry = reinterpret_cast<GbaGameModuleEntry>(reinterpret_cast<void*>(GetProcAddress(library, "gbarecomp_game_module")));
    const GbaGameModule* module = entry ? entry() : nullptr;
    if (!module || module->abi != GBARECOMP_GAME_MODULE_ABI || key(mod) != module->key) {
        *error = "the prepared game belongs to another version: prepare it again in the launcher";
        return false;
    }
    runtime_install_dispatch_tables(module->cart, module->cart_count, module->bios, module->bios_count);
    std::fprintf(stderr, "[local-game] variant=%s functions=%u bios=%u\n", mod ? "mod" : "original", module->cart_count, module->bios_count);
    return loaded_ = true;
}
#else
// Only the Windows package prepares the game on the player's PC.
LocalGame::LocalGame(const LocalGameSpec& spec) : spec_(spec) {}
LocalGame::~LocalGame() = default;
bool LocalGame::with_mod() const { return false; }
bool LocalGame::ready() { return false; }
LocalGameStatus LocalGame::status() { return status_; }
LocalModResult LocalGame::choose_mod(const std::string&) { return LocalModResult::Folder; }
void LocalGame::enable_mod(bool) {}
void LocalGame::remove_mod() {}
bool LocalGame::start(const std::string&, const std::string&) { return false; }
void LocalGame::cancel() {}
void LocalGame::wait() {}
void LocalGame::show_log() const {}
bool LocalGame::transform(std::vector<std::uint8_t>&, std::string* e) { *e = "not available on this system"; return false; }
bool LocalGame::load(std::string* e) { *e = "not available on this system"; return false; }
#endif

int local_game_command(const std::vector<std::string>& args, LocalGame& game) {
    if (std::find(args.begin(), args.end(), "--prepare") == args.end()) return -1;
    std::string rom, bios, mod;
    bool original = false;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const auto value = [&] { return i + 1 < args.size() ? args[++i] : std::string(); };
        if (args[i] == "--rom") rom = value();
        else if (args[i] == "--bios") bios = value();
        else if (args[i] == "--mod") mod = value();
        else if (args[i] == "--no-mod") original = true;
    }
    if (!mod.empty()) {
        const auto r = game.choose_mod(mod);
        if (r != LocalModResult::Ok) { std::printf("mod: refused (%d)\n", int(r)); return 2; }
    }
    if (original) game.enable_mod(false);
    if (game.ready()) { std::printf("ready: already prepared (%s)\n", game.with_mod() ? "mod" : "original"); return 0; }
    game.start(rom, bios);
    int shown = -1;
    for (;;) {
        const auto s = game.status();
        const int percent = int(s.progress * 100);
        if (percent != shown && s.state == LocalGameState::Running) {
            std::printf("step %d  %3d%%  %d/%d  %d s\n", int(s.step), shown = percent, s.parts_done, s.parts, s.seconds);
            std::fflush(stdout);
        }
        if (s.state != LocalGameState::Running) {
            std::printf("%s in %d s (error %d)\n", s.state == LocalGameState::Ready ? "ready" : "failed", s.seconds, int(s.error));
            return s.state == LocalGameState::Ready ? 0 : 1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
}

}  // namespace gbarecomp
