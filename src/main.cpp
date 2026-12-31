#include "game_entry.h"
#include "gba_ppu.h"
#include "gba_bus.h"
#include "runtime_bus_bridge.h"
#include "mod_function_hooks.h"
#include "multiplayer_launch.h"
#include "multiplayer_session.h"
#include "gba_netplay_build_identity.h"
#include "runtime_arm.h"
#include "view_config.h"
#include "traducao.h"
#include "discord.h"
#if defined(GBARECOMP_ENGINE_LIBRARY)
#include "local_game.h"
#endif

#include <stdexcept>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <unordered_map>
#include <utility>

namespace {

using namespace gba;
using namespace gbarecomp;

uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }

constexpr int kIds = 0x300;    // blocos que o jogo conhece
bool art[3][65536];        // tiles de fundo ja vistos no centro
bool seen[3][64];
int seen_at[3][64];            // tile do cenario que a coluna mostrava
uint32_t seen_sum[3][64];     // e o conteudo dela naquele momento          // colunas dos fundos que ja apareceram na tela
int last_hofs[3];
int place = -1;
bool vertical = false, valid = false;
bool fresh[3];             // o centro ja foi conferido neste quadro?
bool exact[3];             // e bate com o mapa do jogo
int end_x = 1 << 30;       // fim da fase, em pixels
unsigned map_version = 1;  // muda quando o jogo carrega outro mapa

void new_area(int id) {
    place = id;
    vertical = valid = false;
    end_x = 1 << 30;
    ++map_version;
    for (int bg = 0; bg < 3; ++bg) fresh[bg] = exact[bg] = false;
    for (auto& row : art) for (auto& v : row) v = false;
    for (auto& row : seen) for (auto& v : row) v = false;
    for (auto& row : seen_at) for (auto& v : row) v = -(1 << 30);
    for (auto& v : last_hofs) v = -1;
}

// Bloco na posicao (mx, my) do mapa; -1 se fora dele. As paginas de 16 x 15
// blocos ficam lado a lado nas areas horizontais e empilhadas nas verticais.
int level_id(GbaBus* bus, int mx, int my) {
    if (mx < 0 || my < 0) return -1;
    if (vertical ? mx >= 16 : my >= 15) return -1;
    const int index = vertical ? my * 16 + mx
                               : (mx / 16) * 240 + my * 16 + (mx % 16);
    if (index >= 11 * 240) return -1;
    const int id = le16(bus->ewram_ptr() + index * 2);
    return id < kIds ? id : -1;
}

int level_key(GbaBus* bus, int wx, int wy) {
    if (wx < 0 || wy < 0) return -1;
    const int id = level_id(bus, wx >> 4, wy >> 4);
    return id < 0 ? -1 : id * 4 + ((wx >> 3) & 1) * 2 + ((wy >> 3) & 1);
}

uint16_t map_entry(GbaBus* bus, unsigned cnt, int col, int row) {
    const unsigned off = ((cnt >> 8) & 31) * 0x800 + (col >> 5) * 0x800 +
                         (row * 32 + (col & 31)) * 2;
    return le16(bus->vram_read_view().data() + off);
}

// O cenario repete este par de tiles lado a lado em algum lugar? (chao, morro)
bool tiles_itself(GbaBus* bus, unsigned cnt, int first, uint16_t a, uint16_t b) {
    struct Answer { bool yes = false; unsigned when = 0; };
    static std::unordered_map<uint32_t, Answer> memo;
    static int owner = -2;
    static unsigned calls = 0;
    ++calls;
    if (owner != place) { owner = place; memo.clear(); }
    Answer& m = memo[(uint32_t(a) << 16) | b];
    if (m.yes || (m.when && calls - m.when < 2500)) return m.yes;   // uma consulta por tile
    m.when = calls;
    for (int row = 0; row < 32 && !m.yes; ++row)
        for (int c = first; c + 3 < first + 32; c += 2)
            if (map_entry(bus, cnt, c, row) == a && map_entry(bus, cnt, c + 1, row) == b &&
                map_entry(bus, cnt, c + 2, row) == a && map_entry(bus, cnt, c + 3, row) == b) {
                m.yes = true;
                break;
            }
    return m.yes;
}

// Prolonga o bloco da borda; quinas, portas e pilares ficam de fora.
int extend_edge(GbaBus* bus, unsigned cnt, int first, bool left,
                int col, int row, uint16_t* out) {
    const int edge = first + (left ? 0 : 30);
    const uint16_t pair[2] = {map_entry(bus, cnt, edge, row),
                              map_entry(bus, cnt, edge + 1, row)};
    if (!tiles_itself(bus, cnt, first, pair[0], pair[1])) return 0;
    *out = pair[col & 1];
    return 1;
}

uint32_t column_sum(GbaBus* bus, unsigned cnt, int col) {
    uint32_t h = 2166136261u;
    for (int r = 0; r < 32; ++r) h = (h ^ map_entry(bus, cnt, col, r)) * 16777619u;
    return h;
}

// Coluna de fundo ja carregada? As que o jogo ainda nao desenhou guardam
// restos de telas anteriores, misturados com tiles vazios.
bool column_loaded(GbaBus* bus, unsigned cnt, int bg, int col, int vofs) {
    static int memo_pos[3][64];
    static bool memo[3][64];
    const int pos = last_hofs[bg] ^ int(unsigned(place) << 20) ^ 0x40000000;
    if (memo_pos[bg][col] == pos) return memo[bg][col];
    memo_pos[bg][col] = pos;
    int good = 0, total = 0;
    bool junk = false;
    for (int y = 0; y < 160; y += 8) {
        const uint16_t e = map_entry(bus, cnt, col, ((vofs + y) & 255) >> 3);
        if ((bg == 1 && (e == 0xA1B0 || e == 0xA181)) || (bg == 2 && e == 0x00A0)) junk = true;
        ++total;
        if (art[bg][e]) ++good;
    }
    // As nuvens nao se repetem a cada 512 px: se a coluna continua igual a
    // quando mostrava outro lugar, o jogo ainda nao a atualizou.
    if (bg == 2 && seen[bg][col] && column_sum(bus, cnt, col) == seen_sum[bg][col]) junk = true;
    return memo[bg][col] = !junk && good * 100 >= total * 45;
}

// As paginas depois do fim da fase vem preenchidas com um bloco so.
int level_end(GbaBus* bus) {
    // O jogo guarda a ultima pagina da fase; a memoria pode ter sobras depois.
    const int last = bus->iwram_ptr()[0x1A06];
    if (last <= 10) return (last + 1) * 256;
    const uint8_t* map = bus->ewram_ptr();
    for (int page = 10; page > 0; --page) {
        const uint16_t first = le16(map + page * 480);
        for (int i = 1; i < 14 * 16; ++i)
            if (le16(map + page * 480 + i * 2) != first) return (page + 1) * 256;
    }
    return 256;
}

// Tile de um bloco da fase, montado como o proprio jogo faz (08029DD4): a tabela
// em 083400E0 guarda os quatro tiles de cada bloco. Assim as laterais nunca
// dependem do que ja passou pela tela nem mostram restos de outra area.
uint32_t rom_at(const uint8_t* rom, uint32_t at) {
    return (le16(rom + at) | uint32_t(le16(rom + at + 2)) << 16) & 0x01FFFFFFu;
}

const uint8_t* game_state(GbaBus* bus) {
    const uint8_t* iw = bus->iwram_ptr();
    const uint32_t at = le16(iw + 0x1110) | uint32_t(le16(iw + 0x1112)) << 16;
    return at < 0x03000000u || at >= 0x03007F00u ? nullptr : iw + (at & 0x7FFF);
}

uint16_t block_tile(GbaBus* bus, int k) {
    const uint8_t* rom = bus->rom_ptr();
    const int id = k >> 2;
    const uint32_t table = rom_at(rom, 0x3400E0 + (id >> 8) * 4);
    const uint16_t entry = le16(rom + table + (id & 255) * 8 + ((k >> 1) & 1) * 2 + (k & 1) * 4);
    const uint8_t* game = game_state(bus);
    if (game && id > 0x26D && id <= 0x2C5) {   // blocos com outra paleta em certos lugares
        if (game[0x5F] == 1) return uint16_t((entry & 0x1FF) + 0x6000);
        if (le16(game + 0x10) == 3 && game[0x3D] == 0) return uint16_t((entry & 0xFF) + 0x2200);
    }
    return entry;
}

// O mesmo para os dois fundos (0802A50C e 0802A748). Paginas como as da fase.
bool scenery_tile(GbaBus* bus, int bg, int tx, int ty, uint16_t* out) {
    const uint8_t* game = game_state(bus);
    if (!game || tx < 0 || tx >= (vertical ? 32 : 11 * 32) || ty < 0 ||
        ty >= (vertical ? 11 * 30 : 30)) return false;
    const uint8_t* rom = bus->rom_ptr();
    const int id = bus->ewram_ptr()[(bg == 1 ? 0x1600 : 0x2100) +
                                    (tx >> 5) * 240 + (ty >> 1) * 16 + ((tx >> 1) & 15)];
    *out = 0xBF;
    if (id == 0xFF) return true;
    const int which = rom[(bg == 1 ? 0x3E741C : 0x3BEE88) +
                          bus->iwram_ptr()[0x1160] * 11 + le16(game + 0x12)];
    const uint32_t table = rom_at(rom, (bg == 1 ? 0x3BEC64 : 0x3BEE78) + which * 4);
    if (table >= 0x400000 - 0x800) return false;
    *out = le16(rom + table + id * 8 + (tx & 1) * 2 + (ty & 1) * 4);
    return true;
}

// Cantos do cenario (ver fix_corners): nestes lugares vale a copia corrigida do tile.
struct Corner { int tx, ty; uint16_t from, to; };
std::vector<Corner> corners;
constexpr int kSpare = 0x370;      // primeiro tile livre para as copias

uint16_t corner_tile(int tx, int ty, uint16_t entry) {
    for (const Corner& c : corners)
        if (c.tx == tx && c.ty == ty && c.from == entry) return c.to;
    return entry;
}

// Uma vez por quadro: o centro da tela confere com o mapa? Enquanto o jogo troca
// de area, a tela ainda mostra a antiga e o mapa ja e o da nova.
void check_centre(GbaBus* bus, int bg, unsigned cnt, int base, int vofs) {
    if (fresh[bg]) return;
    fresh[bg] = true;
    int total = 0, same = 0;
    for (int tx = (base + 7) >> 3; tx < (base + 240) >> 3; ++tx)
        for (int ty = (vofs + 7) >> 3; ty < (vofs + 160) >> 3; ++ty) {
            uint16_t want = 0;
            if (bg == 0) {
                const int k = level_key(bus, tx * 8, ty * 8);
                if (k < 0) continue;
                want = block_tile(bus, k);
            } else if (!scenery_tile(bus, bg, tx, vertical ? ty : ty & 31, &want)) {
                continue;
            }
            ++total;
            if (map_entry(bus, cnt, tx & 63, ty & 31) == want) ++same;
        }
    const bool now = total > 100 && same * 10 >= total * 9;
    if (bg == 0 && now != exact[0]) ++map_version;
    exact[bg] = now;
    if (bg == 0) valid = now;
}

void set_end(int x) {
    if (x == end_x) return;
    end_x = x;
    ++map_version;
}

// Bloco de uma cor so (ceu, o preto em volta do vaso): continua ele mesmo.
bool flat_id(GbaBus* bus, int id) {
    const unsigned cnt = le16(bus->io().raw() + 0x08);
    const uint8_t* tiles = bus->vram_read_view().data() + ((cnt >> 2) & 3) * 0x4000;
    int colour = -1;
    for (int i = 0; i < 4; ++i) {
        const unsigned entry = block_tile(bus, id * 4 + i);
        const uint8_t* tile = tiles + (entry & 1023) * 32;
        for (int j = 0; j < 64; ++j) {
            const int pixel = (tile[j >> 1] >> ((j & 1) * 4)) & 15;
            const int value = pixel ? int(entry >> 12) * 16 + pixel : 0;
            if (colour < 0) colour = value;
            if (value != colour) return false;
        }
    }
    return true;
}

// As portas sao os unicos blocos do cenario com a paleta 5.
bool door_id(GbaBus* bus, int id) {
    if (id < 0) return false;
    for (int i = 0; i < 4; ++i)
        if ((block_tile(bus, id * 4 + i) >> 12) == 5) return true;
    return false;
}

// Area vertical: o bloco da ponta e o fim de um morro (60/62, ou o topo dele) ou de uma nuvem?
bool finished_edge(GbaBus* bus, int side, int my, int id) {
    static const int kEnd[2][2] = {{0x60, 0x101}, {0x62, 0x103}};
    static const int kTop[2][4] = {{0x125, 0x11D, 0x123, 0x11B}, {0x11C, 0x121, 0x124, 0x126}};
    if (id == kEnd[side][0] || id == kEnd[side][1]) return true;
    for (int top : kTop[side])
        if (id == top) return level_id(bus, side == 0 ? 0 : 15, my + 1) == kEnd[side][0];
    return false;
}

// O vazio desta linha: a cachoeira (5) ou o ar (34), pela outra ponta ou pelo que ha mais.
int open_block(GbaBus* bus, int side, int my) {
    const int across = level_id(bus, side == 0 ? 15 : 0, my);
    if (across == 5 || across == 34) return across;
    int water = 0, air = 0;
    for (int x = 0; x < 16; ++x) {
        const int id = level_id(bus, x, my);
        water += id == 5;
        air += id == 34;
    }
    return water > air ? 5 : 34;
}

