#pragma once
// The game code made on the player's own PC.
//
// The published program holds no cartridge, firmware or mod data and no code
// derived from them. The player supplies a clean cartridge image, a clean
// firmware image and, optionally, a mod's patch file. This service checks the
// three by SHA-256, runs the recompiler and the small compiler that come with
// the program, and leaves one library per variant (original, mod) in "local",
// beside the program. Nothing here uses the network.
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace gbarecomp {

struct LocalGameSpec {
    const char* build_id = "";               // fingerprint of the engine and recompiler sources
    const char* config = "game.toml";        // beside the program
    const char* rom_sha256 = "";             // clean cartridge
    std::uint64_t rom_size = 0;
    const char* bios_sha256 = "";            // clean firmware
    const char* rom_sha1 = "";               // image that runs, original variant
    // Optional mod: one exact patch file, supplied by the player.
    const char* mod_sha256 = nullptr;
    std::uint64_t mod_size = 0;
    const char* mod_image_sha1 = nullptr;    // image that runs with the mod
    const char* mod_credit = nullptr;        // shown while the mod is on
    const char* mod_url = nullptr;           // where its author publishes it
    bool (*apply_mod)(std::vector<std::uint8_t>& rom, const std::vector<std::uint8_t>& patch,
                      std::string* error) = nullptr;
};

enum class LocalGameState { Needed, Running, Ready, Failed };
enum class LocalGameStep { Check, Translate, Compile, Link, Done };
// What went wrong, for the launcher to say in the player's language.
enum class LocalGameError { None, Files, Tools, Folder, Disk, Memory, Translate, Compile, Link, InUse, Cancelled };
enum class LocalModResult { Ok, Unreadable, Other, Archive, Folder };

struct LocalGameStatus {
    LocalGameState state = LocalGameState::Needed;
    LocalGameStep step = LocalGameStep::Check;
    LocalGameError error = LocalGameError::None;
    float progress = 0;          // 0..1 over every step
    int parts_done = 0, parts = 0;
    int seconds = 0, seconds_left = -1;
    bool mod_present = false, mod_enabled = false;
    std::string mod_file;        // name of the file the player chose
    bool original_ready = false, mod_ready = false;
};

class LocalGame {
public:
    explicit LocalGame(const LocalGameSpec& spec);
    ~LocalGame();
    LocalGame(const LocalGame&) = delete;
    LocalGame& operator=(const LocalGame&) = delete;

    const LocalGameSpec& spec() const { return spec_; }
    bool with_mod() const;                   // the variant that PLAY starts
    bool ready();                            // its library exists and is current
    LocalGameStatus status();

    // The chosen patch file (or a .zip with it) is checked and copied to "local",
    // so moving or deleting the download later does not break the game.
    LocalModResult choose_mod(const std::string& path);
    void enable_mod(bool on);
    void remove_mod();

    bool start(const std::string& rom, const std::string& bios);
    void cancel();
    void wait();
    void show_log() const;                   // opens it in the text editor
    std::filesystem::path log_path() const { return root_ / "prepare-log.txt"; }

    // At PLAY: the image of the chosen variant, and its library.
    bool transform(std::vector<std::uint8_t>& rom, std::string* error);
    bool load(std::string* error);

private:
    void run(std::string rom, std::string bios, bool mod);
    std::string key(bool mod) const;
    bool current(bool mod) const;
    void refresh();
    void read_mod();
    bool write_mod();
    std::vector<std::uint8_t> patch() const;

    LocalGameSpec spec_;
    std::filesystem::path program_dir_, root_;
    std::string compiler_id_;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<std::uint64_t> done_{0}, total_{1};
    mutable std::mutex lock_;
    LocalGameStatus status_;
    std::uint64_t started_ = 0;
    void* job_ = nullptr;
    bool loaded_ = false;
};

// "--prepare --rom X --bios Y [--mod Z | --no-mod]": the same work without the
// window, for scripts. Returns -1 when the arguments do not ask for it.
int local_game_command(const std::vector<std::string>& args, LocalGame& game);

}
