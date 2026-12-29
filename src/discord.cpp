#include "discord.h"
#include "traducao.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace discord {
namespace {

bool com_mod = true;

// Lugares na memoria interna do console (0x03000000). So leitura.
enum : unsigned {
    kModo = 0x19B0,        // 2 titulo, 3 jogo principal, 4 Mario Bros.; em rede: 1 menus, 0 com sub 1 partida
    kSub1 = 0x1991, kSub2 = 0x1992,
    kFase = 0x1160,        // 0 a 19: 1-1 a 7-2
    kVidas = 0x1161,
    kPontos = 0x114C,      // 32 bits, em dezenas
    kPersonagem = 0x1C70,  // Mario, Peach, Toad, Luigi
    kVida = 0x1C76,        // 15, 31, 47...: um coracao a cada 16
    kFaseMB = 0x1DFC,      // 16 bits
    kPontosMB = 0x1E10,    // 16 bits
    kVidasMB = 0x1E35,
    kEscolhaMulti = 0x5CB8 // 0 classico, 1 batalha
};

unsigned le16(const std::uint8_t* p) { return p[0] | p[1] << 8; }

const char* t(const char* pt, const char* en) { return traducao::idioma() == 0 ? pt : en; }

std::string milhar(unsigned n) {
    std::string s = std::to_string(n);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(i, t(".", ","));
    return s;
}
std::string conta(unsigned n, const char* um, const char* varios) { return std::to_string(n) + " " + (n == 1 ? um : varios); }
std::string vidas(unsigned n) { return conta(n, t("vida", "life"), t("vidas", "lives")); }
std::string pontos(unsigned n) { return milhar(n) + t(" pontos", " points"); }

}  // namespace

void usa_mod(bool mod) { com_mod = mod; }

const char* aplicativo() {
    static const std::string id = [] {
        std::filesystem::path pasta;
#if defined(_WIN32)
        wchar_t nome[1024];
        const DWORD n = GetModuleFileNameW(nullptr, nome, 1024);
        if (n && n < 1024) pasta = std::filesystem::path(nome).parent_path();
#endif
        std::ifstream arquivo(pasta / "assets" / "discord_app_id.txt");
        std::string linha;
        while (std::getline(arquivo, linha)) {
            while (!linha.empty() && (linha.back() == '\r' || linha.back() == ' ')) linha.pop_back();
            if (linha.size() >= 15 && linha.size() <= 22 && linha.find_first_not_of("0123456789") == std::string::npos) return linha;
        }
        return std::string();
    }();
    return id.c_str();
}

bool descreve(const gbarecomp::GamePresenceInput& in, gbarecomp::GamePresence& p) {
    const std::uint8_t* m = in.iwram;
    const unsigned modo = m[kModo], sub1 = m[kSub1], sub2 = m[kSub2];
    static const bool sonda = std::getenv("SMA_DISCORD_SONDA") != nullptr;
    if (sonda) std::fprintf(stderr, "[discord] modo=%u sub=%u,%u escolha=%u jogadores=%u fase=%u/%u vidas=%u/%u\n", modo, sub1, sub2,
                            m[kEscolhaMulti], in.players, m[kFase], le16(m + kFaseMB), m[kVidas], m[kVidasMB]);
    p.large_text = std::string("Super Mario Advance, ") + (com_mod ? t("com o mod SNES Restoration", "with the SNES Restoration mod") : t("jogo original", "original game"));

    if (in.players > 1) {
        p.small_image = "multiplayer";
        p.small_text = conta(in.players, "", t("jogadores em rede", "players online"));
        p.party_size = p.party_max = in.players;
        p.details = "Multiplayer";
        if (in.connecting) p.state = t("Conectando os jogadores", "Connecting the players");
        else if (modo != 0 || sub1 != 1) p.state = t("Escolhendo o modo", "Choosing the mode");
        else {
            p.details += m[kEscolhaMulti] == 1 ? t(": Batalha", ": Battle") : t(": Clássico", ": Classic");
            const unsigned fase = le16(m + kFaseMB);
            p.state = m[kEscolhaMulti] == 1 || !fase || fase > 99 ? std::string(t("Em partida", "In a match"))
                                                                    : std::string(t("Em partida, fase ", "In a match, phase ")) + std::to_string(fase);
        }
        return true;
    }

    p.small_image = "solo";
    p.small_text = t("1 jogador", "1 player");
    if (modo == 3) {
        const unsigned fase = m[kFase];
        if (sub1 == 4) { p.details = t("Vendo o final do jogo", "Watching the ending"); p.state = pontos(static_cast<unsigned>(le16(m + kPontos) | le16(m + kPontos + 2) << 16) * 10); return true; }
        if (sub1 != 1 || fase > 19) { p.details = "Super Mario Bros. 2"; p.state = t("Entre fases", "Between levels"); return true; }
        static const char* const nomes[] = {"Mario", "Peach", "Toad", "Luigi"};
        const std::string onde = std::to_string(fase / 3 + 1) + "-" + std::to_string(fase % 3 + 1);
        const unsigned total = static_cast<unsigned>(le16(m + kPontos) | le16(m + kPontos + 2) << 16) * 10;
        p.details = std::string("Super Mario Bros. 2, ") + t("fase ", "World ") + onde;
        if (sub2 == 6) { p.state = std::string(t("Fim de jogo, ", "Game over, ")) + pontos(total); return true; }
        const char* quem = m[kPersonagem] < 4 ? nomes[m[kPersonagem]] : "Mario";
        p.state = std::string(quem) + ", " + vidas(m[kVidas]) + ", " + pontos(total);
        p.small_text = std::string(quem) + ", " + conta((m[kVida] >> 4) + (m[kVida] ? 1u : 0u), t("coração", "heart"), t("corações", "hearts"));
        return true;
    }
    if (modo == 4) {
        const unsigned fase = le16(m + kFaseMB);
        p.details = "Mario Bros. Classic";
        if (sub1 != 1 || !fase || fase > 99) { p.state = t("Na tela inicial", "On the title screen"); return true; }
        p.details += std::string(", ") + t("fase ", "phase ") + std::to_string(fase);
        p.state = sub2 == 5 ? std::string(t("Fim de jogo", "Game over")) : vidas(m[kVidasMB]);
        p.state += ", " + pontos(le16(m + kPontosMB));
        return true;
    }
    p.details = t("No menu principal", "In the main menu");
    p.state = t("Escolhendo o jogo", "Choosing a game");
    return true;
}

}  // namespace discord
