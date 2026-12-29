// Aba MULTIPLAYER da tela GameCube: criar sala, achar salas na rede local,
// entrar e a sala pronta. Incluida por launcher_gamecube_home.inc, dentro de
// gc. Todo o trabalho de rede e do recomp_netplay_host.c; aqui so ha a tela.

namespace rede {

static struct {
    bool  loaded = false;
    char  nome[32] = "", ip[48] = "";
    int   automatica = 1, atraso = 3, lugares = 2;
    bool  internet = false;
    char  senha[32] = "", codigo[48] = "", senha_dele[32] = "", resposta[32] = "";   // nunca vao para o arquivo
    std::string aviso; bool ruim = false;   // linha de recado
    std::string entrar;  int espera = 0;    // sala escolhida; entra depois de desenhar "Entrando..."
    bool  sentado = false;
    int   partindo = 0;                     // quadros mostrando "Iniciando partida..."
    double copiado = -9;
} st;

static const unsigned kSub = 0xB9B0E0, kOk = 0xA5F5C0, kDot = 0x6FE0A0, kAmber = 0xFFC163;

static std::string ini_text(const char* key) {
    if (!g_launcher_config_path || !g_launcher_config_path[0]) return "";
    std::ifstream f(std::filesystem::u8path(g_launcher_config_path));
    std::string l; bool in = false;
    while (std::getline(f, l)) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (!l.empty() && l[0] == '[') { in = l == "[Multiplayer]"; continue; }
        const size_t e = l.find('=');
        if (!in || e == std::string::npos) continue;
        std::string k = l.substr(0, e); while (!k.empty() && k.back() == ' ') k.pop_back();
        size_t v = e + 1; while (v < l.size() && l[v] == ' ') ++v;
        if (k == key) return l.substr(v);
    }
    return "";
}
static void ini_put(const char* key, const char* value) {
    if (g_launcher_config_path && g_launcher_config_path[0])
        launcher_ini_kv_write(g_launcher_config_path, "Multiplayer", key, value);
}
static void recado(const char* t, bool ruim) { st.aviso = t ? t : ""; st.ruim = ruim; }

static void load() {
    if (st.loaded) return;
    st.loaded = true;
    std::snprintf(st.nome, sizeof st.nome, "%s", ini_text("nome").c_str());
    std::snprintf(st.ip, sizeof st.ip, "%s", ini_text("ip").c_str());
    st.automatica = ini_text("automatica") != "0";
    const int a = std::atoi(ini_text("atraso").c_str());
    st.atraso = a >= 2 && a <= 4 ? a : 3;
    const int n = std::atoi(ini_text("lugares").c_str());
    st.lugares = n >= 2 && n <= 4 ? n : 2;
    st.internet = ini_text("internet") == "1";
    if (const char* c = std::getenv("GBARECOMP_NET_CODIGO")) std::snprintf(st.codigo, sizeof st.codigo, "%s", c);
    if (const char* fim = std::getenv("GBARECOMP_NET_FIM")) {   // voltou de uma partida
        s_tab = 1;
        if (!strcmp(fim, "fim")) recado(L("A partida em rede terminou.", "The online match ended."), false);
        else recado(L("A partida parou: a conex\xC3\xA3o com o outro PC caiu.", "The match stopped: the connection to the other PC was lost."), true);
#if defined(_WIN32)
        _putenv_s("GBARECOMP_NET_FIM", "");
#endif
    }
}

static const char* meu_nome() { return st.nome[0] ? st.nome : L("Jogador", "Player"); }
static bool seated(LauncherModel* m) {
    const auto* np = np_cb(m);
    return np && np->in_lobby && np->in_lobby(np->ctx) != 0;
}
static bool member(LauncherModel* m, int i, RecompLauncherCNetplayMember* out) {
    const auto* np = np_cb(m);
    std::memset(out, 0, sizeof *out); out->latency_ms = -1;
    return np && np->member_get(np->ctx, i, out) && out->display_name[0];
}
static void leave(LauncherModel* m) {
    const auto* np = np_cb(m);
    if (np && seated(m)) np->leave(np->ctx);
    st.sentado = false;
}

static int entrando(LauncherModel* m) {      // ms esperando a sala responder; -1 = nao esta entrando
    const auto* np = np_cb(m);
    return np && np->direct_waiting ? np->direct_waiting(np->ctx) : -1;
}
static int lugares(LauncherModel* m) {
    const auto* np = np_cb(m);
    return std::clamp(np->lobby_max_slots ? np->lobby_max_slots(np->ctx) : 2, 2, 4);
}
static bool can_start(LauncherModel* m) {
    const auto* np = np_cb(m);
    if (st.partindo || !seated(m) || !np->is_host(np->ctx) || !np->all_ready(np->ctx)) return false;
    const int n = np->member_count(np->ctx);
    RecompLauncherCNetplayMember p;
    for (int i = 0; i < n; ++i)
        if (!member(m, i, &p) || (!p.is_local && p.latency_ms < 0)) return false;
    return n >= 2;
}
static const char* why_not(LauncherModel* m) {
    const auto* np = np_cb(m);
    if (st.partindo) return "";
    if (!seated(m)) return L("Crie uma sala ou entre em uma para jogar em rede.", "Create a room or join one to play together.");
    if (entrando(m) >= 0) return L("Espere a sala responder.", "Wait for the room to answer.");
    if (!np->is_host(np->ctx)) return L("Quem criou a sala come\xC3\xA7" "a a partida.", "The room creator starts the match.");
    return np->member_count(np->ctx) < 2 ? L("Espere outro jogador entrar na sala.", "Wait for another player to join.") : L("Medindo a conex\xC3\xA3o dos jogadores...", "Measuring the players' connection...");
}
static void start(LauncherModel* m) {
    const auto* np = np_cb(m);
    if (can_start(m)) np->request_start(np->ctx, &m->s);   // tick() abre a partida
}

