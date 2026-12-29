#include "discord_presence.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>
#endif

namespace gbarecomp {
namespace {

// Discord refuses the whole status when a text has fewer than 2 or more than
// 128 characters; cut on a UTF-8 boundary.
std::string quoted(const std::string& text) {
    std::string cut = text.substr(0, 120);
    if (cut.size() < text.size())
        while (!cut.empty() && (static_cast<unsigned char>(text[cut.size()]) & 0xC0) == 0x80) cut.pop_back();
    std::string out = "\"";
    for (const char ch : cut) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\') { out += '\\'; out += ch; }
        else if (c < 0x20) out += ' ';
        else out += ch;
    }
    return out + '"';
}

bool enabled_in(const std::string& directory) {
    std::ifstream file(directory + "/config.ini");
    std::string line;
    bool here = false, on = true;
    while (std::getline(file, line)) {
        std::string t;
        for (const char c : line) if (c != ' ' && c != '\t' && c != '\r') t += c;
        if (!t.empty() && t[0] == '[') here = t == "[Discord]";
        else if (here && t.rfind("enabled=", 0) == 0) on = std::atoi(t.c_str() + 8) != 0;
    }
    return on;
}

}  // namespace

std::string discord_activity_json(const GamePresence* p, unsigned long pid, long long started, unsigned nonce) {
    std::string j = "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(pid);
    if (p) {
        j += ",\"activity\":{\"type\":0";
        if (p->details.size() > 1) j += ",\"details\":" + quoted(p->details);
        if (p->state.size() > 1) j += ",\"state\":" + quoted(p->state);
        j += ",\"timestamps\":{\"start\":" + std::to_string(started) + "},\"assets\":{\"large_image\":\"logo\"";
        if (p->large_text.size() > 1) j += ",\"large_text\":" + quoted(p->large_text);
        if (!p->small_image.empty()) {
            j += ",\"small_image\":" + quoted(p->small_image);
            if (p->small_text.size() > 1) j += ",\"small_text\":" + quoted(p->small_text);
        }
        j += "}";
        // The party only shows "2 of 4": no secret, no invitation, no address.
        if (p->party_max > 1 && p->party_size)
            j += ",\"party\":{\"id\":\"p" + std::to_string(pid) + "-" + std::to_string(started) + "\",\"size\":[" +
                 std::to_string(p->party_size) + "," + std::to_string(p->party_max) + "]}";
        j += ",\"instance\":false}";
    }
    return j + "},\"nonce\":\"" + std::to_string(nonce) + "\"}";
}

#if defined(_WIN32)

struct DiscordPresence::Impl {
    using Clock = std::chrono::steady_clock;
    static constexpr DWORD kWait = 1000;          // longest wait for one pipe operation
    static constexpr std::uint32_t kLargest = 64 * 1024;

    std::string id;
    std::string only;                             // tests: this pipe and no other
    bool trace = false;
    long long started = static_cast<long long>(std::time(nullptr));
    std::mutex mutex;
    std::condition_variable wake;
    std::optional<GamePresence> wanted;           // guarded by mutex
    bool stop = false;                            // guarded by mutex
    std::thread thread;
    Clock::time_point next_look{};                // caller's thread only

    HANDLE pipe = INVALID_HANDLE_VALUE, event = nullptr;
    unsigned nonce = 0;