// Fora do mapa: escolhe o bloco que mais aparece ao lado deste no resto da
// fase, dando preferencia aos lugares com os mesmos blocos acima e abaixo.
// Assim a rocha continua como rocha e a quina de um morro termina em ceu.
int neighbour_id(GbaBus* bus, int side, int depth, int my) {
    constexpr int kRows = 11 * 15;
    if (my < 0 || my >= kRows) return -1;
    struct Cell { unsigned version = 0; int id = -1; };
    static Cell memo[2][2][kRows];
    if (memo[side][depth][my].version == map_version) return memo[side][depth][my].id;

    const int width = vertical ? 16 : end_x / 16;
    const int height = vertical ? end_x / 256 * 15 : 15;
    const int step = side == 0 ? -1 : 1;
    auto source = [&](int y) {
        return depth == 0 ? level_id(bus, side == 0 ? 0 : width - 1, y)
                          : neighbour_id(bus, side, depth - 1, y);
    };
    const int self = source(my);
    // Porta encostada na lateral nao se repete na margem: vale o que ha acima.
    if (vertical && my > 0 && door_id(bus, self)) {
        const int above = neighbour_id(bus, side, depth, my - 1);
        memo[side][depth][my] = {map_version, above};
        return above;
    }
    // Morro ou nuvem que termina bem na ponta da sala (ja tem a borda desenhada): do lado
    // de fora ha agua ou ar. Escolhido pelos vizinhos, o topo se repetia sozinho na margem, e a
    // cachoeira aparecia dentro do morro (3-1).
    if (vertical && depth == 0 && finished_edge(bus, side, my, self)) {
        const int outside = open_block(bus, side, my);
        memo[side][depth][my] = {map_version, outside};
        return outside;
    }
    if (self >= 0 && flat_id(bus, self)) {
        memo[side][depth][my] = {map_version, self};
        return self;
    }
    int result = self, first = my, last = my;
    if (self >= 0 && my < height) {
        // Blocos iguais empilhados (a lateral de um morro) decidem juntos.
        while (first > 0 && source(first - 1) == self) --first;
        while (last + 1 < height && source(last + 1) == self) ++last;
        const int above = source(first - 1), below = source(last + 1);
        std::unordered_map<int, int> votes;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                if (level_id(bus, x, y) != self) continue;
                const int next = level_id(bus, x + step, y);
                if (next < 0) continue;
                int score = 1;
                if (above >= 0 && level_id(bus, x, y - 1) == above) score += 6;
                if (below >= 0 && level_id(bus, x, y + 1) == below) score += 6;
                votes[next] += score;
            }
        int best = 0;
        for (const auto& [id, score] : votes)
            if (score > best || (score == best && id < result)) {
                best = score;
                result = id;
            }
    }
    for (int y = first; y <= last; ++y) memo[side][depth][y] = {map_version, result};
    return result;
}

int extend_level(GbaBus* bus, int wx, int wy, uint16_t* out) {
    const int width = vertical ? 256 : end_x;
    const int side = wx < 0 ? 0 : 1;
    const int depth = side == 0 ? (-wx - 1) >> 4 : (wx - width) >> 4;
    if (depth < 0 || depth > 1 || wy < 0) return 0;
    const int id = neighbour_id(bus, side, depth, wy >> 4);
    if (id < 0) return 0;
    const int k = id * 4 + ((wx >> 3) & 1) * 2 + ((wy >> 3) & 1);
    *out = block_tile(bus, k);
    return 1;
}

// Area vertical em que da para sair por um lado da tela e entrar pelo outro? O
// bloco 34 e o ar. Salas fechadas por paredes nao tem passagem nenhuma.
bool sides_open = false;
bool side_air[2] = {};            // so um lado aberto: o fundo continua daquele lado

void find_openings(GbaBus* bus) {
    const int rows = level_end(bus) / 256 * 15;
    int open = 0, air[2] = {};
    for (int y = 0; y < rows; ++y) {
        const uint8_t* at = bus->ewram_ptr() + y * 32;
        air[0] += le16(at) == 34;
        air[1] += le16(at + 30) == 34;
        if (le16(at) == 34 && le16(at + 30) == 34) ++open;
    }
    sides_open = open >= 2;
    for (int side = 0; side < 2; ++side) side_air[side] = air[side] >= 2;
}

// Area vertical por dentro de um vaso grande: o desenho do fundo (BG1) nao encosta em
// nenhuma das pontas (la fica um bloco liso e opaco, em quase toda a altura), entao
// ele nao da a volta: esse bloco continua para os lados.
bool lone_picture = false;
uint16_t lone_edge = 0;

void find_lone_picture(GbaBus* bus) {
    const uint8_t* vram = bus->vram_read_view().data();
    const uint8_t* tiles = vram + ((le16(bus->io().raw() + 0x0A) >> 2) & 3) * 0x4000;
    const int rows = level_end(bus) / 256 * 30;
    lone_picture = scenery_tile(bus, 1, 0, 0, &lone_edge);
    const uint8_t* tile = tiles + (lone_edge & 1023) * 32;
    for (int i = 0; lone_picture && i < 32; ++i)
        lone_picture = tile[0] != 0 && tile[i] == tile[0] && (tile[i] >> 4) == (tile[i] & 15);
    int same = 0;
    for (int y = 0; lone_picture && y < rows; ++y)
        for (int x : {0, 1, 30, 31}) {
            uint16_t entry = 0;
            if (scenery_tile(bus, 1, x, y, &entry) && entry == lone_edge) ++same;
        }
    lone_picture = lone_picture && same >= rows * 2;
}

int place_kind(GbaBus* bus);
bool inside_jar(GbaBus* bus);
int shown_kind = 0;            // o lugar que esta na tela (place_kind, sem se adiantar)
bool in_subspace(GbaBus*) { return shown_kind == 2; }

// O jogo troca o estado do jogador um ou dois quadros antes de apagar a tela, e a
// imagem pulava para o lado. O lugar so muda com a tela apagada.
void follow_place(GbaBus* bus, const uint8_t* io, bool jump) {
    static int waiting = 0;
    const int kind = bus->iwram_ptr()[0x1CCF] != 0 ? 2 : place_kind(bus);
    if (kind == shown_kind) { waiting = 0; return; }
    const unsigned display = le16(io);
    if (!jump && (display & 0x80) == 0 && (display & 0x1F00) != 0 && ++waiting < 12) return;
    shown_kind = kind;
    waiting = 0;
}

// Placar da tela Enhanced: coracoes e mundo perto do canto esquerdo, pontos perto do direito,
// moedas e vidas no centro da tela. Ele e so do BG3 (duas linhas de texto, mais os coracoes em
// sprites), e as tres partes andam em tiles inteiros. sma_bg_xy pede essas linhas numa altura
// fora da tela (kHudFar), para o motor perguntar aqui por todas as colunas.
constexpr int kHudFar = -256;
constexpr int kHudLeft = -3, kHudCentre = 1, kHudRight = 4;   // em tiles, a partir do original
bool split_hud = false;

bool hud_shown(GbaBus* bus, const uint8_t* io) {              // o texto do placar esta la?
    static const uint16_t kWorld[5] = {0xF35D, 0xF35E, 0xF35F, 0xF360, 0xF361};
    const unsigned cnt = le16(io + 0x0E);
    if ((cnt >> 14) != 0 || le16(io + 0x1C) || le16(io + 0x1E)) return false;
    for (int i = 0; i < 5; ++i)
        if (map_entry(bus, cnt, 4 + i, 0) != kWorld[i]) return false;
    return map_entry(bus, cnt, 20, 0) == 0xF34A && map_entry(bus, cnt, 24, 0) == 0xF34E;
}

int hud_tile(int hw_x, int row, uint16_t* out) {
    auto* bus = active_bus();
    if (!bus) return 0;
    const int col = hw_x >> 3;
    int from = -1;
    if (col - kHudLeft >= 0 && col - kHudLeft <= 9) from = col - kHudLeft;
    else if (col - kHudCentre >= 10 && col - kHudCentre <= 18) from = col - kHudCentre;
    else if (col - kHudRight >= 19 && col - kHudRight <= 29) from = col - kHudRight;
    if (from < 0) return 0;
    *out = map_entry(bus, le16(bus->io().raw() + 0x0E), from, row);
    return 1;
}

extern "C" int sma_margin_provider(int bg, int hw_x, int screen_y, uint16_t* out) {
    if (bg == 3 && split_hud && screen_y >= kHudFar && screen_y < kHudFar + 16)
        return hud_tile(hw_x, (screen_y - kHudFar) >> 3, out);
    if (bg > 2) return gba::g_ws_pillarbox ? 2 : 0;   // placar: so na area original
    auto* bus = active_bus();
    if (!bus) return 2;
    const uint8_t* iw = bus->iwram_ptr();
    const uint8_t* io = bus->io().raw();
    const unsigned cnt = le16(io + 0x08 + bg * 2);
    if (iw[0x19B0] != 3 || (cnt >> 14) != 1) return 2;

    const int area_id = (iw[0x1160] << 8) | iw[0x19FE];
    if (area_id != place) new_area(area_id);

    const int cam = le16(iw + 0x1168);
    const int raw_vofs = le16(io + 0x12);
    // O jogo marca 1 nas areas horizontais. Antes isto era deduzido da camera
    // e da altura do jogador, e cair num buraco parecia uma area vertical.
    const bool tall = iw[0x19EC] == 0 && cam <= 16;
    if (tall != vertical) {
        new_area(area_id);
        vertical = tall;
        std::fprintf(stderr, "[margin] area %d %s\n", area_id & 255,
                     tall ? "vertical" : "horizontal");
    }

    const int hofs = le16(io + 0x10 + bg * 4) & 511;
    const int vofs = le16(io + 0x12 + bg * 4) & 511;
    const int row = ((vofs + screen_y) & 255) >> 3;
    const int col = ((hofs + hw_x) & 511) >> 3;
    // Linhas acima e abaixo da imagem original: as colunas dela ja estao na
    // memoria de video, que guarda a altura inteira das areas horizontais.
    const bool inside = hw_x >= 0 && hw_x < 240;

    if (inside_jar(bus)) {     // vaso: a memoria de video tem a sala toda, e em volta e preto
        // Os fundos so tem as 30 colunas que o jogo mostra.
        if (col < 32 && (bg == 0 || inside)) return 2;
        *out = map_entry(bus, cnt, bg == 0 || hw_x < 0 ? 0 : 29, row);
        return 1;
    }

    if (in_subspace(bus)) {    // Subspace: uma tela unica de 256 px
        if (bg != 0) return inside ? 2 : 0;
        const int first = ((hofs + 120) & 511) >= 256 ? 32 : 0;
        if (col >= first && col < first + 32) return 2;
        // Sobram 32 px de cada lado: a parede ou o chao da ponta continua.
        // Porta encostada na ponta (paleta 5) nao se repete: vale a parede acima. A ponta da
        // madeira (fix_corners) tambem nao: atras dela o morro continua.
        const int side = first + (hw_x < 0 ? 0 : 30) + (col & 1);
        const uint16_t end = map_entry(bus, cnt, first + (hw_x < 0 ? 0 : 31), row);
        if ((end & 0x3FF) >= kSpare && (end & 0x3FF) < kSpare + 4) {
            *out = map_entry(bus, cnt, side, (row - 2) & 31);
            return 1;
        }
        if (!extend_edge(bus, cnt, first, hw_x < 0, col, row, out)) {
            const int edge = first + (hw_x < 0 ? 0 : 30) + (col & 1);
            int from = row;
            for (int i = 0; i < 3 && (map_entry(bus, cnt, edge, from) >> 12) == 5; ++i)
                from = (from - 2) & 31;
            *out = map_entry(bus, cnt, edge, from);
        }
        return 1;
    }

    if (vertical) {
        // A memoria de video so guarda as linhas perto da tela original; o que
        // passa dela vem do mapa da area.
        if (bg == 0) {
            const int left = int16_t(le16(io + 0x10));
            if (raw_vofs < 0x8000) {
                set_end(level_end(bus));
                check_centre(bus, 0, cnt, left, raw_vofs);
                if (valid) {
                    if (col >= 32) return extend_level(bus, left + hw_x, raw_vofs + screen_y, out);
                    const int k = level_key(bus, left + hw_x, raw_vofs + screen_y);
                    if (k < 0) return 2;
                    *out = block_tile(bus, k);
                    return 1;
                }
            }
            if (col < 32) return 2;
            return extend_edge(bus, cnt, 0, hw_x < 0, col, row, out);
        }
        if (bg == 1 && col >= 32 && lone_picture) {
            *out = lone_edge;
            return 1;
        }
        if (bg == 1 && col >= 32 && !sides_open && !side_air[hw_x < 0 ? 0 : 1]) return 0;
        const int from = col < 32 ? col : bg == 1 ? col - 32 : 63 - col;
        const int flip = col >= 32 && bg == 2 ? 0x400 : 0;
        const int down = int16_t(le16(io + 0x12 + bg * 4));
        check_centre(bus, bg, cnt, int16_t(le16(io + 0x10 + bg * 4)), down);
        if (!exact[bg] || !scenery_tile(bus, bg, from, (down + screen_y) >> 3, out)) {
            if (col < 32) return 2;
            *out = map_entry(bus, cnt, from, row);
        }
        *out = uint16_t(*out ^ flip);
        return 1;
    }

    if (bg != 0) {
        if (inside) return 2;
        const int far = int16_t(le16(io + 0x10 + bg * 4));   // sem dar a volta
        check_centre(bus, bg, cnt, far, vofs);
        if (exact[bg] && scenery_tile(bus, bg, (far + hw_x) >> 3, row, out)) return 1;
        const int pos = far ^ (vofs << 17);
        if (pos != last_hofs[bg]) {
            // A cada 16 px o jogo carrega duas colunas adiante: 32 px a esquerda
            // ou 256 a direita. Elas ja valem, mesmo sem ter passado pelo centro.
            static int last_step[3];
            const int now = far >> 4;
            if (last_hofs[bg] != -1 && now != last_step[bg] && std::abs(now - last_step[bg]) < 4) {
                const int dir = now < last_step[bg] ? -1 : 1;
                for (int s = last_step[bg] + dir;; s += dir) {
                    const int first = dir < 0 ? s * 2 - 4 : s * 2 + 32;
                    for (int c = first; c < first + 2; ++c) seen_at[bg][c & 63] = c;
                    if (s == now) break;
                }
            }
            last_step[bg] = now;
            last_hofs[bg] = pos;
            for (int x = 0; x <= 240; x += 8) {
                const int c = ((hofs + (x < 240 ? x : 239)) & 511) >> 3;
                seen[bg][c] = true;
                seen_at[bg][c] = (far + (x < 240 ? x : 239)) >> 3;
                seen_sum[bg][c] = column_sum(bus, cnt, c);
                for (int y = 0; y <= 160; y += 8) {
                    const int r = ((vofs + (y < 160 ? y : 159)) & 255) >> 3;
                    art[bg][map_entry(bus, cnt, c, r)] = true;
                }
            }
        }
        // Anda da borda visivel ate esta coluna; a partir da primeira que nao
        // foi carregada, espelha as anteriores, sem emenda.
        const int tile = (far + hw_x) >> 3;
        const int step = hw_x < 0 ? -1 : 1;
        for (int t = (far + (hw_x < 0 ? 0 : 239)) >> 3;; t += step) {
            const int c = t & 63;
            if (seen_at[bg][c] != t && (step < 0 || !column_loaded(bus, cnt, bg, c, vofs))) {
                const int mirror = (2 * t - step - tile) & 63;
                *out = uint16_t(map_entry(bus, cnt, mirror, row) ^ 0x400);
                return 1;
            }
            if (t == tile) return 2;
        }
    }

    const int base = cam + (((hofs - cam + 256) & 511) - 256);
    if (!fresh[0]) set_end(level_end(bus));
    check_centre(bus, 0, cnt, base, vofs);
    if (base + hw_x < 0 || (base + 240 <= end_x && base + hw_x >= end_x))
        return valid ? extend_level(bus, base + hw_x, vofs + screen_y, out)
                     : extend_edge(bus, cnt, hw_x < 0 ? 0 : ((end_x >> 3) - 32) & 63,
                                   hw_x < 0, col, row, out);
    if (!valid) return 2;      // trocando de area: vale o que esta na memoria de video
    const int k = level_key(bus, base + hw_x, vofs + screen_y);
    if (k < 0) return 0;
    *out = corner_tile((base + hw_x) >> 3, (vofs + screen_y) >> 3, block_tile(bus, k));
    return 1;
}

