#include "traducao.h"

#include "gba_bus.h"
#include "traducao_dados.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#define NOMINMAX
#include <windows.h>

namespace traducao {
namespace {

// As duas ROMs que o programa conhece: a original e a mesma com o mod.
struct Dados {
    const Trecho* trechos_em; size_t trechos_n;
    const Pedaco* pedacos_em; size_t pedacos_n;
    const uint32_t* folhas_em; size_t folhas_n;
    const uint8_t* proprios;
    uint32_t rom, novos, crc;
    const uint8_t (*letreiro)[128];
    const uint16_t* frase;
    template <class T> struct Lista { const T* a; size_t n; const T* begin() const { return a; } const T* end() const { return a + n; } };
    Lista<Trecho> trechos() const { return {trechos_em, trechos_n}; }
    Lista<Pedaco> pedacos() const { return {pedacos_em, pedacos_n}; }
    Lista<uint32_t> folhas() const { return {folhas_em, folhas_n}; }
};
#define SMA_DADOS(d) {d::kTrechos, std::size(d::kTrechos), d::kPedacos, std::size(d::kPedacos), d::kFolhas, std::size(d::kFolhas), \
    d::kProprios, d::kRomTamanho, d::kNovosTamanho, d::kNovosCrc, d::kLetreiroTiles, d::kLetreiroFrase}
constexpr Dados kDados[] = {SMA_DADOS(mod), SMA_DADOS(pura)};
#undef SMA_DADOS
using mod::kGrupos;                // os grupos sao os mesmos, na mesma ordem
constexpr size_t kGruposN = std::size(kGrupos);
static_assert(std::size(pura::kGrupos) == kGruposN);
const Dados* dados = &kDados[0];   // escolhida em aplica(), pelo tamanho da ROM

bool ligada = true;
bool escolhida = false;            // o jogador mudou o idioma no launcher nesta abertura
bool confere[kGruposN];            // todos os trechos do grupo batem com a ROM esperada
std::vector<uint8_t> novos;        // desenhos em portugues, montados a partir da ROM do jogador
std::vector<uint8_t> velhos;       // bytes originais, na mesma ordem de novos
std::vector<uint8_t> rom_rede;     // partida em rede: copia da ROM ja em portugues

// Fora da rede vale a escolha do jogador; em rede, a ROM que este console usa.
bool em_portugues(const gba::GbaBus& bus) {
    return rom_rede.empty() ? ligada : bus.rom_ptr() == rom_rede.data();
}

// traducao.ini, ao lado do executavel.
std::filesystem::path ini() {
    wchar_t p[4096];
    const DWORD n = GetModuleFileNameW(nullptr, p, DWORD(std::size(p)));
    return std::filesystem::path(std::wstring(p, n)).parent_path() / "traducao.ini";
}

std::string sem_espacos(std::string linha) {
    linha.erase(std::remove_if(linha.begin(), linha.end(), [](unsigned char c) { return c <= ' '; }),
                linha.end());
    return linha;
}

// Sem escolha gravada, vale o idioma do Windows: portugues ou, em qualquer outro, ingles.
void le_escolha() {
    ligada = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE;
    std::ifstream arquivo(ini());
    std::string linha;
    while (std::getline(arquivo, linha)) {
        linha = sem_espacos(linha);
        if (linha.rfind("ligada=", 0) == 0) {
            ligada = linha != "ligada=0";
            return;
        }
    }
}

uint32_t crc32(const uint8_t* p, size_t n) {
    uint32_t c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ ((c & 1) ? 0xEDB88320u : 0u);
    }
    return ~c;
}

// Huffman de 8 bits do BIOS, o formato em que a ROM guarda algumas folhas de desenhos.
bool abre_folha(const uint8_t* d, size_t resta, std::vector<uint8_t>* saida) {
    if (resta < 8 || d[0] != 0x28) return false;
    const size_t tamanho = d[1] | d[2] << 8 | size_t(d[3]) << 16, fim = saida->size() + tamanho;
    size_t p = 4 + (size_t(d[4]) + 1) * 2, no = 5;
    while (saida->size() < fim) {
        if (p + 4 > resta) return false;
        const uint32_t bits = d[p] | d[p + 1] << 8 | d[p + 2] << 16 | uint32_t(d[p + 3]) << 24;
        p += 4;
        for (int i = 31; i >= 0 && saida->size() < fim; --i) {
            const bool b = bits >> i & 1;
            const uint8_t v = d[no];
            const size_t filho = (no & ~size_t(1)) + ((v & 63) + 1) * 2 + b;
            if (filho >= resta) return false;
            if (v & (b ? 0x40 : 0x80)) { saida->push_back(d[filho]); no = 5; }
            else no = filho;
        }
    }
    return true;
}