static const char* motivo(const std::string& e) {
    return e == "lan_full" ? L("Essa sala j\xC3\xA1 est\xC3\xA1 cheia.", "That room is already full.")
         : e == "lan_other_version" ? L("O outro PC est\xC3\xA1 com outra vers\xC3\xA3o do jogo. Use a mesma em todos.", "The other PC has a different version of the game. Use the same one on all PCs.")
         : e == "lan_started" ? L("Essa sala j\xC3\xA1 come\xC3\xA7ou a partida.", "That room has already started its match.")
         : e == "bad_password" ? L("Senha errada.", "Wrong password.")
         : e == "password_blocked" ? L("Muitas senhas erradas. Espere 30 segundos e tente de novo.", "Too many wrong passwords. Wait 30 seconds and try again.")
         : e == "lan_no_crypto" ? L("Conex\xC3\xA3o recusada: a criptografia n\xC3\xA3o p\xC3\xB4" "de ser ativada. Use a mesma vers\xC3\xA3o nos PCs.", "Connection refused: encryption could not be turned on. Use the same version on all PCs.")
         : e == "kicked" ? L("Quem criou a sala tirou voc\xC3\xAA dela.", "The room creator removed you.")
         : e == "host_left" ? L("A sala foi fechada por quem criou.", "The room was closed by its creator.")
         : e == "lan_lost" ? L("A conex\xC3\xA3o com a sala caiu.", "The connection to the room was lost.")
         : e == "peer_not_ready" ? L("Um jogador n\xC3\xA3o ficou pronto a tempo. Tente de novo.", "A player was not ready in time. Try again.")
         : e == "lan_no_answer" ? (st.internet ? L("A sala n\xC3\xA3o respondeu. Confira o c\xC3\xB3" "digo e se os PCs t\xC3\xAAm a mesma vers\xC3\xA3o.", "The room did not answer. Check the code and that all PCs have the same version.")
                                               : L("O outro PC n\xC3\xA3o respondeu. Confira o IP, a sala e se a vers\xC3\xA3o \xC3\xA9 a mesma.", "The other PC did not answer. Check the IP, the room and that the version is the same."))
         : L("N\xC3\xA3o consegui falar com a sala.", "Could not reach the room.");
}
// Mesma versao, mas uma sala com a ROM original e a outra com a ROM e o mod.
static bool com_mod(LauncherModel* m) {
    RecompLauncherCLocalBuildStatus s{}; s.mod_enabled = 1;
    if (m->local_build) m->local_build->status(m->local_build->ctx, &s);
    return s.mod_enabled != 0;
}
static std::string outro_modo(LauncherModel* m) {
    return com_mod(m) ? L("Entrada recusada: a sala usa a ROM original e voc\xC3\xAA est\xC3\xA1 com o mod. Todos precisam usar o mesmo modo.",
                          "Entry refused: that room uses the original ROM and you have the mod on. Everyone must use the same mode.")
                      : L("Entrada recusada: a sala usa a ROM com o mod e voc\xC3\xAA est\xC3\xA1 com a ROM original. Todos precisam usar o mesmo modo.",
                          "Entry refused: that room uses the ROM with the mod and you have the original ROM. Everyone must use the same mode.");
}
static std::string porque(LauncherModel* m, const std::string& e) { return e == "lan_other_variant" ? outro_modo(m) : motivo(e); }
static void prepara(LauncherModel* m, bool internet) {
    const auto* np = np_cb(m);
    np->set_player_name(np->ctx, meu_nome());
    np->clear_last_error(np->ctx);
    if (np->direct_set) np->direct_set(np->ctx, (internet ? 1 : 0) | (st.automatica || internet ? 2 : 0));
}
static void join_now(LauncherModel* m) {
    const auto* np = np_cb(m);
    char bind[64] = "";
    prepara(m, false);
    if (np->join(np->ctx, st.entrar.c_str(), "", bind) == 0) recado("", false);
    else { recado(porque(m, np->last_error(np->ctx)).c_str(), true); np->clear_last_error(np->ctx); }
}

// Uma vez por quadro, em qualquer aba: mantem a sala viva.
static void tick(LauncherModel* m) {
    const auto* np = np_cb(m);
    if (!np) return;
    load();
    if (s_new_language) { s_new_language = false; recado("", false); }
    if (s_tab != 1 && !st.sentado) return;
#if defined(RECOMP_LAUNCHER_HAS_LIST_SCOPE)
    if (np->list_scope_set) np->list_scope_set(np->ctx, RECOMP_LAUNCHER_LIST_SCOPE_LAN);
#endif
    np->pump(np->ctx);
    if (st.espera > 0 && --st.espera == 0) { join_now(m); st.entrar.clear(); }
    if (seated(m)) {
        st.sentado = true;
        if (np->local_launch_gate_set) np->local_launch_gate_set(np->ctx, launcher_model_can_launch(m) ? 1 : 0);
        const std::string e = np->last_error(np->ctx);
        if (!e.empty()) {
            np->clear_last_error(np->ctx);
            st.partindo = 0;
            if (e != "peer_not_ready") leave(m);
            recado(porque(m, e).c_str(), true);
            return;
        }
        // Um instante com "Iniciando partida..." na tela, em todos os PCs.
        if (m->action != LNG_ACTION_LAUNCH && np->launch_pending(np->ctx)) {
            if (++st.partindo > 30) { np_try_launch(m); st.partindo = 0; }
        } else st.partindo = 0;
    } else if (st.sentado) {
        st.sentado = false;
        recado(L("A sala foi fechada por quem criou.", "The room was closed by its creator."), true);
    }
}