// Estado do jogador: 0 = fase, 1 e 3 = vaso, 2 = Subspace.
int place_kind(GbaBus* bus) {
    const uint8_t* iw = bus->iwram_ptr();
    const uint32_t at = le16(iw + 0x1110) | uint32_t(le16(iw + 0x1112)) << 16;
    if (at < 0x03000000u || at >= 0x03007F00u) return 0;
    return iw[(at & 0x7FFF) + 0x3E];
}

// Dentro do vaso o jogo mostra uma sala fechada de 256 px (1 = vaso comum, 3 = vaso
// com saida). Em volta dela nao existe mapa: fica preto.
bool inside_jar(GbaBus*) { return (shown_kind & 1) != 0; }

// --- Tela Enhanced (320 x 180) presa aos limites da fase ------------------
constexpr int kView = 320, kViewHeight = 180;
constexpr int kLeft = (kView - 240) / 2;         // onde comeca a imagem original
constexpr int kTop = (kViewHeight - 160) / 2;
constexpr int kRoomSide = (kView - 256) / 2;     // sobra ao lado de uma sala de 256 px
int view_left = kLeft, view_top = kTop;          // o mesmo canto, neste quadro
// Canto usado para desenhar. So muda na pausa: o menu e feito em volta da imagem original, que
// vai para o centro da tela, e os fundos continuam onde a fase parou.
int drawn_left = kLeft, drawn_top = kTop;

// Coracoes do placar: uma coluna de ate cinco, nos primeiros sprites. Quando ha menos,
// os lugares seguintes sao de outros sprites; por isso a posicao tambem e conferida.
bool heart(int index, uint16_t attr0, uint16_t attr1) {
    if (index < 4) return true;
    auto* bus = active_bus();
    if (index > 7 || !bus) return false;
    const uint8_t* first = bus->iwram_ptr() + 0x5700;
    return ((attr1 ^ le16(first + 2)) & 0xC1FF) == 0 && ((attr0 ^ le16(first)) & 0xC000) == 0 &&
           (attr0 & 255) == ((first[0] + index * 16) & 255);
}
int layer_left[4] = {kLeft, kLeft, kLeft, kLeft};
int layer_top[4] = {kTop, kTop, kTop, kTop};
bool wide_level = false;       // area horizontal em tela larga
bool wrap_level = false;       // area vertical em tela larga

// Perto dos limites da fase a imagem desliza (40 px para os lados, 10 para cima
// e para baixo), em vez de mostrar um pedaco inventado onde o personagem nao
// entra. O placar fica parado e os fundos andam na mesma proporcao de sempre.
extern "C" int sma_bg_xy(int bg, int hw_x, int hw_y, int* out_x, int* out_y) {
    const int dx = drawn_left - layer_left[bg], dy = drawn_top - layer_top[bg];
    if (bg == 3 && split_hud && hw_y + dy >= 0 && hw_y + dy < 16) {
        *out_x = hw_x + dx;
        *out_y = hw_y + dy + kHudFar;
        return 1;
    }
    if (dx == 0 && dy == 0) return 0;
    *out_x = hw_x + dx;
    *out_y = hw_y + dy;
    return 1;
}

// O jogo desenha sprites de -68 a 207; a tela acaba antes de 184. Os que
// estao parados fora da tela (sem uso) ficam todos em 160, com o resto zerado.
extern "C" int sma_obj_y(int index, uint16_t attr0, uint16_t attr1, uint16_t attr2, int* out_y) {
    static const uint8_t kHeight[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};
    const int raw = attr0 & 255;
    if (raw == 160 && attr1 == 0 && attr2 == 0) {
        *out_y = -256;
        return 1;
    }
    const int height = kHeight[std::min(attr0 >> 14, 2)][attr1 >> 14];
    *out_y = raw >= 184 || raw + height > 256 ? raw - 256 : raw;
    if (heart(index, attr0, attr1)) *out_y += kTop - drawn_top;
    return 1;
}

// Interior de um vaso: em volta da sala e preto, e nada aparece ali.
extern "C" int sma_room_bounds(int, int* left, int* right) {
    *left = kRoomSide - drawn_left;
    *right = *left + 256;
    return 1;
}

// Degrade do ceu (080014CC): a cada faixa o jogo troca a cor de fundo da linha,
// contando do alto da tela dele. Aqui a contagem vale do alto da tela inteira.
bool log_colours = false;          // a paleta 1 guarda as cores da madeira com as do morro
uint8_t log_source[16];

extern "C" void sma_row_palette(int y, uint8_t* palette) {
    static constexpr uint8_t kNone[30] = {};
    if (log_colours && !std::memcmp(palette + 34, kNone, sizeof kNone))   // so se o jogo nao a usa
        for (int i = 1; i < 16; ++i) std::memcpy(palette + 32 + i * 2, palette + log_source[i] * 2, 2);
    auto* bus = active_bus();
    if (!bus || bus->iwram_ptr()[0x1997] != 3) return;
    const uint8_t* lines = bus->ewram_ptr() + 0x2B00;
    const uint8_t* colours = bus->ewram_ptr() + 0x2B20;
    const uint16_t now = le16(palette);
    int want = 0;
    bool ours = false;
    for (int i = 0; i < 16; ++i) {
        if (le16(colours + i * 2) == now) ours = true;
        if (i > 0 && le16(lines + i * 2) <= y + drawn_top) want = i;
    }
    if (!ours) return;         // a tela esta apagando ou trocando de cor
    palette[0] = colours[want * 2];
    palette[1] = colours[want * 2 + 1];
}

// Porta toda aberta (080910A8): a folha virada vira um bloco preto de 8 x 16, escondido
// 255 pontos ao lado. Na tela larga ele aparecia como uma faixa preta. O fundo preto da
// porta e outro sprite, de 16 x 16.
bool door_leaf(uint16_t attr0, uint16_t attr1, uint16_t attr2) {
    if ((attr0 & 0xC000) != 0x8000 || (attr1 & 0xC000) != 0 || (attr2 & 0xF3FF) != 0x10D4) return false;
    auto* bus = active_bus();
    if (!bus) return false;
    const uint8_t* iw = bus->iwram_ptr();
    const uint32_t player = le16(iw + 0x5CF0) | uint32_t(le16(iw + 0x5CF2)) << 16;
    if (player < 0x03000000u || player >= 0x03007F00u) return false;
    const unsigned step = iw[(player & 0x7FFF) + 0x61];
    return step >= 1 && step <= 48;
}

extern "C" int sma_obj_x(int index, uint16_t attr0, uint16_t attr1, uint16_t attr2, int* out_x) {
    const int raw = attr1 & 511;
    if (door_leaf(attr0, attr1, attr2)) {
        *out_x = -256;
        return 1;
    }
    // Posicoes logo depois de 255 ficam a direita, na parte nova da tela.
    int x = raw >= 384 ? raw - 512 : raw;
    if (heart(index, attr0, attr1)) {
        *out_x = x + kLeft - drawn_left + (split_hud ? kHudLeft * 8 : 0);
        return gba::kWsObjScreenSpace;
    }
    *out_x = x;
    return 1;
}

int s16_at(const uint8_t* p) { return int16_t(le16(p)); }

// Coluna da tela onde comeca um fundo quando a imagem desliza. A velocidade vem
// do proprio jogo (estrutura em 03001110: byte 1 para o BG1, byte 2 para o BG2).
// Ela nao pode ser deduzida da camera: o jogo atualiza a camera um quadro antes
// dos fundos, e o fundo ia e voltava enquanto o personagem andava.
int parallax_left(const uint8_t* iw, const uint8_t* io, int bg, int start) {
    const uint32_t at = le16(iw + 0x1110) | uint32_t(le16(iw + 0x1112)) << 16;
    if (at < 0x03000000u || at >= 0x03007F00u) return kLeft;
    const unsigned speed = iw[(at & 0x7FFF) + bg];
    int shift = 0;
    if (bg == 1) shift = speed == 0 ? 1 : 0;
    else if (speed == 3) return kLeft;            // fundo parado
    else shift = speed == 1 ? 0 : 2;
    if (shift == 0) return view_left;
    const int layer = int16_t(le16(io + 0x10 + bg * 4));
    return std::clamp(layer - (((start + kLeft) >> shift) - kLeft), 0, kView - 240);
}

// O mesmo na altura. Nas areas horizontais os fundos descem metade e um quarto da
// camera, a partir de 32 e 48; nas verticais (0802B534) a partir de zero.
int parallax_top(const uint8_t* iw, const uint8_t* io, int bg, int start) {
    const uint32_t at = le16(iw + 0x1110) | uint32_t(le16(iw + 0x1112)) << 16;
    if (at < 0x03000000u || at >= 0x03007F00u) return view_top;
    const unsigned speed = iw[(at & 0x7FFF) + bg];
    const int camera = int16_t(le16(io + 0x12)), layer = int16_t(le16(io + 0x12 + bg * 4));
    const auto follow = [&](int y) {
        if (!wrap_level) return bg == 1 ? 32 + ((y + 1) >> 1) : 48 + ((y + 3) >> 2);
        if (bg == 1) return speed == 0 ? y >> 1 : y;
        return speed == 3 ? layer : speed == 1 ? y : y >> 2;
    };
    if (wrap_level && bg == 2 && speed == 3) return kTop;        // fundo parado
    if (std::abs(layer - follow(camera)) > 2) return view_top;
    // No alto de uma area vertical o fundo tambem acaba na linha zero: sem este limite
    // aparecia uma faixa preta em cima.
    const int top = view_top == kTop ? kTop
                                     : std::clamp(layer - (follow(start + kTop) - kTop), 0, kViewHeight - 160);
    return wrap_level ? std::min(top, std::max(layer, 0)) : top;
}

// Os geradores criam inimigos voadores na borda da tela original (tabelas em
// 0835A7BC e 0835A7C0). Na tela larga eles passam para fora da borda real. So a
// copia da ROM em memoria muda, e volta ao original nas outras telas.
void set_generators(GbaBus* bus, bool wide) {
    auto* table = const_cast<uint8_t*>(bus->rom_ptr()) + 0x35A7BC;
    const int left = -view_left - 18, right = kView - view_left + 2;
    wide = wide || wrap_level;
    const int want[4] = {wide ? right : 0xF0, wide ? left : -0x20,
                         wide ? left : 0, wide ? right : 0xEE};
    static bool checked = false, usable = false;
    if (!checked) {
        checked = true;
        usable = s16_at(table) == 0xF0 && s16_at(table + 2) == -0x20 &&
                 s16_at(table + 4) == 0 && s16_at(table + 6) == 0xEE;
    }
    if (!usable) return;
    for (int i = 0; i < 4; ++i) {
        table[i * 2] = uint8_t(want[i]);
        table[i * 2 + 1] = uint8_t(want[i] >> 8);
    }
}

// Limites que o jogo compara com a tela de 240 x 160: onde os inimigos nascem, onde
// os desenhos sao cortados e onde o que cai some. O recompilador so consulta esta
// funcao nos enderecos listados em game.toml. O resultado depende so da memoria do
// jogo e da tela escolhida, por isso o motor pode manter os atalhos de velocidade.
bool enhanced = true;             // conferido a cada quadro em view_frame

// O jogo cria os inimigos coluna por coluna, uma vez so, quando a borda passa por
// elas. Um estado salvo na 1.0.10 (ou a troca de Original para Enhanced no meio da
// fase) ainda nao passou pelas colunas entre a borda antiga e a nova: elas sao
// percorridas nos quadros seguintes, uma por quadro, de cada lado.
constexpr int kCatchUp = 7;
int catch_up[2] = {0, 0};          // colunas que faltam: esquerda, direita
bool side_used[2] = {false, false};

int wide_limits(uint32_t pc, uint32_t, uint32_t* out) {
    auto* bus = active_bus();
    if (!enhanced || !bus) return 0;
    const auto give = [&](uint32_t value) { *out = value; return 1; };
    // Borda esquerda da tela em relacao a camera do jogo (-80 a 0), como em place_view.
    const auto edge = [&] {
        const int cam = le16(bus->iwram_ptr() + 0x1168), end = level_end(bus);
        const int start = end < kView ? (end - kView) / 2 : std::clamp(cam - kLeft, 0, end - kView);
        return std::clamp(start - cam, -(kView - 240), 0);
    };
    const auto column = [&](int side, int distance) {
        side_used[side] = true;
        return give(uint32_t(std::max(48, distance - catch_up[side] * 16)));
    };
    // Area vertical: a sala inteira aparece de lado a lado.
    const auto tall = [&] { const uint8_t* game = game_state(bus); return game && game[0] == 0; };
    switch (pc) {
    // chefes: borda esquerda
    case 0x0803914Cu: case 0x080394D6u:
        return give(uint32_t(-81));
    // chefes: borda direita
    case 0x08039168u: case 0x080394F4u:
        return give(kView - 1);
    // chefes: borda de cima
    case 0x08039184u: case 0x08039514u:
        return give(uint32_t(-21));
    // chefes: borda de baixo
    case 0x0803919Cu: case 0x08039530u:
        return give(kViewHeight - 1);
    // nasce a esquerda (inicio da area)
    case 0x08040C16u: case 0x08040CB4u: case 0x08040CF8u:
        return give(128);
    // nasce a direita (inicio da area)
    case 0x08040C80u: case 0x08040CCAu: case 0x08040D0Eu:
        return give(368 / 2);
    // nasce a direita
    case 0x0804100Cu:
        column(1, kView - 240 + 48 + edge());
        return give((*out + 240) / 2);
    // nasce a esquerda
    case 0x0804104Au:
        return column(0, 48 - edge());
    // some abaixo da tela
    case 0x08042E12u: case 0x080A5504u: case 0x080B21F6u:
        return give(0xD0);
    // inimigos que cospem: so quando aparecem na tela
    case 0x0807CCFAu: case 0x08082FD4u: case 0x080409A8u:      // e o tremor do POW
        return give(tall() ? 0x200u : uint32_t(0x20 - edge()));
    case 0x0807CD0Eu: case 0x08082FE8u:
        return give(uint32_t(tall() ? 0x300 : kView + edge() + 16) / 2);
    case 0x080409BAu:
        return give(uint32_t(kView + edge()));
    case 0x0804096Au: return give(0x20 + kTop);
    case 0x0804097Cu: return give(0xA0 + kViewHeight - 160 - kTop);
    // pontos e vidas que sobem: ficam dentro da tela
    case 0x080A3E56u: case 0x080A3E6Eu:
        return give(uint32_t(0x10 - kTop));
    case 0x080A3E9Eu: case 0x080A3EB6u:
        return give(0xA0 + kViewHeight - 160 - kTop);
    case 0x080A446Au: case 0x080A4482u:
        return give(tall() ? uint32_t(-0x200) : uint32_t(0x20 + edge()));
    case 0x080A44A6u: case 0x080A44BEu:
        return give(tall() ? 0x300u : uint32_t(0xC0 + kView - 240 + edge()));
    // desenho: borda de cima
    case 0x08044E76u: case 0x0807B3FEu: case 0x0807C4A0u: case 0x0808075Eu: case 0x08080DB8u:
    case 0x08082912u: case 0x080835A4u: case 0x080838BEu: case 0x08087C2Eu: case 0x0808A37Cu:
    case 0x0808A7A0u: case 0x080902D6u: case 0x080911E6u: case 0x080918D6u: case 0x08092308u:
    case 0x0809555Cu: case 0x08095C7Au: case 0x0809AF6Eu: case 0x0809C8E6u: case 0x0809F05Eu:
    case 0x080A022Au: case 0x080A1D28u: case 0x080A56B6u: case 0x080AC59Au: case 0x080B193Au:
        return give(0x44);
    // desenho: borda esquerda
    case 0x0808A35Eu: case 0x0808A782u: case 0x080A1D08u:
        return give(0x70);
    default: return 0;
    }
}

