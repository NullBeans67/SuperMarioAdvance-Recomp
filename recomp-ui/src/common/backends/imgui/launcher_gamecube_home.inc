// Tela inicial estilo GameCube: tudo em uma tela so, com as abas JOGO e
// MULTIPLAYER. Incluida por launcher_imgui.cpp, antes de draw_ui.
//
// O desenho usa uma tela de referencia (larga 1366x745, alta 1040x780) e uma
// escala unica, entao nada fica cortado em janela nenhuma. O espaco que sobra
// vai para os paineis. Vale so para o jogo de GBA que traz a arte de fundo e o
// logo_nabo.tga; os outros continuam com o launcher comum.

#include "sha256.h"

extern "C" const char* g_launcher_config_path;
extern "C" void launcher_ini_kv_write(const char*, const char*, const char*, const char*);

namespace gc {

static LauncherTexture s_logo;
static bool  s_logo_tried = false;
static int   s_tab = 0;             // 0 JOGO, 1 MULTIPLAYER
static float S = 1.0f;              // unidades logicas por unidade de referencia
static bool s_new_language = false;   // o recado da rede estava no outro idioma
static bool s_en = false;            // launcher em ingles, junto com o idioma do jogo
static const char* L(const char* pt, const char* en) { return s_en ? en : pt; }
static ImVec2 O;                    // canto da janela
static float VW, VH;                // tamanho da janela em unidades de referencia
static bool  s_tall = false;

static const char* const kCredit = "Author de Snes Restoration - Yutuz";
static const char* const kCreditUrl = "https://www.romhacking.net/hacks/10314/";

enum { F_REG, F_TAG, F_BOLD, F_HEAD, F_BIG, F_COUNT };
static const float kFontCss[F_COUNT] = {13.0f, 11.5f, 13.5f, 15.5f, 25.0f};
static ImFont* s_font[F_COUNT] = {};
static float   s_font_s = 0.0f;     // escala com que as fontes foram feitas

struct R { float x, y, w, h; };

static void layout_for(float w, float h, float* s, bool* tall) {
    const float wide = std::min(w / 1366.0f, h / 745.0f);
    const float high = std::min(w / 1040.0f, h / 780.0f);
    *tall = wide < high * 0.9f;
    *s = std::max(*tall ? high : wide, 0.2f);
}

static bool available(const LauncherModel* m) {
    const auto* prof = m ? (const SystemProfile*)m->profile : nullptr;
    if (!prof || !prof->id || strcmp(prof->id, "gba") != 0) return false;
    if (m->in_session) return false;
    if (!s_logo_tried) {
        s_logo_tried = true;
        s_logo = load_controller_thumbnail(asset("assets/img/logo_nabo.tga").c_str());
    }
    return s_logo.id != 0;
}
static bool active(const LauncherModel* m) {
    return available(m) && (m->view == LNG_VIEW_DASHBOARD || m->view == LNG_VIEW_SETTINGS ||
                            m->view == LNG_VIEW_CONTROLLER);
}
// O idioma do jogo vale tambem para o launcher; chamada antes de cada quadro.
static void sync_language(const LauncherModel* m) {
    if (!available(m) || m->num_text_languages < 2 || !m->text_language_get) return;
    const bool en = m->text_language_get() == 1;
    launcher_i18n_set_language(en ? "en" : nullptr);
    static bool known = false;      // no primeiro quadro ainda nao ha recado para apagar
    if (en != s_en) { s_en = en; s_new_language = known; }
    known = true;
}
static void shutdown() {
    launcher_texture_free(&s_logo);
    s_logo_tried = false;
    for (auto& f : s_font) f = nullptr;
    s_font_s = 0.0f;
    s_tab = 0;
}

// As fontes saem do atlas no tamanho exato da tela; mudou o tamanho da janela,
// refaz (depois que ela para de mudar).
static bool fonts_stale(const LauncherModel* m, float w, float h) {
    static float last = 0.0f; static int still = 0;
    if (!available(m)) return false;
    float s; bool tall; layout_for(w, h, &s, &tall);
    if (s_font_s == 0.0f) return true;
    if (std::fabs(s - last) > 0.0005f) { last = s; still = 0; return false; }
    if (still < 6) { ++still; return false; }
    return std::fabs(s - s_font_s) > 0.004f;
}
static void add_fonts(float density, float w, float h) {
    static const ImWchar ranges[] = {0x20, 0xFF, 0x2010, 0x2027, 0};
    bool tall; layout_for(w, h, &s_font_s, &tall);
    const std::string reg = asset("assets/fonts/LatoLatin-Regular.ttf");
    const std::string bold = asset("assets/fonts/LatoLatin-Bold.ttf");
    for (int i = 0; i < F_COUNT; ++i) {
        const std::string& path = i == F_REG ? reg : bold;
        s_font[i] = nullptr;
        std::error_code ec;
        if (!std::filesystem::exists(std::filesystem::u8path(path), ec)) continue;
        ImFontConfig cfg; cfg.OversampleH = 2; cfg.OversampleV = 1;
        set_raster_density(cfg, density);
        s_font[i] = ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), kFontCss[i] * 1.2f * s_font_s,
                                                             &cfg, ranges);
    }
}

// ---- desenho basico ---------------------------------------------------------
static ImVec2 P(float x, float y) { return ImVec2(O.x + x * S, O.y + y * S); }
static ImU32 C(unsigned rgb, float a = 1.0f) {
    return ImGui::GetColorU32(ImVec4(((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f,
                                     (rgb & 255) / 255.0f, a));
}
static ImDrawList* DL() { return ImGui::GetWindowDrawList(); }
static void shade(int first, float y0, float y1, unsigned top, unsigned bot) {
    ImDrawList* dl = DL();
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, first, dl->VtxBuffer.Size, P(0, y0), P(0, y1), C(top), C(bot));
}
static void grad(R r, float round, unsigned top, unsigned bot) {
    const int v = DL()->VtxBuffer.Size;
    DL()->AddRectFilled(P(r.x, r.y), P(r.x + r.w, r.y + r.h), C(0xFFFFFF), round * S);
    shade(v, r.y, r.y + r.h, top, bot);
}
static void fill(R r, float round, unsigned c, float a = 1.0f) {
    DL()->AddRectFilled(P(r.x, r.y), P(r.x + r.w, r.y + r.h), C(c, a), round * S);
}
static void line(R r, float round, unsigned c, float w = 1.5f, float a = 1.0f) {
    const float k = w * 0.5f;
    DL()->AddRect(P(r.x + k, r.y + k), P(r.x + r.w - k, r.y + r.h - k), C(c, a), std::max(0.0f, round - k) * S, 0, w * S);
}
static void shadow(R r, float round) {
    for (int i = 6; i >= 1; --i)
        fill({r.x - i, r.y - i + 4, r.w + 2 * i, r.h + 2 * i}, round + i, 0x120A30, 0.07f);
}
static float text_w(int f, const char* t, float css = 0) {
    ImFont* font = s_font[f] ? s_font[f] : ImGui::GetFont();
    return font->CalcTextSizeA((css ? css : kFontCss[f]) * 1.2f * S, FLT_MAX, 0, t).x / S;
}
// align: 0 esquerda, 1 centro, 2 direita; y e o meio da linha
static void text(int f, float x, float mid, const char* t, unsigned c, int align = 0, float a = 1.0f, float css = 0) {
    ImFont* font = s_font[f] ? s_font[f] : ImGui::GetFont();
    const float h = (css ? css : kFontCss[f]) * 1.2f;
    if (align) x -= text_w(f, t, css) * (align == 1 ? 0.5f : 1.0f);
    ImVec2 p = P(x, mid - h * 0.5f);
    DL()->AddText(font, h * S, ImVec2(std::floor(p.x + 0.5f), std::floor(p.y + 0.5f)), C(c, a), t);
}
// Encurta com reticencias ate caber.
static std::string fit(int f, const char* t, float w) {
    std::string s = t ? t : "";
    if (text_w(f, s.c_str()) <= w) return s;
    while (!s.empty()) {
        do s.pop_back(); while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80);
        if (!s.empty() && (unsigned char)s.back() >= 0xC0) s.pop_back();
        const std::string cut = s + "\xE2\x80\xA6";
        if (text_w(f, cut.c_str()) <= w) return cut;
    }
    return "\xE2\x80\xA6";
}
static void tooltip(const char* t) {
    if (t && *t && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort)) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
        ImGui::TextUnformatted(t);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}
static void focus_ring(R r, float round) {
    if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)
        line({r.x - 3, r.y - 3, r.w + 6, r.h + 6}, round + 3, 0xFFF0A0, 2.5f);
}
static bool hit(const char* id, R r, float round, bool* hov) {
    ImGui::SetCursorScreenPos(P(r.x, r.y));
    const bool c = ImGui::InvisibleButton(id, ImVec2(r.w * S, r.h * S), ImGuiButtonFlags_EnableNav);
    *hov = ImGui::IsItemHovered();
    focus_ring(r, round);
    return c;
}

