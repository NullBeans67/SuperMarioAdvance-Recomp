// discord_presence.h - "now playing" for the Discord app open on this PC.
//
// Talks only to the Discord client of the same Windows user, through its local
// named pipe. This file opens no socket and contacts no server; what Discord
// then shows, and to whom, follows the player's own Discord settings. Nothing
// here reaches the simulated consoles: the game reads its own memory, fills a
// GamePresence and hands it over. Without Discord it waits quietly.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace gbarecomp {

// What the game knows when it is asked (about once a second, between frames).
struct GamePresenceInput {
    const std::uint8_t* iwram = nullptr;  // 32 KiB of the local console, read-only
    unsigned players = 1;                 // seated consoles; 1 = not an online match
    unsigned player = 0;                  // this player's position in the match, from 0
    bool connecting = false;              // online match that has not started yet
};

struct GamePresence {
    std::string details, state;           // the two lines under the name
    std::string large_text;               // hint of the picture
    std::string small_image, small_text;  // optional badge
    unsigned party_size = 0, party_max = 0;
    bool operator==(const GamePresence&) const = default;
};

using GamePresenceFn = bool (*)(const GamePresenceInput&, GamePresence&);

class DiscordPresence {
public:
    // `application_id` is public (the Discord application that names the game).
    // Does nothing when it is empty or the player switched the option off in
    // config.ini: [Discord] enabled = 0.
    DiscordPresence(const char* application_id, GamePresenceFn describe, const std::string& config_directory);
    ~DiscordPresence();                   // clears the status and closes the pipe
    DiscordPresence(const DiscordPresence&) = delete;
    DiscordPresence& operator=(const DiscordPresence&) = delete;

    // Cheap: looks at the game once a second and never waits for Discord.
    void update(const GamePresenceInput& input);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    GamePresenceFn describe_ = nullptr;
};

// One SET_ACTIVITY command (JSON); null presence = clear. Exposed for tests.
std::string discord_activity_json(const GamePresence* presence, unsigned long pid, long long started, unsigned nonce);

}  // namespace gbarecomp
