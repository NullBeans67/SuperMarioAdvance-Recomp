#include "game_entry.h"
#include "game_launcher_boot.h"
#include "local_game.h"
#include "mobile_platform.h"
#ifdef GBARECOMP_DESKTOP_REVIEW
#include <recomp_diagnostics/review_server.h>
#endif
#if defined(GBAGAME_NETPLAY)
#include "multiplayer_launch.h"
#endif
#include <cstdio>
#include <exception>
#include <filesystem>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#endif

namespace {
void select_game_config(std::vector<std::string>& args, const char* filename) {
    for (std::size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "--config") return;
        if (args[i].rfind("--config=", 0) == 0) {
            const auto path = args[i].substr(9);
            args[i] = "--config";
            args.insert(args.begin() + i + 1, path);
            return;
        }
        if (!args[i].empty() && args[i][0] != '-' &&
            std::filesystem::path(args[i]).extension() == ".toml") return;
    }
    if (!filename || !*filename || args.empty()) return;
    const auto executable = std::filesystem::absolute(args.front()).parent_path();
    const std::filesystem::path candidates[] = {
        filename, executable / filename, executable.parent_path() / filename};
    for (const auto& path : candidates) {
        std::error_code error;
        if (std::filesystem::is_regular_file(path, error)) {
            args.emplace_back("--config");
            args.push_back(std::filesystem::absolute(path).string());
            return;
        }
    }
}

// "Voltar ao launcher": a fresh process, so nothing of the old session stays.
void open_launcher_again() {
#if defined(_WIN32)
    std::wstring program(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, program.data(), DWORD(program.size()));
    if (!length || length >= program.size()) return;
    program.resize(length);
    std::wstring command = L"\"" + program + L"\" --launcher";
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    std::fflush(nullptr);
    if (CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE, 0,
                       nullptr, nullptr, &startup, &process)) {
        AllowSetForegroundWindow(process.dwProcessId);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    } else {
        std::fprintf(stderr, "[launcher] nao foi possivel reabrir (erro %lu)\n", GetLastError());
    }
#endif
}

int game_main(int argc, char** argv) {
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) args.emplace_back(argv[i]);
    for (const auto& arg : args) {
        if (arg == "--version") {
            std::printf("%s %s\n", GBARECOMP_PROGRAM_NAME, GBARECOMP_GAME_VERSION);
            return 0;
        }
    }
    gbarecomp::MobileProcessOptions mobile;
    mobile.game_config = GBARECOMP_DEFAULT_GAME_CONFIG;
    mobile.program_name = GBARECOMP_PROGRAM_NAME;
    const bool on_mobile = gbarecomp::mobile_prepare_process(args, mobile);
    gbarecomp::RunOptions opts;
    opts.launcher_game_version = GBARECOMP_GAME_VERSION;
    opts.launcher_game_config = GBARECOMP_DEFAULT_GAME_CONFIG;
    const auto entry = gbarecomp::game_entry();
    try {
        if (entry.configure) entry.configure(opts, on_mobile);
        if (entry.prepare_arguments) {
            const int result = entry.prepare_arguments(args, opts, on_mobile);
            if (result >= 0) return result;
        }
        if (opts.local_game)
            if (const int result = gbarecomp::local_game_command(args, *opts.local_game); result >= 0) return result;
#ifdef GBARECOMP_DESKTOP_REVIEW
        char endpoint[4096]{}, profile[4096]{};
        if (recomp_review_environment("RECOMP_REVIEW_ENDPOINT_FILE", endpoint, sizeof endpoint)) {
            if (recomp_review_environment("RECOMP_REVIEW_PROFILE_DIR", profile, sizeof profile) != 1) {
                std::fprintf(stderr, "Review requires an isolated profile directory.\n");
                return 1;
            }
            opts.config_dir = profile;
            args.emplace_back("--start-paused");
        }
#endif
        select_game_config(args, opts.launcher_game_config);
#if defined(GBAGAME_NETPLAY)
        if (opts.netplay) gbarecomp::parse_gba_netplay_arguments(args, *opts.netplay);
#endif
        if (game_launcher_preboot(args, opts)) return 0;
        std::vector<char*> av;
        av.reserve(args.size() + 1);
        for (auto& arg : args) av.push_back(arg.data());
        av.push_back(nullptr);
        const int result = gbarecomp::run_game(static_cast<int>(args.size()), av.data(), opts);
#if defined(GBAGAME_NETPLAY) && defined(_WIN32)
        // Partida aberta pelo launcher: volta para ele, com o motivo.
        if (opts.netplay && opts.netplay->enabled && opts.netplay->pump_lobby && (!std::getenv("LNG_SCRIPT") || std::getenv("NETTEST_REABRE"))) {
            SetEnvironmentVariableA("GBARECOMP_NET_FIM", result ? "queda" : "fim");
            gbarecomp::return_to_launcher() = true;
        }
#endif
        if (gbarecomp::return_to_launcher()) open_launcher_again();
        return result;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s: %s\n", GBARECOMP_PROGRAM_NAME, error.what());
        return 1;
    }
}
}

#if defined(__ANDROID__)
extern "C" int SDL_main(int argc, char** argv) {
    return gbarecomp::mobile_run_with_stack(game_main, argc, argv);
}
#elif defined(GBARECOMP_ENGINE_LIBRARY)
extern "C" int gbarecomp_program_main(int argc, char** argv) { return game_main(argc, argv); }
#else
int main(int argc, char** argv) { return game_main(argc, argv); }
#endif