// O programa nao leva nenhum trecho da ROM: guarda so de onde copiar e os pixels da traducao.
bool monta_novos(const uint8_t* rom, size_t tamanho) {
    if (!novos.empty()) return true;
    if (!rom || tamanho != dados->rom) return false;
    std::vector<uint8_t> folhas;
    for (uint32_t em : dados->folhas())
        if (!abre_folha(rom + em, tamanho - em, &folhas)) return false;
    std::vector<uint8_t> r;
    r.reserve(dados->novos);
    const uint8_t* proprio = dados->proprios;
    for (const Pedaco& p : dados->pedacos()) {
        const uint8_t* de = p.origem == kProprio ? proprio : p.origem < tamanho ? rom + p.origem : folhas.data() + (p.origem - tamanho);
        if (p.origem == kProprio) proprio += p.tamanho;
        r.insert(r.end(), de, de + p.tamanho);
    }
    if (r.size() != dados->novos || crc32(r.data(), r.size()) != dados->crc) return false;
    novos = std::move(r);
    return true;
}

// O hash da ROM ja foi calculado: estados salvos e cache de funcoes nao mudam.
void aplica(uint8_t* rom, size_t rom_tamanho, bool escreve) {
    for (const Dados& d : kDados) if (d.rom == rom_tamanho) dados = &d;
    velhos.assign(dados->novos, 0);
    const bool montou = monta_novos(rom, rom_tamanho);
    std::fill(std::begin(confere), std::end(confere), montou);
    if (!montou) {
        novos.assign(dados->novos, 0);
        std::fprintf(stderr, "[traducao] esta ROM nao e a esperada; os desenhos ficam no original\n");
        return;
    }
    for (const Trecho& t : dados->trechos()) {
        if (!t.rom) {                  // desenho comprimido na ROM: so a copia aberta na memoria
            std::memcpy(velhos.data() + t.inicio, novos.data() + t.inicio + t.tamanho, t.tamanho);
            continue;
        }
        if (!rom || uint64_t(t.rom) + t.tamanho > rom_tamanho ||
            crc32(rom + t.rom, t.tamanho) != t.crc) {
            if (confere[t.grupo])
                std::fprintf(stderr, "[traducao] \"%s\" fica no original: os bytes em 0x%06X nao "
                             "sao os esperados\n", kGrupos[t.grupo], unsigned(t.rom));
            confere[t.grupo] = false;
            continue;
        }
        std::memcpy(velhos.data() + t.inicio, rom + t.rom, t.tamanho);
    }
    size_t grupos = 0;
    if (escreve) {
        for (const Trecho& t : dados->trechos())
            if (t.rom && confere[t.grupo]) std::memcpy(rom + t.rom, novos.data() + t.inicio, t.tamanho);
        for (bool ok : confere) grupos += ok;
    }
    std::fprintf(stderr, "[traducao] portugues %s: %zu de %zu grupos\n",
                 escreve ? "ligado" : "desligado", grupos, kGruposN);
}

const uint8_t* na_ram(const gba::GbaBus& bus, const Trecho& t) {
    if ((t.ram >> 24) == 6) return bus.vram_read_view().data() + (t.ram & 0x1FFFF);
    if ((t.ram >> 24) == 2) return const_cast<gba::GbaBus&>(bus).ewram_ptr() + (t.ram & 0x3FFFF);
    return const_cast<gba::GbaBus&>(bus).iwram_ptr() + (t.ram & 0x7FFF);
}