// Campo de texto com o desenho do launcher.
static bool input(const char* id, R r, char* buf, size_t size, const char* hint, ImGuiInputTextFlags flags = 0) {
    well(r);
    ImFont* f = s_font[F_REG] ? s_font[F_REG] : ImGui::GetFont();
    ImGui::PushFont(f);
    const ImVec4 none(0, 0, 0, 0);
    for (int c : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_Border, ImGuiCol_NavCursor})
        ImGui::PushStyleColor(c, none);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImVec4(0.60f, 0.56f, 0.78f, 1));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12 * S, std::max(0.0f, (r.h * S - ImGui::GetFontSize()) * 0.5f)));
    ImGui::SetCursorScreenPos(P(r.x, r.y));
    ImGui::SetNextItemWidth(r.w * S);
    ImGui::InputTextWithHint(id, hint, buf, size, flags);
    const bool fim = ImGui::IsItemDeactivatedAfterEdit();
    if (ImGui::IsItemActive()) line(r, 7, 0xFFB347);
    ImGui::PopStyleVar(); ImGui::PopStyleColor(7); ImGui::PopFont();
    focus_ring(r, 7);
    return fim;
}
static void box(R r) { fill(r, 10, 0x251A58); line(r, 10, 0x6A5AB0); }
static void dot(float x, float y, unsigned c) { DL()->AddCircleFilled(P(x, y), 5 * S, C(c), 20); }

// Maiusculas tambem nas letras com acento do portugues.
static std::string upper(const char* t) {
    std::string s = t;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 'a' && c <= 'z') s[i] = char(c - 32);
        else if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char d = (unsigned char)s[++i];
            if (d >= 0xA0 && d <= 0xBE && d != 0xB7) s[i] = char(d - 32);
        }
    }
    return s;
}
// A sala viaja sempre como "Sala de Fulano"; cada PC mostra no seu idioma.
static std::string nome_sala(const std::string& t) {
    return s_en && t.rfind("Sala de ", 0) == 0 ? t.substr(8) + "'s room" : t;
}
static std::string modo(int rollback, int atraso) {
    return rollback ? L("Autom\xC3\xA1tica", "Automatic") : L("Atraso fixo ", "Fixed delay ") + std::to_string(atraso);
}
static bool ip_valido(const std::string& t, std::string* out) {
    unsigned a, b, c, d, p = 7777; char x;
    const int n = std::sscanf(t.c_str(), " %u.%u.%u.%u:%u %c", &a, &b, &c, &d, &p, &x);
    if ((n != 4 && n != 5) || a > 255 || b > 255 || c > 255 || d > 255 || !p || p > 65535) return false;
    if (n == 4) { char y; if (std::sscanf(t.c_str(), " %u.%u.%u.%u %c", &a, &b, &c, &d, &y) != 4) return false; }
    char s[48]; std::snprintf(s, sizeof s, "lan:%u.%u.%u.%u:%u", a, b, c, d, p);
    *out = s;
    return true;
}
static void pede_entrada(const std::string& id) { st.entrar = id; st.espera = 3; recado(L("Entrando na sala...", "Joining the room..."), false); }

static void aviso_direto(float x, float y, float w) {
    dot(x + 5, y, kAmber);
    text(F_REG, x + 18, y, fit(F_REG, L("Conex\xC3\xA3o criptografada. Mesmo assim os jogadores veem o IP", "Encrypted connection. Players can still see each other's"), w - 18).c_str(), kSub);
    text(F_REG, x + 18, y + 18, fit(F_REG, L("uns dos outros: jogue s\xC3\xB3 com pessoas de confian\xC3\xA7" "a.", "IP address: only play with people you trust."), w - 18).c_str(), kSub);
}