// O corte a direita (303) e um numero guardado na ROM, junto de cada desenho. So a
// copia em memoria muda, e volta ao original na tela Original.
void set_draw_limit(GbaBus* bus, bool wide) {
    static const uint32_t kAt[] = {
        0x44F40, 0x7B528, 0x7C658, 0x7D64C, 0x7D9A8, 0x7EDA8, 0x7F008, 0x808E0, 0x80F6C,
        0x826C8, 0x82A00, 0x837B4, 0x83A20, 0x858DC, 0x87D6C, 0x8829C, 0x890B0, 0x897C8,
        0x89B00, 0x8A460, 0x8A908, 0x8C7B4, 0x8D1F0, 0x8E5C8, 0x9044C, 0x9129C, 0x919D4,
        0x9249C, 0x956A0, 0x95DA4, 0x97838, 0x9B0E0, 0x9CA50, 0x9F1C4, 0xA0394, 0xA1E90,
        0xA57B0, 0xAC6D4, 0xB1AC0,
    };
    static int now = 0;            // 0 = ainda nao conferido, 1 = original, 2 = largo
    auto* rom = const_cast<uint8_t*>(bus->rom_ptr());
    if (now == 0) {
        for (uint32_t at : kAt)
            if (at + 4 > bus->rom_size() || rom_at(rom, at) != 0x12F) { now = -1; break; }
        if (now == 0) now = 1;
    }
    if (now < 0 || (now == 2) == wide) return;
    now = wide ? 2 : 1;
    for (uint32_t at : kAt) rom[at] = wide ? 0x7F : 0x2F;
}

// Chefe de fogo da 4-3 (tipo 2A). No cartucho a area de contato dele (caixa 15) comeca 8 pontos
// a esquerda do desenho e acaba no meio dele: machucava pelo lado vazio, e a metade direita da
// chama nao encostava. Na Enhanced vale a caixa 22, do mesmo tamanho e centrada nos 32 pontos.
void set_boss_box(GbaBus* bus, bool wide) {
    constexpr uint32_t kBox = 0x362771 + 0x2A;      // caixa de cada tipo de inimigo
    if (kBox >= bus->rom_size()) return;
    auto* rom = const_cast<uint8_t*>(bus->rom_ptr());
    if (rom[kBox] == (wide ? 15 : 22)) rom[kBox] = wide ? 22 : 15;
}

struct Actor { uint8_t* game; uint8_t* player; int state; };

bool find_actor(GbaBus* bus, Actor* out) {
    uint8_t* iw = bus->iwram_ptr();
    const uint32_t g = le16(iw + 0x1110) | uint32_t(le16(iw + 0x1112)) << 16;
    const uint32_t p = le16(iw + 0x5CF0) | uint32_t(le16(iw + 0x5CF2)) << 16;
    if (g < 0x03000000u || g >= 0x03007C00u || p < 0x03000000u || p >= 0x03007C00u) return false;
    *out = {iw + (g & 0x7FFF), iw + (p & 0x7FFF), iw[(p & 0x7FFF) + 0x27]};
    return true;
}

void put16(uint8_t* at, int value) { at[0] = uint8_t(value); at[1] = uint8_t(value >> 8); }

// Salas de 256 pontos na tela Enhanced: as areas verticais e o Subspace. A sala fica parada
// no meio e vale na largura toda dos 320: os 32 pontos de cada lado continuam o cenario da
// ponta, com a mesma colisao do desenho. Nas areas verticais quem sai por um lado da tela entra
// pelo outro, como no jogo original, e so uma parede do cenario impede; a sala nao se repete.
// No Subspace das areas horizontais o jogo ja tinha uma parede invisivel: ela fica na borda.
int walled_room(GbaBus* bus) {           // 0 = nao, 1 = area vertical, 2 = Subspace
    Actor a;
    if (!enhanced || !bus || !find_actor(bus, &a)) return 0;
    const uint8_t* iw = bus->iwram_ptr();
    if (iw[0x19B0] != 3 || iw[0x1991] == 0) return 0;          // fora da fase
    // Em area vertical vale o estado do jogo, e nao o do quadro anterior: um estado salvo
    // aberto na borda da tela ainda dava a volta antiga por um quadro.
    if (a.game[0x3E] == 2) return a.game[0] == 0 || in_subspace(bus) ? 2 : 0;
    return a.game[0] == 0 && a.game[0x3E] == 0 ? 1 : 0;
}

int room_base(GbaBus* bus, const Actor& a) {
    return a.game[0] == 0 ? 0 : le16(bus->iwram_ptr() + 0x1168) & ~255;
}

constexpr int kAir = 34, kWall = 0x213;  // blocos do jogo: vazio e tijolo

// Area vertical: entre a borda direita e a esquerda ha 32 pontos escondidos, a largura do
// personagem. Ele sai inteiro por um lado antes de aparecer no outro, sem corte.
constexpr int kHidden = 32, kLap = kView + kHidden;

// Bloco da faixa ao lado da sala, o mesmo que sma_margin_provider desenha.
int strip_block(GbaBus* bus, const Actor& a, int kind, int x, int y) {
    if (x < -kRoomSide || x >= 256 + kRoomSide) {
        if (a.game[0] != 0) return kWall;
        // Trecho escondido: solido se um dos lados for, para ninguem sair dentro de uma parede.
        const int left = strip_block(bus, a, kind, -kRoomSide, y);
        const int right = strip_block(bus, a, kind, 255 + kRoomSide, y);
        return (left >> 8) >= (right >> 8) ? left : right;
    }
    if (y < 0) return kAir;
    if (kind == 1) {
        const int id = neighbour_id(bus, x < 0 ? 0 : 1, x < 0 ? (-x - 1) >> 4 : (x - 256) >> 4, y >> 4);
        return id < 0 ? kAir : id;
    }
    const uint8_t* map = bus->ewram_ptr();
    const int column = x < 0 ? 0 : 15;
    int at = a.game[0] == 0 ? (y >> 4) * 16 + column
                            : (room_base(bus, a) >> 8) * 240 + (y >> 4) * 16 + column;
    for (int i = 0; i < 2 && at >= 16 && door_id(bus, le16(map + at * 2)); ++i) at -= 16;
    return at * 2 + 2 <= 0x2B00 ? le16(map + at * 2) : kAir;
}

int leave(ArmCpuState* cpu);

// 0804B270: bloco do mapa em (G+0x14, G+0x16), devolvido em G+0x18.
int map_at(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    const int kind = walled_room(bus);
    Actor a;
    if (!kind || !find_actor(bus, &a)) return 0;
    int x = s16_at(a.game + 0x14) - room_base(bus, a);
    const int y = s16_at(a.game + 0x16);
    // 080A9984 (personagem) recua 16 pontos quando passa de 255: vale a posicao verdadeira.
    if (a.game[0] == 0 && (cpu->R[14] & ~1u) == 0x080A9AD2u) {
        const uint8_t* iw = bus->iwram_ptr();
        const uint32_t frame = cpu->R[7];
        if (frame >= 0x03000000u && frame < 0x03007F00u) {
            const uint8_t* slot = iw + (frame & 0x7FFF) + 4;
            const uint32_t from = le16(slot) | uint32_t(le16(slot + 2)) << 16;
            if (from >= 0x08000000u && (from & 0x1FFFFFF) < bus->rom_size())
                x = s16_at(a.player + 0x18) + int8_t(bus->rom_ptr()[from & 0x1FFFFFF]);
        }
    }
    if (x >= 0 && x < 256) return 0;
    put16(a.game + 0x18, strip_block(bus, a, kind, x, y));
    return leave(cpu);
}

// 0804B694 troca um bloco do mapa em (G+0x14, G+0x16). As faixas nao fazem parte do mapa.
int map_change(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    Actor a;
    if (!walled_room(bus) || !find_actor(bus, &a)) return 0;
    const int x = s16_at(a.game + 0x14) - room_base(bus, a);
    return x < 0 || x > 255 ? leave(cpu) : 0;
}

// Parede dos dois lados da tela, para o canto do personagem dentro da sala.
constexpr int kFirstX = 7 - kRoomSide, kLastX = 232 + kRoomSide;

// Area vertical: ha parede do cenario do outro lado, na altura do corpo? Entao nao da para sair
// da tela por ali, e o personagem para inteiro dentro dela.
bool edge_closed(GbaBus* bus, const Actor& a) {
    const int y = s16_at(a.player + 0x1A), kind = a.game[0x3E] == 2 ? 2 : 1;
    for (int down : {14, 28})
        if (strip_block(bus, a, kind, -kRoomSide - 1, y + down) > 0x1FF) return true;
    return false;
}

// 080A8950: encosta o personagem na parede. O final faz o mesmo que o jogo: marca o lado
// encostado e zera a velocidade nessa direcao (080AD490).
int side_wall(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    Actor a;
    if (!walled_room(bus) || !find_actor(bus, &a) ) return 0;
    const int x = s16_at(a.player + 0x18) - room_base(bus, a), way = a.player[0x42];
    if (way != 1 && way != 2) return 0;
    if (way == 1 ? x < kLastX : x > kFirstX) return leave(cpu);
    if (a.game[0] == 0 && (x < kFirstX - 8 || x > kLastX + 8 || !edge_closed(bus, a))) return leave(cpu);
    a.player[0x41] |= bus->rom_ptr()[0x367D62 + way - 1];
    const bool minus = way == 2;
    if (((a.player[0x0F] & 0x80) != 0) == minus && (le16(a.player + 0x0C) | le16(a.player + 0x0E))) {
        std::memset(a.player + 0x0C, 0, 4);
        a.player[0x8E] = 1;
    }
    if (((a.player[0x3B] & 0x80) != 0) == minus) std::memset(a.player + 0x38, 0, 4);
    return leave(cpu);
}

// 080ABF40: anda com o personagem e, em area vertical, passa de um lado ao outro. O jogo fazia
// isso a cada 256 pontos; aqui e na borda dos 320. Em cima de um inimigo, vai junto com ele.
int player_step(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    Actor a;
    if (!walled_room(bus) || !find_actor(bus, &a) || a.game[0] != 0 ||
        (cpu->R[0] & 0x7FFF) != uint32_t(a.player - bus->iwram_ptr())) return 0;
    const auto get = [&](int o) { return int32_t(le16(a.player + o) | uint32_t(le16(a.player + o + 2)) << 16); };
    if (!a.player[0x8E]) {
        int32_t x = get(0) + ((get(0x0C) + get(0x38)) >> 4);
        if (!a.player[0x90]) {
            const int32_t low = (kFirstX - 1) * 65536, high = (kLastX + 1) * 65536;
            if (((x < low && get(0) >= low) || (x > high && get(0) <= high)) && edge_closed(bus, a))
                x = std::clamp(x, low, high);
            if (x < (kFirstX - 31) * 65536) x += kLap * 65536;
            else if (x > (kLastX + 32) * 65536) x -= kLap * 65536;
        }
        put16(a.player, x);
        put16(a.player + 2, x >> 16);
        put16(a.player + 0x18, x >> 16);
    }
    std::memcpy(a.player + 0x15C, a.player + 0x38, 4);
    std::memset(a.player + 0x38, 0, 4);
    a.player[0x8E] = 0;
    return leave(cpu);
}

// 080AC9C4: troca de lugar. O jogo guarda so a posicao dentro dos 256 pontos; quem estava na
// faixa ao lado volta pela borda da sala em vez de aparecer do outro lado.
int place_change(uint32_t, int, ArmCpuState*) {
    auto* bus = active_bus();
    Actor a;
    if (!walled_room(bus) || !find_actor(bus, &a)) return 0;
    const int base = room_base(bus, a), x = s16_at(a.player + 0x18) - base;
    if ((x < 0 && x >= -96) || (x > 255 && x < 336)) {
        const int now = base + (x < 0 ? 7 : 217);
        put16(a.player + 0x18, now);
        put16(a.player + 2, now);
    }
    return 0;
}

// Termina uma funcao do jogo feita aqui: volta para quem chamou e tira a chamada
// da pilha do motor, como o "bx lr" original. Sem isso a pilha enche e o jogo fecha.
int leave(ArmCpuState* cpu) {
    cpu->R[15] = cpu->R[14] & ~1u;
    runtime_call_should_return(cpu->R[15]);
    return 1;
}

// Inimigos e itens no Subspace das areas horizontais, que tem parede. O jogo deixa o inimigo entrar 4 pontos na parede
// antes de virar, e os que andam pulando nem olham paredes: aqui todos viram com o corpo
// inteiro na tela.
void hold_inside(GbaBus* bus, const Actor& a, uint8_t* enemy, unsigned type) {
    if (enemy[0x4B]) return;                     // na mao do personagem
    if (type == 0x1B || type == 0x35 || (bus->rom_ptr()[0x3627EA + type] & 4)) return;   // passam
    const int base = room_base(bus, a), x = s16_at(enemy + 0x30);
    const int held = std::clamp(x, base - kRoomSide, base + 240 + kRoomSide);
    if (x == held) return;
    enemy[0] = enemy[1] = 0;
    put16(enemy + 2, held);
    put16(enemy + 0x30, held);
    const uint32_t speed = le16(enemy + 8) | uint32_t(le16(enemy + 10)) << 16;
    if (!speed || (int32_t(speed) < 0) != (x < held)) return;
    put16(enemy + 8, int(0u - speed));
    put16(enemy + 10, int((0u - speed) >> 16));
    if (enemy[0x42] == 1 || enemy[0x42] == 2) enemy[0x42] ^= 3;
}

