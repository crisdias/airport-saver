#include "feeds.hpp"
#include "geo.hpp"
#include "json_mini.hpp"
#include "scene.hpp"
#include "tracker.hpp"
#include "viewer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

struct Options {
    std::string scene = "rio";
    uint64_t seed = 0;
    bool has_seed = false;
    int width = 1280;
    int height = 720;
    bool fullscreen = false;
    bool saver = false;
    bool hud = true;
    bool radar = true;
    bool labels = true;
    bool trails = true;
    bool demo = false;
    bool enable_fr24 = true;
    bool enable_adsbfi = true;
    bool enable_opensky = true;
    float live_wait = 0.0f;
    bool mouse_dismiss = false;
    float char_size = 1.0f;
    int frames = -1;
    std::string snapshot;
    bool text = false;
    float time_offset = 0.0f;
    float rio_hour = -1.0f;
    std::string opensky_client_id;
    std::string opensky_client_secret;
};

void print_help() {
    std::printf(
        "airport-saver [--scene rio|tma|gig|sdu|random] [--fullscreen | --screensaver]\n"
        "  --screensaver       Fullscreen on every display. Enter, Escape or SIGTERM exits.\n"
        "  --demo              Use deterministic offline Rio air traffic simulation.\n"
        "  --size WxH          Window size, or canvas dimensions for --text (1280x720).\n"
        "  --no-hud            Hide status line.\n"
        "  --no-radar          Disable radar sweep.\n"
        "  --no-labels         Hide airport and flight labels.\n"
        "  --no-trails         Hide aircraft flight trails.\n"
        "  --no-fr24           Disable FlightRadar24 web feed.\n"
        "  --no-adsbfi         Disable adsb.fi / adsb.lol live feed.\n"
        "  --no-opensky        Disable OpenSky Network live feed.\n"
        "  --live-wait SEC     Wait up to SEC seconds for live data before --snapshot/--text.\n"
        "  --hour H            Override Rio local hour (0.0...24.0; default follows UTC-3 clock).\n"
        "  --char-size F       Scale ASCII cell size (0.2...2.5, default 1.0).\n"
        "  --dismiss-on-mouse  Exit screensaver on mouse movement or click.\n"
        "  --seed N            Deterministic seed for --demo or --scene random.\n"
        "  --frames N          Exit after presenting N frames.\n"
        "  --snapshot FILE     Save one GPU-rendered PNG and exit.\n"
        "  --text              Print one ASCII frame without opening a window.\n"
        "  --time SECONDS      Advance animation time before capture (0...21600).\n"
        "  -h, --help          Show this help.\n"
        "\n"
        "Interactive controls: 1-4 scenes | +/- zoom | arrows/WASD pan | 0 reset | [ ] hour (-/+1h, C live) | R radar | T trails | L labels | H hud | F fullscreen | Q/Esc quit\n");
}

void load_user_config(Options &opt) {
    if (const char *cid = std::getenv("OPENSKY_CLIENT_ID"); cid && *cid) opt.opensky_client_id = cid;
    if (const char *csec = std::getenv("OPENSKY_CLIENT_SECRET"); csec && *csec) opt.opensky_client_secret = csec;

    const char *xdg = std::getenv("XDG_CONFIG_HOME");
    const char *home = std::getenv("HOME");
    std::string base = (xdg && *xdg) ? xdg : ((home && *home) ? std::string(home) + "/.config" : "");
    if (base.empty()) return;
    std::ifstream in(base + "/airport-saver/config.json");
    if (!in) return;
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    json_mini::JsonValue root;
    if (!json_mini::parse_json(content, root) || !root.is_object()) return;

    if (const auto *v = root.get("mouse_dismiss"); v && v->is_bool()) opt.mouse_dismiss = v->as_bool();
    if (const auto *v = root.get("show_hud"); v && v->is_bool()) opt.hud = v->as_bool();
    if (opt.opensky_client_id.empty()) {
        if (const auto *v = root.get("opensky_client_id"); v && v->is_string()) opt.opensky_client_id = v->as_string();
    }
    if (opt.opensky_client_secret.empty()) {
        if (const auto *v = root.get("opensky_client_secret"); v && v->is_string()) opt.opensky_client_secret = v->as_string();
    }
}