static void draw_criar(LauncherModel* m, R r, bool pronto) {
    const auto* np = np_cb(m);
    const float x = r.x + 22, w = r.w - 44;
    const bool net = st.internet;
    box(r);
    text(F_HEAD, x, r.y + 28, L("CRIAR SALA", "CREATE ROOM"), 0xFFFFFF);
    text(F_REG, x, r.y + 55, fit(F_REG, net ? L("Voc\xC3\xAA recebe um c\xC3\xB3" "digo para mandar aos seus amigos.", "You get a code to send to your friends.")
                                            : L("Voc\xC3\xAA ser\xC3\xA1 o jogador 1 e os outros PCs entram na sua sala.", "You will be player 1 and the other PCs join your room."), w).c_str(), kSub);
    text(F_BOLD, x, r.y + 88, L("Seu nome", "Your name"), 0xFFFFFF);
    if (input("##nome", {x, r.y + 100, w, 34}, st.nome, 24, L("Jogador", "Player"))) ini_put("nome", st.nome);
    text(F_BOLD, x, r.y + 157, L("Jogadores", "Players"), 0xFFFFFF);
    static const char* const lug[] = {"2", "3", "4"};
    int c = segments("##lugares", {x, r.y + 169, std::min(270.0f, w), 32}, lug, 3, st.lugares - 2);
    if (c >= 0) { st.lugares = c + 2; ini_put("lugares", lug[c]); }
    if (net) {
        text(F_BOLD, x, r.y + 224, L("Senha da sala (opcional)", "Room password (optional)"), 0xFFFFFF);
        input("##senha", {x, r.y + 236, w, 34}, st.senha, sizeof st.senha, L("Sem senha, o c\xC3\xB3" "digo j\xC3\xA1 leva uma chave secreta", "Without one, the code already carries a secret key"));
        text(F_REG, x, r.y + 291, fit(F_REG, L("O atraso se ajusta sozinho ao ping de quem entrar.", "The delay adjusts itself to the ping of whoever joins."), w).c_str(), kSub);
        aviso_direto(x, r.y + 326, w);
    } else {
        text(F_BOLD, x, r.y + 224, L("Conex\xC3\xA3o", "Connection"), 0xFFFFFF);
        const char* const modos[] = {L("Autom\xC3\xA1tica (recomendada)", "Automatic (recommended)"), L("Atraso fixo", "Fixed delay")};
        c = segments("##conexao", {x, r.y + 236, w, 32}, modos, 2, st.automatica ? 0 : 1);
        if (c >= 0) { st.automatica = c == 0; ini_put("automatica", st.automatica ? "1" : "0"); }
        text(F_REG, x, r.y + 287, st.automatica ? L("Ajusta-se sozinha quando o Wi-Fi oscila.", "Adjusts itself when the Wi-Fi wavers.")
                                                : L("Atraso sempre igual; o jogo espera se o Wi-Fi oscilar.", "Always the same delay; the game waits if the Wi-Fi wavers."), kSub);
        text(F_BOLD, x, r.y + 319, L("Quadros de atraso", "Delay frames"), 0xFFFFFF, 0, st.automatica ? 0.4f : 1.0f);
        static const char* const quadros[] = {"2", "3", "4"};
        c = segments("##atraso", {x, r.y + 331, std::min(270.0f, w), 32}, quadros, 3, (st.automatica ? 3 : st.atraso) - 2, !st.automatica);
        if (c >= 0) { st.atraso = c + 2; ini_put("atraso", quadros[c]); }
    }
    if (button("##criar", {x, r.y + 390, w, 46}, L("CRIAR SALA", "CREATE ROOM"), pronto, true)) {
        char host[64] = "0.0.0.0:7777";
        const std::string sala = std::string("Sala de ") + meu_nome();
        const bool automatica = net || st.automatica;
        prepara(m, net);
        np->rollback_set(np->ctx, automatica);
        np->input_delay_set(np->ctx, automatica ? 3 : st.atraso);
        const bool ok = np->create(np->ctx, sala.c_str(), host, net ? st.senha : "", &m->s, 1, st.lugares) == 0;
        st.resposta[0] = 0;
        recado(ok ? "" : L("N\xC3\xA3o consegui abrir a sala neste PC.", "Could not open the room on this PC."), !ok);
        if (!ok) np->clear_last_error(np->ctx);
    }
}

static void draw_entrar_internet(LauncherModel* m, R r, bool pronto) {
    const auto* np = np_cb(m);
    const float x = r.x + 22, w = r.w - 44;
    box(r);
    text(F_HEAD, x, r.y + 28, L("ENTRAR PELA INTERNET", "JOIN OVER THE INTERNET"), 0xFFFFFF);
    text(F_REG, x, r.y + 55, fit(F_REG, L("Pe\xC3\xA7" "a o c\xC3\xB3" "digo a quem criou a sala e cole aqui.", "Ask the room creator for the code and paste it here."), w).c_str(), kSub);
    text(F_BOLD, x, r.y + 88, L("C\xC3\xB3" "digo da sala ou IP", "Room code or IP"), 0xFFFFFF);
    input("##codigo", {x, r.y + 100, w - 128, 34}, st.codigo, sizeof st.codigo, L("XXXXXX-XXXXXX-XXXXXX ou 200.10.20.30:7777", "XXXXXX-XXXXXX-XXXXXX or 200.10.20.30:7777"));
    if (button("##colar", {r.x + r.w - 138, r.y + 99, 116, 36}, L("COLAR", "PASTE")))
        if (const char* c = ImGui::GetClipboardText()) {
            std::string s = c; while (!s.empty() && (unsigned char)s.back() <= ' ') s.pop_back();
            size_t a = 0; while (a < s.size() && (unsigned char)s[a] <= ' ') ++a;
            std::snprintf(st.codigo, sizeof st.codigo, "%s", s.substr(a, 47).c_str());
        }
    text(F_BOLD, x, r.y + 157, L("Senha", "Password"), 0xFFFFFF);
    input("##senhadele", {x, r.y + 169, w - 128, 34}, st.senha_dele, sizeof st.senha_dele, L("S\xC3\xB3 se quem criou a sala passou uma senha", "Only if the room creator gave you a password"));
    if (button("##entrarnet", {x, r.y + 226, w, 46}, L("ENTRAR NA SALA", "JOIN ROOM"), pronto && st.codigo[0] && st.espera == 0, true)) {
        prepara(m, true);
        const int e = np->direct_join ? np->direct_join(np->ctx, st.codigo, st.senha_dele) : -2;
#if defined(_WIN32)
        if (e == 0) _putenv_s("GBARECOMP_NET_CODIGO", st.codigo);     // o mesmo codigo serve depois da partida
#endif
        recado(e == 0 ? "" : e == -1 ? L("Esse c\xC3\xB3" "digo ou IP n\xC3\xA3o est\xC3\xA1 certo. Confira se copiou inteiro.", "That code or IP is not right. Check that you copied all of it.")
                                     : L("N\xC3\xA3o consegui abrir a rede neste PC.", "Could not open the network on this PC."), e != 0);
        np->clear_last_error(np->ctx);
    }
    const float y = r.y + 312;
    text(F_BOLD, x, y, L("Como funciona", "How it works"), 0xFFFFFF);
    text(F_REG, x, y + 24, fit(F_REG, L("Os PCs se ligam direto e ninguém precisa de conta. Se o roteador bloquear, aparece um", "The PCs connect directly and nobody needs an account. If the router blocks it, you get a"), w).c_str(), kSub);
    text(F_REG, x, y + 42, fit(F_REG, L("c\xC3\xB3" "digo de resposta para voc\xC3\xAA mandar a quem criou a sala.", "reply code to send to the room creator."), w).c_str(), kSub);
    aviso_direto(x, y + 76, w);
}