static const float TAB_H = 28;
// Moldura lavanda; com titulo, ganha a orelha e o detalhe laranja.
static void panel(R r, const char* title) {
    ImDrawList* dl = DL();
    const float T = title ? TAB_H : 0;
    const R body = {r.x, r.y + T, r.w, r.h - T};
    shadow(body, 12);
    if (title) {
        const float tw = text_w(F_HEAD, title) + 36;
        ImVec2 q[4] = {P(r.x + tw - 10, r.y + 3), P(r.x + tw + 22, r.y + 3), P(r.x + tw + 50, r.y + T + 4), P(r.x + tw, r.y + T + 4)};
        int v = dl->VtxBuffer.Size;
        dl->AddConvexPolyFilled(q, 4, C(0xFFFFFF)); shade(v, r.y, r.y + T, 0xFFC163, 0xEE7F1E);
        v = dl->VtxBuffer.Size;
        dl->PathLineTo(P(r.x, r.y + T + 14));
        dl->PathArcToFast(P(r.x + 12, r.y + 12), 12 * S, 6, 9);
        dl->PathLineTo(P(r.x + tw, r.y));
        dl->PathLineTo(P(r.x + tw + 26, r.y + T));
        dl->PathLineTo(P(r.x + tw + 26, r.y + T + 14));
        dl->PathFillConvex(C(0xFFFFFF));
        dl->AddRectFilled(P(body.x, body.y), P(body.x + body.w, body.y + body.h), C(0xFFFFFF), 12 * S,
                          ImDrawFlags_RoundCornersTopRight | ImDrawFlags_RoundCornersBottom);
        shade(v, r.y, r.y + r.h, 0x9A8FD2, 0x5D4FA2);
        dl->PathArcToFast(P(r.x + 12, r.y + 12), 12 * S, 6, 9);
        dl->PathLineTo(P(r.x + tw, r.y));
        dl->PathLineTo(P(r.x + tw + 26, r.y + T));
        dl->PathArcToFast(P(r.x + r.w - 12, r.y + T + 12), 12 * S, 9, 12);
        dl->PathArcToFast(P(r.x + r.w - 12, r.y + r.h - 12), 12 * S, 0, 3);
        dl->PathArcToFast(P(r.x + 12, r.y + r.h - 12), 12 * S, 3, 6);
        dl->PathStroke(C(0xC9C1F2), ImDrawFlags_Closed, 1.5f * S);
        text(F_HEAD, r.x + 18, r.y + 17, title, 0xFFFFFF);
    } else {
        grad(body, 12, 0x9A8FD2, 0x5D4FA2);
        line(body, 12, 0xC9C1F2);
    }
    const R in = {body.x + 7, body.y + 7, body.w - 14, body.h - 14};
    grad(in, 8, 0x473B85, 0x2C2161);
    line(in, 8, 0x4A3C8C);
}

static bool button(const char* id, R r, const char* label, bool enabled = true, bool gold = false) {
    ImGui::BeginDisabled(!enabled);
    bool hov; const bool c = hit(id, r, 7, &hov);
    const bool down = ImGui::IsItemActive();
    const float a = enabled ? 1.0f : 0.45f;
    if (gold) for (int i = 3; i >= 1; --i) fill({r.x - i * 1.5f, r.y - i * 1.5f, r.w + i * 3, r.h + i * 3}, 7 + i, 0xFFB347, 0.13f);
    const float dim = ImGui::GetStyle().Alpha;
    ImGui::GetStyle().Alpha = a;
    grad(r, 7, down ? 0x4A2F96 : hov ? 0x8A6ADB : 0x7455C4, down ? 0x3C2580 : hov ? 0x5A3BB0 : 0x4A2F96);
    line(r, 7, gold ? 0xFFB347 : 0x9D8EDB, 2);
    line({r.x + 2, r.y + 2, r.w - 4, r.h - 4}, 5, 0x35206F);
    text(F_BOLD, r.x + r.w / 2, r.y + r.h / 2, label, 0xFFFFFF, 1);
    ImGui::GetStyle().Alpha = dim;
    ImGui::EndDisabled();
    return c && enabled;
}

static void well(R r) { fill(r, 7, 0x1C1442); line(r, 7, 0x6A5AB0); }

// Escolha entre poucas opcoes; devolve a clicada ou -1.
static int segments(const char* id, R r, const char* const* names, int n, int now, bool enabled = true) {
    int out = -1;
    ImGui::PushID(id);
    ImGui::BeginDisabled(!enabled);
    const float dim = ImGui::GetStyle().Alpha;
    if (!enabled) ImGui::GetStyle().Alpha = 0.42f;
    well(r);
    // Cada parte com a largura do proprio texto, para "Sem bordas" nao apertar.
    float w[8], sum = 0; n = std::min(n, 8);
    for (int i = 0; i < n; ++i) { w[i] = text_w(F_BOLD, names[i]); sum += w[i]; }
    const float room = r.w - 6, spare = (room - sum) / n;
    bool even = true;
    for (int i = 0; i < n; ++i) if (w[i] + 14 > room / n) even = false;
    float x = r.x + 3;
    for (int i = 0; i < n; ++i) {
        const R c = {x, r.y + 3, even ? room / n : w[i] + spare, r.h - 6};
        x += c.w;
        ImGui::PushID(i);
        bool hov; if (hit("##seg", c, 5, &hov) && i != now) out = i;
        ImGui::PopID();
        if (i == now) {
            if (enabled) for (int g = 3; g >= 1; --g) fill({c.x - g, c.y - g, c.w + 2 * g, c.h + 2 * g}, 5 + g, 0x3FE0A8, 0.12f);
            grad(c, 5, 0x2F9C7C, 0x1C6F5C); line(c, 5, 0x7FF0C8);
        } else if (hov) fill(c, 5, 0x4A3A8C, 0.8f);
        text(i == now ? F_BOLD : F_REG, c.x + c.w / 2, c.y + c.h / 2, names[i], i == now || hov ? 0xFFFFFF : 0xB9B0E0, 1);
    }
    ImGui::GetStyle().Alpha = dim;
    ImGui::EndDisabled();
    ImGui::PopID();
    return out;
}
// < valor > ; devolve -1, 0 ou +1
static int stepper(const char* id, R r, const char* value) {
    int out = 0;
    ImGui::PushID(id);
    well(r);
    for (int i = 0; i < 2; ++i) {
        const R c = {i ? r.x + r.w - 37 : r.x + 3, r.y + 3, 34, r.h - 6};
        ImGui::PushID(i);
        bool hov; if (hit("##step", c, 5, &hov)) out = i ? 1 : -1;
        ImGui::PopID();
        fill(c, 5, hov ? 0x6A55B8 : 0x4A3A8C);
        const float cx = c.x + c.w / 2, cy = c.y + c.h / 2, d = i ? 1.0f : -1.0f;
        ImVec2 a = P(cx - 4 * d, cy - 5), b = P(cx + 5 * d, cy), e = P(cx - 4 * d, cy + 5);
        if (i) DL()->AddTriangleFilled(a, b, e, C(0xFFFFFF)); else DL()->AddTriangleFilled(a, e, b, C(0xFFFFFF));
    }
    text(F_BOLD, r.x + r.w / 2, r.y + r.h / 2, value, 0xFFFFFF, 1);
    ImGui::PopID();
    return out;
}
// Barra deslizante: o widget do ImGui por baixo (mouse, teclado e controle),
// com o desenho por cima.
static bool slider(const char* id, R r, int* v, int lo, int hi) {
    well(r);
    ImGui::SetCursorScreenPos(P(r.x, r.y));
    const ImVec4 none(0, 0, 0, 0);
    for (int c : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab,
                  ImGuiCol_SliderGrabActive, ImGuiCol_Border, ImGuiCol_NavCursor, ImGuiCol_Text})
        ImGui::PushStyleColor(c, none);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, std::max(0.0f, (r.h * S - ImGui::GetFontSize()) * 0.5f)));
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 18 * S);
    ImGui::SetNextItemWidth(r.w * S);
    const bool ch = ImGui::SliderInt(id, v, lo, hi, "", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(8);
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    focus_ring(r, 7);
    const float t = std::clamp((*v - lo) / (float)std::max(1, hi - lo), 0.0f, 1.0f);
    const float x0 = r.x + 12, x1 = r.x + r.w - 12, kx = x0 + (x1 - x0 - 18) * t, cy = r.y + r.h / 2;
    fill({x0, cy - 4, x1 - x0, 8}, 4, 0x0F0A28);
    if (kx > x0) fill({x0, cy - 4, kx - x0 + 9, 8}, 4, 0x35C795);
    fill({kx, cy - 11, 18, 22}, 5, hot ? 0xFFFFFF : 0xE6E1FF); line({kx, cy - 11, 18, 22}, 5, 0x9D8EDB, 2);
    return ch;
}
static const char* base_name(const char* p) {
    const char* b = p ? p : "";
    for (const char* q = b; *q; ++q) if (*q == '/' || *q == '\\') b = q + 1;
    return b;
}