// 080410E0: em area vertical, apaga o inimigo que ficou longe na altura (o lugar dele na lista
// serve para os proximos) e passa de um lado ao outro quem sai da tela. Aqui so muda a volta,
// que e na borda dos 320; o resto continua com o jogo.
int enemy_wrap(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    Actor a;
    if (!walled_room(bus) || !find_actor(bus, &a) || a.game[0] != 0) return 0;
    uint8_t* iw = bus->iwram_ptr();
    const uint32_t at = cpu->R[0];
    const uint32_t list = le16(iw + 0x5CD8) | uint32_t(le16(iw + 0x5CDA)) << 16;
    const unsigned slot = cpu->R[1] & 255;
    if (at < 0x03000000u || at >= 0x03007F00u || list < 0x03000000u || list >= 0x03007900u ||
        slot > 12) return 0;
    uint8_t* enemy = iw + (at & 0x7FFF);
    const uint8_t* all = iw + (list & 0x7FFF);
    const uint8_t kind = bus->rom_ptr()[0x3627EA + (le16(all + 0x5CE + slot * 2) & 255)];
    const int y = s16_at(enemy + 0x32), cam = le16(iw + 0x116A);
    if (!(kind & 1) && (y < cam - 0x70 || y > cam + 0x100)) return 0;    // o jogo apaga
    // As mesmas condicoes do jogo: quadro sim, quadro nao; nem na mao, nem com tudo parado.
    if (!(iw[0x1993] & 1) || !all[0x5C0 + slot] || (enemy[0x59] & 8) || enemy[0x4B] ||
        all[0x639] || (kind & 4)) return leave(cpu);
    const int x = s16_at(enemy + 0x30);
    const int move = x < -kRoomSide - 32 ? kLap : x > 256 + kRoomSide ? -kLap : 0;
    if (!move) return leave(cpu);
    put16(enemy + 2, s16_at(enemy + 2) + move);
    put16(enemy + 0x30, x + move);
    const int over = y - s16_at(a.player + 0x1A);
    if (a.player[0x90] && std::abs(s16_at(a.player + 0x18) - x) <= 32 && over >= 0 && over <= 56) {   // em cima dele
        put16(a.player + 2, s16_at(a.player + 2) + move);
        put16(a.player + 0x18, s16_at(a.player + 0x18) + move);
    }
    return leave(cpu);
}

// 080AE308: contato entre o personagem e um inimigo. Em area vertical o jogo mede a distancia
// so nos 256 pontos da sala dele. Na sala de 320, um inimigo a 256 pontos, do outro lado da
// tela, contava como encostado: morria-se por algo que nao estava ali. Tambem nao ha contato
// quando um dos dois esta inteiro no trecho escondido, entre uma borda e a outra.
int enemy_touch(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    Actor a;
    if (!walled_room(bus) || !find_actor(bus, &a) || a.game[0] != 0) return 0;
    const uint32_t at = cpu->R[0];
    if (at < 0x03000000u || at >= 0x03007F00u) return 0;
    uint8_t* enemy = bus->iwram_ptr() + (at & 0x7FFF);
    const int x = s16_at(a.player + 0x18), ex = s16_at(enemy + 0x30);
    const auto hidden = [](int left, int width) {
        return left + width <= -kRoomSide || left >= 256 + kRoomSide;
    };
    const bool apart = std::abs(ex - x) > 128;
    if (!apart && (a.player[0x90] || (!hidden(x, 16) && !hidden(ex, 16)))) return 0;
    // O que o jogo faz quando nada encosta.
    std::memset(enemy + 0x50, 0, 4);
    enemy[0x43] &= 0x0F;
    enemy[0x68] = 0;
    return leave(cpu);
}

// 080413E0: liga o inimigo perto da tela e desliga o que ficou longe. O jogo
// media pela tela de 240 px, e o inimigo sumia ainda visivel na margem.
int enemy_awake(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    if (!bus) return 0;
    uint8_t* iw = bus->iwram_ptr();
    const uint32_t at = cpu->R[0];
    if (at < 0x03000000u || at >= 0x03007F00u) return 0;
    Actor a;
    if (walled_room(bus) == 2 && find_actor(bus, &a) && a.game[0] != 0)
        hold_inside(bus, a, iw + (at & 0x7FFF), cpu->R[1] & 0xFFFF);
    if (!wide_level && !wrap_level) return 0;
    if (iw[0x1993] & 1) {
        uint8_t* enemy = iw + (at & 0x7FFF);
        const unsigned type = cpu->R[1] & 0xFFFF;
        const int x = s16_at(enemy + 0x30) - le16(iw + 0x1168);
        const int y = s16_at(enemy + 0x32) - le16(iw + 0x116A);
        const bool always = type == 0x62 || type == 0x60;
        // Area vertical: a sala inteira esta na tela.
        const int low = wrap_level ? -0x90 : std::min(-0x20, -view_left - 34);
        const int high = wrap_level ? 0x190 : std::max(0x110, kView - view_left + 18);
        enemy[0x65] = always || (x >= low && x <= high && y >= -0x20 - view_top &&
                                 y <= 0xA8 + kViewHeight - 160 - view_top);
    }
    return leave(cpu);
}

// 08045948 apaga um inimigo. Em areas verticais, voadores (0807FAF8) e projeteis
// (080859F8) eram apagados na borda da tela original: enquanto aparecem na tela
// larga, seguem voando.
int keep_flying(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    const uint32_t from = cpu->R[14] & ~1u, at = cpu->R[0];
    const bool flyer = from == 0x0807FC1Eu;
    if (!wrap_level || !bus || (!flyer && from != 0x08085B12u) || at < 0x03000000u ||
        at >= 0x03007F00u) return 0;
    uint8_t* enemy = bus->iwram_ptr() + (at & 0x7FFF);
    const int x = s16_at(enemy + 0x30);
    if (x < -kRoomSide - 34 || x > 256 + kRoomSide + 2 || (!flyer && enemy[0x44])) return 0;
    const auto get = [&](int o) { return le16(enemy + o) | uint32_t(le16(enemy + o + 2)) << 16; };
    const auto put = [&](int o, uint32_t v) {
        for (int i = 0; i < 4; ++i) enemy[o + i] = uint8_t(v >> (i * 8));
    };
    int steps = 1;
    if (flyer) {
        if (enemy[0x44]) steps = 2;
        else if (int32_t(get(0xC)) > 0) put(0xC, get(0xC) - 0x800);
        else { put(0xC, 0); enemy[0x44] = 1; }
    }
    put(0, get(0) + get(8) * steps);
    if (flyer) put(4, get(4) + get(0xC));
    enemy[0x30] = enemy[2]; enemy[0x31] = enemy[3];
    enemy[0x32] = enemy[6]; enemy[0x33] = enemy[7];
    enemy[0x5A] = 0;
    return leave(cpu);
}

// 0809286C: monta a luz da porta com varios sprites de recorte e descarta os que
// saem da tela de 240 px. Igual a original, com o corte na borda real.
int door_light(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    if ((!wide_level && !wrap_level) || !bus) return 0;
    uint8_t* iw = bus->iwram_ptr();
    const uint8_t* rom = bus->rom_ptr();
    const auto le32 = [](const uint8_t* p) { return uint32_t(le16(p)) | uint32_t(le16(p + 2)) << 16; };
    const uint32_t at = cpu->R[0], list = le32(iw + 0x5CD8);
    const unsigned slot = cpu->R[1] & 255;
    if (at < 0x03000000u || at >= 0x03007F00u || list < 0x03000000u || list >= 0x03007900u ||
        slot > 12) return 0;
    const uint8_t* door = iw + (at & 0x7FFF);
    uint8_t* game = iw + (list & 0x7FFF);
    const uint32_t shape = le32(rom + 0x346368 + le16(game + 0x5CE + slot * 2) * 4) - 0x08000000u;
    if (shape >= bus->rom_size() - 0x1000) return 0;
    const unsigned count = le16(rom + shape);
    if (count > 32) return 0;
    const uint8_t* part = rom + shape + 2 + door[0x3E] * count * 8;
    const int x0 = s16_at(door + 0x30) - le16(iw + 0x1168);
    const int y0 = s16_at(door + 0x32) - le16(iw + 0x116A);
    const bool mirrored = door[0x44] != 0;
    unsigned used = game[0x5E8];
    for (unsigned i = 0; i < count; ++i, part += 8) {
        int x = int16_t(x0 + s16_at(part));
        if (mirrored && i > 2) x = int16_t(x0 - (s16_at(part) - 8));
        else if (mirrored && i == 2) x = int16_t(x0 - 16);
        const int y = int16_t(y0 + s16_at(part + 2));
        const unsigned tile = le16(part + 4), look = le16(part + 6);
        if (x >= kView - view_left || x < -view_left - 0x40 || y >= kViewHeight - view_top ||
            y < -view_top - 0x20 || used >= 128) continue;
        uint8_t* oam = iw + 0x5700 + used * 8;
        oam[2] = uint8_t(x);
        oam[3] = uint8_t((x >> 8 & 1) | (look >> 9 & 3) << 6 | (mirrored ? (door[0x44] & 1) << 4 : 0));
        oam[0] = uint8_t(y);
        oam[1] = uint8_t((oam[1] & 0x33) | 8 | (look >> 14) << 6);
        oam[4] = uint8_t(tile);
        oam[5] = uint8_t((tile >> 8 & 3) | 4 | (look & 15) << 4);
        ++used;
    }
    game[0x5E8] = uint8_t(used);
    return leave(cpu);
}

// 080A1494: moeda grande que o jogador ja pegou em outra vez. O jogo a desenhava um quadro sim,
// um nao: na tela lenta do GBA parecia transparente, num monitor pisca. Aqui ela aparece em todo
// quadro, como sprite translucido, e o motor mistura um pouco do fundo nela.
int ghost_coin(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    if (!bus) return 0;
    uint8_t* iw = bus->iwram_ptr();
    const uint8_t* rom = bus->rom_ptr();
    const auto le32 = [](const uint8_t* p) { return uint32_t(le16(p)) | uint32_t(le16(p + 2)) << 16; };
    const uint32_t at = cpu->R[0], list = le32(iw + 0x5CD8);
    const unsigned slot = cpu->R[1] & 255;
    if (at < 0x03000000u || at >= 0x03007F00u || list < 0x03000000u || list >= 0x03007900u ||
        slot > 12) return 0;
    const uint8_t* coin = iw + (at & 0x7FFF);
    uint8_t* game = iw + (list & 0x7FFF);
    const unsigned type = le16(game + 0x5CE + slot * 2);
    if (!le32(coin + 0x24) || type < 0x6F || type > 0x73) return 0;    // moeda nova: o jogo desenha
    const uint32_t shape = le32(rom + 0x346368 + type * 4) - 0x08000000u;
    if (shape >= bus->rom_size() - 0x1000) return 0;
    const unsigned count = le16(rom + shape);
    unsigned used = game[0x5E8];
    if (count > 4 || used + count > 128) return 0;
    const uint8_t* part = rom + shape + 2 + coin[0x3E] * 8;
    const int x0 = s16_at(coin + 0x30) - le16(iw + 0x1168);
    const int y0 = s16_at(coin + 0x32) - le16(iw + 0x116A);
    for (unsigned i = 0; i < count; ++i, part += 8, ++used) {
        const int x = x0 + s16_at(part), y = y0 + s16_at(part + 2);
        const unsigned tile = le16(part + 4), look = le16(part + 6);
        const unsigned flip = (look >> 7 & 1) ^ (coin[0x40] ? 1u : 0u);
        uint8_t* oam = iw + 0x5700 + used * 8;
        oam[0] = uint8_t(y);
        oam[1] = uint8_t((oam[1] & 0x33) | 4 | (look >> 14) << 6);      // 4 = translucido
        oam[2] = uint8_t(x);
        oam[3] = uint8_t((oam[3] & 0x0E) | (x >> 8 & 1) | flip << 4 | (coin[0x41] & 1) << 5 |
                         (look >> 9 & 3) << 6);
        oam[4] = uint8_t(tile);
        oam[5] = uint8_t((tile >> 8 & 3) | (((look >> 5) + coin[0x64]) & 3) << 2 | (look & 15) << 4);
    }
    game[0x5E8] = uint8_t(used);
    return leave(cpu);
}

// --- Camera da tela Enhanced ------------------------------------------------
// O jogo decidia quando mover a camera pela tela de 240 x 160. Nas areas verticais ele
// parava tudo e rolava 88 pontos, 2 por quadro; nas horizontais ela so subia por uma
// zona marcada no mapa ou pelo botao L; e de lado o personagem ficava preso no centro.
// Aqui ela segue o personagem o tempo todo, com uma folga em que fica parada.
bool follow_view = false;          // fase, vaso ou Subspace na tela Enhanced
constexpr int kSlack = 24;         // folga para cada lado do centro
constexpr int kHigh = 60, kLow = 84, kHighAir = 24;   // topo do personagem na tela de 180
int look_way = -1, look_now = 0;   // botao L: olhar para cima ou para baixo

// O Subspace de uma area vertical fica guardado depois do fim da fase (altura 2400) e e
// uma tela parada: quem cuida dela e o jogo. Seguir ali levava a camera para o fim da
// fase, e o personagem morria como se tivesse caido.
bool still_room(const Actor& a) { return a.game[0] == 0 && a.game[0x3E] == 2; }

// Altura da camera do jogo para este quadro. No maximo 8 pontos por quadro: e o que o
// jogo consegue acompanhar ao carregar linhas e criar inimigos (a cada dois quadros).
int follow_height(GbaBus* bus, const Actor& a, bool arriving = false) {
    const uint8_t* iw = bus->iwram_ptr();
    const int cam = le16(iw + 0x116A);
    if (!arriving && (a.state == 7 || a.state == 8)) return cam;   // perdeu a vida, trocando de lugar
    const int full = a.game[0] == 0 ? a.game[0x1A] * 240 + 64 : 64;
    int low = 0, high = full;
    const int area = iw[0x1160] * 11 + le16(a.game + 0x12);
    if (a.game[0] != 0 && area < 220) {
        low = le16(bus->rom_ptr() + 0xDD9E4 + area * 2);
        high = le16(bus->rom_ptr() + 0xDDB9C + area * 2);
    } else if (iw[0x1160] == 13 && le16(a.game + 0x12) == 4) {
        high = std::min(high, 0xC0);
    }
    const int first = low == 0 ? 0 : low - kTop;
    const int last = std::max(first, high == full ? high - 2 * kTop : high - kTop);
    const int now = std::clamp(cam - kTop, first, last);
    const int y = s16_at(a.player + 0x1A);
    const bool standing = arriving || a.player[0x29] == 0 || a.state == 1 || a.state == 3;   // ou subindo
    int want = now;
    if (y - now > kLow) want = y - kLow;
    else if (y - now < (standing ? kHigh : kHighAir)) want = y - (standing ? kHigh : kHighAir);
    want = std::clamp(want, first, last);
    if (!arriving && (le16(iw + 0x117A) & 0x200)) {    // L: olhar em volta
        if (look_now == 0) {
            look_now = look_way;
            if (look_now < 0 ? now <= first : now >= last) look_now = -look_now;
            look_way = -look_now;
        }
        want = std::clamp(look_now < 0 ? y - 146 : y - 16, first, last);
    } else {
        look_now = 0;
    }
    const int gap = want - now;
    const int next = now + std::clamp(gap / 4 + (gap > 0) - (gap < 0), -8, 8);
    const int aim = next <= first ? low : next >= last ? high : next + kTop;
    return cam + std::clamp(aim - cam, -8, 8);
}