// Um estado salvo com a traducao na outra posicao (ou numa versao anterior) traz
// os desenhos antigos ja carregados: troca os que forem reconhecidos.
void acerta_ram(gba::GbaBus& bus) {
    const uint8_t* de = ligada ? velhos.data() : novos.data();
    const uint8_t* para = ligada ? novos.data() : velhos.data();
    bool achou[kGruposN];
    bool vazio[kGruposN]{}, prova[kGruposN]{};   // so quadradinhos vazios nao identificam a tela
    std::copy(std::begin(confere), std::end(confere), achou);
    const auto desenho = [](const Trecho& t) { return (t.ram >> 24) == 6 && t.tamanho == 32; };
    for (const Trecho& t : dados->trechos()) {
        if (!achou[t.grupo] || !desenho(t)) continue;
        const uint8_t* d = de + t.inicio;
        if (std::all_of(d, d + 32, [](uint8_t b) { return b == 0; })) {
            vazio[t.grupo] = true;
            continue;
        }
        if (std::memcmp(na_ram(bus, t), d, 32) != 0) achou[t.grupo] = false;
        prova[t.grupo] = true;
    }
    for (size_t g = 0; g < kGruposN; ++g)
        if (vazio[g] && !prova[g]) achou[g] = false;
    // Estado de uma versao anterior da traducao: parte dos desenhos ja e a de hoje e o
    // resto ainda e o antigo. Com um quarto do grupo reconhecido, troca um por um.
    unsigned total[kGruposN]{}, certos[kGruposN]{};
    for (const Trecho& t : dados->trechos()) {
        if (!confere[t.grupo] || !desenho(t)) continue;
        const uint8_t *r = na_ram(bus, t), *d = de + t.inicio, *n = para + t.inicio;
        ++total[t.grupo];
        if (std::any_of(r, r + 32, [&](uint8_t b) { return b != r[0]; }) &&
            (std::memcmp(r, d, 32) == 0 || std::memcmp(r, n, 32) == 0)) ++certos[t.grupo];
    }
    for (const Trecho& t : dados->trechos()) {
        if (achou[t.grupo] || !desenho(t) || !certos[t.grupo] || certos[t.grupo] * 4 < total[t.grupo])
            continue;
        const uint8_t* r = na_ram(bus, t);
        const bool limpo = !t.rom && std::all_of(r, r + 32, [](uint8_t b) { return b == 0; });
        if (!limpo && std::memcmp(r, de + t.inicio, 32) != 0) continue;
        for (uint32_t i = 0; i < 32; i += 2)
            bus.write16(t.ram + i, uint16_t(para[t.inicio + i] | para[t.inicio + i + 1] << 8));
    }
    for (const Trecho& t : dados->trechos()) {
        if (!achou[t.grupo] || !t.ram) continue;
        if (!desenho(t) && std::memcmp(na_ram(bus, t), de + t.inicio, t.tamanho) != 0) continue;
        for (uint32_t i = 0; i < t.tamanho; i += 2)
            bus.write16(t.ram + i, uint16_t(para[t.inicio + i] | para[t.inicio + i + 1] << 8));
    }
}

// COURSE CLEAR ! no fim da fase. O jogo escreve as letras uma a uma no mapa do BG3
// (funcao 08039828, a cada quadro), com C, R e E repetidos: trocar so os desenhos nao
// basta. Em portugues, a mesma escrita e feita aqui com FASE COMPLETA!. O brilho vem da
// ROM, menos P e T, que usam quadradinhos vazios do jogo.
constexpr uint32_t kLetras = 0x06006C80, kExtras = kLetras + 9 * 64, kBrilho = 0x32BD10;
constexpr int kEspacos[] = {6, 12};    // o jogo nunca escreve nos espacos da frase dele

bool tem_grupo(const char* nome) {
    const size_t grupo = size_t(std::find_if(std::begin(kGrupos), std::end(kGrupos),
        [nome](const char* g) { return std::strcmp(g, nome) == 0; }) - std::begin(kGrupos));
    return grupo < kGruposN && confere[grupo];
}

bool tem_letreiro() { return tem_grupo("fim de fase"); }

uint32_t mapa_da_frase(gba::GbaBus& bus) {
    return 0x06000000u + (bus.io().raw()[0x0F] & 31u) * 0x800u + 6 * 64 + 8 * 2;
}