// ---- config.ini: opcoes que o menu do jogo (ESC) tambem grava ----------------
static int ini_get(const char* section, const char* key, int fallback) {
    if (!g_launcher_config_path || !g_launcher_config_path[0]) return fallback;
    std::ifstream f(std::filesystem::u8path(g_launcher_config_path));
    std::string l, sec;
    auto trim = [](std::string s) {
        const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    while (std::getline(f, l)) {
        l = trim(l);
        if (l.size() > 1 && l[0] == '[') { sec = trim(l.substr(1, l.find(']') - 1)); continue; }
        const size_t e = l.find('=');
        if (e == std::string::npos || SDL_strcasecmp(sec.c_str(), section) || SDL_strcasecmp(trim(l.substr(0, e)).c_str(), key)) continue;
        return std::atoi(l.c_str() + e + 1) != 0;
    }
    return fallback;
}
static int s_lock60 = -1, s_enhanced = -1, s_discord = -1;
static void ini_toggle(const char* section, const char* key, int* v, int on) {
    *v = on;
    if (g_launcher_config_path && g_launcher_config_path[0])
        launcher_ini_kv_write(g_launcher_config_path, section, key, on ? "1" : "0");
}

#include "launcher_gamecube_rede.inc"

// ---- os dois arquivos do jogador: ROM limpa e BIOS limpa ----------------------
static std::string sha256_of(const std::vector<uint8_t>& b) {
    uint8_t d[32]; char h[65];
    recompui_sha256_compute(b.data(), b.size(), d);
    for (int i = 0; i < 32; ++i) snprintf(h + i * 2, 3, "%02x", d[i]);
    return h;
}
static std::vector<uint8_t> file_bytes(const char* path, size_t most) {
    std::vector<uint8_t> b;
    std::ifstream f(std::filesystem::path(path ? path : ""), std::ios::binary);
    if (!f) return b;
    b.resize(most);
    f.read((char*)b.data(), (std::streamsize)most);
    b.resize((size_t)f.gcount());
    return b;
}
static bool rom_ok(const LauncherModel* m) { return launcher_model_rom_verified(m); }
static bool bios_ok(const LauncherModel* m) { return m->s.bios_path[0] && m->setup_bios_ok; }

// Por que o arquivo nao serve, na lingua do launcher.
static std::string rom_reason(const LauncherModel* m) {
    const auto b = file_bytes(m->rom_full, (32u << 20) + 1);
    if (b.empty()) return L("Não deu para ler o arquivo. Ele pode ter sido movido, apagado ou estar vazio.",
                            "The file could not be read. It may have been moved, deleted or be empty.");
    if (m->rom_verdict == LNG_ROM_ARCHIVE)
        return L("Esse arquivo é um pacote compactado. Extraia a ROM de dentro dele e escolha o arquivo .gba.",
                 "That file is a compressed archive. Extract the ROM from it and choose the .gba file.");
    const bool gba = b.size() >= 0xC0 && b[0xB2] == 0x96;
    if (!gba) return L("Esse arquivo não é uma ROM de Game Boy Advance, ou está corrompido logo no começo.",
                       "That file is not a Game Boy Advance ROM, or its first bytes are damaged.");
    const std::string code((const char*)&b[0xAC], 4);
    if (code.compare(0, 3, "AMA") != 0)
        return L("Essa ROM é de outro jogo.", "That ROM is a different game.");
    if (code != "AMAE")
        return L("Essa ROM é do Super Mario Advance, mas de outra região.",
                 "That ROM is Super Mario Advance, but from another region.");
    if (b.size() > 0x400000)
        return L("Essa ROM já foi modificada: ela é maior do que a original. Escolha a ROM limpa; o mod entra separado, e o programa aplica sozinho.",
                 "That ROM has already been modified: it is larger than the original. Choose the clean ROM; a mod is added separately and applied for you.");
    if (b.size() < 0x400000)
        return L("Essa ROM está incompleta: ela é menor do que a original.",
                 "That ROM is incomplete: it is smaller than the original.");
    return L("Essa ROM é do jogo certo, mas o conteúdo não bate com o original. Ela foi modificada, traduzida ou o arquivo está corrompido.",
             "That ROM is the right game, but its contents do not match the original. It was modified, translated or the file is damaged.");
}
static std::string bios_reason(const char* path) {
    const auto b = file_bytes(path, (32u << 20) + 1);
    if (b.empty()) return L("Não deu para ler o arquivo. Ele pode ter sido movido, apagado ou estar vazio.",
                            "The file could not be read. It may have been moved, deleted or be empty.");
    if (b.size() != 0x4000)
        return L("Esse arquivo não tem o tamanho da BIOS do Game Boy Advance.",
                 "That file does not have the size of the Game Boy Advance BIOS.");
    return L("Esse arquivo tem o tamanho certo, mas não é a BIOS original do Game Boy Advance. Ele pode ser de outro aparelho, modificado ou estar corrompido.",
             "That file has the right size, but it is not the original Game Boy Advance BIOS. It may come from another device, be modified or be damaged.");
}

static void pick_rom(LauncherModel* m) {
    const RomFilterSpec f = active_rom_filter(m, (const SystemProfile*)m->profile);
    request_rom_picker(m, L("Escolha a ROM limpa do Super Mario Advance (USA, Europe)", "Choose the clean Super Mario Advance (USA, Europe) ROM"),
                       f.patterns, f.pattern_count, f.desc, false);
}
static void pick_bios(LauncherModel* m) {
    request_bios_picker(m, L("Escolha a BIOS original do Game Boy Advance (gba_bios.bin)", "Choose the original Game Boy Advance BIOS (gba_bios.bin)"), false);
}

// ---- o jogo compilado neste PC e o mod opcional --------------------------------
static RecompLauncherCLocalBuildStatus build_of(const LauncherModel* m) {
    RecompLauncherCLocalBuildStatus s{};
    if (m->local_build) m->local_build->status(m->local_build->ctx, &s);
    return s;
}
static std::string s_mod_refused; static int s_mod_why = 0;     // mostrado por draw_wrong_file
static void mod_picked(LauncherModel* m, const char* p) {
    const int r = m->local_build->choose_mod(m->local_build->ctx, p);
    if (r) { s_mod_refused = p; s_mod_why = r; }
}
static void pick_mod(LauncherModel* m) {
    ui_pick_file(m, L("Escolha o arquivo do mod (.bps ou o .zip dele)", "Choose the mod file (.bps or its .zip)"), {"*.bps", "*.zip"}, "Mod (.bps .zip)", [m](const char* p) {
        if (p) mod_picked(m, p);
    });
}
static std::string mod_reason(int why) {
    return why == 1 ? L("Não deu para ler o arquivo. Ele pode ter sido movido, apagado ou estar vazio.", "The file could not be read. It may have been moved, deleted or be empty.")
         : why == 3 ? L("Esse arquivo é um pacote compactado (.7z ou .rar). Extraia e escolha o arquivo .bps de dentro dele.", "That file is a compressed archive (.7z or .rar). Extract it and choose the .bps file inside.")
         : why == 4 ? L("Não deu para guardar uma cópia do mod na pasta do jogo. Confira o espaço livre e se a pasta permite gravar.", "Could not keep a copy of the mod in the game folder. Check the free space and that the folder can be written to.")
         : L("Esse arquivo não é o mod que esta versão do programa conhece. Ele pode ser de outra versão, de outro jogo ou estar corrompido.",
             "That file is not the mod this version of the program knows. It may be another version, for another game, or damaged.");
}
static std::string build_error(int e) {
    return e == 1 ? L("A ROM, a BIOS ou o mod não confere.", "The ROM, the BIOS or the mod does not match.")
         : e == 2 ? L("Falta um arquivo do programa. Extraia o .zip inteiro de novo.", "A program file is missing. Extract the whole .zip again.")
         : e == 3 ? L("A pasta do jogo não permite gravar. Mude-a de lugar.", "The game folder cannot be written to. Move it elsewhere.")
         : e == 4 ? L("Falta espaço no disco: libere 1,5 GB.", "Not enough disk space: free up 1.5 GB.")
         : e == 5 ? L("Faltou memória. Feche outros programas.", "Not enough memory. Close other programs.")
         : e == 9 ? L("O jogo está aberto ou sendo preparado em outra janela.", "The game is open or being prepared in another window.")
         : L("Algo falhou no preparo. O log diz o que foi.", "Something failed. The log says what.");
}
static const char* step_name(int i) {
    return i == 0 ? L("Validando arquivos", "Checking files") : i == 1 ? L("Recompilando a ROM", "Recompiling the ROM")
         : i == 2 ? L("Compilando o jogo", "Compiling the game") : i == 3 ? L("Montando o jogo", "Putting the game together") : L("Pronto", "Done");
}
static std::string time_left(int s) {
    if (s < 0) return L("calculando o tempo...", "estimating the time...");
    char t[64];
    if (s < 60) return L("falta menos de 1 minuto", "less than 1 minute left");
    snprintf(t, sizeof t, s < 90 ? L("falta cerca de 1 minuto", "about 1 minute left") : L("faltam cerca de %d minutos", "about %d minutes left"), (s + 30) / 60);
    return t;
}
static bool link_text(const char* id, int f, float x, float mid, const char* t) {
    const float w = text_w(f, t);
    bool hov; const R l = {x - 2, mid - 10, w + 4, 20};
    const bool c = hit(id, l, 4, &hov);
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const unsigned ink = hov ? 0xFFFFFF : 0x9FD8FF;
    text(f, x, mid, t, ink);
    DL()->AddLine(P(x, mid + 8), P(x + w, mid + 8), C(ink), S);
    return c;
}

// Aviso de arquivo recusado. Abre uma vez para cada escolha errada.
static void draw_wrong_file(LauncherModel* m) {
    static std::string seen_rom; static int seen_bios = 0; static bool seen_seed = false;
    static int kind = 0; static std::string file, found; static bool open = false;
    static bool lang = false; static std::string why; static int mod_why = 0;
    auto show = [&](int k, const char* path) {
        kind = k; file = path; open = true; lang = s_en;
        const auto b = file_bytes(path, (32u << 20) + 1);
        found = b.empty() ? "" : sha256_of(b);
        why = k == 1 ? rom_reason(m) : bios_reason(path);
    };
    const std::string now = m->rom_present && !rom_ok(m) ? m->rom_full : "";
    if (now != seen_rom) { seen_rom = now; if (!now.empty()) show(1, m->rom_full); }
    if (m->bios_rejects != seen_bios) { seen_bios = m->bios_rejects; show(2, m->bios_rejected_path); }
    else if (!seen_seed && !open) {      // a BIOS lembrada da ultima vez nao serve mais
        seen_seed = true;
        if (m->s.bios_path[0] && !m->setup_bios_ok) show(2, m->s.bios_path);
    }
    if (s_mod_why) { kind = 3; file = s_mod_refused; open = true; lang = s_en; why = mod_reason(mod_why = s_mod_why); s_mod_why = 0;
        const auto b = mod_why == 1 ? std::vector<uint8_t>() : file_bytes(file.c_str(), 256u << 20); found = b.empty() ? "" : sha256_of(b); }
    const char* const id = "##arquivo-errado";
    if (open) { ImGui::OpenPopup(id); open = false; }
    if (lang != s_en) { lang = s_en; if (kind) why = kind == 1 ? rom_reason(m) : kind == 3 ? mod_reason(mod_why) : bios_reason(file.c_str()); }
    const float w = 560;
    ImGui::SetNextWindowPos(P(VW / 2, VH / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(w * S, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26 * S, 22 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8 * S, 9 * S));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(C(0xFFC163)));
    const bool shown = ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                              ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleColor(); ImGui::PopStyleVar(4);
    if (!shown) return;
    auto say = [&](int f, unsigned c, const std::string& t) {
        ImFont* font = s_font[f] ? s_font[f] : ImGui::GetFont();
        ImGui::PushFont(font);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(C(c)));
        ImGui::PushTextWrapPos(0); ImGui::TextUnformatted(t.c_str()); ImGui::PopTextWrapPos();
        ImGui::PopStyleColor(); ImGui::PopFont();
    };
    const bool rom = kind == 1, mod = kind == 3;
    say(F_HEAD, 0xFFC163, mod ? L("ESSE MOD NÃO SERVE", "THIS MOD WILL NOT WORK") : rom ? L("ESSA ROM NÃO SERVE", "THIS ROM WILL NOT WORK") : L("ESSA BIOS NÃO SERVE", "THIS BIOS WILL NOT WORK"));
    say(F_REG, 0xB9B0E0, base_name(file.c_str()));
    say(F_REG, 0xFFFFFF, why);
    ImGui::Dummy(ImVec2(0, 2 * S));
    say(F_BOLD, 0xA5F5C0, L("O programa espera:", "The program expects:"));
    say(F_REG, 0xFFFFFF, mod ? std::string(L("O arquivo .bps do hack SNES Restoration, de Yutuz, como o autor publica, ou o .zip com ele dentro.", "The .bps file of the SNES Restoration hack, by Yutuz, as its author publishes it, or the .zip that holds it.")) : rom
        ? L("Super Mario Advance (USA, Europe), 4 MB (4.194.304 bytes): uma cópia limpa, sem modificações, do seu cartucho.",
            "Super Mario Advance (USA, Europe), 4 MB (4,194,304 bytes): a clean, unmodified dump of your own cartridge.")
        : L("A BIOS original do Game Boy Advance (gba_bios.bin), 16 KB (16.384 bytes), copiada do seu aparelho.",
            "The original Game Boy Advance BIOS (gba_bios.bin), 16 KB (16,384 bytes), dumped from your own console."));
    const char* need = mod ? m->local_build->mod_sha256 : rom ? (m->num_known_sha256 ? nullptr : "") : m->bios_expected_sha256;
    std::string hex = need ? need : "";
    if (rom && m->num_known_sha256) { char h[3]; for (int i = 0; i < 32; ++i) { snprintf(h, 3, "%02x", m->known_sha256[0][i]); hex += h; } }
    if (!hex.empty()) say(F_TAG, 0xB9B0E0, std::string(L("SHA-256 esperado:\n", "Expected SHA-256:\n")) + hex);
    if (!found.empty()) say(F_TAG, 0xB9B0E0, std::string(L("SHA-256 desse arquivo:\n", "SHA-256 of this file:\n")) + found);
    ImGui::Dummy(ImVec2(0, 4 * S));
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float bx = (at.x - O.x) / S, by = (at.y - O.y) / S, bw = (w - 52 - 12) / 2;
    const bool again = button("##outro", {bx, by, bw, 38}, L("ESCOLHER OUTRO", "CHOOSE ANOTHER"), true, true);
    const bool close = button("##fechar", {bx + bw + 12, by, bw, 38}, L("FECHAR", "CLOSE"));
    ImGui::SetCursorScreenPos(at); ImGui::Dummy(ImVec2((w - 52) * S, 38 * S));
    if (again || close || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    if (again) { if (mod) pick_mod(m); else if (rom) pick_rom(m); else pick_bios(m); }
}

static void wrapped(int f, float x, float y, float w, const char* t, unsigned c) {
    ImFont* font = s_font[f] ? s_font[f] : ImGui::GetFont();
    DL()->AddText(font, kFontCss[f] * 1.2f * S, P(x, y), C(c), t, nullptr, w * S);
}
static float wrapped_h(int f, float w, const char* t) {
    ImFont* font = s_font[f] ? s_font[f] : ImGui::GetFont();
    return font->CalcTextSizeA(kFontCss[f] * 1.2f * S, FLT_MAX, w * S, t).y / S;
}
static void mark(float x, float y, bool ok) {      // sinal de pronto ou de falta
    const unsigned ink = ok ? 0x7EF0A8 : 0xFFC163;
    DL()->AddCircleFilled(P(x, y), 10 * S, C(ok ? 0x1B4A48 : 0x5A3A2A));
    DL()->AddCircle(P(x, y), 10 * S, C(ink), 0, 1.5f * S);
    if (ok) {
        const ImVec2 k[3] = {P(x - 5, y), P(x - 1.5f, y + 4), P(x + 5, y - 4)};
        DL()->AddPolyline(k, 3, C(ink), 0, 2.2f * S);
    } else text(F_HEAD, x, y, "!", ink, 1);
}
// Enquanto falta um arquivo, o lugar da capa explica o que escolher.
static void draw_first_steps(LauncherModel* m, R r) {
    const float x = r.x + 20, w = r.w - 40;
    const bool ok[2] = {rom_ok(m), bios_ok(m)};
    const char* const head[2] = {L("ROM limpa do jogo", "Clean game ROM"), L("BIOS original do GBA", "Original GBA BIOS")};
    const char* const sub[2] = {"Super Mario Advance (USA, Europe), .gba, 4 MB", "gba_bios.bin, 16 KB"};
    const char* const intro = m->local_build ? L("Escolha os seus dois arquivos no quadro abaixo:", "Choose your two files in the panel below:")
        : L("Escolha os seus dois arquivos no quadro ROM, BIOS E SAVE:", "Choose your two files in the ROM, BIOS AND SAVE panel:");
    const char* const end = m->local_build ? L("Depois aperte PREPARAR. É uma vez só, sem internet.", "Then press PREPARE. Only once, no internet needed.")
        : L("O hack do SNES de Yutuz é aplicado sozinho, e os seus arquivos não são alterados.",
                              "The SNES hack by Yutuz is applied for you, and your files are never changed.");
    const float hi = wrapped_h(F_REG, w, intro), he = wrapped_h(F_REG, w, end);
    float hs[2]; for (int i = 0; i < 2; ++i) hs[i] = 20 + wrapped_h(F_TAG, w - 32, sub[i]);
    const float total = 22 + hi + hs[0] + hs[1] + he, gap = std::max(2.0f, (r.h - 36 - total) / 4);
    float y = r.y + 18;
    text(F_HEAD, x, y + 9, L("PARA COMEÇAR", "GETTING STARTED"), 0xFFC163); y += 22 + gap * 0.5f;
    wrapped(F_REG, x, y, w, intro, 0xFFFFFF); y += hi + gap;
    for (int i = 0; i < 2; ++i) {
        mark(x + 10, y + 11, ok[i]);
        text(F_BOLD, x + 32, y + 9, head[i], ok[i] ? 0xA5F5C0 : 0xFFFFFF);
        wrapped(F_TAG, x + 32, y + 20, w - 32, sub[i], 0xB9B0E0);
        y += hs[i] + gap;
    }
    wrapped(F_REG, x, y, w, end, 0xB9B0E0);
}

// As etapas do preparo, no lugar da capa enquanto ele roda.
static void draw_steps(R r, const RecompLauncherCLocalBuildStatus& b) {
    const float x = r.x + 20, w = r.w - 40, pitch = std::min(36.0f, (r.h - 60) / 5);
    text(F_HEAD, x, r.y + 28, L("PREPARANDO O JOGO", "PREPARING THE GAME"), 0xFFC163);
    float y = r.y + 46 + std::max(0.0f, (r.h - 60 - 5 * pitch) / 2) + pitch / 2;
    for (int i = 0; i < 5; ++i, y += pitch) {
        const bool done = i < b.step, now = i == b.step;
        if (done) mark(x + 10, y, true);
        else {
            DL()->AddCircle(P(x + 10, y), 10 * S, C(now ? 0xFFC163 : 0x6A5AB0), 0, 1.5f * S);
            if (now) DL()->AddCircleFilled(P(x + 10, y), 5 * S, C(0xFFC163, 0.55f + 0.45f * std::sin(float(ImGui::GetTime()) * 4.0f)));
        }
        text(now ? F_BOLD : F_REG, x + 32, y, fit(now ? F_BOLD : F_REG, step_name(i), w - 32).c_str(), done ? 0xA5F5C0 : now ? 0xFFFFFF : 0x9A90C8);
    }
}
// Se o preparo falha, o motivo fica no mesmo lugar, por inteiro.
static void draw_failure(R r, const RecompLauncherCLocalBuildStatus& b) {
    const float x = r.x + 20, w = r.w - 40;
    text(F_HEAD, x, r.y + 28, L("NÃO DEU CERTO", "IT DID NOT WORK"), 0xFFC163);
    const std::string why = build_error(b.error);
    wrapped(F_BOLD, x, r.y + 50, w, why.c_str(), 0xFFFFFF);
    wrapped(F_REG, x, r.y + 62 + wrapped_h(F_BOLD, w, why.c_str()), w, L("Depois aperte TENTAR, aqui embaixo. Os seus arquivos não mudaram.", "Then press RETRY, below. Your files were not changed."), 0xB9B0E0);
}
// Quadro de baixo: o estado do jogo neste PC, o botao de preparar e a barra.
static void draw_build(LauncherModel* m, R r) {
    panel(r, nullptr);
    const auto b = build_of(m); const auto* lb = m->local_build;
    const bool files = rom_ok(m) && bios_ok(m);
    const float x = r.x + 20, mid = r.y + r.h / 2, bw = 124;
    const R go = {r.x + r.w - bw - 17, mid - 18, bw, 36};
    const float tw = go.x - x - 12;
    if (b.state == RECOMP_LAUNCHER_BUILD_RUNNING) {
        char pc[16]; snprintf(pc, sizeof pc, "%d%%", int(b.progress * 100));
        std::string t = step_name(b.step);
        if (b.step == 2 && b.parts) t = L("Compilando: ", "Compiling: ") + std::to_string(std::min(b.parts_done + 1, b.parts)) + L(" de ", " of ") + std::to_string(b.parts);
        text(F_BOLD, x, r.y + 20, fit(F_BOLD, t.c_str(), tw - 44).c_str(), 0xFFFFFF);
        text(F_BOLD, x + tw, r.y + 20, pc, 0xA5F5C0, 2);
        fill({x, r.y + 30, tw, 10}, 5, 0x0F0A28); line({x, r.y + 30, tw, 10}, 5, 0x6A5AB0, 1);
        const float full = std::max(10.0f, (tw - 2) * std::clamp(b.progress, 0.0f, 1.0f));
        fill({x + 1, r.y + 31, full, 8}, 4, 0x35C795);
        text(F_REG, x, r.y + 51, time_left(b.seconds_left).c_str(), 0xB9B0E0);
        if (button("##cancela", go, L("CANCELAR", "CANCEL"))) lb->cancel(lb->ctx);
        return;
    }
    const bool ready = b.state == RECOMP_LAUNCHER_BUILD_READY, failed = b.state == RECOMP_LAUNCHER_BUILD_FAILED;
    if (ready && files) {
        mark(x + 10, mid, true);
        text(F_BOLD, x + 32, mid - 9, L("Jogo preparado neste PC", "Game prepared on this PC"), 0xA5F5C0);
        text(F_REG, x + 32, mid + 10, b.mod_enabled ? L("ROM com mod", "ROM with mod") : L("ROM original, sem mod", "Original ROM, no mod"), 0xB9B0E0);
        return;
    }
    if (failed) {
        text(F_BOLD, x, mid - 10, L("O preparo não terminou", "The game is not ready"), 0xFFC163);
        if (link_text("##log", F_REG, x, mid + 11, L("Abrir o log", "Open the log"))) lb->open_log(lb->ctx);
    } else {
        text(F_BOLD, x, mid - 9, !files ? L("Falta preparar o jogo", "The game is not prepared") : L("Prepare o jogo neste PC", "Prepare the game on this PC"), 0xFFFFFF);
        text(F_REG, x, mid + 10, fit(F_REG, !files ? L("Escolha a ROM e a BIOS primeiro", "Choose the ROM and BIOS first") :
             b.mod_enabled ? L("Uma vez para a ROM com mod", "Once for the ROM with mod") : L("Uma vez para a ROM original", "Once for the original ROM"), tw).c_str(), 0xB9B0E0);
    }
    if (button("##prepara", go, failed ? L("TENTAR", "RETRY") : L("PREPARAR", "PREPARE"), files, files)) lb->start(lb->ctx, m->rom_full, m->s.bios_path);
    tooltip(L("Compila o jogo neste PC, a partir dos seus arquivos. Leva alguns minutos e não usa a internet.", "Compiles the game on this PC, from your own files. It takes a few minutes and does not use the internet."));
}

// ---- paineis ----------------------------------------------------------------
static void draw_cover(LauncherModel* m, R r) {
    panel(r, nullptr);
    if (m->local_build) { const auto b = build_of(m); if (b.state == RECOMP_LAUNCHER_BUILD_RUNNING) { draw_steps(r, b); return; } if (b.state == RECOMP_LAUNCHER_BUILD_FAILED && b.error != 10) { draw_failure(r, b); return; } }
    if (!rom_ok(m) || !bios_ok(m)) { draw_first_steps(m, r); return; }
    const float box = std::min(r.w, r.h) - 30;
    if (!g_boxart.id || !g_boxart.w || !g_boxart.h) return;
    const float k = std::min(box / g_boxart.w, box / g_boxart.h), w = g_boxart.w * k, h = g_boxart.h * k;
    const float x = r.x + (r.w - w) / 2, y = r.y + (r.h - h) / 2;
    DL()->AddImage(tid(g_boxart), P(x, y), P(x + w, y + h));
}

static std::string save_message(const char* s) {
    if (!strncmp(s, "Imported", 8)) return L("Save importado.", "Save imported.");
    if (!strncmp(s, "Save import rejected", 20)) return L("Esse arquivo n\xC3\xA3o \xC3\xA9 um save deste jogo. O seu save n\xC3\xA3o mudou.", "That file is not a save of this game. Your save did not change.");
    if (!strncmp(s, "Could not import", 16)) return L("N\xC3\xA3o deu para importar. O seu save n\xC3\xA3o mudou.", "Could not import it. Your save did not change.");
    if (!strncmp(s, "That file is already", 20)) return L("Esse arquivo j\xC3\xA1 \xC3\xA9 o save atual.", "That file is already the current save.");
    return s;
}

static void draw_rom(LauncherModel* m, R r) {
    // Com o preparo local ha a linha do mod, e o estado fica no quadro de baixo.
    const auto* lb = m->local_build; const auto bs = build_of(m);
    const bool busy = bs.state == RECOMP_LAUNCHER_BUILD_RUNNING;
    panel(r, lb ? L("ROM, BIOS, MOD E SAVE", "ROM, BIOS, MOD, SAVE") : L("ROM, BIOS E SAVE", "ROM, BIOS AND SAVE"));
    const float x = r.x + 18, w = r.w - 36;
    const bool inl = w > 320;                       // painel largo e baixo
    const float bh = inl ? (lb ? 31 : 34) : lb ? 31 : 33, fh = inl ? bh : lb ? 29 : 31, pill = lb ? 0 : 28, about = lb ? 34 : 0;
    const int lines = lb ? 4 : 3;
    const float rows = pill + about + lines * (inl ? bh : fh + bh);
    const float top = r.y + TAB_H + 14, room = r.h - TAB_H - 28;
    const float gap = std::clamp((room - rows) / (lb ? (inl ? 4.0f : 6.0f) : inl ? 3.0f : 5.0f), 2.0f, 18.0f), near_ = std::min(gap * 0.6f, 6.0f);
    float y = top;

    const bool rom = rom_ok(m), bios = bios_ok(m), ok = rom && bios;
    if (!lb) {
    const char* state = ok ? L("Tudo pronto para jogar", "Ready to play")
        : m->rom_present && !rom ? L("Essa ROM não serve", "This ROM will not work")
        : m->s.bios_path[0] && !bios ? L("Essa BIOS não serve", "This BIOS will not work")
        : !rom && !bios ? L("Faltam a ROM e a BIOS", "ROM and BIOS needed")
        : !rom ? L("Falta a ROM limpa", "Clean ROM needed") : L("Falta a BIOS original", "Original BIOS needed");
    const float pw = text_w(F_BOLD, state) + 58, px0 = r.x + (r.w - pw) / 2;
    fill({px0, y, pw, pill}, 14, ok ? 0x1B4A48 : 0x5A3A2A); line({px0, y, pw, pill}, 14, ok ? 0x7EF0A8 : 0xFFC163);
    if (ok) {
        const ImVec2 k[3] = {P(px0 + 18, y + 14), P(px0 + 23, y + 19), P(px0 + 32, y + 8)};
        DL()->AddPolyline(k, 3, C(0x7EF0A8), 0, 2.5f * S);
    } else text(F_HEAD, px0 + 25, y + 14, "!", 0xFFC163, 1);
    text(F_BOLD, px0 + 41, y + 14, state, ok ? 0xA5F5C0 : 0xFFE0B0);
    y += pill + gap;
    }

    const char* save = launcher_model_native_save_path(m); if (!save) save = "";
    const bool has_save = save[0] && launcher_native_save_size(save) >= 0;
    // O aviso do ultimo save importado aparece por alguns segundos no lugar do nome.
    static std::string last_status; static double until = 0;
    if (last_status != m->sram_status) { last_status = m->sram_status; until = ImGui::GetTime() + 8.0; }
    const std::string note = !last_status.empty() && ImGui::GetTime() < until ? save_message(m->sram_status) : "";

    for (int n = 0; n < lines; ++n) {
        const int i = lb && n == 2 ? 3 : std::min(n, 2);        // 0 ROM, 1 BIOS, 2 SAVE, 3 MOD
        const bool have = i == 0 ? m->rom_present : i == 1 ? m->s.bios_path[0] != 0 : i == 3 ? bs.mod_present != 0 : has_save;
        const bool good = i == 0 ? rom : i == 1 ? bios : bs.mod_enabled != 0;
        const bool seen = i < 2 || (i == 3 && have);            // linha com o sinal de pronto
        const char* const tag[4] = {"ROM", "BIOS", "SAVE", "MOD"};
        std::string value, tip;
        if (i == 0) {
            value = have ? m->rom_file : L("escolha a ROM limpa", "choose the clean ROM");
            if (have) { tip = m->rom_full; if (rom) tip += L("\nROM limpa conferida pelo SHA-256: ", "\nClean ROM checked by SHA-256: ") + std::string(m->rom_sha256_hex); }
            else tip = L("Super Mario Advance (USA, Europe), sem modificações.", "Super Mario Advance (USA, Europe), unmodified.");
        } else if (i == 1) {
            value = have ? base_name(m->s.bios_path) : L("escolha a BIOS original", "choose the original BIOS");
            if (have) { tip = m->s.bios_path; if (bios) tip += L("\nBIOS original conferida pelo SHA-256: ", "\nOriginal BIOS checked by SHA-256: ") + std::string(m->bios_expected_sha256 ? m->bios_expected_sha256 : ""); }
            else tip = L("BIOS original do Game Boy Advance (gba_bios.bin), 16 KB.", "Original Game Boy Advance BIOS (gba_bios.bin), 16 KB.");
        } else if (i == 3) {
            value = !have ? L("opcional", "optional") : bs.mod_enabled ? bs.mod_file : L("desativado", "off");
            tip = have ? std::string(bs.mod_file) + (bs.mod_enabled ? L("\nMod ativo, conferido pelo SHA-256.", "\nMod on, checked by SHA-256.") : L("\nMod guardado, mas desativado.", "\nMod kept, but turned off."))
                       : L("Um arquivo de mod seu, .bps ou o .zip dele. O jogo funciona sem ele.", "A mod file of yours, .bps or its .zip. The game works without it.");
        } else {
            value = !note.empty() ? note : has_save ? base_name(save) : L("vazio", "empty");
            tip = !note.empty() ? note : save;
        }
        const float bw = inl ? 88.0f : (w - 10) / 2, icon = seen ? 26.0f : 0.0f;
        const R f = {x, y, inl ? w - 2 * bw - 16 : w, fh};
        well(f);
        if (i < 2 || (seen && good)) line(f, 7, good ? 0x3FA985 : 0xC98A3A);
        const float tw = 50;
        DL()->AddRectFilled(P(f.x + 1.5f, f.y + 1.5f), P(f.x + tw, f.y + f.h - 1.5f), C(0x5B4A9E), 6 * S, ImDrawFlags_RoundCornersLeft);
        text(F_TAG, f.x + tw / 2, f.y + f.h / 2, tag[i], 0xD9D2FF, 1);
        text(F_REG, f.x + tw + 8, f.y + f.h / 2, fit(F_REG, value.c_str(), f.w - tw - 14 - icon).c_str(),
             i == 2 && !note.empty() ? 0xFFD48A : have && (i != 3 || good) ? 0xFFFFFF : 0x9A90C8);
        if (i < 2 || (seen && good)) mark(f.x + f.w - 16, f.y + f.h / 2, good);
        ImGui::SetCursorScreenPos(P(f.x, f.y)); ImGui::Dummy(ImVec2(f.w * S, f.h * S)); tooltip(tip.c_str());

        const float bx = inl ? f.x + f.w + 8 : x;
        if (!inl) y += fh + near_;
        ImGui::PushID(i);
        if (i == 3) {
            // Em uma sala, os outros jogadores ja contam com o modo atual.
            const bool room_open = m->netplay_supported && rede::seated(m), free_ = !busy && !room_open;
            if (button("##a", {bx, y, bw, bh}, !have ? L("ESCOLHER", "CHOOSE") : bs.mod_enabled ? L("DESATIVAR", "TURN OFF") : L("ATIVAR", "TURN ON"), free_)) {
                if (have) lb->enable_mod(lb->ctx, !bs.mod_enabled); else pick_mod(m);
            }
            if (room_open) tooltip(L("Saia da sala para trocar o mod.", "Leave the room to change the mod."));
            else if (have) tooltip(L("Cada modo é preparado uma vez, e depois é só trocar.", "Each mode is prepared once, then you can switch freely."));
            if (button("##b", {bx + bw + (inl ? 8 : 10), y, bw, bh}, L("REMOVER", "REMOVE"), have && free_)) lb->remove_mod(lb->ctx);
            tooltip(L("Tira o mod do programa. O arquivo que você baixou não é apagado.", "Removes the mod from the program. The file you downloaded is not deleted."));
            ImGui::PopID();
            y += bh + 2;
            // O mod nao vem no programa: so a indicacao da pagina oficial dele.
            const std::string by = bs.mod_enabled ? std::string(L("Mod ativo: ", "Active mod: ")) + L("SNES Restoration, de Yutuz", "SNES Restoration, by Yutuz") : L("É recomendado o uso deste hack:", "This hack is recommended:");
            text(F_TAG, x + 2, y + 8, fit(F_TAG, by.c_str(), w).c_str(), bs.mod_enabled ? 0xA5F5C0 : 0xB9B0E0);
            if (link_text("##pagina", F_TAG, x + 2, y + 23, lb->mod_url)) SDL_OpenURL(lb->mod_url);
            y += about - 2 + gap;
            continue;
        }
        const char* first = i == 2 ? L("IMPORTAR", "IMPORT") : have ? L("TROCAR", "CHANGE") : L("ESCOLHER", "CHOOSE");
        if (button("##a", {bx, y, bw, bh}, first, i < 2 ? !busy : save[0] != 0, i < 2 && !good)) {
            if (i == 0) pick_rom(m);
            else if (i == 1) pick_bios(m);
            else ui_pick_file(m, L("Importar save", "Import save"), {"*.srm", "*.sav"}, "Save (.srm .sav)", [m](const char* p) {
                if (p) { m->sram_status[0] = 0; last_status.clear(); launcher_model_import_sram(m, p); }
            });
        }
        if (i == 2) tooltip(L("Troca o save atual por outro arquivo. O atual vira uma cópia .bak.", "Replaces the current save with another file. The current one is kept as a .bak copy."));
        if (button("##b", {bx + bw + (inl ? 8 : 10), y, bw, bh}, L("LIMPAR", "CLEAR"), have && (i == 2 || !busy))) {
            if (i == 0) launcher_model_forget_rom(m);
            else if (i == 1) launcher_model_request_bios_path(m, "");
            else launcher_model_clear_sram(m);
        }
        if (i == 0) tooltip(L("Esquece esta ROM. O arquivo não é apagado.", "Forgets this ROM. The file is not deleted."));
        else if (i == 1) tooltip(L("Esquece esta BIOS. O arquivo não é apagado.", "Forgets this BIOS. The file is not deleted."));
        else tooltip(L("Apaga o save deste jogo. Fica uma cópia .bak na pasta de saves.", "Deletes this game's save. A .bak copy stays in the saves folder."));
        ImGui::PopID();
        y += bh + gap;
    }
}

static void draw_pad(LauncherModel* m, R r) {
    panel(r, L("CONTROLE", "CONTROLLER"));
    const float top = r.y + TAB_H + 14, room = r.h - TAB_H - 28, w = r.w - 36;
    const float aw = w * 0.46f, rx = r.x + 18 + aw + 18, rw = w - aw - 18;
    if (g_pad.id && g_pad.w && g_pad.h) {
        const float k = std::min(aw / g_pad.w, room / g_pad.h), iw = g_pad.w * k, ih = g_pad.h * k;
        const float ix = r.x + 18 + (aw - iw) / 2, iy = top + (room - ih) / 2;
        DL()->AddImage(tid(g_pad), P(ix, iy), P(ix + iw, iy + ih));
    }
    float y = top + std::max(0.0f, (room - 138) / 2);
    text(F_REG, rx, y + 8, L("Dispositivo", "Device"), 0xB9B0E0);
    const R d = {rx, y + 20, rw, 36};
    bool hov; const bool open = hit("##dev", d, 7, &hov);
    well(d);
    if (hov) line(d, 7, 0x9D8EDB);
    text(F_BOLD, d.x + 12, d.y + 18, fit(F_BOLD, player_source_label(m, 0), rw - 44).c_str(), 0xFFFFFF);
    DL()->AddTriangleFilled(P(d.x + d.w - 26, d.y + 14), P(d.x + d.w - 12, d.y + 14), P(d.x + d.w - 19, d.y + 23), C(0xFFFFFF));
    if (open) ImGui::OpenPopup("##devlist");
    ImGui::SetNextWindowPos(P(d.x, d.y + d.h + 4));
    ImGui::SetNextWindowSizeConstraints(ImVec2(rw * S, 0), ImVec2(FLT_MAX, FLT_MAX));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 10));
    if (ImGui::BeginPopup("##devlist")) {
        draw_source_selectables(m, 0);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    if (button("##cfg", {rx, y + 68, rw, 38}, L("CONFIGURAR", "CONFIGURE"), true, true)) launcher_model_open_config(m, 0);
    const bool on = m->s.player_src[0] != 0;
    const char* st = ui_text(on ? "connected" : "not assigned");
    const float sw = text_w(F_REG, st) + 17, sx = rx + (rw - sw) / 2;
    DL()->AddCircleFilled(P(sx + 5, y + 126), 5 * S, C(on ? 0x6FE0A0 : 0x8F86BD));
    text(F_REG, sx + 17, y + 126, st, on ? 0xA5F5C0 : 0xB9B0E0);
}