// Ao chegar a uma area (porta, vaso, cipo, inicio) o jogo escolhe a camera pela tela pequena, e
// ela aparecia fora do lugar e corria ate o personagem. Aqui ela ja comeca onde vai parar.
void settle_height(GbaBus* bus, const Actor& a) {
    uint8_t* cam = bus->iwram_ptr() + 0x116A;
    for (int i = 0; i < 400; ++i) {
        const int next = follow_height(bus, a, true);
        if (next == le16(cam)) break;
        put16(cam, next);
    }
}

// 080B1410, a ultima a mexer na camera ao chegar a uma area vertical. A largura o jogo ja fez.
int arrive_tower(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    Actor a;
    if (!enhanced || !bus || !find_actor(bus, &a) || a.game[0] != 0 || a.game[0x3E] != 0) return 0;
    uint8_t* iw = bus->iwram_ptr();
    const int level = iw[0x1160], area = le16(a.game + 0x12), page = a.game[0x1C];
    // Tela do comeco, ou uma destas tres salas do fim: o jogo marca que ali nao se rola.
    a.game[0x242] = page == 0 || (page != a.game[0x1A] &&
                    ((level == 11 && area == 3 && page == 3) || (level == 14 && area == 3 && page == 3) ||
                     (level == 19 && area == 6 && page == 6)));
    put16(iw + 0x116A, std::max(0, s16_at(a.player + 0x1A) - (kHigh + kLow) / 2 + kTop));
    settle_height(bus, a);
    return leave(cpu);
}

// 080B3070, chamada por 08048AFC: chegou a uma area horizontal e a camera ja foi escolhida.
// O jogo continua dali e poe os fundos na altura certa.
int arrive_level(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    Actor a;
    if (!enhanced || !bus || (cpu->R[14] & ~1u) != 0x08048D54u || !find_actor(bus, &a) ||
        a.game[0x3E] != 0) return 0;
    uint8_t* iw = bus->iwram_ptr();
    settle_height(bus, a);
    const int cam = le16(iw + 0x1168), off = s16_at(a.player + 0x18) - cam - 112;
    const int move = off > kSlack ? off - kSlack : off < -kSlack ? off + kSlack : 0;
    if (!a.game[0x240] && (!a.game[0x34] || a.game[0x256]))
        put16(iw + 0x1168, std::clamp(cam + move, 0, a.game[0x1A] * 256 + 16));
    return 0;
}

// 080B2B0C: quanto a camera anda para o lado neste quadro.
int follow_side(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    Actor a;
    if (!wide_level || !bus || !find_actor(bus, &a)) return 0;
    if (a.game[0x240] || (a.game[0x34] && !a.game[0x256])) return 0;
    // Perto de um chefe (0x256) o jogo so segura a camera quando o personagem recua: a
    // folga ja faz isso. A regra original puxava 24 pontos de uma vez.
    a.game[0x34] = 0;
    const int off = s16_at(a.player + 0x18) - le16(bus->iwram_ptr() + 0x1168) - 112;
    const int move = off > kSlack ? off - kSlack : off < -kSlack ? off + kSlack : 0;
    a.game[0x35] = uint8_t(std::clamp(move, -8, 8));
    a.game[0x23C] = 0;
    a.game[0x23D] &= uint8_t(~4);
    return leave(cpu);
}

// 080B2CA4, area horizontal: altura da camera e dos dois fundos (080B3070).
int follow_level(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    Actor a;
    if (!follow_view || !bus || !find_actor(bus, &a)) return 0;
    uint8_t* iw = bus->iwram_ptr();
    const int cam = follow_height(bus, a);
    const int kind = a.game[0x3E], up = 0x40 - cam;
    const bool whole = kind == 1 || kind == 3 ||
                       ((iw[0x1160] == 6 || iw[0x1160] == 7) && le16(a.game + 0x12) == 0);
    put16(iw + 0x116A, cam);
    put16(iw + 0x116E, whole ? cam : 0x40 - (up >> 1));
    put16(iw + 0x1172, kind == 3 ? cam : 0x40 - (up >> 2));
    a.game[0x37] = 0;
    return leave(cpu);
}

// 080B3C74, area vertical.
int follow_tower(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    Actor a;
    if (!follow_view || !bus || !find_actor(bus, &a) || still_room(a)) return 0;
    if (a.game[0x38]) {            // rolagem que ja estava em curso (estado salvo antigo)
        a.game[0x38] = 0;
        a.player[0x46] = 0;
    }
    put16(bus->iwram_ptr() + 0x116A, follow_height(bus, a));
    return leave(cpu);
}

// Zonas do mapa e botoes que rolavam a tela pequena: a camera ja faz isso.
int follow_instead(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    Actor a;
    if (!follow_view || !bus || !find_actor(bus, &a) || still_room(a)) return 0;
    a.player[0x159] &= uint8_t(~0x16);
    a.game[0x5E] = 0;
    return leave(cpu);
}

// 08041D08 cria o inimigo da lista da area (08364D84). No Subspace so vale a tela em que
// o personagem esta: os das telas vizinhas nasciam na faixa ao lado, fora do alcance dele.
int spawn_inside(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    Actor a;
    if (!enhanced || !bus || !find_actor(bus, &a) || a.game[0x3E] != 2) return 0;
    const uint8_t* iw = bus->iwram_ptr();
    const uint32_t list = rom_at(bus->rom_ptr(), 0x364D84 +
                                 (iw[0x1160] * 11 + le16(a.game + 0x12)) * 4);
    const uint32_t at = list + (cpu->R[1] & 255) * 6 + (a.game[0] ? 2 : 4);
    if (list == 0 || at + 2 > bus->rom_size()) return 0;
    const int x = le16(bus->rom_ptr() + at) * 16, cam = le16(iw + 0x1168);
    const int room = (cam + 120) & ~255;
    return a.game[0] && (x < room || x >= room + 256) ? leave(cpu) : 0;
}

// 08039828: escreve COURSE CLEAR ! no mapa do BG3 (src/traducao.cpp).
int course_clear(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    return bus && traducao::letreiro(*bus) ? leave(cpu) : 0;
}

// 08007658: PRESS START em sprites, no titulo de um jogador e no do multijogador.
int press_start(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    return bus && traducao::aperte_start(*bus, uint8_t(cpu->R[0])) ? leave(cpu) : 0;
}

// 08016B8C: CLASSIC e BATTLE no menu do multijogador.
int menu_multi(uint32_t, int, ArmCpuState* cpu) {
    auto* bus = active_bus();
    return bus && traducao::menu_multi(*bus) ? leave(cpu) : 0;
}

// Decide a posicao da tela larga e das camadas para o proximo quadro.
void place_view(GbaBus* bus, const uint8_t* io, bool level, bool jar) {
    const uint8_t* iw = bus->iwram_ptr();
    const int cam = le16(iw + 0x1168);
    const bool sub = level && !jar && in_subspace(bus);
    const bool room = level && !jar && !sub;
    const bool closed = sub || (level && jar);     // salas de uma tela
    wrap_level = room && iw[0x19EC] == 0 && cam <= 16;
    wide_level = room && !wrap_level;
    sides_open = false;
    if (wrap_level) find_openings(bus);
    if (wrap_level) find_lone_picture(bus);
    view_left = kLeft;
    view_top = kTop;
    int start = cam - kLeft, start_y = 0;
    if (wide_level) {
        const int shown = cam + (((le16(io + 0x10) - cam + 256) & 511) - 256);
        const int end = level_end(bus);
        start = end < kView ? (end - kView) / 2 : std::clamp(shown - kLeft, 0, end - kView);
        view_left = std::clamp(shown - start, 0, kView - 240);
    }
    // Area vertical: tem 256 px de largura e a camera so anda de 0 a 16. A sala
    // inteira fica parada no meio da tela, com 32 px de cenario de cada lado.
    if (wrap_level)
        view_left = std::clamp(kRoomSide + int(int16_t(le16(io + 0x10))), 0, kView - 240);
    // Subspace e vaso: a sala inteira (256 px) no meio da tela.
    if (closed) view_left = std::clamp((cam & 255) + kRoomSide, 0, kView - 240);
    // Na altura vale o mesmo: a camera do jogo para 16 px antes do fim do mapa.
    if (room || closed) {
        const int height = wrap_level ? level_end(bus) / 256 * 240 : 240;
        const int shown = int16_t(le16(io + 0x12));
        start_y = std::clamp(shown - kTop, 0, height - 16 - kViewHeight);
        view_top = std::clamp(shown - start_y, 0, kViewHeight - 160);
    }
    const bool moved = room || closed;
    split_hud = moved && hud_shown(bus, io);
    follow_view = moved;
    layer_left[0] = view_left;
    layer_top[0] = view_top;
    for (int bg = 1; bg <= 2; ++bg) {
        layer_left[bg] = !moved || jar ? view_left
                         : wrap_level ? std::clamp(kRoomSide + int(int16_t(le16(io + 0x10 + bg * 4))),
                                                   0, kView - 240)
                                      : parallax_left(iw, io, bg, start);
        layer_top[bg] = moved && !jar ? parallax_top(iw, io, bg, start_y) : view_top;
    }
    layer_left[3] = kLeft;
    layer_top[3] = kTop;
    gba::g_ws_bg_xy_provider = moved ? &sma_bg_xy : nullptr;
    // Menu de pausa na tela: a janela da moldura fica ligada desde que ele comeca a abrir.
    const bool paused = moved && (le16(io) & 0x6000) == 0x6000 && le16(io + 0x42) == 0x20D0 &&
                        le16(io + 0x46) == 0x1090;
    drawn_left = paused ? kLeft : view_left;
    drawn_top = paused ? kTop : view_top;
    gba::g_ws_bg_xy_provider_layers = paused ? 0xF : 0xE;
    gba::g_ws_obj_attr_x_provider = moved ? &sma_obj_x : nullptr;
    gba::g_ws_obj_attr_y_provider = moved ? &sma_obj_y : nullptr;
    gba::g_ws_obj_world_bounds_provider = moved && jar ? &sma_room_bounds : nullptr;
    gba::g_ws_obj_window_first_negative_y = kViewHeight;
    gba::g_ws_row_palette_provider = moved ? &sma_row_palette : nullptr;
    gba::g_ws_native_view_left = drawn_left;
    gba::g_ws_native_view_top = drawn_top;
    // Menus, titulos e o Mario Bros. sao telas de 240 x 160: enchem a altura.
    // No Bonus Chance a borda e toda vermelha: ela continua ate os lados da tela.
    gba::g_ws_native_crop = level ? 0 : iw[0x19B0] == 3 && iw[0x1991] == 2 ? 2 : 1;
    set_generators(bus, wide_level);
    gba_mod_set_function_hook_enabled("sma.tela-larga", 1);
}

// Musica do final (184 do SMAFIXMUSIC): a volta caia sobre o acorde final da abertura,
// que tocava de novo por 0,9 s no sonho do Mario. A gravacao tem duas voltas iguais; a
// segunda (68,01 s) continua igual, sem o acorde. So a copia da ROM em memoria muda, e
// depois do hash: em prepare_rom os estados salvos seriam recusados.
void fix_ending_loop(GbaBus* bus) {
    static bool done = false;
    if (done) return;
    done = true;
    if (bus->rom_size() <= 0x400000) return;   // ROM original: a musica do final e a do cartucho
    constexpr uint32_t kAt = 0x403708;   // ponteiro da volta + estado do ADPCM
    static const uint32_t kOld[5] = {0x08D99D3C, 0x00000183, 0x30, 0xFFFFF742, 0x38};
    static const uint32_t kNew[5] = {0x08DEDEC8, 0xFFFFFEFB, 0x29, 0xFFFFFEFB, 0x29};
    auto* rom = const_cast<uint8_t*>(bus->rom_ptr());
    bool ok = rom && bus->rom_size() >= kAt + sizeof kOld;
    for (int i = 0; ok && i < 20; ++i) ok = rom[kAt + i] == uint8_t(kOld[i / 4] >> (i % 4 * 8));
    for (int i = 0; ok && i < 20; ++i) rom[kAt + i] = uint8_t(kNew[i / 4] >> (i % 4 * 8));
    std::fprintf(stderr, "[musica] volta da musica do final: %s\n",
                 ok ? "corrigida" : "no original, os bytes em 0x403708 nao sao os esperados");
}

// Porta vermelha do cenario: o desenho do jogo tem os dois cantos de cima transparentes, e
// numa parede o ceu de tras aparecia por eles como dois pontos claros. Eles passam a ter a
// cor do contorno. So a copia da ROM em memoria muda; um estado salvo ja traz o desenho
// na memoria de video, e la a troca e feita quando ele e aberto.
void fix_door_corners(GbaBus* bus, const uint8_t* io, bool opened) {
    constexpr uint32_t kAt = 0x2C1F30;       // tile 0x80 do cenario; o 0x82 vem 64 bytes depois
    static const uint8_t kOld[2][4] = {{0x20, 0x22, 0x22, 0x22}, {0x22, 0x22, 0x22, 0x02}};
    static const uint8_t kNew[4] = {0x22, 0x22, 0x22, 0x22};
    static bool done = false;
    if (!done) {
        done = true;
        auto* rom = const_cast<uint8_t*>(bus->rom_ptr());
        bool ok = rom && bus->rom_size() >= kAt + 96;
        for (int k = 0; ok && k < 2; ++k) ok = !std::memcmp(rom + kAt + k * 64, kOld[k], 4);
        for (int k = 0; ok && k < 2; ++k) std::memcpy(rom + kAt + k * 64, kNew, 4);
        std::fprintf(stderr, "[porta] cantos da porta: %s\n", ok ? "corrigidos" : "no original");
    }
    if (!opened) return;
    const uint8_t* rom = bus->rom_ptr();
    const size_t at = ((le16(io + 0x08) >> 2) & 3) * 0x4000 + 0x80 * 32;
    const uint8_t* tiles = bus->vram_read_view().data() + at;
    for (int k = 0; k < 2; ++k)              // o resto do desenho precisa ser o da porta
        if (std::memcmp(tiles + k * 64, kOld[k], 4) ||
            std::memcmp(tiles + k * 64 + 4, rom + kAt + k * 64 + 4, 28)) return;
#if defined(GBARECOMP_NATIVE_DRAW_JOBS)
    for (int k = 0; k < 2; ++k) bus->try_write_draw_vram(at + k * 64, kNew);
#else
    for (int k = 0; k < 2; ++k) std::memcpy(bus->vram_ptr() + at + k * 64, kNew, 4);
#endif
}