static void draw_entrar(LauncherModel* m, R r, bool pronto) {
    const auto* np = np_cb(m);
    const float x = r.x + 22, w = r.w - 44;
    const bool ocupado = st.espera > 0;
    box(r);
    text(F_HEAD, x, r.y + 28, L("ENTRAR EM UMA SALA", "JOIN A ROOM"), 0xFFFFFF);
    text(F_REG, x, r.y + 55, L("Salas encontradas na sua rede", "Rooms found on your network"), kSub);
    static double desde = -9;
    if (button("##atualizar", {r.x + r.w - 150, r.y + 22, 128, 36}, L("ATUALIZAR", "REFRESH"))) { desde = ImGui::GetTime(); recado("", false); }
    // O anuncio chega sozinho a cada segundo; o botao so recomeca a lista na tela.
    const bool limpa = ImGui::GetTime() - desde < 0.6;
    const int total = limpa ? 0 : np->list_count(np->ctx), cabem = std::max(3, int((r.h - 230) / 72));
    int feitas = 0;
    for (int i = 0; i < total && feitas < cabem; ++i) {
        RecompLauncherCNetplayLobby l{};
        if (!np->list_get(np->ctx, i, &l)) break;
        const R q = {x, r.y + 82 + feitas * 72.0f, w, 62};
        const bool cheia = l.player_count >= l.max_slots;
        const float bx = q.x + q.w - 134;
        ImGui::PushID(l.lobby_id);
        fill(q, 8, 0x1C1442); line(q, 8, 0x6A5AB0);
        dot(q.x + 23, q.y + 31, cheia || l.other_version ? 0x8F86BD : kDot);
        const std::string nome = nome_sala(strncmp(l.name, "LAN - ", 6) ? l.name : l.name + 6);
        text(F_HEAD, q.x + 42, q.y + 21, fit(F_HEAD, nome.c_str(), bx - q.x - 118).c_str(), 0xFFFFFF);
        const std::string info = l.other_version == 2 ? std::string(com_mod(m) ? L("Usa a ROM original, sem mod", "Uses the original ROM, no mod") : L("Usa a ROM com mod", "Uses the ROM with the mod")) : l.other_version ? std::string(L("Outra vers\xC3\xA3o do jogo", "Different game version")) :
            std::to_string(l.player_count) + L(" de ", " of ") + std::to_string(l.max_slots) + L(" jogadores \xC2\xB7 ", " players \xC2\xB7 ") +
            (l.rollback ? L("Conex\xC3\xA3o autom\xC3\xA1tica", "Automatic connection") : modo(0, l.input_delay));
        text(F_REG, q.x + 42, q.y + 43, fit(F_REG, info.c_str(), bx - q.x - 118).c_str(), kSub);
        if (l.latency_ms >= 0) text(F_REG, bx - 20, q.y + 31, (std::to_string(std::max(1, l.latency_ms)) + " ms").c_str(), kOk, 2);
        const bool pode = pronto && !ocupado && !cheia && !l.other_version;
        if (button("##entrar", {bx, q.y + 12, 118, 38}, cheia ? L("CHEIA", "FULL") : L("ENTRAR", "JOIN"), pode, pode)) pede_entrada(l.lobby_id);
        ImGui::PopID();
        ++feitas;
    }
    const float y = r.y + 82 + feitas * 72.0f + 14;
    const float pulso = 0.55f + 0.45f * std::sin(float(ImGui::GetTime()) * 4.0f);
    DL()->AddCircleFilled(P(x + 5, y), 5 * S, C(kAmber, pulso), 20);
    text(F_REG, x + 20, y, feitas ? L("Procurando mais salas...", "Looking for more rooms...") : L("Procurando salas na sua rede...", "Looking for rooms on your network..."), kSub);
    if (total > feitas && feitas == cabem)
        text(F_REG, r.x + r.w - 22, y, (L("e mais ", "and more: ") + std::to_string(total - feitas)).c_str(), kSub, 2);

    const float b = r.y + r.h - 462;    // a parte de baixo acompanha a altura
    text(F_BOLD, x, b + 371, L("Conectar por IP (se a sala n\xC3\xA3o aparecer)", "Connect by IP (if the room is not listed)"), 0xFFFFFF);
    input("##ip", {x, b + 387, w - 140, 34}, st.ip, sizeof st.ip, "192.168.0.10", ImGuiInputTextFlags_CharsNoBlank);
    std::string id;
    const bool ok = ip_valido(st.ip, &id);
    if (button("##conectar", {r.x + r.w - 150, b + 386, 128, 36}, L("CONECTAR", "CONNECT"), pronto && ok && !ocupado)) {
        ini_put("ip", st.ip); pede_entrada(id);
    }
}

static void copiar(const char* id, R r, const char* o_que) {
    if (button(id, r, ImGui::GetTime() - st.copiado < 1.5 ? L("COPIADO", "COPIED") : L("COPIAR", "COPY"), o_que && *o_que, true)) {
        ImGui::SetClipboardText(o_que); st.copiado = ImGui::GetTime();
    }
}