static void draw_hotkeys(LauncherModel* m, R r) {
    panel(r, L("ATALHOS", "HOTKEYS"));
    const auto* prof = (const SystemProfile*)m->profile;
    const uint32_t mask = prof ? prof->hotkeys_mask : LNG_HOTKEYS_ALL;
    int list[LNG_HK_COUNT], n = 0;
    // Na ordem da tela: primeiro os do jogo, depois janela e volume.
    static const int first[] = {LNG_HK_FULLSCREEN, LNG_HK_PAUSE, LNG_HK_TURBO, LNG_HK_DISPLAY_PERF};
    for (int h : first) if (mask & (1u << h)) list[n++] = h;
    for (int h = 0; h < LNG_HK_COUNT; ++h)
        if ((mask & (1u << h)) && std::find(std::begin(first), std::end(first), h) == std::end(first)) list[n++] = h;
    const int cols = r.w > 800 ? 4 : 2, rows = std::max(1, (n + cols - 1) / cols);
    const float pitch = (r.h - TAB_H - 22) / rows, cw = (r.w - 36 + 12) / cols;
    const float bw = 106, bh = std::min(28.0f, pitch - 3);
    for (int i = 0; i < n; ++i) {
        const int h = list[i];
        const float x = r.x + 18 + (i / rows) * cw, y = r.y + TAB_H + 11 + (i % rows) * pitch + (pitch - bh) / 2;
        const bool cap = m->hk_capturing && m->capture_hk == (LngHotkey)h;
        const bool none = !m->hotkeys[h][0] || !strcmp(m->hotkeys[h], "(unbound)");
        const char* key = cap ? ui_text("[ press... ]") : none ? ui_text("(unbound)") : m->hotkeys[h];
        int twin = -1;
        for (int o = 0; !cap && !none && o < LNG_HK_COUNT; ++o)
            if (o != h && (mask & (1u << o)) && !strcmp(m->hotkeys[h], m->hotkeys[o])) { twin = o; break; }
        const R b = {x + cw - 12 - bw, y, bw, bh};
        text(F_REG, x, y + bh / 2, fit(F_REG, ui_text(launcher_hotkey_name((LngHotkey)h)), cw - bw - 18).c_str(), 0xFFFFFF);
        ImGui::PushID(h);
        bool hov; if (hit("##hk", b, 6, &hov)) launcher_model_begin_hk_capture(m, (LngHotkey)h);
        fill(b, 6, cap ? 0x1C6F5C : 0x1C1442); line(b, 6, cap ? 0x7FF0C8 : hov ? 0x9D8EDB : 0x6A5AB0);
        text(F_REG, b.x + b.w / 2, b.y + b.h / 2, fit(F_REG, key, bw - 8).c_str(),
             twin >= 0 ? 0xFFC163 : none && !cap ? 0x9A90C8 : 0xFFFFFF, 1);
        if (twin >= 0) tooltip((std::string(L("A mesma tecla de: ", "Same key as: ")) + ui_text(launcher_hotkey_name((LngHotkey)twin))).c_str());
        else tooltip(L("Clique e aperte a tecla nova. Esc cancela e Backspace tira a tecla.", "Click and press the new key. Esc cancels and Backspace removes the key."));
        ImGui::PopID();
    }
}