// Madeira e quina do chao encostadas num morro: o desenho arredondado tem pontos vazios nos
// cantos, e por eles aparecia o ceu de tras. Nesses lugares o tile passa a ser uma copia com os
// pontos preenchidos: na madeira, com o desenho do proprio morro; no chao, com o contorno. As
// copias ficam em tiles que o jogo nao usa, e as cores juntas, na paleta 1, vazia nessas areas.
// Encostado so no ceu, o canto continua redondo. O mapa do jogo nao muda.

void write_vram(GbaBus* bus, size_t at, const uint8_t* bytes, size_t size) {
    if (!std::memcmp(bus->vram_read_view().data() + at, bytes, size)) return;
#if defined(GBARECOMP_NATIVE_DRAW_JOBS)
    bus->try_write_draw_vram(at, {bytes, size});
#else
    std::memcpy(bus->vram_ptr() + at, bytes, size);
#endif
}

void fix_corners(GbaBus* bus, const uint8_t* io, bool wanted, unsigned long long epoch) {
    const uint8_t* iw = bus->iwram_ptr();
    const uint8_t* game = game_state(bus);
    const uint8_t* vram = bus->vram_read_view().data();
    const unsigned cnt = le16(io + 0x08);
    const uint8_t* tiles = vram + ((cnt >> 2) & 3) * 0x4000;
    const auto id_at = [&](int x, int y) {
        return x < 0 || x >= 176 || y < 0 || y >= 15 ? -1
             : int(le16(bus->ewram_ptr() + ((x >> 4) * 240 + y * 16 + (x & 15)) * 2));
    };
    // Cor de um ponto do bloco: 0 = vazio; senao, paleta * 16 + cor.
    const auto dot = [&](int id, int x, int y) {
        const unsigned entry = block_tile(bus, id * 4 + (x >> 3) * 2 + (y >> 3));
        if (entry & 0xC00) return 0;
        const int colour = (tiles[(entry & 1023) * 32 + (y & 7) * 4 + ((x & 7) >> 1)] >> ((x & 1) * 4)) & 15;
        return colour ? int(entry >> 12) * 16 + colour : 0;
    };
    // Devolve os lugares ja trocados ao desenho do jogo (outra tela, ou deixou de valer).
    const auto place_all = [&](bool on) {
        const int cam = le16(iw + 0x1168);
        for (const Corner& c : corners) {
            if (c.tx * 8 < cam - 128 || c.tx * 8 > cam + 368) continue;     // outra volta da memoria
            const size_t at = ((cnt >> 8) & 31) * 0x800 + ((c.tx & 63) >> 5) * 0x800 +
                              (c.ty * 32 + (c.tx & 31)) * 2;
            const uint16_t now = le16(vram + at), want = on ? c.to : c.from;
            if (now != (on ? c.from : c.to)) continue;
            const uint8_t bytes[2] = {uint8_t(want), uint8_t(want >> 8)};
            write_vram(bus, at, bytes, 2);
        }
    };
    const bool level = game && iw[0x19B0] == 3 && iw[0x1991] != 0 && (cnt >> 14) == 1 && game[0] != 0;
    static int last_area = -1;
    static bool fresh = true;
    static int wait = 0;             // o numero da area muda antes do mapa e das cores
    static unsigned long long loaded = ~0ull;
    const int area = iw[0x1160] << 8 | iw[0x19FE];
    if (area != last_area || !level) {
        last_area = level ? area : -1;
        fresh = true;
        wait = 12;
        corners.clear();
        log_colours = false;
        if (!level) return;
    }
    if (epoch != loaded) {            // estado salvo aberto: tudo ja e desta area
        loaded = epoch;
        fresh = true;
        wait = 0;
    }
    if (le16(io) & 0x80) {            // tela apagada: a area nova esta sendo carregada
        wait = 0;
        return;
    }
    if (wait > 0 && --wait > 0) return;
    static uint8_t copies[6][32];
    if (game[0x3E] != 0 && game[0x3E] != 2) return;
    // O mapa e procurado de novo a cada 16 quadros: o jogo pode trocar blocos.
    if (fresh || (game[0x3E] == 0 && (iw[0x1993] & 15) == 0)) {
        fresh = false;
        std::vector<Corner> found;
        bool logs = false;
        const int width = std::min(level_end(bus) / 16, 176);
        const uint8_t* palette = std::as_const(*bus).pal_ptr();
        bool spare = true;                               // paleta 1 sem uso nesta area
        for (int i = 2; i < 32; ++i) spare = spare && palette[32 + i] == 0;
        for (int y = 0; y < 15; ++y)
            for (int x = 0; x < width; ++x) {
                const int id = id_at(x, y);
                const bool log = id == 0x220 || id == 0x222, ground = id == 0x20B || id == 0x20C;
                if (!log && !ground) continue;
                const bool left = id == 0x220 || id == 0x20B;
                const int beside = id_at(x + (left ? -1 : 1), y), above = id_at(x, y - 1);
                if (beside < 0 || beside >= kIds || above < 0 || above >= kIds) continue;
                const int edge = left ? 0 : 15;
                if (!dot(beside, 15 - edge, 0) || !dot(above, edge, 15)) continue;
                if (log && (!spare || beside != 0x61)) continue;             // 61 = miolo do morro
                logs = logs || log;
                for (int half = 0; half < (log ? 2 : 1); ++half) {
                    const uint16_t from = block_tile(bus, id * 4 + (left ? 0 : 2) + half);
                    const int slot = log ? (left ? 0 : 2) + half : left ? 4 : 5;
                    found.push_back({x * 2 + (left ? 0 : 1), y * 2 + half, from,
                                     uint16_t(kSpare + slot + (log ? 0x1000 : from & 0xF000))});
                }
            }
        // Cores: as da madeira ficam no mesmo numero; as do morro, nos que sobram.
        uint8_t source[16] = {}, number[256] = {};
        if (logs) {
            bool used[16] = {true};
            for (int id : {0x220, 0x222})
                for (int i = 0; i < 128; ++i)
                    if (const int c = dot(id, (id == 0x220 ? 0 : 8) + (i & 7), i >> 3)) {
                        used[c & 15] = true;
                        source[c & 15] = uint8_t(c);
                    }
            int next = 1;
            for (int id : {0x220, 0x222})
                for (int i = 0; i < 128; ++i) {
                    const int x = (id == 0x220 ? 0 : 8) + (i & 7), y = i >> 3;
                    const int c = dot(id, x, y) ? 0 : dot(0x61, x, y);
                    if (!c || number[c]) continue;
                    while (next < 16 && used[next]) ++next;
                    if (next == 16) return;
                    used[next] = true;
                    source[next] = uint8_t(c);
                    number[c] = uint8_t(next);
                }
        }
        // O que deixou de valer volta ao desenho do jogo.
        if (!found.empty() || !corners.empty()) {
            bool same = found.size() == corners.size();
            for (size_t i = 0; same && i < found.size(); ++i)
                same = found[i].tx == corners[i].tx && found[i].ty == corners[i].ty &&
                       found[i].from == corners[i].from;
            if (!same && game[0x3E] == 0) place_all(false);
        }
        corners = std::move(found);
        if (logs) std::memcpy(log_source, source, sizeof source);
        log_colours = logs;
        if (wanted)
            for (int slot = 0; slot < 6; ++slot) {
                if (slot < 4 && !logs) continue;
                const int id = slot < 2 ? 0x220 : slot < 4 ? 0x222 : slot == 4 ? 0x20B : 0x20C;
                const int x0 = id == 0x220 || id == 0x20B ? 0 : 8, y0 = slot < 4 ? (slot & 1) * 8 : 0;
                uint8_t copy[32] = {};
                for (int i = 0; i < 64; ++i) {
                    const int x = x0 + (i & 7), y = y0 + (i >> 3), c = dot(id, x, y);
                    const int value = c ? c & 15 : slot < 4 ? number[dot(0x61, x, y)] : 2;
                    copy[i >> 1] |= uint8_t(value << ((i & 1) * 4));
                }
                bool any = false;
                for (const Corner& c : corners) any = any || (c.to & 1023) == kSpare + slot;
                const uint8_t* old = tiles + (kSpare + slot) * 32;
                static constexpr uint8_t kBlank[32] = {};
                if (any && std::memcmp(old, kBlank, 32) && std::memcmp(old, copy, 32) &&
                    std::memcmp(old, copies[slot], 32)) {      // o jogo usa este tile aqui
                    std::fprintf(stderr, "[cantos] tile %d em uso na area %04X\n", kSpare + slot, area);
                    if (game[0x3E] == 0) place_all(false);
                    corners.clear();
                    log_colours = false;
                    return;
                }
                std::memcpy(copies[slot], copy, 32);
                if (any) write_vram(bus, size_t(tiles - vram) + (kSpare + slot) * 32, copy, 32);
            }
    }
    if (game[0x3E] == 2 && wanted && !corners.empty()) {
        // O Subspace desenha a mesma parte do mapa espelhada: os tiles vem virados.
        const size_t map = ((cnt >> 8) & 31) * 0x800;
        const auto entry_at = [&](int x, int y) {
            return unsigned(le16(vram + map + (x >> 5) * 0x800 + (y * 32 + (x & 31)) * 2));
        };
        const auto cliff = [&](unsigned entry) {          // algum tile do miolo do morro, virado
            for (int i = 0; i < 4; ++i)
                if (entry == (block_tile(bus, 0x61 * 4 + i) ^ 0x400u)) return true;
            return false;
        };
        for (int slot = 0; slot < 4 && log_colours; ++slot) {
            const unsigned from = block_tile(bus, (slot < 2 ? 0x220 : 0x222) * 4 +
                                                  (slot < 2 ? 0 : 2) + (slot & 1)) ^ 0x400u;
            const unsigned to = unsigned(kSpare + slot) | 0x1400u;
            for (int y = 2; y < 32; ++y)
                for (int x = 0; x < 64; ++x) {
                    if (entry_at(x, y) != from) continue;
                    const int out = x + (slot < 2 ? 1 : -1);          // virado: a ponta troca de lado
                    const bool edge = (out & 31) == (slot < 2 ? 0 : 31);     // fim da sala
                    if (!cliff(edge ? entry_at(x, (y - 2 - (slot & 1)) & 31) : entry_at(out, y)) &&
                        !(edge && entry_at(x, (y - 1 - (slot & 1)) & 31) >> 12 == 2)) continue;
                    write_vram(bus, size_t(tiles - vram) + (kSpare + slot) * 32, copies[slot], 32);
                    const uint8_t bytes[2] = {uint8_t(to), uint8_t(to >> 8)};
                    write_vram(bus, map + (x >> 5) * 0x800 + (y * 32 + (x & 31)) * 2, bytes, 2);
                }
        }
        return;
    }
    if (game[0x3E] == 0) place_all(wanted);
}

// A cada quadro: tela larga so durante a fase; bordas pretas no resto.
void view_frame(const gbarecomp::ExtendedViewFrameInfo* frame) {
    auto* bus = active_bus();
    if (!frame || !frame->io || !bus) return;
    traducao::quadro(*bus, frame->state_epoch);
    fix_ending_loop(bus);
    static unsigned long long epoch = ~0ull;
    fix_door_corners(bus, frame->io, epoch != frame->state_epoch);
    if (frame->view_width != unsigned(kView) || epoch != frame->state_epoch)
        catch_up[0] = catch_up[1] = kCatchUp;
    follow_place(bus, frame->io, epoch != frame->state_epoch);
    epoch = frame->state_epoch;
    enhanced = frame->view_width == unsigned(kView);
    for (int side : {0, 1}) {
        if (side_used[side] && catch_up[side] > 0) --catch_up[side];
        side_used[side] = false;
    }
    set_draw_limit(bus, enhanced);
    set_boss_box(bus, enhanced);
    fix_corners(bus, frame->io, enhanced, frame->state_epoch);
    gba_mod_set_function_hook_enabled("sma.traducao", 1);
    // Aqui e nao em install_view, que so roda quando o jogo abre em Enhanced.
    static const bool coin_ready = [] {
        gba::set_wide_capture_hints({true, true, true, true});
        return gba_mod_register_function_entry_plugin("sma.moeda", 0x080A1494u, 1, &ghost_coin) != 0;
    }();
    if (coin_ready) gba_mod_set_function_hook_enabled("sma.moeda", 1);
    if (frame->view_width != unsigned(kView)) {
        wide_level = wrap_level = follow_view = false;
        set_generators(bus, false);
        gba::g_ws_row_palette_provider = nullptr;
        gba::g_ws_native_crop = 0;
        gba::g_ws_bg_xy_provider = nullptr;
        gba::g_ws_obj_attr_x_provider = nullptr;
        gba::g_ws_obj_attr_y_provider = nullptr;
        gba::g_ws_obj_world_bounds_provider = nullptr;
        gba::g_ws_native_view_left = kLeft;
        gba::g_ws_native_view_top = kTop;
        if (frame->view_width <= 240) return;
    }
    const uint8_t* iw = bus->iwram_ptr();
    const unsigned mode = iw[0x19B0], bg0 = le16(frame->io + 0x08),
                   bg3 = le16(frame->io + 0x0E);
    // Ao perder uma vida o jogo sai da fase um quadro antes de apagar a tela: a imagem
    // da fase continua no lugar ate la.
    static int leaving = 0;
    const bool picture = mode == 3 && (bg0 >> 14) == 1 && (bg3 >> 14) == 0;
    if (iw[0x1991] != 0) leaving = 4;
    else if (!picture || (le16(frame->io) & 0x80) || !(le16(frame->io) & 0x1F00)) leaving = 0;
    const bool level = picture && (iw[0x1991] != 0 || leaving-- > 0);
    const bool jar = level && inside_jar(bus);
    gba::g_ws_pillarbox = level ? 0 : 1;
    // A luz das portas recorta a tela com um sprite: vale ate a borda real.
    gba::g_ws_obj_window_wide = level ? 1 : 0;
    gba::g_ws_authored_margin_layers = level ? 1 : 0;
    // O jogo so carrega o cenario ate 256 px. Mostrar 8 px a mais do lado ja
    // percorrido e 8 a menos do lado novo esconde as colunas em atualizacao.
    fresh[0] = fresh[1] = fresh[2] = false;
    if (frame->view_width == unsigned(kView)) place_view(bus, frame->io, level, jar);

    static unsigned long long last = ~0ull;
    static int lines = 200;
    const unsigned long long now =
        (unsigned long long)(mode) << 56 | (unsigned long long)(iw[0x1991]) << 48 |
        (unsigned long long)(iw[0x1992]) << 40 | (unsigned long long)(bg0) << 24 |
        (unsigned long long)(bg3) << 8 | (iw[0x19FE] & 15) << 4 |
        (in_subspace(bus)) << 2 | (jar ? 8 : 0) << 5 | (vertical ? 2 : 0) | (valid ? 1 : 0);
    if (now == last || lines <= 0) return;
    last = now;
    --lines;
    std::fprintf(stderr, "[view] modo=%u,%u,%u bg0=%04X bg3=%04X area=%u subspace=%d "
                 "vaso=%d vertical=%d mapa=%d %s\n", mode, iw[0x1991], iw[0x1992], bg0, bg3,
                 iw[0x19FE], in_subspace(bus), jar, vertical, valid,
                 level ? "larga" : "bordas");
}