// Convidado que ainda espera a sala responder.
static void draw_espera(LauncherModel* m, R r, int ms) {
    const auto* np = np_cb(m);
    box(r);
    const float mx = r.x + r.w / 2, y = r.y + 70, pulso = 0.55f + 0.45f * std::sin(float(ImGui::GetTime()) * 4.0f);
    DL()->AddCircleFilled(P(mx, y), 8 * S, C(kAmber, pulso), 24);
    text(F_BIG, mx, y + 42, L("Entrando na sala...", "Joining the room..."), 0xFFFFFF, 1, 1, 21);
    char codigo[64] = "";
    const int sei = st.internet && np->direct_code ? np->direct_code(np->ctx, codigo, sizeof codigo) : -1;
    if (st.internet && ms > 4000) {
        text(F_REG, mx, y + 88, L("A sala ainda n\xC3\xA3o respondeu. O roteador de quem criou pode estar bloqueando.", "The room has not answered yet. The creator's router may be blocking it."), kSub, 1);
        if (sei == 1) {
            text(F_REG, mx, y + 110, L("Mande este c\xC3\xB3" "digo de resposta para essa pessoa colar na tela da sala. Deixe esta tela aberta.", "Send this reply code to that person to paste on the room screen. Keep this screen open."), kSub, 1);
            const float cw = text_w(F_BIG, codigo, 26) + 44, tudo = cw + 146;
            well({mx - tudo / 2, y + 138, cw, 54});
            text(F_BIG, mx - tudo / 2 + cw / 2, y + 165, codigo, kOk, 1, 1, 26);
            copiar("##copiaresp", {mx - tudo / 2 + cw + 16, y + 143, 130, 44}, codigo);
        } else text(F_REG, mx, y + 110, sei == 0 ? L("Descobrindo o endere\xC3\xA7o deste PC na internet...", "Finding this PC's internet address...")
                                                 : L("Tamb\xC3\xA9m n\xC3\xA3o consegui descobrir o endere\xC3\xA7o deste PC na internet. Confira a conex\xC3\xA3o.", "Could not find this PC's internet address either. Check the connection."), kSub, 1);
    } else text(F_REG, mx, y + 88, L("Procurando quem criou a sala...", "Looking for the room creator..."), kSub, 1);
    if (button("##cancelar", {mx - 80, y + 232, 160, 42}, L("CANCELAR", "CANCEL"))) { leave(m); recado("", false); }
}

static void draw_jogador(LauncherModel* m, R r, int n, const RecompLauncherCNetplayMember& p, bool presente, bool so_dois, bool sozinho) {
    const auto* np = np_cb(m);
    box(r);
    const std::string t = L("JOGADOR ", "PLAYER ") + std::to_string(n);
    const float tw = text_w(F_TAG, t.c_str()) + 18;
    fill({r.x + 22, r.y + 20, tw, 21}, 5, 0x5B4A9E);
    text(F_TAG, r.x + 22 + tw / 2, r.y + 30.5f, t.c_str(), 0xD9D2FF, 1);
    if (!presente) {
        text(F_BIG, r.x + 22, r.y + 74, fit(F_BIG, so_dois ? L("Esperando o outro jogador", "Waiting for the other player") : L("Lugar livre", "Open seat"), r.w - 44).c_str(), kSub);
        text(F_REG, r.x + 22, r.y + 107, fit(F_REG, so_dois ? L("No outro PC, abra MULTIPLAYER e entre na sua sala.", "On the other PC, join from the MULTIPLAYER tab.") : L("Esperando um jogador", "Waiting for a player"), r.w - 44).c_str(), kSub);
        if (so_dois) { dot(r.x + 27, r.y + 150, kAmber); text(F_BOLD, r.x + 42, r.y + 150, L("Aguardando jogador...", "Waiting for player..."), kAmber); }
        return;
    }
    const bool dono = np->is_host(np->ctx) != 0;
    // Quem criou a sala mede todos; um convidado mede so quem criou.
    const bool medido = !p.is_local && (dono || p.is_host), responde = !medido || p.latency_ms >= 0;
    text(F_BIG, r.x + 22, r.y + 74, fit(F_BIG, p.display_name, r.w - 44).c_str(), 0xFFFFFF);
    std::string s = p.is_local ? L("Este PC", "This PC") : L("Outro PC", "Other PC");
    if (p.is_host) s += L(" \xC2\xB7 criou a sala", " \xC2\xB7 room creator");
    if (!p.is_local && p.address[0] && dono) s += std::string(" \xC2\xB7 ") + std::string(p.address).substr(0, std::string(p.address).find(':'));
    text(F_REG, r.x + 22, r.y + 107, fit(F_REG, s.c_str(), r.w - 44).c_str(), kSub);
    dot(r.x + 27, r.y + 150, responde ? kDot : kAmber);
    text(F_BOLD, r.x + 42, r.y + 150, st.partindo ? L("Iniciando partida...", "Starting match...") : !responde ? L("Medindo...", "Measuring...") : sozinho ? L("Pronto", "Ready") : L("Conectado", "Connected"), responde ? kOk : kAmber);
    if (medido && p.latency_ms >= 0 && !so_dois)
        text(F_BOLD, r.x + r.w - 22, r.y + 150, (std::to_string(std::max(1, p.latency_ms)) + " ms").c_str(), p.latency_ms <= 120 ? kOk : kAmber, 2);
    if (dono && !p.is_local && !st.partindo) {
        ImGui::PushID(p.slot);
        if (button("##tirar", {r.x + r.w - 94, r.y + 16, 78, 28}, L("TIRAR", "REMOVE"))) np->kick_member(np->ctx, p.slot);
        ImGui::PopID();
    }
}