static void draw_settings_panel(LauncherModel* m, R r) {
    panel(r, L("AJUSTES", "SETTINGS"));
    const char* const onoff[] = {L("Ligado", "On"), L("Desligado", "Off")};
    // Tela alta o bastante: 4 linhas de 4. Senao, 3 linhas de 5.
    const int cols = r.h > 300 ? 4 : 5, rows = cols == 4 ? 4 : 3;
    const float cw = (r.w - 44 + 18) / cols, w = cw - 18, pitch = (r.h - TAB_H - 22) / rows;
    const float lab = 22, bh = 32, off = std::max(0.0f, (pitch - lab - bh) / 2);
    int cell = 0;
    auto next = [&](const char* name, bool on = true) {
        const float x = r.x + 22 + (cell % cols) * cw, y = r.y + TAB_H + 11 + (cell / cols) * pitch + off;
        ++cell;
        text(F_BOLD, x, y + 8, name, 0xFFFFFF, 0, on ? 1.0f : 0.42f);
        return R{x, y + lab, w, bh};
    };
    int k;
    if (s_discord < 0) s_discord = ini_get("Discord", "enabled", 1);
    if (s_lock60 < 0) { s_lock60 = ini_get("Timing", "lock60", 1); s_enhanced = ini_get("Audio", "enhanced", 1); }

    { const R c = next(L("Idioma", "Language"));
      if (m->num_text_languages > 1 && m->text_language_labels && m->text_language_get && m->text_language_set) {
          k = segments("lang", c, m->text_language_labels, m->num_text_languages, m->text_language_get());
          if (k >= 0) m->text_language_set(k);
      } }
    { const R c = next(L("Formato da tela", "Screen format"));
      if (m->aspect_labels && m->num_aspect_labels > 0) {
          k = segments("fmt", c, m->aspect_labels, m->num_aspect_labels, m->s.aspect_index);
          if (k >= 0) m->s.aspect_index = k;
      } }
    { const char* const names[] = {L("Sem bordas", "Borderless"), L("Exclusivo", "Exclusive"), L("Janela", "Window")}; static const int val[] = {1, 2, 0};
      R c = next(L("Tela cheia", "Fullscreen"));
      if (cols == 5) { c.w += cw; ++cell; }          // tres nomes compridos: duas casas
      k = segments("full", c, names, 3, m->s.fullscreen == 1 ? 0 : m->s.fullscreen == 2 ? 1 : 2);
      if (k >= 0) launcher_model_set_fullscreen(m, val[k]); }
    { static const char* const names[] = {"1x", "2x", "3x", "4x", "5x", "6x"};
      const bool win = m->s.fullscreen == 0;
      k = segments("size", next(L("Tamanho da janela", "Window size"), win), names, 6, m->s.window_scale - 1, win);
      if (k >= 0) launcher_model_set_scale(m, k + 1); }

    k = segments("60", next(L("60 Hz travado", "Locked 60 Hz")), onoff, 2, s_lock60 ? 0 : 1);
    if (k >= 0) ini_toggle("Timing", "lock60", &s_lock60, k == 0);
    k = segments("int", next(L("Escala inteira", "Integer scaling")), onoff, 2, m->s.integer_scale ? 0 : 1);
    if (k >= 0) launcher_model_toggle_integer_scale(m);
    k = segments("lin", next(L("Suavizar imagem", "Smooth image")), onoff, 2, m->s.linear_filter ? 0 : 1);
    if (k >= 0) launcher_model_toggle_filter(m);
    { const int n = std::max(1, launcher_model_screen_kind_count(m));
      k = stepper("kind", next(L("Cores da tela", "Screen colors")), ui_text(launcher_model_screen_kind_name(m, m->s.screen_kind)));
      if (k) launcher_model_set_screen_kind(m, (m->s.screen_kind + k + n) % n); }

    k = segments("aud", next(L("\xC3\x81udio Enhanced", "Enhanced audio")), onoff, 2, s_enhanced ? 0 : 1);
    if (k >= 0) ini_toggle("Audio", "enhanced", &s_enhanced, k == 0);
    { const R c = next("Volume"); char t[16]; snprintf(t, sizeof t, "%d%%", m->s.volume);
      text(F_BOLD, c.x + c.w, c.y - lab + 8, t, 0xA5F5C0, 2);
      int v = m->s.volume, hi = m->volume_max_percent > 100 ? m->volume_max_percent : 100;
      if (slider("##vol", c, &v, 0, hi)) launcher_model_volume_delta(m, v - m->s.volume); }
    k = stepper("rate", next(L("Taxa de som", "Sample rate")), launcher_model_freq_label(m));
    for (int i = 0; i < (k > 0 ? 1 : k < 0 ? 3 : 0); ++i) launcher_model_cycle_freq(m);
    if (k && g_launcher_config_path && g_launcher_config_path[0]) {   // o programa le daqui, mas nao grava
        char hz[16]; snprintf(hz, sizeof hz, "%d", m->s.audio_freq);
        launcher_ini_kv_write(g_launcher_config_path, "Sound", "AudioFreq", hz);
    }
    k = segments("scan", next("Scanlines"), onoff, 2, m->s.scanlines ? 0 : 1);
    if (k >= 0) launcher_model_toggle_scanlines(m);
    { const bool on = m->s.scanlines;
      const R c = next(L("For\xC3\xA7""a das scanlines", "Scanline strength"), on);
      char t[16]; int v = launcher_model_scanline_strength_pct(m); snprintf(t, sizeof t, "%d%%", v);
      text(F_BOLD, c.x + c.w, c.y - lab + 8, t, 0xA5F5C0, 2, on ? 1.0f : 0.42f);
      ImGui::BeginDisabled(!on);
      if (slider("##scan", c, &v, 1, 100) && on) launcher_model_set_scanline_strength_pct(m, v);
      ImGui::EndDisabled(); }
    { const R c = next(L("Mostrar no Discord", "Show on Discord"));
      k = segments("discord", c, onoff, 2, s_discord ? 0 : 1);
      if (k >= 0) ini_toggle("Discord", "enabled", &s_discord, k == 0);
      const char* about = L("Seus amigos veem a fase, o personagem e os pontos.", "Your friends see the level, character and score.");
      if (cols == 4) text(F_REG, c.x + cw, c.y + c.h / 2, about, 0xB9B0E0);
      else tooltip(about); }
}