bool parse_args(int argc, char **argv, Options &opt) {
    load_user_config(opt);
    auto need_val = [&](int &i, const char *flag) -> const char * {
        if (i + 1 >= argc || argv[i + 1][0] == '\0') {
            std::fprintf(stderr, "airport-saver: missing value for %s\n", flag);
            return nullptr;
        }
        return argv[++i];
    };
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "-h" || a == "--help") {
            print_help();
            std::exit(0);
        } else if (a == "--scene") {
            const char *v = need_val(i, "--scene");
            if (!v) return false;
            opt.scene = v;
            geo::SceneKind sk;
            if (opt.scene != "random" && !geo::parse_scene(opt.scene, sk)) {
                std::fprintf(stderr, "airport-saver: unknown scene '%s'\n", v);
                return false;
            }
        } else if (a == "--size") {
            const char *v = need_val(i, "--size");
            if (!v) return false;
            int w = 0, h = 0;
            if (std::sscanf(v, "%dx%d", &w, &h) != 2 || w < 64 || w > 16384 || h < 64 || h > 16384) {
                std::fprintf(stderr, "airport-saver: invalid --size '%s'\n", v);
                return false;
            }
            opt.width = w;
            opt.height = h;
        } else if (a == "--char-size") {
            const char *v = need_val(i, "--char-size");
            if (!v) return false;
            opt.char_size = std::strtof(v, nullptr);
            if (opt.char_size < 0.2f || opt.char_size > 2.5f) {
                std::fprintf(stderr, "airport-saver: invalid --char-size\n");
                return false;
            }
        } else if (a == "--seed") {
            const char *v = need_val(i, "--seed");
            if (!v) return false;
            opt.seed = std::strtoull(v, nullptr, 10);
            opt.has_seed = true;
        } else if (a == "--frames") {
            const char *v = need_val(i, "--frames");
            if (!v) return false;
            opt.frames = std::atoi(v);
            if (opt.frames < 1) {
                std::fprintf(stderr, "airport-saver: invalid --frames\n");
                return false;
            }
        } else if (a == "--time") {
            const char *v = need_val(i, "--time");
            if (!v) return false;
            opt.time_offset = std::clamp(std::strtof(v, nullptr), 0.0f, 21600.0f);
        } else if (a == "--hour") {
            const char *v = need_val(i, "--hour");
            if (!v) return false;
            float hv = std::strtof(v, nullptr);
            if (!std::isfinite(hv) || hv < 0.0f || hv > 24.0f) {
                std::fprintf(stderr, "airport-saver: invalid --hour (expected 0..24)\n");
                return false;
            }
            opt.rio_hour = std::fmod(hv, 24.0f);
        } else if (a == "--snapshot") {
            const char *v = need_val(i, "--snapshot");
            if (!v) return false;
            opt.snapshot = v;
        } else if (a == "--screensaver") {
            opt.saver = true;
        } else if (a == "--fullscreen") {
            opt.fullscreen = true;
        } else if (a == "--dismiss-on-mouse") {
            opt.mouse_dismiss = true;
        } else if (a == "--demo") {
            opt.demo = true;
        } else if (a == "--no-trails") {
            opt.trails = false;
        } else if (a == "--no-fr24") {
            opt.enable_fr24 = false;
        } else if (a == "--no-adsbfi") {
            opt.enable_adsbfi = false;
        } else if (a == "--no-opensky") {
            opt.enable_opensky = false;
        } else if (a == "--live-wait") {
            const char *v = need_val(i, "--live-wait");
            if (!v) return false;
            opt.live_wait = std::clamp(std::strtof(v, nullptr), 0.0f, 30.0f);
        } else if (a == "--no-hud") {
            opt.hud = false;
        } else if (a == "--no-radar") {
            opt.radar = false;
        } else if (a == "--no-labels") {
            opt.labels = false;
        } else if (a == "--text") {
            opt.text = true;
        } else {
            std::fprintf(stderr, "airport-saver: unknown option '%s' (see --help)\n", a.c_str());
            return false;
        }
    }
    if (!opt.snapshot.empty() && (opt.text || opt.saver)) {
        std::fprintf(stderr, "airport-saver: --snapshot requires a single graphical view\n");
        return false;
    }
    return true;
}