    // Every operation is overlapped, so a frozen Discord can never hold the
    // game when it closes.
    bool finish(OVERLAPPED& o, BOOL started_ok, DWORD want) {
        DWORD done = 0;
        if (!started_ok) {
            if (GetLastError() != ERROR_IO_PENDING) return false;
            if (WaitForSingleObject(event, kWait) != WAIT_OBJECT_0) {
                CancelIoEx(pipe, &o);
                GetOverlappedResult(pipe, &o, &done, TRUE);
                return false;
            }
        }
        return GetOverlappedResult(pipe, &o, &done, FALSE) && done == want;
    }
    bool write(std::uint32_t op, const std::string& body) {
        std::vector<char> b(8 + body.size());
        const std::uint32_t n = static_cast<std::uint32_t>(body.size());
        std::memcpy(b.data(), &op, 4); std::memcpy(b.data() + 4, &n, 4); std::memcpy(b.data() + 8, body.data(), n);
        OVERLAPPED o{}; o.hEvent = event; ResetEvent(event);
        const BOOL ok = WriteFile(pipe, b.data(), static_cast<DWORD>(b.size()), nullptr, &o);
        return finish(o, ok, static_cast<DWORD>(b.size()));
    }
    bool read(void* to, DWORD n) {
        if (!n) return true;
        OVERLAPPED o{}; o.hEvent = event; ResetEvent(event);
        const BOOL ok = ReadFile(pipe, to, n, nullptr, &o);
        return finish(o, ok, n);
    }
    bool message(std::uint32_t& op, std::string& body) {
        std::uint32_t head[2];
        if (!read(head, 8) || head[1] > kLargest) return false;
        op = head[0]; body.resize(head[1]);
        return read(body.data(), head[1]);
    }
    void close() {
        if (pipe != INVALID_HANDLE_VALUE) CloseHandle(pipe);
        pipe = INVALID_HANDLE_VALUE;
    }
    bool connect() {
        for (int i = 0; i < (only.empty() ? 10 : 1); ++i) {
            const std::string name = "\\\\.\\pipe\\" + (only.empty() ? "discord-ipc-" + std::to_string(i) : only);
            // Identification only: whoever owns the pipe cannot act as the player.
            pipe = CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                               FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
            if (pipe == INVALID_HANDLE_VALUE) continue;
            std::uint32_t op = 0; std::string body;
            if (write(0, "{\"v\":1,\"client_id\":\"" + id + "\"}") && message(op, body) && op == 1) return true;
            if (trace) std::fprintf(stderr, "[discord] refused op=%u %s\n", op, body.substr(0, 200).c_str());
            close();
        }
        return false;
    }
    // Answers and pings that arrived meanwhile. false: the connection ended.
    bool drain() {
        for (int i = 0; i < 32; ++i) {
            DWORD waiting = 0;
            if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &waiting, nullptr)) return false;
            if (!waiting) return true;
            std::uint32_t op = 0; std::string body;
            if (!message(op, body) || op == 2) return false;
            if (op == 3 && !write(4, body)) return false;
            if (trace && op == 1 && body.find("\"ERROR\"") != std::string::npos)
                std::fprintf(stderr, "[discord] %s\n", body.substr(0, 300).c_str());
        }
        return true;
    }
    void run() {
        std::optional<GamePresence> shown;
        Clock::time_point next_try{}, next_send{};
        std::unique_lock lock(mutex);
        while (!stop) {
            wake.wait_for(lock, std::chrono::seconds(1));
            if (stop) break;
            const auto want = wanted;
            lock.unlock();
            const auto now = Clock::now();
            if (pipe != INVALID_HANDLE_VALUE && !drain()) { close(); shown.reset(); next_try = now + std::chrono::seconds(15); }
            if (pipe == INVALID_HANDLE_VALUE && want && now >= next_try) {
                shown.reset();
                next_try = now + std::chrono::seconds(15);
                if (connect() && trace) std::fprintf(stderr, "[discord] connected\n");
            }
            // Discord accepts 5 changes in 20 seconds; the newest one wins.
            if (pipe != INVALID_HANDLE_VALUE && want && want != shown && now >= next_send) {
                if (write(1, discord_activity_json(&*want, GetCurrentProcessId(), started, ++nonce))) {
                    shown = want; next_send = now + std::chrono::seconds(5);
                } else close();
            }
            lock.lock();
        }
        lock.unlock();
        if (pipe != INVALID_HANDLE_VALUE && shown) write(1, discord_activity_json(nullptr, GetCurrentProcessId(), started, ++nonce));
        close();
    }
    Impl() { event = CreateEventW(nullptr, TRUE, FALSE, nullptr); }
    ~Impl() {
        { std::lock_guard lock(mutex); stop = true; }
        wake.notify_all();
        if (thread.joinable()) thread.join();
        if (event) CloseHandle(event);
    }
};

DiscordPresence::DiscordPresence(const char* application_id, GamePresenceFn describe, const std::string& directory)
    : describe_(describe) {
    const char* const test = std::getenv("GBARECOMP_DISCORD_PIPE");
    std::string id = application_id ? application_id : "";
    if (test && *test && id.empty()) id = "1";
    // A hidden window is an automated run: it never shows up on anyone's Discord.
    const char* const hidden = std::getenv("GBARECOMP_WINDOW_HIDDEN");
    if (!describe || id.empty() || id.find_first_not_of("0123456789") != std::string::npos ||
        (hidden && *hidden && !(test && *test)) || !enabled_in(directory)) return;
    try {
        impl_ = std::make_unique<Impl>();
        impl_->id = id;
        if (test) impl_->only = test;
        impl_->trace = std::getenv("GBARECOMP_DISCORD_TRACE") != nullptr;
        impl_->thread = std::thread([p = impl_.get()] { try { p->run(); } catch (...) {} });
    } catch (...) { impl_.reset(); }              // never a reason to stop the game
}
DiscordPresence::~DiscordPresence() = default;

void DiscordPresence::update(const GamePresenceInput& input) {
    if (!impl_ || !input.iwram) return;
    const auto now = Impl::Clock::now();
    if (now < impl_->next_look) return;
    impl_->next_look = now + std::chrono::seconds(1);
    GamePresence p;
    if (!describe_(input, p)) return;
    std::lock_guard lock(impl_->mutex);
    impl_->wanted = std::move(p);
}

#else

struct DiscordPresence::Impl {};
DiscordPresence::DiscordPresence(const char*, GamePresenceFn, const std::string&) {}
DiscordPresence::~DiscordPresence() = default;
void DiscordPresence::update(const GamePresenceInput&) {}

#endif

}  // namespace gbarecomp