static void draw_credit(R r) {
    panel(r, nullptr);
    ImVec2 star[10], mid = P(r.x + 33, r.y + r.h / 2);
    for (int i = 0; i < 10; ++i) {
        const float a = -IM_PI / 2 + i * IM_PI / 5, q = (i & 1 ? 7.0f : 16.0f) * S;
        star[i] = ImVec2(mid.x + std::cos(a) * q, mid.y + std::sin(a) * q);
    }
    DL()->AddConcavePolyFilled(star, 10, C(0xFFD257));
    DL()->AddPolyline(star, 10, C(0xA86A10), ImDrawFlags_Closed, 1.5f * S);
    text(F_BOLD, r.x + 58, r.y + 25, kCredit, 0xFFFFFF);
    const float w = text_w(F_REG, kCreditUrl);
    bool hov; const R l = {r.x + 56, r.y + 34, w + 4, 20};
    if (hit("##yutuz", l, 4, &hov)) SDL_OpenURL(kCreditUrl);
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const unsigned c = hov ? 0xFFFFFF : 0x9FD8FF;
    text(F_REG, l.x + 2, l.y + 10, kCreditUrl, c);
    DL()->AddLine(P(l.x + 2, l.y + 18), P(l.x + 2 + w, l.y + 18), C(c), S);
}