// Estado salvo em portugues e aberto em ingles: tira o que ficou nos espacos.
void limpa_espacos(gba::GbaBus& bus) {
    if (ligada || !tem_letreiro()) return;
    const uint32_t em = mapa_da_frase(bus);
    const uint8_t* vram = bus.vram_read_view().data();
    for (int i : kEspacos)
        for (uint32_t linha = 0; linha < 2; ++linha) {
            const uint32_t onde = em + linha * 64 + uint32_t(i) * 2;
            const uint8_t* p = vram + (onde & 0x1FFFF);
            if ((p[0] | p[1] << 8) == int(dados->frase[i] + linha)) bus.write16(onde, 0x00BF);
        }
}

}

void configura() {
    if (!escolhida) le_escolha();      // sem launcher, ou nada mudou nele
    if (const char* v = std::getenv("SMA_TRADUCAO")) ligada = std::strcmp(v, "0") != 0;
}

uint8_t opcao_da_rede() { return ligada ? 1 : 0; }

const uint8_t* rom_da_rede(const uint8_t* original, size_t tamanho, bool portugues) {
    if (rom_rede.empty()) {
        rom_rede.assign(original, original + tamanho);
        aplica(rom_rede.data(), tamanho, true);
    }
    return portugues ? rom_rede.data() : original;
}

int idioma() {
    static const bool lida = (le_escolha(), true);
    (void)lida;
    return ligada ? 0 : 1;
}

void escolhe_idioma(int qual) {
    ligada = qual == 0;
    escolhida = true;                  // vale nesta partida mesmo se o arquivo nao puder ser gravado
    const std::string nova = ligada ? "ligada = 1" : "ligada = 0";
    std::string texto, linha;
    bool achou = false;
    {
        std::ifstream arquivo(ini());
        while (std::getline(arquivo, linha)) {
            if (sem_espacos(linha).rfind("ligada=", 0) == 0) {
                if (achou) continue;
                achou = true;
                linha = nova;
            }
            texto += linha + "\n";
        }
    }
    if (!achou) texto += nova + "\n";
    // Grava ao lado e troca: o arquivo nunca fica pela metade.
    std::filesystem::path novo = ini();
    novo += ".novo";
    std::error_code erro;
    {
        std::ofstream arquivo(novo, std::ios::trunc);
        arquivo << texto;
        arquivo.close();
        if (!arquivo) erro = std::make_error_code(std::errc::io_error);
    }
    if (!erro) std::filesystem::rename(novo, ini(), erro);
    if (erro) {
        std::fprintf(stderr, "[traducao] nao gravei traducao.ini: %s\n", erro.message().c_str());
        std::error_code ignorado;
        std::filesystem::remove(novo, ignorado);
    }
}

void quadro(gba::GbaBus& bus, uint64_t epoca) {
    static bool pronta = false;
    static uint64_t ultima = 0;
    if (!pronta) aplica(const_cast<uint8_t*>(bus.rom_ptr()), bus.rom_size(), ligada);
    if (!pronta || epoca != ultima) {
        acerta_ram(bus);
        limpa_espacos(bus);
    }
    pronta = true;
    ultima = epoca;
}

bool letreiro(gba::GbaBus& bus) {
    if (!em_portugues(bus) || !tem_letreiro()) return false;
    const uint32_t em = mapa_da_frase(bus);
    for (uint32_t i = 0; i < 14; ++i) {
        const uint16_t v = dados->frase[i];
        bus.write16(em + i * 2, v);
        bus.write16(em + 64 + i * 2, uint16_t(v == 0x00BF ? v : v + 1));
    }
    // P e T acompanham o quadro do brilho que o jogo acabou de carregar.
    const uint8_t* c = bus.vram_read_view().data() + (kLetras & 0x1FFFF);
    for (int q = 0; q < 6; ++q) {
        if (std::memcmp(c, bus.rom_ptr() + kBrilho + q * 9 * 64, 64) != 0) continue;
        for (uint32_t i = 0; i < 128; i += 2)
            bus.write16(kExtras + i, uint16_t(dados->letreiro[q][i] | dados->letreiro[q][i + 1] << 8));
        break;
    }
    return true;
}