// Quem criou a sala pela internet: o que mandar aos amigos e onde colar a resposta.
static void draw_codigo(LauncherModel* m, R i) {
    const auto* np = np_cb(m);
    char codigo[64] = "", ip[64] = "", senha[64] = "";
    const int sei = np->direct_code(np->ctx, codigo, sizeof codigo);
    np->direct_address(np->ctx, ip, sizeof ip, senha, sizeof senha);
    const float x = i.x + 22, meio = i.x + i.w * 0.54f, w = i.w * 0.54f - 44;
    box(i);
    text(F_BOLD, x, i.y + 26, L("Mande este c\xC3\xB3" "digo aos seus amigos", "Send this code to your friends"), 0xFFFFFF);
    well({x, i.y + 42, w - 132, 44});
    text(F_BIG, x + (w - 132) / 2, i.y + 64, sei == 1 ? codigo : sei == 0 ? L("descobrindo...", "finding...") : L("sem c\xC3\xB3" "digo", "no code"), sei == 1 ? kOk : kSub, 1, 1, sei == 1 ? 20.0f : 16.0f);
    copiar("##copiar", {x + w - 118, i.y + 43, 118, 42}, sei == 1 ? codigo : "");
    std::string s;
    if (sei == 1) s = std::string(L("Ou o IP ", "Or the IP ")) + ip + L(" com a senha ", " with the password ") + senha;
    else if (sei == 0) s = L("Perguntando \xC3\xA0 internet qual \xC3\xA9 o endere\xC3\xA7o desta sala...", "Asking the internet for this room's address...");
    else s = std::string(L("N\xC3\xA3o consegui descobrir seu IP. Passe seu IP da internet e a senha ", "Could not find your IP. Share your internet IP and the password ")) + senha;
    if (sei == 1 && st.senha[0]) s = std::string(L("Passe tamb\xC3\xA9m a senha que voc\xC3\xAA escolheu. IP direto: ", "Also share the password you chose. Direct IP: ")) + ip;
    text(F_REG, x, i.y + 107, fit(F_REG, s.c_str(), w).c_str(), kSub);
    aviso_direto(x, i.y + 133, w);
    text(F_BOLD, meio, i.y + 26, L("O amigo n\xC3\xA3o conseguiu entrar?", "Your friend could not join?"), 0xFFFFFF);
    const float rw = i.x + i.w - 22 - meio;
    input("##resposta", {meio, i.y + 43, rw - 132, 42}, st.resposta, sizeof st.resposta, L("Cole aqui o c\xC3\xB3" "digo de resposta", "Paste the reply code here"));
    if (button("##liberar", {meio + rw - 118, i.y + 43, 118, 42}, L("LIBERAR", "ALLOW"), st.resposta[0] != 0)) {
        const bool ok = np->direct_reply(np->ctx, st.resposta) == 0;
        recado(ok ? L("Liberado. O amigo deve entrar em alguns segundos.", "Allowed. Your friend should join in a few seconds.") : L("Esse c\xC3\xB3" "digo de resposta n\xC3\xA3o est\xC3\xA1 certo.", "That reply code is not right."), !ok);
        if (ok) st.resposta[0] = 0;
    }
    text(F_REG, meio, i.y + 107, fit(F_REG, L("Na tela dele aparece um c\xC3\xB3" "digo de resposta.", "Their screen shows a reply code."), rw).c_str(), kSub);
    text(F_REG, meio, i.y + 125, fit(F_REG, L("Se nem assim der, abra a porta UDP 7777 no roteador.", "If that fails too, open UDP port 7777 on the router."), rw).c_str(), kSub);
}