static void draw_skip(LauncherModel* m, R r) {
    panel(r, nullptr);
    const char* const names[] = {L("Sim", "Yes"), L("N\xC3\xA3o", "No")};
    text(F_BOLD, r.x + 18, r.y + r.h / 2, L("Abrir direto no jogo", "Skip the launcher"), 0xFFFFFF);
    const int k = segments("skip", {r.x + r.w - 164, r.y + (r.h - 32) / 2, 146, 32}, names, 2, m->s.skip_launcher ? 0 : 1);
    if (k >= 0) launcher_model_request_skip_toggle(m);
}

static bool tab(const char* id, float x, float w, const char* t, bool on) {
    bool hov; const R r = {x + 10, 14, w - 20, 42};
    const bool c = hit(id, r, 4, &hov);
    ImVec2 q[4] = {P(x + 20, 14), P(x + w, 14), P(x + w - 20, 56), P(x, 56)};
    ImVec2 sh[4]; for (int i = 0; i < 4; ++i) sh[i] = ImVec2(q[i].x, q[i].y + 4 * S);
    DL()->AddConvexPolyFilled(sh, 4, C(0x120A30, 0.35f));
    const int v = DL()->VtxBuffer.Size;
    DL()->AddConvexPolyFilled(q, 4, C(0xFFFFFF));
    shade(v, 14, 56, on ? 0x5A3BB0 : hov ? 0x4A3A8C : 0x3A2D78, on ? 0x35206F : hov ? 0x35206F : 0x241A56);
    DL()->AddPolyline(q, 4, C(on ? 0xFFB347 : 0x8A7DCB), ImDrawFlags_Closed, (on ? 2.5f : 1.5f) * S);
    if (on) DL()->AddLine(P(x + 7, 52), P(x + w - 21, 52), C(0xFFB347), 4 * S);
    text(F_HEAD, x + w / 2, 34, t, on || hov ? 0xFFFFFF : 0xB9B0E0, 1);
    return c;
}

