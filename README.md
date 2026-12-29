# Super Mario Advance: native PC port

**[Leia em português](README.pt-BR.md)**

A native Windows port of *Super Mario Advance* (Game Boy Advance), made by static recompilation, with widescreen, better sound, a Portuguese translation and online multiplayer for 2 to 4 players. **The launcher builds the game on your own PC, offline, from your own files.**

> **There is no game in the download.** No ROM, no BIOS, no hack and no program made from them. You use your own copies, and nobody here can give you one. This is a free, non-commercial fan project. It is not affiliated with, sponsored by or endorsed by Nintendo.

![The launcher asking for the ROM and the BIOS](docs/launcher-en.png)

## Screenshots

| ![World 1-1 in widescreen](docs/game-world-1-1.png) | ![The Bonus Chance slot machine](docs/game-bonus-chance.png) |
|:---:|:---:|
| World 1-1 on the Enhanced screen | Bonus Chance |

Captured in the Brazilian Portuguese version. The game is also available in English.

## Features

- **Native program**: 60 frames per second, matched to your screen, with an optional 59.73 Hz mode for VRR displays.
- **Enhanced screen**: 320 x 180 widescreen that shows more of the level. The original 240 x 160 screen is one click away.
- **Screen colors**: raw colors, or the look of each Game Boy Advance screen (unlit, SP frontlit, SP backlit) and a classic one. Change it in the launcher or in the `ESC` menu.
- **Discord status**: shows the level, character, lives and score, or your multiplayer match. You can turn it off in the launcher.
- **Better sound**: music mixed in 16 bits at your sound card's rate, or the original sound if you prefer it.
- **Prepared on your PC**: the package carries the launcher, the recompiler and a small portable compiler. It needs no internet, no installation and no developer tools.
- **Optional mod**: play the original game or, if you have it, the game with a mod you downloaded yourself. Each one is prepared once, and you switch between them with a click.
- **Two languages**: launcher and game in English or Brazilian Portuguese. Pick one with a click.
- **Multiplayer for 2 to 4 players**, one PC each: Classic and Battle modes, on the local network or over the Internet with a room code. It uses rollback, so your own buttons answer quickly on a real connection.
- **Encrypted matches**: every match is encrypted end to end with libsodium and CPace. If the secure handshake fails, the connection is refused; there is no unencrypted mode.

## How to play

You need Windows 10 or 11 (64 bits), a video card with OpenGL 3.0 or newer, and two files of your own:

| File | Exact version | Size | SHA-256 |
|---|---|---|---|
| ROM | *Super Mario Advance (USA, Europe)*, clean and unmodified `.gba` | 4,194,304 bytes | `d29dec02caacbf449e2a93c6042258b0669542e102eb0e6fd0eb92a5411e0244` |
| BIOS | Game Boy Advance BIOS, `gba_bios.bin` | 16,384 bytes | `fd2547724b505f487e6dcb29ec2ecff3af35a841a77ab2e85fd87350abd36570` |

1. Extract the whole folder somewhere you can write to and open `Super Mario Advance.exe`.
2. Choose your ROM and your BIOS. Each one gets a green mark when it is the right file. If it is not, the launcher tells you what is wrong with it.
3. Optional: choose a mod (see below).
4. Press **PREPARE**. The launcher checks the files, translates the game and compiles it, with a progress bar. This happens **once**: about 5 minutes on a fast six-core PC, and an estimated 10 to 30 minutes on a modest one. You can cancel at any time.
5. **PLAY** unlocks. From then on the game opens straight away.

It is prepared again only when something changes: another version of the port, or the first time you turn a mod on. If anything fails, the launcher says so and leaves the details in `local/prepare-log.txt`.

Saves are kept in the `saves` folder. `ESC` opens the in-game menu, in English or Portuguese.

### Mod (optional)

No mod is included. **This hack is recommended:** <https://www.romhacking.net/hacks/10314/> (*SNES Restoration*, by Yutuz). Download it from its page and choose the file in the **MOD** row of the launcher, either the `.zip` as it comes or the `.bps` inside it. The launcher recognizes the file by its SHA-256:

`930d3a9a574581931258f5c92580c56b96edf54e7e304d140f03ca211ed76b7f` (`SMAFIXMUSIC.bps`)

Keep using the **clean** ROM: the mod is applied to a copy in memory, and your file is never changed. You can turn the mod off or remove it at any time. Widescreen, sound, translation, saves and multiplayer work both ways.

### Discord status