// Defeito do hack SNES na partida em rede: ele pos um `bl` de 4 bytes em 0803DC88, mas o
// `beq` de 0803DC5E cai em 0803DC8A, no meio dele, e a CPU salta para o lugar errado
// (tela branca nos dois jogadores). Aqui volta a instrucao original daquele endereco:
// ldr r0, =0x04000202. Vem com o hack, nao com o port; a ROM em si nao muda. Na ROM pura a
// instrucao certa ja esta la: prepare_rom so liga esta troca quando encontra o `bl` do hack.
int link_vblank_fix(uint32_t, int, ArmCpuState* cpu) {
    cpu->R[0] = 0x04000202u;
    cpu->R[15] = 0x0803DC8Cu;
    return 1;
}

// Partida em rede: o console de cada jogador usa a ROM do idioma que ele escolheu.
void link_language(gbarecomp::GbaInstance& m) {
    static const uint8_t* const original = m.bus.rom_ptr();   // a primeira chamada vem da ROM original
    if (m.player_option > 1) throw std::invalid_argument("idioma desconhecido na partida em rede");
    const size_t size = m.bus.rom_size();
    m.bus.set_rom(traducao::rom_da_rede(original, size, m.player_option == 1), size, &m.bus);
}

void link_setup(gbarecomp::GbaInstance& m) {
    m.apply_player_option = link_language;
    link_language(m);
    gba_mod_set_function_hook_enabled("sma.traducao", 1);
}

void install_view(uint32_t, uint32_t) {
    new_area(-1);
    gba::g_ws_tilemap_provider = &sma_margin_provider;
    // As respostas valem para o tile inteiro (margem), para a linha inteira (fundos) e
    // para o quadro inteiro (sprites): o motor pergunta uma vez so.
    gba::set_wide_capture_hints({true, true, true, true});
    g_runtime_thumb_alu_imm_override = &wide_limits;
    g_runtime_thumb_alu_imm_pure = 1;
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x080413E0u, 1, &enemy_awake);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x0809286Cu, 1, &door_light);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x080410E0u, 1, &enemy_wrap);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x080AE308u, 1, &enemy_touch);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x08045948u, 1, &keep_flying);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x080B1410u, 1, &arrive_tower);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x080B3070u, 1, &arrive_level);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x080B2B0Cu, 1, &follow_side);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x080B2CA4u, 1, &follow_level);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x080B3C74u, 1, &follow_tower);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x0804B270u, 1, &map_at);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x0804B694u, 1, &map_change);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x080A8950u, 1, &side_wall);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x080ABF40u, 1, &player_step);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x080AC9C4u, 1, &place_change);
    for (uint32_t at : {0x08047BE0u, 0x0804A5E4u, 0x08086DD4u, 0x08086FE0u, 0x08087290u, 0x0804A910u,
                        0x0804AB34u})
        gba_mod_register_function_entry_plugin("sma.tela-larga", at, 1, &follow_instead);
    gba_mod_register_function_entry_plugin("sma.tela-larga", 0x08041D08u, 1, &spawn_inside);
}

uint32_t crc32_of(const uint8_t* p, size_t n) {
    static uint32_t table[256];
    if (!table[1])
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c >> 1) ^ ((c & 1) ? 0xEDB88320u : 0u);
            table[i] = c;
        }
    uint32_t c = ~0u;
    while (n--) c = (c >> 8) ^ table[(c ^ *p++) & 255];
    return ~c;
}

// Aplica um patch BPS. Confere a origem, os limites e o resultado.
bool apply_bps(std::vector<uint8_t>& rom, const std::vector<uint8_t>& p,
               uint32_t expected, std::string* error) {
    auto fail = [error](const char* why) { *error = why; return false; };
    auto le32 = [&p](size_t at) {
        return uint32_t(p[at]) | uint32_t(p[at + 1]) << 8 | uint32_t(p[at + 2]) << 16 |
               uint32_t(p[at + 3]) << 24;
    };
    if (p.size() < 19 || p[0] != 'B' || p[1] != 'P' || p[2] != 'S' || p[3] != '1')
        return fail("o arquivo nao e um patch BPS");
    const size_t end = p.size() - 12;
    if (le32(end + 4) != expected) return fail("nao e a versao do patch usada nesta compilacao");
    if (crc32_of(rom.data(), rom.size()) != le32(end)) return fail("a ROM nao e a original");
    size_t at = 4;
    bool ok = true;
    auto number = [&]() -> uint64_t {
        uint64_t value = 0, scale = 1;
        for (int i = 0; i < 9; ++i) {
            if (at >= end) break;
            const uint8_t x = p[at++];
            value += (x & 0x7F) * scale;
            if (x & 0x80) return value;
            scale <<= 7;
            value += scale;
        }
        ok = false;
        return 0;
    };
    number();
    const uint64_t size = number();
    const uint64_t meta = number();
    if (!ok || size > 32u * 1024 * 1024 || meta > end - at) return fail("patch invalido");
    at += size_t(meta);
    std::vector<uint8_t> out;
    out.reserve(size_t(size));
    int64_t from_rom = 0, from_out = 0;
    while (at < end) {
        const uint64_t action = number();
        const uint64_t count = (action >> 2) + 1;
        if (!ok || count > size - out.size()) return fail("patch danificado");
        const unsigned kind = action & 3;
        if (kind == 0) {
            if (out.size() + count > rom.size()) return fail("patch danificado");
            const size_t o = out.size();
            out.insert(out.end(), rom.begin() + o, rom.begin() + o + count);
        } else if (kind == 1) {
            if (count > end - at) return fail("patch danificado");
            out.insert(out.end(), p.begin() + at, p.begin() + at + count);
            at += size_t(count);
        } else {
            const uint64_t raw = number();
            const int64_t delta = (raw & 1) ? -int64_t(raw >> 1) : int64_t(raw >> 1);
            int64_t& pos = kind == 2 ? from_rom : from_out;
            pos += delta;
            if (!ok || pos < 0 || (kind == 2 && uint64_t(pos) + count > rom.size()) ||
                (kind == 3 && uint64_t(pos) >= out.size()))
                return fail("patch danificado");
            for (uint64_t i = 0; i < count; ++i, ++pos)
                out.push_back(kind == 2 ? rom[size_t(pos)] : out[size_t(pos)]);
        }
    }
    if (out.size() != size || crc32_of(out.data(), out.size()) != expected)
        return fail("o resultado nao confere");
    rom = std::move(out);
    return true;
}

// O mod, na copia da ROM em memoria: o arquivo do jogador nunca muda.
bool apply_mod(std::vector<uint8_t>& rom, const std::vector<uint8_t>& patch, std::string* error) {
    return apply_bps(rom, patch, 0x03802947u, error);
}

#if !defined(GBARECOMP_ENGINE_LIBRARY)
// Compilacao de desenvolvimento, com o jogo ja dentro do programa: a ROM recompilada e a do mod.
bool apply_snes_patch(std::vector<uint8_t>& rom, const char* program, std::string* error) {
    const std::filesystem::path name = "patches/SMAFIXMUSIC.bps";
    std::error_code ignored;
    std::filesystem::path path = std::filesystem::absolute(program, ignored).parent_path() / name;
    if (!std::filesystem::exists(path, ignored)) path = name;
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        *error = "nao achei patches/SMAFIXMUSIC.bps ao lado do jogo";
        return false;
    }
    const std::vector<uint8_t> patch{std::istreambuf_iterator<char>(file), {}};
    return apply_mod(rom, patch, error);
}
#else
std::shared_ptr<gbarecomp::LocalGame> local_game;
#endif

// Padroes deste jogo; uma variavel definida por fora tem prioridade.
void env_default(const char* name, const char* value) {
    if (!std::getenv(name)) _putenv_s(name, value);
}

bool prepare_rom(std::vector<uint8_t>& rom, const char* program, std::string* error) {
    traducao::configura();
#if defined(GBARECOMP_ENGINE_LIBRARY)
    (void)program;
    if (!local_game->transform(rom, error)) return false;
    discord::usa_mod(local_game->with_mod());
#else
    if (!apply_snes_patch(rom, program, error)) return false;
#endif
    // A metade do `bl` do hack que cai em 0803DC8A (link_vblank_fix).
    constexpr size_t kAt = 0x3DC88;
    const bool hack = rom.size() > kAt + 4 && (rom[kAt + 1] & 0xF8) == 0xF0 && (rom[kAt + 3] & 0xF8) == 0xF8;
    gba_mod_set_function_hook_enabled("sma.cabo", hack ? 1 : 0);
    std::fprintf(stderr, "[cabo] correcao do hack: %s\n", hack ? "ligada" : "nao precisa");
    return true;
}

constexpr char kModSha1[] = "b6f2ec2a41008bc5f22e3cf6424b273569b037ed";   // a ROM limpa com o mod

// Duas telas: Enhanced (320 x 180) e Original (240 x 160).
void view_geometry(gbarecomp::ViewGeometry* view, int, int) {
    const bool enhanced = view->width > 240;
    *view = {};
    if (enhanced) *view = {kView, kLeft, kLeft, kViewHeight, kTop, kTop};
}
void configure(gbarecomp::RunOptions& opts, bool) {
    env_default("GBARECOMP_PRESENT_IN_PLACE", "0");
    env_default("GBARECOMP_SYNC_OVERLAY_HEAL", "0");
    env_default("GBARECOMP_VSYNC", "1");
    env_default("GBARECOMP_DISPLAY_SYNC", "1");
    // Quem desenvolve pode apontar um compilador em GBARECOMP_HEAL_CXX; sem ele nada e compilado durante o jogo.
    if (!std::getenv("GBARECOMP_HEAL_CXX")) env_default("GBARECOMP_HEAL_LOAD_ONLY", "1");
    env_default("GBARECOMP_HEAL_BACKEND", "gcc");

    opts.bios_free_supported = false;

    opts.builtin_game_name = "Super Mario Advance (USA, Europe)";
    opts.builtin_rom_sha1 = "f071d45d8f5cb05b48d7d2b804c6cb6a79ad96fb";
    opts.builtin_rom_sha256 = "d29dec02caacbf449e2a93c6042258b0669542e102eb0e6fd0eb92a5411e0244";

    opts.launcher_game_version = GBARECOMP_GAME_VERSION;
    opts.launcher_game_config = "game.toml";

    opts.max_view_width = kView;
    opts.view_geometry = view_geometry;
    static const char* const kAspects[] = {"Enhanced", "Original"};
    static const std::uint16_t kWidths[] = {kView, 240};
    opts.launcher_aspect_labels = kAspects;
    opts.launcher_aspect_view_widths = kWidths;
    opts.launcher_num_aspects = 2;
    opts.launcher_aspect_experimental = false;
    opts.launcher_region = "EUA / Europa";
    static const char* const kIdiomas[] = {"Português", "English"};
    opts.launcher_text_languages = kIdiomas;
    opts.launcher_num_text_languages = 2;
    opts.launcher_text_language_title = "Idioma";
    opts.launcher_text_language_get = traducao::idioma;
    opts.launcher_text_language_set = traducao::escolhe_idioma;
    opts.extended_view_init = install_view;
    opts.extended_view_frame = view_frame;
    opts.transform_rom = prepare_rom;
    opts.discord_application_id = discord::aplicativo();
    opts.presence = discord::descreve;
    // Aqui e nao em install_view: a traducao vale tambem no modo Original e na partida em rede.
    gba_mod_register_function_entry_plugin("sma.traducao", 0x08039828u, 1, &course_clear);
    gba_mod_register_function_entry_plugin("sma.traducao", 0x08007658u, 1, &press_start);
    gba_mod_register_function_entry_plugin("sma.traducao", 0x08016B8Cu, 1, &menu_multi);
    // Partida em rede: a identidade e a da imagem que roda, pura ou com o mod.
    gba_mod_register_function_entry_plugin("sma.cabo", 0x0803DC8Au, 1, &link_vblank_fix);
    opts.netplay_rom_sha1 = kModSha1;
#if defined(GBARECOMP_ENGINE_LIBRARY)
    gbarecomp::LocalGameSpec spec;
    spec.build_id = GBARECOMP_NETPLAY_BUILD_ID;
    spec.rom_sha256 = opts.builtin_rom_sha256;
    spec.rom_size = 0x400000;
    spec.rom_sha1 = opts.builtin_rom_sha1;
    spec.bios_sha256 = "fd2547724b505f487e6dcb29ec2ecff3af35a841a77ab2e85fd87350abd36570";
    spec.mod_sha256 = "930d3a9a574581931258f5c92580c56b96edf54e7e304d140f03ca211ed76b7f";
    spec.mod_size = 11097786;
    spec.mod_image_sha1 = kModSha1;
    spec.mod_credit = "SNES Restoration Hack created by Yutuz";
    spec.mod_url = "https://www.romhacking.net/hacks/10314/";
    spec.apply_mod = apply_mod;
    local_game = std::make_shared<gbarecomp::LocalGame>(spec);
    opts.local_game = local_game;
#endif
    opts.netplay = gbarecomp::make_gba_netplay_launch("sma1-snes", GBARECOMP_NETPLAY_BUILD_ID,
        "5c9bca53f66568d2eb13c649d0d3c56ab287b46cf50f8c9ebd554fd2abbe5223", link_setup);
    opts.netplay->player_option = traducao::opcao_da_rede;
    opts.netplay->max_players = 4;
    opts.netplay->encrypted_only = true;
}

}

namespace gbarecomp {

GameEntry game_entry() {
    return {configure, nullptr};
}

}