static void draw_header(LauncherModel* m) {
    ImDrawList* dl = DL();
    auto plate = [&](float top_x, float bot, float hgt) {   // placa com a quina de baixo arredondada
        dl->PathLineTo(P(-4, -4)); dl->PathLineTo(P(top_x + 2, -4));
        dl->PathLineTo(P(bot + 27, hgt - 16));
        dl->PathBezierQuadraticCurveTo(P(bot + 18, hgt), P(bot, hgt));
        dl->PathLineTo(P(-4, hgt));
    };
    plate(484, 414, 90); dl->PathFillConvex(C(0x120A30, 0.30f));
    int v = dl->VtxBuffer.Size;
    plate(478, 410, 84); dl->PathFillConvex(C(0xFFFFFF)); shade(v, 0, 84, 0xFFC163, 0xEE7F1E);
    v = dl->VtxBuffer.Size;
    plate(456, 389, 82); dl->PathFillConvex(C(0xFFFFFF)); shade(v, 0, 82, 0x5A3BB0, 0x35206F);
    plate(456, 389, 82); dl->PathStroke(C(0xA89CE0), ImDrawFlags_Closed, 2 * S);
    if (s_logo.w && s_logo.h) dl->AddImage(tid(s_logo), P(18, 12), P(76, 70));

    std::string name = m->game_name ? m->game_name : "";
    if (const size_t cut = name.find(" ("); cut != std::string::npos) name.resize(cut);
    for (char& ch : name) ch = (char)std::toupper((unsigned char)ch);
    text(F_BIG, 88, 24, fit(F_BIG, name.c_str(), 320).c_str(), 0xFFFFFF);
    text(F_REG, 89, 47, m->platform ? m->platform : "", 0xB9B0E0);
    const char* ver = recomp_launcher_get_game_version();
    if (ver && ver[0]) {
        const std::string t = std::string(L("VERS\xC3\x83O ", "VERSION ")) + ver;
        const float w = text_w(F_TAG, t.c_str()) + 20;
        fill({88, 58, w, 18}, 9, 0xCFC8F2);
        text(F_TAG, 88 + w / 2, 67, t.c_str(), 0x35206F, 1);
    }
    if (tab("##jogo", 500, 150, L("JOGO", "GAME"), s_tab == 0)) { s_tab = 0; launcher_model_set_view(m, LNG_VIEW_DASHBOARD); }
    if (tab("##multi", 640, 196, "MULTIPLAYER", s_tab == 1)) { s_tab = 1; launcher_model_set_view(m, LNG_VIEW_DASHBOARD); }
}

static void draw_play(LauncherModel* m) {
    ImDrawList* dl = DL();
    const float X = VW - 1366, Y = VH - 745;
    auto corner = [&](float a, float top) {
        dl->PathLineTo(P(X + 1372, Y + 751)); dl->PathLineTo(P(X + a - 4, Y + 751)); dl->PathLineTo(P(X + a + 39, Y + top + 14));
        dl->PathBezierQuadraticCurveTo(P(X + a + 48, Y + top), P(X + a + 64, Y + top)); dl->PathLineTo(P(X + 1372, Y + top));
    };
    int v = dl->VtxBuffer.Size;
    corner(1066, 672); dl->PathFillConvex(C(0xFFFFFF)); shade(v, Y + 672, Y + 745, 0xFFC163, 0xEE7F1E);
    v = dl->VtxBuffer.Size;
    corner(1082, 668); dl->PathFillConvex(C(0xFFFFFF)); shade(v, Y + 668, Y + 745, 0x5A3BB0, 0x35206F);
    corner(1082, 668); dl->PathStroke(C(0xA89CE0), ImDrawFlags_Closed, 2 * S);

    // Voltar/Start do controle e Backspace trazem o foco para o JOGAR.
    if (rui_nav_rehome_to_play()) ImGui::SetKeyboardFocusHere();
    const bool launching = launcher_model_launch_announced(m);
    const bool missing = launcher_model_missing_controller(m) != 0;
    const bool on = launcher_model_can_launch(m) && rom_ok(m) && bios_ok(m) && launcher_model_rom_sources_ready(m) &&
                    launcher_model_system_files_ready(m) && !launching && !missing && !launcher_model_custom_content_busy(m) &&
                    (s_tab != 1 || rede::can_start(m));
    const R r = {X + 1144, Y + 682, 206, 52};
    ImGui::BeginDisabled(!on);
    bool hov; const bool click = hit("##play", r, 26, &hov);
    ImGui::EndDisabled();
    if (hov && on) for (int i = 4; i >= 1; --i) fill({r.x - i * 1.5f, r.y - i * 1.5f, r.w + 3 * i, r.h + 3 * i}, 26 + i * 1.5f, 0xFFD48A, 0.14f);
    fill(r, 26, on ? 0xFFB347 : 0x8A7DCB); line(r, 26, on ? 0x8A4A10 : 0x4A3C8C, 1);
    const R in = {r.x + 4, r.y + 4, r.w - 8, r.h - 8};
    if (on) grad(in, 22, hov ? 0x45D3A0 : 0x35B98A, hov ? 0x1A8A66 : 0x137052); else grad(in, 22, 0x5A4F8A, 0x3A2F68);
    line(in, 22, on ? 0x0D4A37 : 0x2A2050);
    const unsigned ink = on ? 0xFFFFFF : 0xB9B0E0;
    if (launching) text(F_BIG, r.x + r.w / 2, r.y + 26, L("Abrindo...", "Starting..."), ink, 1, 1, 21);
    else {
        dl->AddTriangleFilled(P(r.x + 46, r.y + 16), P(r.x + 63, r.y + 26), P(r.x + 46, r.y + 36), C(ink));
        text(F_BIG, r.x + 73, r.y + 26, ui_text("PLAY"), ink);
    }
    if (!on && !launching) {
        if (s_tab == 1 && launcher_model_can_launch(m)) tooltip(rede::why_not(m));
        else if (!m->rom_present || !launcher_model_rom_verified(m)) tooltip(L("Escolha primeiro a ROM original do jogo na tela inicial.", "Choose the game's original ROM first on the main screen."));
        else if (m->has_bios && !m->setup_bios_ok) tooltip(L("Escolha primeiro a BIOS original do GBA na tela inicial.", "Choose the original GBA BIOS first on the main screen."));
        else if (m->local_build && build_of(m).state != RECOMP_LAUNCHER_BUILD_READY)
            tooltip(build_of(m).state == RECOMP_LAUNCHER_BUILD_RUNNING ? L("O jogo está sendo preparado.", "The game is being prepared.") : L("Aperte PREPARAR antes de jogar.", "Press PREPARE before playing."));
        else if (m->rom_detail[0]) tooltip(m->rom_detail);
        else tooltip(L("Espere a prepara\xC3\xA7\xC3\xA3o terminar.", "Wait for the setup to finish."));
    }
    if (click && on) { if (s_tab == 1) rede::start(m); else { rede::leave(m); press_play(m); } }
    if (s_tab != 1 && !on && !launching && !missing && ImGui::IsItemClicked() && m->setup_wizard_supported) m->setup_wizard_open = true;
    ImGui::SetItemDefaultFocus();
}

static void begin(ImVec2 pos, ImVec2 size) {
    O = pos;
    layout_for(size.x, size.y, &S, &s_tall);
    VW = size.x / S; VH = size.y / S;
}

static void draw(LauncherModel* m, const LauncherTheme& th) {
    auto& cores = ImGui::GetStyle().Colors;   // janelas e listas no mesmo roxo
    cores[ImGuiCol_PopupBg] = ImVec4(0.14f, 0.10f, 0.33f, 1.0f);
    cores[ImGuiCol_TitleBg] = cores[ImGuiCol_TitleBgActive] = ImVec4(0.35f, 0.23f, 0.69f, 1.0f);
    cores[ImGuiCol_ModalWindowDimBg] = ImVec4(0.05f, 0.02f, 0.15f, 0.6f);
    // Os ajustes moram na tela principal; a pagina antiga nao existe mais aqui.
    if (m->view == LNG_VIEW_SETTINGS) launcher_model_set_view(m, LNG_VIEW_DASHBOARD);
    const bool config = m->view == LNG_VIEW_CONTROLLER;
    if (config) s_tab = 0;
    rede::tick(m);
    draw_header(m);
    if (config) {
        const R r = {20, 100, VW - 40, VH - 193};
        panel(r, L("CONFIGURAR CONTROLE", "CONTROLLER SETUP"));
        ImGui::SetCursorScreenPos(P(r.x + 14, r.y + TAB_H + 12));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
        ImGui::BeginChild("##gc_config", ImVec2((r.w - 28) * S, (r.h - TAB_H - 24) * S));
        ImGui::PopStyleColor();
        ImGui::PushStyleColor(ImGuiCol_SliderGrab, col(th.accent));
        ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, col(th.accent2));
        ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, col(th.control_hovered));
        draw_controller(m, th);
        ImGui::PopStyleColor(3);
        ImGui::EndChild();
        if (button("##voltar", {20, VH - 62, 170, 42}, L("VOLTAR", "BACK"), true, true)) launcher_model_set_view(m, LNG_VIEW_DASHBOARD);
    } else if (s_tab == 1) {
        rede::draw(m);
    } else if (!s_tall) {
        const float dx = VW - 1366, dy = VH - 745, hk = dx * 0.5f;
        const float up = m->local_build ? 46 : 0;       // a linha do mod toma o lugar da capa
        draw_cover(m, {20, 100, 280, 280 - up});
        draw_rom(m, {20, 392 - up, 280, 344 + dy + up});
        draw_pad(m, {316, 100, 504 + dx - hk, 212});
        draw_hotkeys(m, {836 + dx - hk, 100, 510 + hk, 212});
        draw_settings_panel(m, {316, 324, 1030 + dx, 332 + dy});
        if (m->local_build) draw_build(m, {316, 668 + dy, 406, 68}); else draw_credit({316, 668 + dy, 406, 68});
        draw_skip(m, {734, 668 + dy, 318, 68});
    } else {
        const float dx = VW - 1040, dy = VH - 780, a = std::min(dy * 0.4f, 60.0f);
        draw_cover(m, {20, 96, 236 + a, 236 + a});
        const float x = 268 + a, w = (VW - 20 - x - 12) / 2;
        draw_rom(m, {x, 96, w, 236 + a});
        draw_pad(m, {x + w + 12, 96, w, 236 + a});
        draw_hotkeys(m, {20, 342 + a, 1000 + dx, 112});
        draw_settings_panel(m, {20, 464 + a, 1000 + dx, 230 + dy - a});
        if (m->local_build) draw_build(m, {20, 703 + dy, 386, 68}); else draw_credit({20, 703 + dy, 386, 68});
        draw_skip(m, {416, 703 + dy, 318, 68});
    }
    draw_play(m);
    draw_wrong_file(m);
}

} // namespace gc