struct Layout {
    int width, height, base, cell, cols, rows;
    Layout(int w, int h, float scale) : width(w), height(h) {
        base = std::max(static_cast<int>(std::lround(std::min(w / 110.0, h / 120.0))), 4);
        double map_cell = std::min(w / 176.0, h / 192.0);
        cell = std::max(static_cast<int>(std::lround(map_cell * scale)), 3);
        cols = std::max((w + cell - 1) / cell, 16);
        rows = std::max((h + 2 * cell - 1) / (2 * cell), 8);
    }
};

geo::SceneKind pick_scene(const std::string &opt_scene, uint64_t seed) {
    geo::SceneKind sk = geo::SceneKind::RIO;
    if (geo::parse_scene(opt_scene, sk)) return sk;
    constexpr geo::SceneKind all[] = {
        geo::SceneKind::RIO,
        geo::SceneKind::TMA,
        geo::SceneKind::GIG,
        geo::SceneKind::SDU,
    };
    return all[seed % 4];
}

struct Display {
    std::string name;
    Viewer *handle = nullptr;
    geo::SceneKind kind = geo::SceneKind::RIO;
    std::unique_ptr<RioScene> scene;
    int last_w = 0;
    int last_h = 0;

    Display(int index, std::string disp_name, const Options &opt, uint64_t seed)
        : name(std::move(disp_name)), kind(pick_scene(opt.scene, seed)) {
        handle = viewer_open(opt.width, opt.height, opt.fullscreen, index);
    }

    ~Display() {
        if (handle) viewer_destroy(handle);
    }

    Display(const Display &) = delete;
    Display &operator=(const Display &) = delete;

    bool draw(const Options &opt, float dt, float fps,
              const std::vector<AircraftView> &ac, const std::vector<GhostTrail> &ghosts,
              const FeedStats &stats, double now_sec) {
        if (!handle || !viewer_select(handle)) return false;
        int w = 0, h = 0;
        viewer_size(&w, &h);
        if (w < 16 || h < 16) return false;
        if (!scene || w != last_w || h != last_h) {
            Layout layout(w, h, opt.char_size);
            if (!viewer_layout(w, h, layout.cols, layout.rows, layout.cell, layout.base)) {
                return false;
            }
            bool had_scene = (scene != nullptr);
            geo::Camera prev_cam = had_scene ? scene->cam : geo::Camera{};
            geo::SceneKind prev_kind = had_scene ? scene->kind : kind;
            bool prev_hud = had_scene ? scene->show_hud : opt.hud;
            bool prev_radar = had_scene ? scene->show_radar : opt.radar;
            bool prev_labels = had_scene ? scene->show_labels : opt.labels;
            bool prev_trails = had_scene ? scene->show_trails : opt.trails;
            float prev_hour = had_scene ? scene->rio_hour : opt.rio_hour;
            float prev_time = had_scene ? scene->time : opt.time_offset;

            scene = std::make_unique<RioScene>(layout.cols, layout.rows, prev_kind);
            if (had_scene) {
                scene->cam = prev_cam;
                scene->clamp_camera();
            }
            scene->show_hud = prev_hud;
            scene->show_radar = prev_radar;
            scene->show_labels = prev_labels;
            scene->show_trails = prev_trails;
            scene->rio_hour = prev_hour;
            scene->time = prev_time;
            kind = prev_kind;
            last_w = w;
            last_h = h;
        }
        scene->fps = fps;
        scene->set_traffic(ac, ghosts, stats, now_sec);
        if (opt.snapshot.empty()) scene->advance(dt);
        scene->render();
        const char *snap = opt.snapshot.empty() ? nullptr : opt.snapshot.c_str();
        return viewer_frame(scene->cells.data(), scene->glow.data(), scene->backdrop.data(),
                            scene->water_colors, scene->hud_line, scene->hud_tint, snap);
    }
};

} // namespace