// CLASSIC e BATTLE do menu do multijogador (funcao 08016B8C): o jogo escreve sete e seis
// letras de 8 x 16 no mapa do BG1; em portugues sao oito e sete, com as mesmas cores.
bool menu_multi(gba::GbaBus& bus) {
    static constexpr uint8_t kClassico[2][8] = {{0x10, 0x11, 0x16, 0x13, 0x13, 0x17, 0x10, 0x14},
                                                {0x20, 0x21, 0x22, 0x23, 0x23, 0x27, 0x20, 0x2F}};
    static constexpr uint8_t kBatalha[2][8] = {{0x18, 0x12, 0x19, 0x12, 0x11, 0x15, 0x12, 0},
                                               {0x28, 0x22, 0x29, 0x22, 0x21, 0x30, 0x22, 0}};
    if (!em_portugues(bus) || !tem_grupo("multijogador")) return false;
    const uint8_t* iw = bus.iwram_ptr();
    const uint32_t estado = uint32_t(iw[0x51E4] | iw[0x51E5] << 8 | iw[0x51E6] << 16) | uint32_t(iw[0x51E7]) << 24;
    const uint16_t brilho = uint16_t((bus.read8(estado + 0x75) + 11) << 12);
    const auto escreve = [&](uint32_t em, const uint8_t (&letras)[2][8], int n, uint16_t cor) {
        for (int l = 0; l < 2; ++l)
            for (int i = 0; i < n; ++i)
                bus.write16(em + uint32_t(l * 64 + i * 2), uint16_t(cor + letras[l][i]));
    };
    escreve(0x0600EAD8, kClassico, 8, iw[0x5CB8] == 0 ? brilho : 0xB000);
    escreve(0x0600EB58, kBatalha, 7, iw[0x5CB8] == 1 ? brilho : 0xB000);
    return true;
}

// PRESS START do titulo do Mario Bros. (funcao 08007658): dez letras soltas, numero fixo no
// codigo. APERTE START tem onze, todas ja na folha do titulo, entao nenhum desenho muda.
// Para trocar a frase, use so P U S H T A R E e espaco; ela fica centralizada sozinha.
bool aperte_start(gba::GbaBus& bus, uint8_t y) {
    static constexpr char kFrase[] = "APERTE START";
    static constexpr char kTem[] = "PUSHTARE";
    static constexpr uint16_t kTile[] = {0x216, 0x217, 0x218, 0x219, 0x236, 0x237, 0x238, 0x239};
    static constexpr uint16_t kOriginal[] = {0, 0x216, 8, 0x238, 16, 0x239, 24, 0x218, 32, 0x218,
                                             48, 0x218, 56, 0x236, 64, 0x237, 72, 0x238, 80, 0x236};
    static const bool bate = [&] {
        const uint8_t* t = bus.rom_ptr() + 0x33D6BA;
        for (size_t i = 0; i < std::size(kOriginal); ++i)
            if ((t[i * 2] | t[i * 2 + 1] << 8) != kOriginal[i]) {
                std::fprintf(stderr, "[traducao] \"APERTE START\" fica no original: a tabela em "
                                     "0x33D6BA nao e a esperada\n");
                return false;
            }
        return true;
    }();
    if (!em_portugues(bus) || !bate) return false;
    const uint8_t* iw = bus.iwram_ptr();
    const auto le32 = [&](uint32_t a) {
        return uint32_t(iw[a] | iw[a + 1] << 8 | iw[a + 2] << 16) | uint32_t(iw[a + 3]) << 24;
    };
    const uint32_t tela = le32(0x1120 + 0x40C4);
    if ((tela >> 24) != 3) return false;
    if (!(iw[tela & 0x7FFF] & 16)) return true;                 // metade apagada do piscar
    constexpr int n = int(std::size(kFrase)) - 1;
    uint8_t usados = iw[0x1120 + 0x893];
    for (int i = 0; i < n && usados < 128; ++i) {
        if (kFrase[i] == ' ') continue;
        const uint32_t em = 0x03005700u + usados++ * 8u;
        bus.write16(em, y);
        bus.write16(em + 2, uint16_t(120 - n * 4 + i * 8));
        bus.write16(em + 4, uint16_t(0x2000 | kTile[std::strchr(kTem, kFrase[i]) - kTem]));
    }
    bus.write8(0x03001120u + 0x893, usados);
    return true;
}

}