static void draw_sala(LauncherModel* m, R area) {
    const auto* np = np_cb(m);
    const int n = lugares(m), dentro = np->member_count(np->ctx);
    RecompLauncherCNetplayMember p[4], dono_p{}; bool tem[4] = {};
    for (int i = 0; i < dentro; ++i) {
        RecompLauncherCNetplayMember q;
        if (member(m, i, &q) && q.slot >= 0 && q.slot < 4) { p[q.slot] = q; tem[q.slot] = true; if (q.is_host) dono_p = q; }
    }
    const bool dono = np->is_host(np->ctx) != 0, cheia = dentro >= n;
    char nada[64]; const bool net = st.internet && np->direct_address && (np->direct_address(np->ctx, nada, sizeof nada, nullptr, 0) >= 0 || dono);
    const float x = area.x, y = area.y, w = area.w;

    text(F_BIG, x, y + 17, fit(F_BIG, upper(nome_sala(std::string("Sala de ") + dono_p.display_name).c_str()).c_str(), w - 170).c_str(), 0xFFFFFF, 0, 1, 21);
    const std::string onde = dono_p.address;
    const std::string dica = st.partindo ? std::string(L("Iniciando partida...", "Starting match..."))
        : dono && dentro < 2 ? (net ? std::string(L("Esperando os amigos entrarem com o c\xC3\xB3" "digo.", "Waiting for your friends to join with the code."))
                                    : std::string(L("Esperando outro PC. Se a sala n\xC3\xA3o aparecer l\xC3\xA1, digite este IP: ", "Waiting for another PC. If the room is not listed there, type this IP: ")) +
                                      (onde.size() > 5 && onde.compare(onde.size() - 5, 5, ":7777") == 0 ? onde.substr(0, onde.size() - 5) : onde))
        : dono ? (cheia ? std::string(L("Todos est\xC3\xA3o na sala. Aperte JOGAR para come\xC3\xA7" "ar.", "Everyone is here. Press PLAY to start."))
                        : std::to_string(dentro) + L(" de ", " of ") + std::to_string(n) + L(" na sala. Espere os outros ou aperte JOGAR para come\xC3\xA7" "ar assim mesmo.", " in the room. Wait for the others or press PLAY to start anyway."))
               : std::string(L("Quem criou a sala come\xC3\xA7" "a a partida no bot\xC3\xA3o JOGAR.", "The room creator starts the match with the PLAY button."));
    text(F_REG, x, y + 45, fit(F_REG, dica.c_str(), w - 170).c_str(), kSub);
    if (button("##sair", {x + w - 140, y + 6, 140, 36}, L("SAIR DA SALA", "LEAVE ROOM"))) { leave(m); recado("", false); return; }

    const float cy = y + 78;
    if (n == 2) {
        const float cw = (w - 186) / 2, mx = x + w / 2;
        draw_jogador(m, {x, cy, cw, 184}, 1, p[0], tem[0], true, dentro < 2);
        draw_jogador(m, {x + w - cw, cy, cw, 184}, 2, p[1], tem[1], true, dentro < 2);
        const int ms = dono ? (tem[1] ? p[1].latency_ms : -1) : dono_p.latency_ms;
        fill({mx - 71, cy + 50, 142, 3}, 2, cheia && ms >= 0 ? 0x35C795 : 0x5B4A9E);
        if (cheia) {
            const char* q = ms < 0 ? L("medindo...", "measuring...") : ms <= 20 ? L("conex\xC3\xA3o boa", "good connection") : ms <= 120 ? L("conex\xC3\xA3o razo\xC3\xA1vel", "fair connection") : L("conex\xC3\xA3o lenta", "slow connection");
            if (ms >= 0) text(F_BIG, mx, cy + 77, (std::to_string(std::max(1, ms)) + " ms").c_str(), ms <= 120 ? kOk : kAmber, 1, 1, 18);
            text(F_REG, mx, cy + 100, q, kSub, 1);
        }
    } else {
        const float vao = 16, cw = (w - vao * (n - 1)) / n;
        for (int i = 0; i < n; ++i) draw_jogador(m, {x + i * (cw + vao), cy, cw, 184}, i + 1, p[i], tem[i], false, dentro < 2);
    }

    const bool duas = w < 1200;            // janela alta: 2 x 2
    if (net && dono) { draw_codigo(m, {x, cy + 200, w, 166}); return; }
    const R i = {x, cy + 210, w, duas ? 158.0f : 92.0f};
    box(i);
    const std::string con = np->rollback_get(np->ctx) ? L("Autom\xC3\xA1tica (recomendada)", "Automatic (recommended)") : modo(0, np->input_delay_get(np->ctx));
    const struct { float x; const char* t; const char* s; } col4[] = {
        {22, L("Mesma vers\xC3\xA3o do jogo", "Same game version"), dentro > 1 ? L("conferida em todos os PCs", "checked on all PCs") : L("conferida quando algu\xC3\xA9m entrar", "checked when someone joins")},
        {i.w * 0.20f, L("Conex\xC3\xA3o", "Connection"), con.c_str()},
        {i.w * 0.38f, L("No jogo", "In the game"), L("Todos escolhem Multijogador; o jogador 1 escolhe Cl\xC3\xA1ssico ou Batalha.", "Everyone picks Multiplayer; player 1 picks Classic or Battle.")},
        {i.w * 0.72f, L("Seu save fica guardado", "Your save is safe"), L("A partida em rede n\xC3\xA3o mexe no save da sua aventura.", "An online match never touches your adventure save.")}};
    for (int k = 0; k < 4; ++k) {
        const float cx = i.x + (duas ? (k % 2 ? i.w * 0.42f : 22) : col4[k].x);
        const float ty = i.y + (duas ? (k / 2) * 72.0f : 0);
        const float fimx = i.x + (duas ? (k % 2 ? i.w - 12 : i.w * 0.42f - 12) : (k < 3 ? col4[k + 1].x - 14 : i.w - 12));
        const float s = k == 0 && dentro > 1 ? 18.0f : 0.0f;
        text(F_BOLD, cx, ty + 29, col4[k].t, 0xFFFFFF);
        if (s > 0) dot(cx + 5, ty + 57, kDot);
        // Reduz um pouco a letra antes de cortar a frase.
        const float cabe = fimx - cx - s, largura = text_w(F_REG, col4[k].s);
        const float css = largura > cabe ? std::max(11.0f, 13.0f * cabe / largura) : 13.0f;
        text(F_REG, cx + s, ty + 57, col4[k].s, kSub, 0, 1, css);
    }
}

static void draw(LauncherModel* m) {
    panel({20, 100, VW - 40, VH - 193}, "MULTIPLAYER");
    if (!np_cb(m)) return;
    const R area = {50, 158, VW - 100, VH - 283};
    const bool pronto = launcher_model_can_launch(m) && !launcher_model_launch_announced(m);
    if (const int ms = entrando(m); ms >= 0) {
        draw_espera(m, area, ms);
    } else if (seated(m)) {
        draw_sala(m, area);
    } else {
        const char* const redes[] = {L("REDE LOCAL", "LOCAL NETWORK"), "INTERNET"};
        const int c = segments("##rede", {VW - 330, 92, 300, 32}, redes, 2, st.internet ? 1 : 0, st.espera == 0);
        if (c >= 0) { st.internet = c == 1; ini_put("internet", c ? "1" : "0"); recado("", false); }
        const float esq = std::min(590.0f, (area.w - 20) * 0.4735f);
        const R dir = {area.x + esq + 20, area.y, area.w - esq - 20, area.h};
        ImGui::BeginDisabled(st.espera > 0);
        draw_criar(m, {area.x, area.y, esq, area.h}, pronto);
        if (st.internet) draw_entrar_internet(m, dir, pronto); else draw_entrar(m, dir, pronto);
        ImGui::EndDisabled();
    }
    // Recado na faixa de baixo, ao lado do JOGAR.
    std::string t = st.aviso; bool ruim = st.ruim;
    if (t.empty() && !seated(m) && !launcher_model_can_launch(m)) { t = L("Escolha primeiro a ROM e a BIOS na aba JOGO.", "Choose the ROM and the BIOS first, on the GAME tab."); ruim = true; }
    if (!t.empty()) {
        t = fit(F_BOLD, t.c_str(), VW - 400);
        const R q = {36, VH - 67, text_w(F_BOLD, t.c_str()) + 54, 42};
        shadow(q, 10); fill(q, 10, 0x251A58); line(q, 10, ruim ? kAmber : 0x6A5AB0);
        dot(56, VH - 46, ruim ? kAmber : kDot);
        text(F_BOLD, 72, VH - 46, t.c_str(), ruim ? kAmber : 0xFFFFFF);
    }
}

} // namespace rede