If the Discord app is open on the same PC, your profile can show what you are playing. The game talks only to that app, on your own computer, and contacts no server itself. It sends the game and mod in use, the level, character, lives, score, playing time and, in multiplayer, the mode and the number of players. It never sends file names, player names, room codes or addresses. To turn it off, set **Show on Discord** to **Off** in the launcher.

### If your antivirus complains

The programs in the package are not signed, because a certificate costs money, and new unsigned programs sometimes get a "machine learning" alert by mistake. They are plain compiler output, with no packer. You can compare your download with `SHA256SUMS.txt`, or build everything yourself with the steps below. Do not turn your antivirus off.

Do not ask for ROM or BIOS files in the issues. Those requests are closed.

## Multiplayer and your privacy

- Everyone needs the **same version** of the port and the **same mode**: all with the original ROM, or all with the mod. The launcher checks this before a match and says what is different.
- Each PC runs the consoles of everyone in the match, so 4 players need more power than 2. A modest PC may fall below 60 frames per second with 4.
- Matches are **peer to peer**: the players' computers talk directly to each other. **The people in your room can see your IP address**, and you can see theirs. Encryption protects the contents of the match, not your address. Play over the Internet with people you trust.
- **A room code contains the address of whoever created the room** and the key to join it. Send it in private and do not post it in public.
- **Choose a room password** on shared networks such as schools, hotels and cafés, and send the password separately from the code.
- To find out your public address, Internet mode asks a public STUN server (Google's, then Cloudflare's). They see your IP address, as any website does. Nothing is sent to the authors of this project, and local network mode contacts no server at all.
- Rooms use UDP port 7777; the local network list uses UDP port 48777. The port never opens anything on your router. Some mobile and company networks block direct connections, and there is no relay server for them.

## Building from source

Install [MSYS2](https://www.msys2.org/), open the **MSYS2 UCRT64** shell and run:

```sh
pacman -S --needed git mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,python,sdl2-compat,sdl3,zlib}
```

Then, in the project folder:

```sh
python tools/build.py            # launcher, engine and recompiler. Needs no ROM and no BIOS
python tools/package.py          # dist/: the offline package, its .zip and SHA256SUMS.txt
```

`launcher/discord_app_id.txt` holds the public ID of the Discord application that names the game. If the file is empty, the status is simply not shown.

That is the same thing [GitHub Actions does](.github/workflows/release.yml), and the result is the complete package players download.

### What is ours and what comes from your ROM

| Part | Where | In this repository? |
|---|---|---|
| Port code, hooks, translation, tools | `src/`, `tools/` | Yes |
| Recompiler, runtime, network, launcher | `engine/`, `recomp-ui/` | Yes, see [UPSTREAM.md](UPSTREAM.md) |
| Launcher pictures and program icon | `launcher/`, `src/programa.ico`, drawn by `tools/art.py` | Yes, original drawings |
| Portable compiler | GCC and GNU binutils, taken from MSYS2 by `tools/compilador.py` | No, only in the package |
| Addresses inside the game | `game.toml`, `src/traducao_dados.h` | Yes: positions and our own differences, no pieces of the ROM |
| Translated game and BIOS code | `local/`, on the player's PC | **No.** The launcher makes it there, from the player's own files |
| ROM, BIOS and mods | wherever the player keeps them | **Never** |

What the launcher leaves in the `local` folder is derived from your ROM and BIOS. Do not share that folder.

`python tools/audit.py PATH` checks a folder, a zip or the repository, with its whole history, for ROM, BIOS or mod files, raw pieces of them, saves, packed programs and personal paths.

## Credits

- **[NullBeans67](https://github.com/NullBeans67)**, creator of this port: idea, direction, design choices and testing
- **gbarecomp**, the recompiler and runtime, by Matthew Stanley and contributors
- Everyone listed in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md)

## License

The project is under the [PolyForm Noncommercial License 1.0.0](LICENSE), the license of the engine it is built on. You may use, study, change and share it for any **noncommercial** purpose. Because of that limit it is "source available" rather than open source as the OSI defines it. Some parts have more permissive terms; [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) says which.

## Legal notice

*Super Mario Advance*, Mario, Game Boy Advance and all related names and characters belong to Nintendo. They are mentioned only to say what this program works with. The project is free, earns no money, and contains no ROM, no BIOS, no pieces of either and no program made from them. The recommended mod is the work of its author, is not included here and is not part of this project. You are responsible for using copies you are legally entitled to.

If you hold rights to something here and want it changed or removed, please open an issue.
