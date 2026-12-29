#include "multiplayer_launch.h"
#include "multiplayer_match.h"
#include "multiplayer_pacing.h"
#include "multiplayer_overlap.h"
#include "host_window.h"
#include "gba_bios.h"
#include "audio_presentation.h"
#include "runtime_bus_bridge.h"
#include "bios_hle.h"
#include "sha1.h"
#include "runtime_stats.h"
#include "execution_coverage.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <utility>
#include <chrono>
#include <cstdio>
#include <exception>
#include <fstream>
#include <stdexcept>

namespace gbarecomp {
namespace {
// Testes automaticos (variaveis NETTEST_*): botoes por roteiro, fotos, som e tempos.
struct NetTest {
    std::vector<std::pair<std::uint32_t,std::uint16_t>> script;
    std::string capture; unsigned every=0; bool uncapped=false;
    std::vector<double> frame_ms; double busy=0;
    // Um registro por quadro novo, guardado na memoria e gravado so na saida.
    struct Row { double t, busy, present, idle_max; unsigned replays, delay, rx_age; int lead; };
    std::vector<Row> rows; Row row{};
    NetTest() {
        if (const char* p=std::getenv("NETTEST_INPUTS")) {
            std::ifstream in(p); unsigned tick,keys;
            while (in>>std::setbase(0)>>tick>>keys) script.push_back({tick,std::uint16_t(keys&0x3ff)});
        }
        if (const char* p=std::getenv("NETTEST_CAPTURE")) capture=p;
        if (const char* p=std::getenv("NETTEST_EVERY")) every=std::atoi(p);
        uncapped=std::getenv("NETTEST_UNCAPPED")!=nullptr;
    }
    std::uint16_t at(std::uint32_t tick) const {
        std::uint16_t keys=0;
        for (const auto& [t,k]:script) { if (t>tick) break; keys=k; }
        return keys;
    }
    std::vector<std::int16_t> sound; std::uint32_t sound_rate=0;
    ~NetTest() {
        if (const char* p=std::getenv("NETTEST_SOM"); p && sound_rate) {
            std::ofstream out(p,std::ios::binary);
            const auto put=[&](std::uint32_t v,int n) { while (n--) { out.put(char(v)); v>>=8; } };
            const auto bytes=std::uint32_t(sound.size()*2);
            out<<"RIFF"; put(36+bytes,4); out<<"WAVEfmt "; put(16,4); put(1,2); put(2,2); put(sound_rate,4); put(sound_rate*4,4); put(4,2); put(16,2);
            out<<"data"; put(bytes,4); out.write(reinterpret_cast<const char*>(sound.data()),bytes);
        }
        if (const char* p=std::getenv("NETTEST_CSV")) {
            std::ofstream out(p); out<<"t_ms,trabalho_ms,imagem_ms,espera_max_ms,refeitos,atraso,sem_pacote_ms,folga\n";
            for (const auto& x:rows) out<<std::fixed<<std::setprecision(3)<<x.t<<','<<x.busy<<','<<x.present<<','<<x.idle_max<<','<<x.replays<<','<<x.delay<<','<<x.rx_age<<','<<x.lead<<'\n';
        }
        if (frame_ms.empty()) return;
        double total=0; for (double v:frame_ms) total+=v;
        std::sort(frame_ms.begin(),frame_ms.end()); const auto n=frame_ms.size();
        std::fprintf(stderr,"[NETTEST] quadros=%zu media=%.3f p95=%.3f p99=%.3f max=%.3f acima16_7=%zu\n",n,total/n,
            frame_ms[n*95/100],frame_ms[n*99/100],frame_ms.back(),
            std::size_t(frame_ms.end()-std::upper_bound(frame_ms.begin(),frame_ms.end(),16.74)));
    }
};
// Banco (NETTEST_BANCO): roda quadros a partir de um estado guardado, sem rede,
// e separa simulacao, copia do estado e conferencia. Um processo sozinho.
int banco(GbaMultiplayerSession& s) {
    using C=std::chrono::steady_clock;
    std::ifstream in(std::getenv("NETTEST_BANCO"),std::ios::binary);
    std::vector<std::uint8_t> st((std::istreambuf_iterator<char>(in)),{});
    std::string error;
    if (!s.load_state(st,&error)) throw std::runtime_error("banco: "+error);
    std::vector<std::vector<std::uint16_t>> keys;
    { std::ifstream k(std::getenv("NETTEST_BANCO_BOTOES")); unsigned a,b; while (k>>a>>b) { std::vector<std::uint16_t> r(s.input_count()); for (std::size_t i=0;i<r.size();++i) r[i]=std::uint16_t(i%2 ? b : a); keys.push_back(std::move(r)); } }
    std::ofstream log; if (const char* p=std::getenv("NETTEST_BANCO_SAI")) log.open(p);
    std::vector<double> v[5];
    std::vector<std::uint8_t> anel;
    const auto ms=[](C::time_point a,C::time_point b) { return std::chrono::duration<double,std::milli>(b-a).count(); };
    const auto c0=s.counters();
    for (const auto& k:keys) {
        const auto a=C::now(); s.run_frame(k); s.discard_audio_output();
        const auto b=C::now(); auto x=s.save_state();
        const auto c=C::now(); const auto h=GbaMultiplayerSession::state_digest(x);
        const auto d=C::now(); anel.assign(x.begin(),x.end());
        const auto e=C::now();
        v[0].push_back(ms(a,b)); v[1].push_back(ms(b,c)); v[2].push_back(ms(c,d)); v[3].push_back(ms(d,e)); v[4].push_back(ms(a,e));
        if (log) { std::uint32_t f=2166136261u+(h&0); for (auto q:x) f=(f^q)*16777619u; log<<std::hex<<f<<"\n"; }
    }
    const char* nome[]{"simulacao","copia","conferencia","anel","total"};
    for (int i=0;i<5;++i) {
        double t=0; for (double x:v[i]) t+=x; std::sort(v[i].begin(),v[i].end()); const auto n=v[i].size();
        std::fprintf(stderr,"[BANCO] %-12s media=%.3f p95=%.3f p99=%.3f max=%.3f\n",nome[i],t/n,v[i][n*95/100],v[i][n*99/100],v[i].back());
    }
    const auto& c1=s.counters(); const double n=keys.size();
    std::fprintf(stderr,"[BANCO] por quadro: dispatches=%.0f passes=%.0f",(c1.dispatches-c0.dispatches)/n,(c1.passes-c0.passes)/n);
    for (std::size_t i=0;i<std::size(c1.yields);++i) std::fprintf(stderr," y%zu=%.0f",i,(c1.yields[i]-c0.yields[i])/n);
    std::fprintf(stderr," fim=%08x\n",s.state_hash());
    return 0;
}
void configure_save(gba::GbaSave& save,const SaveConfiguration& config) {
    switch (config.type) {
    case gba::SaveType::SRAM: save.configure_sram(config.size); break;
    case gba::SaveType::EEPROM: save.configure_eeprom(config.size); break;
    case gba::SaveType::Flash512:
    case gba::SaveType::Flash1M: save.configure_flash(config.size); break;
    default: throw std::invalid_argument("netplay cartridge save type is not configured");
    }
}
void load_owner_save(gba::GbaSave& save,const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) return; // new cartridge
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    if (!input) throw std::runtime_error("cannot open player's save: "+path.string());
    const auto size=input.tellg();
    if (size<=0 || size>128*1024) throw std::runtime_error("invalid player save length");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()),bytes.size()))
        throw std::runtime_error("cannot read player's save");
    const bool loaded=save.flash_enabled() ? save.load_flash_bytes(bytes.data(),bytes.size()) :
        save.sram_enabled() ? save.load_sram_bytes(bytes.data(),bytes.size()) :
        save.load_eeprom_bytes(bytes.data(),bytes.size());
    if (!loaded) throw std::runtime_error("player save does not fit the cartridge");
    save.clear_dirty();
}
int run(const GbaNetplayLaunch& launch,const GbaNetplayBoot& boot) {
    // Sem isto o registro em arquivo sai letra por letra.
    if (!std::getenv("NETTEST_LOG_DIRETO")) std::setvbuf(stderr,nullptr,_IOFBF,1<<16);
    validate_gba_netplay_launch(launch);
    const auto checkpoint_path=launch.checkpoint_path.empty() ?
        boot.config_directory/"netplay"/("session-"+std::to_string(launch.session_id)+".paired") : launch.checkpoint_path;
    const auto checkpoint_absolute=std::filesystem::weakly_canonical(checkpoint_path);
    for (const auto& original:{boot.local_save,boot.rom_path,boot.bios_path})
        if (!original.empty() && checkpoint_absolute==std::filesystem::weakly_canonical(original))
            throw std::invalid_argument("paired checkpoint must not replace a cartridge save, ROM or BIOS");
    std::filesystem::create_directories(checkpoint_absolute.parent_path());
    if (!boot.bios || !boot.rom || boot.bios->sha1_hex()!=gba::GbaBios::kExpectedSha1 ||
        gba::sha1(boot.rom->data(),boot.rom->size()).hex()!=boot.expected_rom_sha1)
        throw std::invalid_argument("netplay asset verification failed");
    if (!valid_save_size(boot.save.type,boot.save.size))
        throw std::invalid_argument("invalid netplay save hardware");
    const unsigned players=launch.player_count;
    GbaSessionConfig config;
    GbaLinkGroup link{launch.medium,{}};
    for (unsigned id=0;id<players;++id) {
        config.machines.push_back({id,launch.program_id,boot.expected_rom_sha1});
        link.machines.push_back(id); // machine ID == cable port
        config.input_machines.push_back(launch.seat_machine[id]);
    }
    config.links={std::move(link)};
    GbaMultiplayerSession simulation(std::move(config));
    struct CoverageReport {
        GbaMultiplayerSession& simulation;
        unsigned players;
        ~CoverageReport() {
            gba::Mp2kNativeAudit total;
            for (unsigned id = 0; id < players; ++id) {
                const auto& audit = simulation.machine(id).bus.mp2k_native_audit();
                total.calls += audit.calls;
                total.native += audit.native;
                total.guest_family += audit.guest_family;
                total.guest_bytes += audit.guest_bytes;
                total.guest_window += audit.guest_window;
                total.guest_input += audit.guest_input;
            }
            report_execution_coverage(total, std::uncaught_exceptions() == 0);
        }
    } coverage{simulation, players};
    simulation.set_native_slices(true);
    for (unsigned id=0;id<players;++id) {
        auto& m=simulation.machine(id);
        m.ppu.set_rasterization_enabled(false);
        m.bus.set_bios(boot.bios); m.bus.set_rom(boot.rom->data(),boot.rom->size());
        configure_save(m.bus.save(),boot.save);
        if (launch.setup_instance) launch.setup_instance(m);
    }
    if (launch.resume_path.empty()) {
        auto& own=simulation.input_machine(launch.local_seat);
        load_owner_save(own.bus.save(),boot.local_save);
        // Startup sends this with the save; the other consoles get theirs.
        if (launch.player_option) {
            own.player_option=launch.player_option();
            if (own.apply_player_option) own.apply_player_option(own);
        }
    }
    // Reject unsupported peripheral/enhancement state before opening transport.
    simulation.save_state();
    GbaNetplayMatchOptions options;
    options.network.local_slot=launch.local_seat;
    options.network.session_id=launch.session_id;
    options.network.input_delay=launch.input_delay;
    options.network.slot_count=static_cast<rnet_u8>(players);
    options.network.occupied_mask=(1u<<players)-1;
    options.prediction=launch.prediction; options.rollback=launch.rollback;
    options.force_turn=launch.force_turn;
    options.planned_finish_tick=boot.finish_tick;
    options.identity=std::string(launch.medium==GbaLinkMedium::Wireless ? "gba-wireless/1:" : "gba-cable/1:")+launch.program_id+":"+launch.build_identity+":"+
        boot.expected_rom_sha1+":"+boot.bios->sha1_hex()+":"+
        std::to_string(static_cast<unsigned>(boot.save.type))+":"+std::to_string(boot.save.size)+":"+
        gba_netplay_seat_identity(launch)+(gba::bios_hle_build_default() ? ":bios-hle" : ":bios-lle");
    const auto identity_digest=gba::sha1(reinterpret_cast<const std::uint8_t*>(options.identity.data()),options.identity.size());
    options.build_fingerprint=std::uint32_t(identity_digest.bytes[0])|
        (std::uint32_t(identity_digest.bytes[1])<<8)|(std::uint32_t(identity_digest.bytes[2])<<16)|
        (std::uint32_t(identity_digest.bytes[3])<<24);
    if (!options.build_fingerprint) options.build_fingerprint=1;
    // Wall time is sampled only here; startup exchanges each owner's seed.
    options.rtc_seed_seconds=std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    if (!launch.resume_path.empty()) {
        GbaConfirmedCheckpoint saved;
        std::string error;
        if (!gba_load_checkpoint_archive(launch.resume_path,options.identity,saved,&error) ||
            !simulation.load_state(saved.state,&error)) throw std::runtime_error("cannot resume paired session: "+error);
        options.restored_pair=true;
    }
    std::unique_ptr<GbaNetplayPresentation> presentation;
    const bool adaptive = launch.view == GbaNetplayView::Adaptive;
    const unsigned initial_width = gba_netplay_view_width(launch.view, 0, 0,
                                                          launch.view_policy.max_width);
    presentation = std::make_unique<GbaNetplayPresentation>(launch.view_policy, boot.affine_filter, boot.internal_resolution);
    presentation->request_width(initial_width);
    simulation.input_machine(launch.local_seat).ppu.set_presentation_observer(presentation.get());
    struct DetachPresentation {
        GbaMultiplayerSession& simulation;
        unsigned seat;
        ~DetachPresentation() { simulation.input_machine(seat).ppu.set_presentation_observer(nullptr); }
    } detach{simulation, launch.local_seat};
    HostWindow window;
#if defined(GBARECOMP_NATIVE_DRAW_JOBS)
    const auto graphics_error=[](const char* reason) {
        HostWindow::report_graphics_error(reason);
        return std::runtime_error(std::string("Native GPU graphics are required: ")+reason);
    };
    window.prefer_gpu_hd(true);
#endif
    if (!window.open(boot.scale,initial_width,160,boot.title.c_str(),boot.screen.c_str(),
            boot.linear_filter,boot.sharp_filter,adaptive,true,boot.audio_rate)) {
#if defined(GBARECOMP_NATIVE_DRAW_JOBS)
        throw graphics_error("the netplay GPU window could not start");
#else
        throw std::runtime_error("cannot open netplay window");
#endif
    }
#if defined(GBARECOMP_NATIVE_DRAW_JOBS)
    if (!window.hd_jobs_available())
        throw graphics_error("a compatible GPU renderer is required for netplay");
    // Only this host mirror has a GPU reader. Rollback machines and their
    // snapshots remain independent of window geometry and host pixels.
    presentation->set_native_pixel_reader([&](const auto& frame, auto& rgb) {
        if (!window.is_open() || !window.readback_native(frame,rgb) ||
            rgb.size()!=std::size_t(frame->width())*frame->height()*3)
            throw graphics_error("the GPU could not capture the netplay image");
        return true;
    });
#endif
    window.load_input_config(boot.config_directory.string().c_str(),false);
    window.set_fullscreen(boot.fullscreen); window.set_volume(boot.volume);
    window.set_fps_readout(boot.show_fps);
    // Enhanced sound, for the speakers of this PC only. The simulated consoles
    // keep the original mixer, so two players may choose differently.
    window.set_touch_config_dir(boot.config_directory.string().c_str());
    bool enhanced=boot.audio_enhanced;
    window.saved_audio_enhanced(enhanced);
    if (const char* e=std::getenv("GBARECOMP_AUDIO_SHADOW")) enhanced=!(e[0]=='0' && !e[1]);
    auto& local_audio=simulation.input_machine(launch.local_seat).bus.audio();
    gba::AudioPresentation sound(local_audio,enhanced);
    local_audio.set_presentation(&sound);
    struct SoundScope {
        GbaMultiplayerSession& simulation; unsigned seat; gba::AudioPresentation& sound;
        ~SoundScope() {
            g_runtime_dispatch_observer=nullptr; g_runtime_observed_pc_count=0;
            simulation.input_machine(seat).bus.audio().set_presentation(nullptr);
            sound.log_summary();
        }
    } sound_scope{simulation,launch.local_seat,sound};
    if (sound.enhanced()) {
        g_runtime_observed_pc_count=static_cast<unsigned>(
            local_audio.shadow_hook_pcs(g_runtime_observed_pcs,RUNTIME_MAX_OBSERVED_PCS));
        g_runtime_dispatch_observer=+[](std::uint32_t pc,int thumb) {
            if (auto* bus=active_bus()) bus->audio().presentation_driver_tick(pc,thumb!=0);
        };
    }
    if (std::getenv("NETTEST_BANCO")) {
        if (std::getenv("NETTEST_SEM_TELA")) simulation.input_machine(launch.local_seat).ppu.set_presentation_observer(nullptr);
        return banco(simulation);
    }
    // A peer must have a working presentation before opening either transport;
    // a graphics startup failure must not leave another player connecting.
    options.audio=&sound;
    GbaNetplayMatch match(simulation,std::move(options));
    const auto transport=gba_netplay_transport(launch);
    std::array<const char*,kGbaMaxSessionPlayers> guests{};
    for (unsigned seat=0;seat<players;++seat) guests[seat]=launch.guest_hosts[seat].c_str();
    if (transport!=GbaNetplayTransport::Relay) {
        std::array<RNetLinkKey,RNET_MAX_SLOTS> keys{};
        static_assert(sizeof(keys[0])==64);
        for (unsigned seat=1;seat<players;++seat) std::memcpy(&keys[seat],launch.link_keys[seat].data(),64);
        const std::uint32_t seats=launch.local_seat ? 1u<<launch.local_seat : (1u<<players)-2u;
        const bool refused=!launch.encrypted || rnet_session_secure(match.transport(),keys.data(),seats)!=0;
        rnet_link_key_wipe(keys.data(),static_cast<int>(keys.size()));
        launch.link_keys={};
        if (refused) throw std::runtime_error("cannot encrypt the connection: match refused");
        std::fprintf(stderr,"[MULTIPLAYER] encrypted links: %u\n",launch.local_seat ? 1u : players-1u);
    }
    if ((transport==GbaNetplayTransport::Hub ?
            rnet_session_start_lan_hub_for(match.transport(),launch.bind_endpoint.c_str(),guests.data(),int(players)) :
            rnet_session_start_lan(match.transport(),launch.bind_endpoint.c_str(),launch.peer_endpoint.c_str())))
        throw std::runtime_error("cannot open netplay transport");
    if (const auto& guest=launch.guest_hosts[1]; transport==GbaNetplayTransport::Pair && guest.find(':')!=guest.npos)
        rnet_session_lan_guest_port(match.transport(),static_cast<unsigned short>(std::stoul(guest.substr(guest.find(':')+1))));
    std::uint16_t buttons=0;
    NetTest test;
    match.sample_local=[&](std::uint32_t tick) { return test.script.empty() ? buttons : test.at(tick); };
    GbaNetplayPacer pacer;
    GbaNetplayOutput output;
    std::string previous_title;
    bool closing=false;
    // Always-on stage record for the netplay loop: simulation (including
    // rollback resimulation), presentation and audio push per forwarded tick,
    // printed with the unit counters on every exit.
    struct NetplayStages {
        std::chrono::steady_clock::duration sim{}, present{}, audio{};
        std::uint64_t forwarded=0;
        ~NetplayStages() {
            const double n=forwarded ? double(forwarded) : 1.0;
            const auto ms=[n](auto d) { return std::chrono::duration<double,std::milli>(d).count()/n; };
            std::fprintf(stderr,"[GBA-STAGES] path=netplay frames=%llu sim_ms=%.4f present_ms=%.4f audio_push_ms=%.4f\n",
                static_cast<unsigned long long>(forwarded),ms(sim),ms(present),ms(audio));
            gba_stage_report_units("netplay",forwarded);
        }
    } stages;
    // The next tick may run while this thread draws the last picture. The
    // result waits here for the loop below, which handles it as its own.
    struct Polled {
        GbaNetplayPacer::Time now{};
        GbaNetplayMatch::Step step=GbaNetplayMatch::Step::Idle;
        GbaNetplayPacer::Clock::duration spent{};
    } polled;
    const auto poll_match=[&] {
        Polled p; p.now=GbaNetplayPacer::Clock::now();
        p.step=match.poll(test.uncapped || pacer.ready(p.now));
        p.spent=GbaNetplayPacer::Clock::now()-p.now;
        return p;
    };
    bool have_polled=false;
    static const bool overlap_allowed=std::getenv("GBARECOMP_NETPLAY_SERIAL")==nullptr;
    GbaNetplayPacer overlap_pacer; // its own wake timer; never decides a tick
    GbaNetplayOverlap overlap;     // last: joins before anything it uses ends
    DiscordPresence discord(boot.discord_application_id,boot.presence,boot.config_directory.string());
    while (true) {
        if (launch.pump_lobby) launch.pump_lobby();
        // No tick runs here (see overlap), and the game only reads.
        discord.update({simulation.input_machine(launch.local_seat).bus.iwram_ptr(),unsigned(players),
            launch.seat_machine[launch.local_seat],match.phase()==GbaNetplayMatch::Phase::Starting});
        const auto events=window.pump();
        if (events.terminating) return 0; // keep the previous durable pair
        if (events.quit) {
            if (closing || match.phase()==GbaNetplayMatch::Phase::Starting) return 0;
            closing=true; match.request_checkpoint();
        }
        if (events.save_slot && match.phase()==GbaNetplayMatch::Phase::Running) {
            closing=true; match.request_checkpoint();
        }
        buttons=static_cast<std::uint16_t>(~events.keyinput&0x3ff);
        if (events.toggle_fullscreen) window.set_fullscreen(window.fullscreen() ? 0 : 1);
        if (events.window_bigger) window.adjust_scale(1);
        if (events.window_smaller) window.adjust_scale(-1);
        if (events.volume_up) window.set_volume(window.volume()+5);
        if (events.volume_down) window.set_volume(window.volume()-5);
        if (events.toggle_fps) window.set_fps_readout(!window.fps_readout());
        if (adaptive && presentation) {
            int width=0, height=0;
            if (window.drawable_size(&width,&height))
                presentation->request_width(gba_netplay_view_width(launch.view,width,height,
                    launch.view_policy.max_width));
        }
        // Pause, turbo, rewind and single-machine load never reach this
        // simulation. A save hotkey requests a confirmed paired save-and-leave.
        if (!std::exchange(have_polled,false)) polled=poll_match();
        const auto [now,step,spent]=polled;
        stages.sim+=spent;
        // Tempo de um quadro novo, somado ao que foi refeito antes dele.
        if (match.phase()==GbaNetplayMatch::Phase::Running) {
            if (step!=GbaNetplayMatch::Step::Idle) test.busy+=std::chrono::duration<double,std::milli>(spent).count();
            if (step==GbaNetplayMatch::Step::Replay) ++test.row.replays;
            if (step==GbaNetplayMatch::Step::Idle) test.row.idle_max=std::max(test.row.idle_max,std::chrono::duration<double,std::milli>(spent).count());
            if (step==GbaNetplayMatch::Step::Forward) {
                RNetSessionStats net{}; rnet_session_get_stats(match.transport(),&net);
                test.row.t=std::chrono::duration<double,std::milli>(now.time_since_epoch()).count(); test.row.busy=test.busy;
                test.row.delay=net.delay; test.row.rx_age=unsigned(std::min<rnet_u64>(net.last_peer_rx_age_ms,99999)); test.row.lead=net.remote_lead;
                test.rows.push_back(test.row); test.row={};
            }
            if (step==GbaNetplayMatch::Step::Forward) { if (test.busy>25) std::fprintf(stderr,"[NETTEST] lento f=%llu ms=%.1f ultima=%.1f\n",(unsigned long long)stages.forwarded,test.busy,std::chrono::duration<double,std::milli>(spent).count()); test.frame_ms.push_back(test.busy); test.busy=0; }
        }
        if (step==GbaNetplayMatch::Step::Forward) { pacer.forwarded(now); ++stages.forwarded; }
        if (match.phase()==GbaNetplayMatch::Phase::Failed)
            throw std::runtime_error(match.error());
        if (match.checkpoint_pending() && !boot.finish_tick) closing=true;
        if (match.phase()==GbaNetplayMatch::Phase::CheckpointReady) {
            std::string error;
            if (!match.store_checkpoint(checkpoint_absolute,&error))
                throw std::runtime_error(error);
            if (const char* p=std::getenv("NETTEST_ESTADO")) {
                const auto& st=match.checkpoint().state; std::ofstream(p,std::ios::binary).write(reinterpret_cast<const char*>(st.data()),st.size());
            }
            std::printf("netplay agreed tick=%u bytes=%zu machine=%u\n",match.checkpoint().next_tick,
                match.checkpoint().state.size(),launch.seat_machine[launch.local_seat]);
            std::printf("netplay replay=%llu view=%u\n",static_cast<unsigned long long>(match.replay_ticks()),
                static_cast<unsigned>(launch.view));
            std::printf("netplay saved pair=%s\n",checkpoint_absolute.string().c_str());
            const auto until=GbaNetplayPacer::Clock::now()+std::chrono::seconds(1);
            while (GbaNetplayPacer::Clock::now()<until) {
                if (launch.pump_lobby) launch.pump_lobby();
                window.pump(); match.poll(false); pacer.idle();
            }
            return 0;
        }
        const auto connection=match.connection();
        const auto status=connection.phase==GbaConnectionPhase::Reconnecting ?
            (boot.english ? "Reconnecting " : "Reconectando ")+gba_netplay_seat_names(connection.seats)+" ("+std::to_string((connection.grace_remaining_ms+999)/1000)+"s)" :
            match.phase()==GbaNetplayMatch::Phase::Starting ? std::string(boot.english ? "Connecting..." : "Conectando...") :
            (closing || (match.checkpoint_pending() && !boot.finish_tick)) ?
                std::string(boot.english ? "Ending the match... (close again to quit now)"
                    : "Encerrando a partida... (feche de novo para sair agora)") :
            (boot.english ? "Online match - Player " : "Partida em rede - Jogador ")+std::to_string(launch.seat_machine[launch.local_seat]+1);
        const auto title=boot.title+" - "+status;
        if (title!=previous_title) { window.set_title(title.c_str()); previous_title=title; }
        if (match.take_output(output)) {
            // Canonical consoles keep no raster. After a mid-frame restore,
            // wait for a complete private presentation, while audio advances.
            const auto present_start=std::chrono::steady_clock::now();
            // A picture owns all of its data, so the next tick may start now.
            const auto run_next=[&] {
                if (!overlap_allowed || test.every || adaptive || closing) return false;
                overlap.start([&] {
                    do {
                        polled=poll_match();
                        if (polled.step!=GbaNetplayMatch::Step::Idle || match.phase()!=GbaNetplayMatch::Phase::Running) break;
                        if (!overlap.drawn()) overlap_pacer.idle();
                    } while (!overlap.drawn());
                });
                return true;
            };
            struct Joined {
                GbaNetplayOverlap& overlap; bool active=false;
                ~Joined() { if (active) try { overlap.finish(); } catch (...) {} }
                void finish() { if (std::exchange(active,false)) overlap.finish(); }
            } joined{overlap};
#if defined(GBARECOMP_NATIVE_DRAW_JOBS)
            if (const auto frame=presentation->native_frame()) {
                const unsigned width=presentation->logical_width();
                joined.active=have_polled=run_next();
                if (!window.set_surface_size(width,160))
                    throw graphics_error("the netplay GPU surface could not resize");
                window.set_view_margins((width-240)/2,(width-240)-(width-240)/2,0,0);
                if (!window.present_native(frame))
                    throw graphics_error("the GPU could not present the netplay frame");
            }
#else
            if (const auto* pixels=presentation->pixels()) {
                const unsigned width=presentation->logical_width();
                if (!window.set_surface_size(width,160))
                    throw std::runtime_error("cannot resize netplay presentation surface");
                window.set_view_margins((width-240)/2,(width-240)-(width-240)/2,0,0);
                window.present(pixels,presentation->width(),presentation->height());
            }
#endif
            if (test.every && stages.forwarded%test.every==0) for (unsigned id=0;id<players;++id) {
                auto& m=simulation.machine(id); const auto& c=m.execution.cpu;
                std::fprintf(stderr,"[ESTADO] f=%llu m=%u pc=%08x lr=%08x sp=%08x cpsr=%08x ie=%04x if=%04x halt=%d dispcnt=%04x siocnt=%04x r0-3=%08x %08x %08x %08x irq=%u\n",
                    static_cast<unsigned long long>(stages.forwarded),id,c.R[15],c.R[14],c.R[13],c.cpsr,m.bus.io().ie(),m.bus.io().if_reg(),int(m.bus.io().halted()),
                    m.bus.read16(0x04000000),m.bus.read16(0x04000128),c.R[0],c.R[1],c.R[2],c.R[3],unsigned(m.execution.irq_depth));
            }
            if (test.every && stages.forwarded%test.every==0)
                if (const auto* px=presentation->pixels()) {
                    char name[32]; std::snprintf(name,sizeof name,"%06llu.ppm",static_cast<unsigned long long>(stages.forwarded));
                    std::ofstream out(test.capture+name,std::ios::binary);
                    out<<"P6\n"<<presentation->width()<<" "<<presentation->height()<<"\n255\n";
                    out.write(reinterpret_cast<const char*>(px),std::streamsize(presentation->width())*presentation->height()*3);
                }
            const auto audio_start=std::chrono::steady_clock::now();
            stages.present+=audio_start-present_start;
            if (!test.rows.empty()) test.rows.back().present=std::chrono::duration<double,std::milli>(audio_start-present_start).count();
            std::size_t offset=0;
            for (const auto& block:output.audio_blocks) {
                if (output.stereo) window.push_audio_stereo_block(output.audio.data()+offset,block.count,block.rate);
                else window.push_audio_block(output.audio.data()+offset,block.count,block.rate);
                offset+=block.count*(output.stereo ? 2 : 1);
            }
            stages.audio+=std::chrono::steady_clock::now()-audio_start;
            static const bool keep_sound=std::getenv("NETTEST_SOM")!=nullptr;
            if (keep_sound && output.stereo && !output.audio_blocks.empty() && output.audio_blocks.back().rate==65536) {
                test.sound_rate=65536; test.sound.insert(test.sound.end(),output.audio.begin(),output.audio.end());
            }
            joined.finish();
        }
        if (step==GbaNetplayMatch::Step::Idle && !have_polled) pacer.idle();
    }
}
}
std::shared_ptr<GbaNetplayLaunch> make_gba_netplay_launch(std::string program,std::string build,
    std::string content,void (*setup)(GbaInstance&)) {
    auto launch=std::make_shared<GbaNetplayLaunch>();
    launch->program_id=std::move(program); launch->build_identity=std::move(build);
    launch->content_sha256=std::move(content); launch->setup_instance=setup; launch->run=run;
    return launch;
}
}