int main(int argc, char **argv) {
    Options opt;
    if (!parse_args(argc, argv, opt)) return 2;

    uint64_t seed = opt.has_seed ? opt.seed : std::random_device{}();

    AircraftTracker tracker;
    FeedConfig fcfg;
    fcfg.enable_fr24 = !opt.demo && opt.enable_fr24;
    fcfg.enable_adsbfi = !opt.demo && opt.enable_adsbfi;
    fcfg.enable_opensky = !opt.demo && opt.enable_opensky;
    fcfg.opensky_client_id = opt.opensky_client_id;
    fcfg.opensky_client_secret = opt.opensky_client_secret;
    FeedManager feeds(tracker, fcfg);
    DemoTraffic demo(seed);

    auto wait_for_live = [&]() {
        if (opt.demo || opt.live_wait <= 0.0f) return;
        double start_w = monotonic_now_sec();
        double first_ok = -1.0;
        while (monotonic_now_sec() - start_w < opt.live_wait) {
            auto st = tracker.stats();
            bool need_fr = fcfg.enable_fr24;
            bool need_fi = fcfg.enable_adsbfi;
            bool need_os = fcfg.enable_opensky;
            if ((!need_fr || st.fr24_ok) && (!need_fi || st.adsbfi_ok) && (!need_os || st.opensky_ok)) break;
            if ((st.fr24_ok || st.adsbfi_ok || st.opensky_ok) && first_ok < 0.0) first_ok = monotonic_now_sec();
            if (first_ok > 0.0 && monotonic_now_sec() - first_ok >= 2.0) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
        }
    };

    if (opt.text) {
        if (!opt.demo && opt.live_wait > 0.0f) {
            feeds.start();
            wait_for_live();
        }
        Layout layout(opt.width, opt.height, opt.char_size);
        RioScene scene(layout.cols, layout.rows, pick_scene(opt.scene, seed));
        scene.show_hud = opt.hud;
        scene.show_radar = opt.radar;
        scene.show_labels = opt.labels;
        scene.show_trails = opt.trails;
        scene.rio_hour = opt.rio_hour;
        scene.time = opt.time_offset;
        if (opt.demo) {
            auto ac = demo.snapshot(opt.time_offset);
            scene.set_traffic(ac, {}, demo.stats(static_cast<int>(ac.size())), opt.time_offset);
        } else {
            double now = monotonic_now_sec();
            auto ac = tracker.snapshot(now);
            scene.set_traffic(ac, tracker.ghost_trails(now), tracker.stats(), now);
        }
        feeds.stop();
        scene.render();
        std::printf("%s", scene.to_text().c_str());
        return 0;
    }

    if (!viewer_init(opt.saver, opt.mouse_dismiss)) {
        std::fprintf(stderr, "airport-saver: failed to initialize video\n");
        return 1;
    }

    if (!opt.demo) {
        feeds.start();
        if (!opt.snapshot.empty() && opt.live_wait > 0.0f) {
            wait_for_live();
        }
    }

    int exit_code = 0;
    {
        std::vector<std::unique_ptr<Display>> displays;
        uint64_t next_idx = 0;

        auto sync_displays = [&]() -> bool {
            int n = opt.saver ? viewer_displays() : 1;
            if (n < 0) return false;
            std::vector<std::string> names;
            std::unordered_map<std::string, int> counts;
            for (int i = 0; i < n; i++) {
                const char *dn = viewer_display_name(i);
                std::string nm = dn ? dn : "";
                names.push_back(nm);
                counts[nm]++;
            }
            std::unordered_map<std::string, std::unique_ptr<Display>> old_unique;
            for (auto &d : displays) {
                if (!d->name.empty() && counts[d->name] == 1 && !old_unique.count(d->name)) {
                    old_unique[d->name] = std::move(d);
                }
            }
            displays.clear();
            for (int i = 0; i < n; i++) {
                auto it = old_unique.find(names[i]);
                if (it != old_unique.end()) {
                    displays.push_back(std::move(it->second));
                    old_unique.erase(it);
                } else {
                    uint64_t dseed = seed + next_idx * 0x9e3779b97f4a7c15ULL;
                    next_idx++;
                    auto d = std::make_unique<Display>(i, names[i], opt, dseed);
                    if (!d->handle) return false;
                    displays.push_back(std::move(d));
                }
            }
            return !displays.empty();
        };

        if (!sync_displays()) {
            std::fprintf(stderr, "airport-saver: failed to open OpenGL ES 3 window\n");
            viewer_close();
            return 1;
        }

        using clock = std::chrono::steady_clock;
        auto last = clock::now() - std::chrono::milliseconds(33);
        auto sample_start = clock::now();
        float fps = 30.0f;
        int total_frames = 0;
        int sampled_frames = 0;
        bool running = true;

        while (running) {
            ViewerAction act;
            while ((act = viewer_next_event()) != VIEWER_ACT_NONE) {
                if (act == VIEWER_ACT_QUIT) {
                    running = false;
                    break;
                } else if (act == VIEWER_ACT_DISPLAYS_CHANGED && opt.saver) {
                    if (!sync_displays()) {
                        running = false;
                        exit_code = 1;
                        break;
                    }
                } else if (!displays.empty() && displays[0]->scene) {
                    auto &sc = *displays[0]->scene;
                    switch (act) {
                        case VIEWER_ACT_SCENE_RIO: sc.set_scene(geo::SceneKind::RIO); displays[0]->kind = geo::SceneKind::RIO; break;
                        case VIEWER_ACT_SCENE_TMA: sc.set_scene(geo::SceneKind::TMA); displays[0]->kind = geo::SceneKind::TMA; break;
                        case VIEWER_ACT_SCENE_GIG: sc.set_scene(geo::SceneKind::GIG); displays[0]->kind = geo::SceneKind::GIG; break;
                        case VIEWER_ACT_SCENE_SDU: sc.set_scene(geo::SceneKind::SDU); displays[0]->kind = geo::SceneKind::SDU; break;
                        case VIEWER_ACT_ZOOM_IN: sc.zoom(0.82); break;
                        case VIEWER_ACT_ZOOM_OUT: sc.zoom(1.22); break;
                        case VIEWER_ACT_PAN_LEFT: sc.pan(-0.08, 0.0); break;
                        case VIEWER_ACT_PAN_RIGHT: sc.pan(0.08, 0.0); break;
                        case VIEWER_ACT_PAN_UP: sc.pan(0.0, -0.08); break;
                        case VIEWER_ACT_PAN_DOWN: sc.pan(0.0, 0.08); break;
                        case VIEWER_ACT_RESET_CAM: sc.reset_camera(); break;
                        case VIEWER_ACT_TOGGLE_RADAR: sc.show_radar = !sc.show_radar; break;
                        case VIEWER_ACT_TOGGLE_LABELS: sc.show_labels = !sc.show_labels; break;
                        case VIEWER_ACT_TOGGLE_TRAILS: sc.show_trails = !sc.show_trails; break;
                        case VIEWER_ACT_TOGGLE_HUD: sc.show_hud = !sc.show_hud; break;
                        case VIEWER_ACT_TOGGLE_FULLSCREEN: viewer_toggle_fullscreen(displays[0]->handle); break;
                        case VIEWER_ACT_HOUR_PREV: sc.adjust_hour(-1.0f); break;
                        case VIEWER_ACT_HOUR_NEXT: sc.adjust_hour(1.0f); break;
                        case VIEWER_ACT_HOUR_NOW: sc.reset_real_hour(); break;
                        default: break;
                    }
                }
            }
            if (!running) break;

            auto start = clock::now();
            float dt = std::chrono::duration<float>(start - last).count();
            dt = std::clamp(dt, 0.0f, 0.2f);

            std::vector<AircraftView> traffic;
            std::vector<GhostTrail> ghosts;
            FeedStats fstats;
            double traffic_now = 0.0;
            if (opt.demo) {
                double demo_t = !displays.empty() && displays[0]->scene
                                    ? static_cast<double>(displays[0]->scene->time)
                                    : static_cast<double>(opt.time_offset);
                traffic = demo.snapshot(demo_t);
                fstats = demo.stats(static_cast<int>(traffic.size()));
                traffic_now = demo_t;
            } else {
                traffic_now = monotonic_now_sec();
                traffic = tracker.snapshot(traffic_now);
                ghosts = tracker.ghost_trails(traffic_now);
                fstats = tracker.stats();
            }

            bool shown = false;
            for (auto &d : displays) {
                if (d->draw(opt, dt, fps, traffic, ghosts, fstats, traffic_now)) shown = true;
            }
            last = start;

            if (!opt.snapshot.empty()) break;

            if (shown) {
                total_frames++;
                sampled_frames++;
                if (opt.frames > 0 && total_frames >= opt.frames) break;
                double elapsed_sample = std::chrono::duration<double>(clock::now() - sample_start).count();
                if (elapsed_sample >= 0.5) {
                    fps = static_cast<float>(sampled_frames / elapsed_sample);
                    sampled_frames = 0;
                    sample_start = clock::now();
                }
            }

            auto frame_end = start + std::chrono::microseconds(33333);
            if (clock::now() < frame_end) {
                std::this_thread::sleep_until(frame_end);
            }
        }
    }

    feeds.stop();
    viewer_close();
    return exit_code;
}
