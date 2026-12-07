#pragma once

#include "geo.hpp"
#include "tracker.hpp"

#include <cstdint>
#include <string>
#include <vector>

class RioScene {
public:
    int cols = 0;
    int rows = 0;
    geo::SceneKind kind = geo::SceneKind::RIO;
    geo::Camera cam;
    bool show_hud = true;
    bool show_radar = true;
    bool show_labels = true;
    bool show_trails = true;
    float fps = 0.0f;
    float time = 0.0f;
    float rio_hour = -1.0f; // <0 means follow live Rio de Janeiro UTC-3 clock
    int day_of_year = 341;

    std::vector<uint8_t> cells;
    std::vector<uint8_t> glow;
    std::vector<uint8_t> backdrop;
    float water_colors[6] = {
        0.011f, 0.025f, 0.048f, // top
        0.004f, 0.010f, 0.022f, // deep
    };
    float hud_tint[3] = {0.66f, 0.78f, 0.88f};
    char hud_line[160] = {};

    RioScene(int cols, int rows, geo::SceneKind kind);

    void set_scene(geo::SceneKind next_kind);
    void reset_camera();
    void zoom(double factor);
    void pan(double dcol_frac, double drow_frac);
    void set_hour(float h);
    void adjust_hour(float delta);
    void reset_real_hour();
    float active_hour(int *out_doy = nullptr) const;
    void set_traffic(std::vector<AircraftView> list, std::vector<GhostTrail> ghosts,
                     const FeedStats &stats, double now_sec = 0.0);

    void advance(float dt);
    void render();
    void clamp_camera();
    std::string to_text() const;

private:
    struct StaticCache {
        bool valid = false;
        int cols = 0;
        int rows = 0;
        double center_lat = 0.0;
        double center_lon = 0.0;
        double span_lat = 0.0;
        bool show_labels = true;
        int hour_bucket = -999;
        float day_factor = 0.0f;
        float urban_lights = 1.0f;
        float wave_rgb[3] = {0.28f, 0.72f, 1.00f};

        std::vector<uint8_t> terrain; // CellType per cell
        std::vector<float> urban;     // continuous urban density (0..1)
        std::vector<uint8_t> occupied;
        std::vector<char> glyph;
        std::vector<float> fg_r, fg_g, fg_b;
        std::vector<float> bg_r, bg_g, bg_b;
        std::vector<float> emit_r, emit_g, emit_b;
        std::vector<uint8_t> is_beacon;
    } cache_;

    std::vector<AircraftView> aircraft_;
    std::vector<GhostTrail> ghosts_;
    FeedStats feed_stats_;
    double traffic_now_ = 0.0;
    std::vector<float> blur_a_;
    std::vector<float> blur_b_;

    void rebuild_static();
    void plot_static(int c, int r, char ch, float fr, float fg, float fb,
                     float er = 0.0f, float eg = 0.0f, float eb = 0.0f, bool overwrite = true);
    void stroke_static(geo::GridPt a, geo::GridPt b, char force_ch,
                       float fr, float fg, float fb,
                       float er = 0.0f, float eg = 0.0f, float eb = 0.0f,
                       bool overwrite = true);
    bool place_label(int c, int r, const char *text,
                     float fr, float fg, float fb,
                     float er, float eg, float eb,
                     std::vector<uint8_t> &occupied);
};
