#include "scene.hpp"
#include "rio_map_data.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <iterator>

namespace {

struct Rgb {
    float r = 0.0f, g = 0.0f, b = 0.0f;
};

inline Rgb lerp_rgb(Rgb a, Rgb b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

inline float smoothstep(float e0, float e1, float x) {
    float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct DayPalette {
    Rgb water_top;
    Rgb water_deep;
    Rgb hud_tint;
    Rgb ocean_bg;
    Rgb bay_bg;
    Rgb lagoon_bg;
    Rgb land_bg;
    Rgb land_fg;
    Rgb urban_bg;
    Rgb urban_fg;
    Rgb relief_lit_bg;
    Rgb relief_shad_bg;
    Rgb relief_hi_tint;
    Rgb relief_shad_fg;
    Rgb relief_mid_fg;
    Rgb relief_peak_fg;
    Rgb relief_contour_fg;
    Rgb coast_fg;
    Rgb coast_halo;
    Rgb lagoon_fg;
    Rgb bridge_fg;
    Rgb runway_fg;
    Rgb wave_rgb;
    float urban_lights;
    float day_factor;
};

DayPalette make_night_palette() {
    return {
        {0.011f, 0.025f, 0.048f}, // water_top
        {0.004f, 0.010f, 0.022f}, // water_deep
        {0.66f, 0.78f, 0.88f},    // hud_tint
        {0.003f, 0.009f, 0.020f}, // ocean_bg
        {0.015f, 0.048f, 0.084f}, // bay_bg
        {0.012f, 0.055f, 0.078f}, // lagoon_bg
        {0.020f, 0.024f, 0.032f}, // land_bg
        {0.16f, 0.19f, 0.24f},    // land_fg
        {0.056f, 0.032f, 0.016f}, // urban_bg
        {0.36f, 0.25f, 0.15f},    // urban_fg
        {0.025f, 0.042f, 0.044f}, // relief_lit_bg (base)
        {0.008f, 0.012f, 0.018f}, // relief_shad_bg
        {0.035f, 0.020f, 0.045f}, // relief_hi_tint
        {0.13f, 0.21f, 0.25f},    // relief_shad_fg
        {0.22f, 0.38f, 0.38f},    // relief_mid_fg
        {0.34f, 0.56f, 0.52f},    // relief_peak_fg
        {0.26f, 0.52f, 0.48f},    // relief_contour_fg
        {0.52f, 0.86f, 0.98f},    // coast_fg
        {0.30f, 0.64f, 0.88f},    // coast_halo
        {0.35f, 0.72f, 0.86f},    // lagoon_fg
        {0.98f, 0.72f, 0.30f},    // bridge_fg
        {1.00f, 0.92f, 0.66f},    // runway_fg
        {0.28f, 0.72f, 1.00f},    // wave_rgb
        1.0f,                     // urban_lights
        0.0f,                     // day_factor
    };
}

DayPalette make_dawn_palette() {
    return {
        {0.055f, 0.044f, 0.088f}, // water_top
        {0.022f, 0.030f, 0.064f}, // water_deep
        {0.82f, 0.82f, 0.92f},    // hud_tint
        {0.018f, 0.026f, 0.052f}, // ocean_bg
        {0.048f, 0.082f, 0.132f}, // bay_bg
        {0.038f, 0.095f, 0.125f}, // lagoon_bg
        {0.056f, 0.052f, 0.058f}, // land_bg
        {0.28f, 0.28f, 0.30f},    // land_fg
        {0.088f, 0.058f, 0.048f}, // urban_bg
        {0.44f, 0.33f, 0.28f},    // urban_fg
        {0.120f, 0.105f, 0.070f}, // relief_lit_bg
        {0.020f, 0.020f, 0.036f}, // relief_shad_bg
        {0.060f, 0.045f, 0.025f}, // relief_hi_tint
        {0.20f, 0.22f, 0.30f},    // relief_shad_fg
        {0.38f, 0.44f, 0.36f},    // relief_mid_fg
        {0.66f, 0.62f, 0.48f},    // relief_peak_fg
        {0.46f, 0.54f, 0.48f},    // relief_contour_fg
        {0.76f, 0.86f, 0.96f},    // coast_fg
        {0.45f, 0.62f, 0.84f},    // coast_halo
        {0.52f, 0.78f, 0.88f},    // lagoon_fg
        {1.00f, 0.80f, 0.42f},    // bridge_fg
        {1.00f, 0.94f, 0.78f},    // runway_fg
        {0.55f, 0.76f, 0.98f},    // wave_rgb
        0.25f,                    // urban_lights
        0.45f,                    // day_factor
    };
}

DayPalette make_day_palette() {
    return {
        {0.040f, 0.110f, 0.185f}, // water_top
        {0.018f, 0.064f, 0.128f}, // water_deep
        {0.84f, 0.92f, 0.98f},    // hud_tint
        {0.016f, 0.058f, 0.118f}, // ocean_bg
        {0.042f, 0.140f, 0.185f}, // bay_bg
        {0.038f, 0.150f, 0.160f}, // lagoon_bg
        {0.095f, 0.112f, 0.085f}, // land_bg
        {0.28f, 0.34f, 0.26f},    // land_fg
        {0.132f, 0.124f, 0.106f}, // urban_bg
        {0.38f, 0.36f, 0.31f},    // urban_fg
        {0.085f, 0.195f, 0.105f}, // relief_lit_bg (Atlantic Forest green)
        {0.022f, 0.048f, 0.038f}, // relief_shad_bg
        {0.035f, 0.075f, 0.040f}, // relief_hi_tint
        {0.18f, 0.32f, 0.24f},    // relief_shad_fg
        {0.30f, 0.56f, 0.34f},    // relief_mid_fg
        {0.44f, 0.76f, 0.42f},    // relief_peak_fg
        {0.34f, 0.66f, 0.44f},    // relief_contour_fg
        {0.76f, 0.95f, 1.00f},    // coast_fg
        {0.40f, 0.78f, 0.96f},    // coast_halo
        {0.50f, 0.88f, 0.92f},    // lagoon_fg
        {0.98f, 0.82f, 0.44f},    // bridge_fg
        {0.98f, 0.96f, 0.86f},    // runway_fg
        {0.62f, 0.88f, 1.00f},    // wave_rgb
        0.0f,                     // urban_lights
        1.0f,                     // day_factor
    };
}

DayPalette make_sunset_palette() {
    return {
        {0.085f, 0.040f, 0.068f}, // water_top
        {0.030f, 0.020f, 0.048f}, // water_deep
        {0.92f, 0.84f, 0.80f},    // hud_tint
        {0.035f, 0.028f, 0.056f}, // ocean_bg
        {0.088f, 0.058f, 0.084f}, // bay_bg
        {0.075f, 0.065f, 0.082f}, // lagoon_bg
        {0.060f, 0.044f, 0.050f}, // land_bg
        {0.30f, 0.24f, 0.25f},    // land_fg
        {0.105f, 0.058f, 0.038f}, // urban_bg
        {0.52f, 0.33f, 0.22f},    // urban_fg
        {0.145f, 0.088f, 0.042f}, // relief_lit_bg (golden copper)
        {0.024f, 0.016f, 0.034f}, // relief_shad_bg (deep violet shadow)
        {0.065f, 0.035f, 0.015f}, // relief_hi_tint
        {0.22f, 0.17f, 0.28f},    // relief_shad_fg
        {0.50f, 0.38f, 0.30f},    // relief_mid_fg
        {0.78f, 0.56f, 0.36f},    // relief_peak_fg
        {0.58f, 0.44f, 0.38f},    // relief_contour_fg
        {0.90f, 0.80f, 0.76f},    // coast_fg
        {0.62f, 0.48f, 0.52f},    // coast_halo
        {0.68f, 0.72f, 0.78f},    // lagoon_fg
        {1.00f, 0.76f, 0.34f},    // bridge_fg
        {1.00f, 0.94f, 0.76f},    // runway_fg
        {0.78f, 0.64f, 0.74f},    // wave_rgb
        0.45f,                    // urban_lights
        0.40f,                    // day_factor
    };
}

DayPalette lerp_palette(const DayPalette &a, const DayPalette &b, float t) {
    return {
        lerp_rgb(a.water_top, b.water_top, t),
        lerp_rgb(a.water_deep, b.water_deep, t),
        lerp_rgb(a.hud_tint, b.hud_tint, t),
        lerp_rgb(a.ocean_bg, b.ocean_bg, t),
        lerp_rgb(a.bay_bg, b.bay_bg, t),
        lerp_rgb(a.lagoon_bg, b.lagoon_bg, t),
        lerp_rgb(a.land_bg, b.land_bg, t),
        lerp_rgb(a.land_fg, b.land_fg, t),
        lerp_rgb(a.urban_bg, b.urban_bg, t),
        lerp_rgb(a.urban_fg, b.urban_fg, t),
        lerp_rgb(a.relief_lit_bg, b.relief_lit_bg, t),
        lerp_rgb(a.relief_shad_bg, b.relief_shad_bg, t),
        lerp_rgb(a.relief_hi_tint, b.relief_hi_tint, t),
        lerp_rgb(a.relief_shad_fg, b.relief_shad_fg, t),
        lerp_rgb(a.relief_mid_fg, b.relief_mid_fg, t),
        lerp_rgb(a.relief_peak_fg, b.relief_peak_fg, t),
        lerp_rgb(a.relief_contour_fg, b.relief_contour_fg, t),
        lerp_rgb(a.coast_fg, b.coast_fg, t),
        lerp_rgb(a.coast_halo, b.coast_halo, t),
        lerp_rgb(a.lagoon_fg, b.lagoon_fg, t),
        lerp_rgb(a.bridge_fg, b.bridge_fg, t),
        lerp_rgb(a.runway_fg, b.runway_fg, t),
        lerp_rgb(a.wave_rgb, b.wave_rgb, t),
        a.urban_lights + (b.urban_lights - a.urban_lights) * t,
        a.day_factor + (b.day_factor - a.day_factor) * t,
    };
}

struct RioSun {
    float elev_deg = -20.0f;
    float lx = -0.68f, ly = -0.52f, lz = 0.52f;
    DayPalette pal;
};

RioSun compute_rio_sun(float rio_hour, int doy) {
    constexpr double kPiL = 3.14159265358979323846;
    constexpr double kD2R = kPiL / 180.0;
    double lat = -22.90 * kD2R;
    double decl = -23.44 * std::cos(2.0 * kPiL / 365.0 * (doy + 10)) * kD2R;
    // Rio longitude (-43.20) vs UTC-3 meridian (-45.0) => +0.12 h
    double solar_hour = static_cast<double>(rio_hour) + 0.12;
    double hour_ang = (solar_hour - 12.0) * 15.0 * kD2R;

    double sin_el = std::sin(lat) * std::sin(decl) + std::cos(lat) * std::cos(decl) * std::cos(hour_ang);
    double el_deg = std::asin(std::clamp(sin_el, -1.0, 1.0)) / kD2R;

    // Horizontal sun direction in ENU: East = -cos(decl)*sin(H), North = cos(lat)*sin(decl) - sin(lat)*cos(decl)*cos(H)
    double sun_e = -std::cos(decl) * std::sin(hour_ang);
    double sun_n = std::cos(lat) * std::sin(decl) - std::sin(lat) * std::cos(decl) * std::cos(hour_ang);
    // Screen space: +x = East, -y = North, +z = Up
    float sx = static_cast<float>(sun_e);
    float sy = static_cast<float>(-sun_n);
    float sz = std::max(0.30f, static_cast<float>(sin_el));
    float slen = std::sqrt(sx * sx + sy * sy + sz * sz);
    sx /= slen; sy /= slen; sz /= slen;

    // Night moonlight fallback from NW
    constexpr float mx0 = -0.68f, my0 = -0.52f, mz0 = 0.52f;
    float mlen = std::sqrt(mx0 * mx0 + my0 * my0 + mz0 * mz0);
    float mx = mx0 / mlen, my = my0 / mlen, mz = mz0 / mlen;

    float el_f = static_cast<float>(el_deg);
    float sun_mix = smoothstep(-6.0f, 6.0f, el_f);
    float lx = mx + (sx - mx) * sun_mix;
    float ly = my + (sy - my) * sun_mix;
    float lz = mz + (sz - mz) * sun_mix;
    float llen = std::sqrt(lx * lx + ly * ly + lz * lz);
    lx /= llen; ly /= llen; lz /= llen;

    DayPalette night = make_night_palette();
    DayPalette day = make_day_palette();
    DayPalette twi = (rio_hour < 12.0f) ? make_dawn_palette() : make_sunset_palette();

    DayPalette pal = night;
    if (el_f < 2.0f) {
        pal = lerp_palette(night, twi, smoothstep(-8.0f, 2.0f, el_f));
    } else {
        pal = lerp_palette(twi, day, smoothstep(2.0f, 16.0f, el_f));
    }
    return {el_f, lx, ly, lz, pal};
}

float get_rio_clock_hour(int *out_doy) {
    std::time_t now_utc = std::time(nullptr) - 3 * 3600; // BRT (UTC-3, no DST)
    std::tm tm_rio{};
    gmtime_r(&now_utc, &tm_rio);
    if (out_doy) *out_doy = tm_rio.tm_yday + 1;
    return static_cast<float>(tm_rio.tm_hour) +
           static_cast<float>(tm_rio.tm_min) / 60.0f +
           static_cast<float>(tm_rio.tm_sec) / 3600.0f;
}

enum CellType : uint8_t {
    CELL_OCEAN = 0,
    CELL_BAY = 1,
    CELL_LAGOON = 2,
    CELL_LAND = 3,
    CELL_URBAN = 4,
    CELL_MOUNTAIN = 5,
};

constexpr double kPi = 3.14159265358979323846;

inline uint32_t hash2(int x, int y) {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    return h ^ (h >> 16u);
}

inline float hash01(int x, int y) {
    return static_cast<float>(hash2(x, y) & 0xFFFFu) / 65535.0f;
}

inline uint8_t clamp_u8(float v) {
    int x = static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
    return static_cast<uint8_t>(x);
}

inline char stroke_glyph(float dx, float dy) {
    float ax = std::fabs(dx);
    float ay = std::fabs(dy);
    if (ay < 0.42f * ax) return '-';
    if (ax < 0.42f * ay) return '|';
    return (dx * dy < 0.0f) ? '/' : '\\';
}

inline float decode_elev_q(uint8_t q) {
    if (q == 0) return 0.0f;
    float v = static_cast<float>(q) / rio_map::ELEV_QUANT_SCALE;
    return v * v;
}

float sample_elev_m(double lat, double lon) {
    using namespace rio_map;
    auto bilerp = [](const uint8_t *arr, int w, int h, double s, double west, double n, double e,
                     double qlat, double qlon) -> float {
        double fx = std::clamp((qlon - west) / (e - west) * w - 0.5, 0.0, static_cast<double>(w - 1));
        double fy = std::clamp((n - qlat) / (n - s) * h - 0.5, 0.0, static_cast<double>(h - 1));
        int x0 = static_cast<int>(std::floor(fx));
        int y0 = static_cast<int>(std::floor(fy));
        int x1 = std::min(w - 1, x0 + 1);
        int y1 = std::min(h - 1, y0 + 1);
        float tx = static_cast<float>(fx - x0);
        float ty = static_cast<float>(fy - y0);
        float e00 = decode_elev_q(arr[y0 * w + x0]);
        float e10 = decode_elev_q(arr[y0 * w + x1]);
        float e01 = decode_elev_q(arr[y1 * w + x0]);
        float e11 = decode_elev_q(arr[y1 * w + x1]);
        float e0 = e00 + (e10 - e00) * tx;
        float e1 = e01 + (e11 - e01) * tx;
        return e0 + (e1 - e0) * ty;
    };

    if (lat >= RIO_S && lat <= RIO_N && lon >= RIO_W && lon <= RIO_E) {
        return bilerp(RIO_ELEV, RIO_ELEV_W, RIO_ELEV_H, RIO_S, RIO_W, RIO_N, RIO_E, lat, lon);
    }
    double clat = std::clamp(lat, TMA_S, TMA_N);
    double clon = std::clamp(lon, TMA_W, TMA_E);
    return bilerp(TMA_ELEV, TMA_ELEV_W, TMA_ELEV_H, TMA_S, TMA_W, TMA_N, TMA_E, clat, clon);
}

bool in_guanabara_bay(double lat, double lon) {
    if (lon < -43.32 || lon > -42.98 || lat < -22.96 || lat > -22.65) return false;
    double t = (lon - (-43.1555)) / ((-43.1335) - (-43.1555));
    double mouth_lat = -22.9425 + t * (-22.9388 - (-22.9425));
    if (lon < -43.1555) return lat > -22.9425;
    if (lon > -43.1335) return lat > -22.9388;
    return lat > mouth_lat;
}

float urban_score(double lat, double lon) {
    struct Blob {
        double clat, clon, rlat, rlon;
        float w;
    };
    static constexpr Blob urban[] = {
        {-22.905, -43.185, 0.024, 0.032, 1.00f},
        {-22.968, -43.185, 0.016, 0.026, 0.95f},
        {-22.984, -43.212, 0.011, 0.024, 0.95f},
        {-22.915, -43.245, 0.030, 0.042, 0.90f},
        {-22.855, -43.275, 0.038, 0.065, 0.85f},
        {-22.808, -43.210, 0.018, 0.030, 0.85f},
        {-23.001, -43.365, 0.015, 0.055, 0.90f},
        {-23.018, -43.465, 0.012, 0.035, 0.80f},
        {-22.896, -43.108, 0.024, 0.030, 0.95f},
        {-22.830, -43.050, 0.028, 0.040, 0.80f},
    };
    float best = 0.0f;
    for (const auto &b : urban) {
        double dy = (lat - b.clat) / b.rlat;
        double dx = (lon - b.clon) / b.rlon;
        double d2 = dy * dy + dx * dx;
        if (d2 < 9.0) {
            float v = b.w * static_cast<float>(std::exp(-d2));
            if (v > best) best = v;
        }
    }
    return best;
}

void scanline_intersections(double lat, const rio_map::GeoPt *pts,
                            const rio_map::PolySpan *spans, size_t count,
                            bool closed_only, std::vector<double> &xs) {
    for (size_t si = 0; si < count; si++) {
        const auto &sp = spans[si];
        if (closed_only && !sp.closed) continue;
        if (sp.count < 3) continue;
        if (lat < static_cast<double>(sp.min_lat) || lat > static_cast<double>(sp.max_lat)) continue;
        uint32_t off = sp.offset;
        uint32_t cnt = sp.count;
        for (uint32_t k = 0; k < cnt; k++) {
            uint32_t k2 = (k + 1 == cnt) ? 0u : (k + 1);
            double y1 = pts[off + k].lat;
            double x1 = pts[off + k].lon;
            double y2 = pts[off + k2].lat;
            double x2 = pts[off + k2].lon;
            if ((y1 <= lat && lat < y2) || (y2 <= lat && lat < y1)) {
                xs.push_back(x1 + (lat - y1) * (x2 - x1) / (y2 - y1));
            }
        }
    }
}

void scanline_one_poly(double lat, const rio_map::GeoPt *pts, uint32_t off, uint32_t cnt,
                       std::vector<double> &xs) {
    xs.clear();
    if (cnt < 3) return;
    for (uint32_t k = 0; k < cnt; k++) {
        uint32_t k2 = (k + 1 == cnt) ? 0u : (k + 1);
        double y1 = pts[off + k].lat;
        double x1 = pts[off + k].lon;
        double y2 = pts[off + k2].lat;
        double x2 = pts[off + k2].lon;
        if ((y1 <= lat && lat < y2) || (y2 <= lat && lat < y1)) {
            xs.push_back(x1 + (lat - y1) * (x2 - x1) / (y2 - y1));
        }
    }
    std::sort(xs.begin(), xs.end());
}

inline bool bbox_intersects(float min_lat, float max_lat, float min_lon, float max_lon,
                            double vp_s, double vp_n, double vp_w, double vp_e) {
    return static_cast<double>(max_lat) >= vp_s && static_cast<double>(min_lat) <= vp_n &&
           static_cast<double>(max_lon) >= vp_w && static_cast<double>(min_lon) <= vp_e;
}

} // namespace

RioScene::RioScene(int c, int r, geo::SceneKind k)
    : cols(c), rows(r), kind(k), cam(geo::camera_for_scene(k)) {
    size_t n = static_cast<size_t>(cols) * static_cast<size_t>(rows);
    cells.assign(n * 4, 0);
    glow.assign(n * 4, 0);
    backdrop.assign(n * 4, 0);
    blur_a_.assign(n * 3, 0.0f);
    blur_b_.assign(n * 3, 0.0f);
    rebuild_static();
}

void RioScene::clamp_camera() {
    double cos_lat = std::cos(cam.center_lat * kPi / 180.0);
    double aspect = static_cast<double>(cols) / (2.0 * std::max(rows, 1));
    double max_span_lon = (rio_map::TMA_E - rio_map::TMA_W - 0.04) * cos_lat / aspect;
    double max_span = std::min(0.86, max_span_lon);
    cam.span_lat = std::clamp(cam.span_lat, 0.015, std::max(0.10, max_span));

    double half_lat = 0.5 * cam.span_lat;
    double half_lon = 0.5 * cam.span_lat * aspect / cos_lat;
    double min_lat = rio_map::TMA_S + 0.02 + half_lat;
    double max_lat = rio_map::TMA_N - 0.02 - half_lat;
    double min_lon = rio_map::TMA_W + 0.02 + half_lon;
    double max_lon = rio_map::TMA_E - 0.02 - half_lon;
    if (min_lat <= max_lat) cam.center_lat = std::clamp(cam.center_lat, min_lat, max_lat);
    else cam.center_lat = 0.5 * (rio_map::TMA_S + rio_map::TMA_N);
    if (min_lon <= max_lon) cam.center_lon = std::clamp(cam.center_lon, min_lon, max_lon);
    else cam.center_lon = 0.5 * (rio_map::TMA_W + rio_map::TMA_E);
}

void RioScene::set_scene(geo::SceneKind next_kind) {
    kind = next_kind;
    cam = geo::camera_for_scene(next_kind);
    clamp_camera();
}

void RioScene::reset_camera() {
    cam = geo::camera_for_scene(kind);
    clamp_camera();
}

void RioScene::zoom(double factor) {
    cam.span_lat = std::clamp(cam.span_lat * factor, 0.015, 0.86);
    clamp_camera();
}

void RioScene::pan(double dcol_frac, double drow_frac) {
    double cos_lat = std::cos(cam.center_lat * kPi / 180.0);
    double span_lon = cam.span_lat * (static_cast<double>(cols) / (2.0 * rows)) / cos_lat;
    cam.center_lon += dcol_frac * span_lon;
    cam.center_lat -= drow_frac * cam.span_lat;
    clamp_camera();
}

void RioScene::set_hour(float h) {
    float mod = std::fmod(h, 24.0f);
    if (mod < 0.0f) mod += 24.0f;
    rio_hour = mod;
}

void RioScene::adjust_hour(float delta) {
    float cur = active_hour();
    set_hour(cur + delta);
}

void RioScene::reset_real_hour() {
    rio_hour = -1.0f;
}

float RioScene::active_hour(int *out_doy) const {
    if (rio_hour >= 0.0f) {
        if (out_doy) *out_doy = day_of_year;
        return rio_hour;
    }
    return get_rio_clock_hour(out_doy);
}

void RioScene::set_traffic(std::vector<AircraftView> list, std::vector<GhostTrail> ghosts,
                           const FeedStats &stats, double now_sec) {
    aircraft_ = std::move(list);
    ghosts_ = std::move(ghosts);
    feed_stats_ = stats;
    traffic_now_ = now_sec;
}

void RioScene::advance(float dt) {
    time += dt;
}

void RioScene::plot_static(int c, int r, char ch, float fr, float fg, float fb,
                           float er, float eg, float eb, bool overwrite) {
    if (c < 0 || r < 0 || c >= cols || r >= rows) return;
    size_t i = static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c);
    if (!overwrite && cache_.glyph[i] != 0) return;
    cache_.glyph[i] = ch;
    cache_.fg_r[i] = fr;
    cache_.fg_g[i] = fg;
    cache_.fg_b[i] = fb;
    if (er > cache_.emit_r[i]) cache_.emit_r[i] = er;
    if (eg > cache_.emit_g[i]) cache_.emit_g[i] = eg;
    if (eb > cache_.emit_b[i]) cache_.emit_b[i] = eb;
}

void RioScene::stroke_static(geo::GridPt a, geo::GridPt b, char force_ch,
                             float fr, float fg, float fb,
                             float er, float eg, float eb, bool overwrite) {
    float dx = b.col - a.col;
    float dy = b.row - a.row;
    if (!std::isfinite(dx) || !std::isfinite(dy)) return;
    float span = std::max(std::fabs(dx), std::fabs(dy));
    if (span > 4000.0f) return;
    // Quick off-screen reject
    if ((a.col < -10 && b.col < -10) || (a.col > cols + 10 && b.col > cols + 10) ||
        (a.row < -10 && b.row < -10) || (a.row > rows + 10 && b.row > rows + 10)) {
        return;
    }
    int n = std::max(static_cast<int>(std::ceil(span)), 1);
    char g = force_ch ? force_ch : stroke_glyph(dx, dy);
    for (int k = 0; k <= n; k++) {
        float t = static_cast<float>(k) / static_cast<float>(n);
        int c = static_cast<int>(std::floor(a.col + dx * t));
        int r = static_cast<int>(std::floor(a.row + dy * t));
        plot_static(c, r, g, fr, fg, fb, er, eg, eb, overwrite);
    }
}

bool RioScene::place_label(int c, int r, const char *text,
                           float fr, float fg, float fb,
                           float er, float eg, float eb,
                           std::vector<uint8_t> &occupied) {
    int len = static_cast<int>(std::strlen(text));
    if (len == 0) return false;
    int start_c = c - len / 2;
    if (start_c < 1 || start_c + len >= cols - 1 || r < 2 || r >= rows - 1) return false;

    // Check padding of 1 cell around label
    for (int rr = std::max(0, r - 1); rr <= std::min(rows - 1, r + 1); rr++) {
        for (int cc = std::max(0, start_c - 1); cc <= std::min(cols - 1, start_c + len); cc++) {
            if (occupied[static_cast<size_t>(rr) * static_cast<size_t>(cols) + static_cast<size_t>(cc)]) {
                return false;
            }
        }
    }

    // Clear 1-cell side padding so terrain/mountain glyphs don't touch label edges
    auto clear_pad = [&](int cc) {
        if (cc < 0 || cc >= cols) return;
        size_t pidx = static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(cc);
        if (!occupied[pidx]) cache_.glyph[pidx] = 0;
    };
    clear_pad(start_c - 1);
    clear_pad(start_c + len);

    for (int k = 0; k < len; k++) {
        int cc = start_c + k;
        size_t idx = static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(cc);
        occupied[idx] = 1;
        char ch = text[k];
        if (ch == ' ') {
            cache_.glyph[idx] = 0;
            continue;
        }
        cache_.glyph[idx] = ch;
        cache_.fg_r[idx] = fr;
        cache_.fg_g[idx] = fg;
        cache_.fg_b[idx] = fb;
        cache_.emit_r[idx] = std::max(cache_.emit_r[idx], er);
        cache_.emit_g[idx] = std::max(cache_.emit_g[idx], eg);
        cache_.emit_b[idx] = std::max(cache_.emit_b[idx], eb);
    }
    return true;
}

void RioScene::rebuild_static() {
    size_t n = static_cast<size_t>(cols) * static_cast<size_t>(rows);
    int doy = day_of_year;
    float cur_hr = active_hour(&doy);
    int bucket = static_cast<int>(std::lround(cur_hr * 20.0f));
    RioSun sun = compute_rio_sun(cur_hr, doy);
    const DayPalette &pal = sun.pal;

    cache_.valid = true;
    cache_.cols = cols;
    cache_.rows = rows;
    cache_.center_lat = cam.center_lat;
    cache_.center_lon = cam.center_lon;
    cache_.span_lat = cam.span_lat;
    cache_.show_labels = show_labels;
    cache_.hour_bucket = bucket;
    cache_.day_factor = pal.day_factor;
    cache_.urban_lights = pal.urban_lights;
    cache_.wave_rgb[0] = pal.wave_rgb.r;
    cache_.wave_rgb[1] = pal.wave_rgb.g;
    cache_.wave_rgb[2] = pal.wave_rgb.b;

    water_colors[0] = pal.water_top.r;
    water_colors[1] = pal.water_top.g;
    water_colors[2] = pal.water_top.b;
    water_colors[3] = pal.water_deep.r;
    water_colors[4] = pal.water_deep.g;
    water_colors[5] = pal.water_deep.b;
    hud_tint[0] = pal.hud_tint.r;
    hud_tint[1] = pal.hud_tint.g;
    hud_tint[2] = pal.hud_tint.b;

    cache_.terrain.assign(n, CELL_OCEAN);
    cache_.urban.assign(n, 0.0f);
    cache_.glyph.assign(n, 0);
    cache_.fg_r.assign(n, 0.0f);
    cache_.fg_g.assign(n, 0.0f);
    cache_.fg_b.assign(n, 0.0f);
    cache_.bg_r.assign(n, 0.0f);
    cache_.bg_g.assign(n, 0.0f);
    cache_.bg_b.assign(n, 0.0f);
    cache_.emit_r.assign(n, 0.0f);
    cache_.emit_g.assign(n, 0.0f);
    cache_.emit_b.assign(n, 0.0f);
    cache_.is_beacon.assign(n, 0);

    std::vector<uint8_t> occupied(n, 0);

    double cos_lat = std::cos(cam.center_lat * kPi / 180.0);
    double aspect = static_cast<double>(cols) / (2.0 * std::max(rows, 1));
    double span_lon = cam.span_lat * aspect / cos_lat;
    double vp_s = cam.center_lat - 0.56 * cam.span_lat;
    double vp_n = cam.center_lat + 0.56 * cam.span_lat;
    double vp_w = cam.center_lon - 0.56 * span_lon;
    double vp_e = cam.center_lon + 0.56 * span_lon;

    // 1. Exact per-row vector scanline rasterization + SRTM elevation sampling
    std::vector<float> elev(n, 0.0f);
    std::vector<double> land_xs;
    std::vector<double> lag_xs;
    land_xs.reserve(64);
    lag_xs.reserve(16);

    for (int r = 0; r < rows; r++) {
        double row_lat = geo::grid_to_latlon(0.5, r + 0.5, cam, cols, rows).lat;
        land_xs.clear();
        lag_xs.clear();
        scanline_intersections(row_lat, rio_map::LAND_FILL_PTS, rio_map::LAND_FILL_SPANS,
                               rio_map::LAND_FILL_COUNT, true, land_xs);
        scanline_intersections(row_lat, rio_map::COAST_PTS, rio_map::COAST_SPANS,
                               std::size(rio_map::COAST_SPANS), true, land_xs);
        std::sort(land_xs.begin(), land_xs.end());

        scanline_intersections(row_lat, rio_map::LAGOON_PTS, rio_map::LAGOON_SPANS,
                               rio_map::LAGOON_COUNT, true, lag_xs);
        std::sort(lag_xs.begin(), lag_xs.end());

        size_t li = 0, gi = 0;
        for (int c = 0; c < cols; c++) {
            size_t i = static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c);
            double col_lon = geo::grid_to_latlon(c + 0.5, r + 0.5, cam, cols, rows).lon;

            while (li + 1 < land_xs.size() && land_xs[li + 1] < col_lon) li += 2;
            bool is_land = (li + 1 < land_xs.size() && land_xs[li] <= col_lon && col_lon <= land_xs[li + 1]);

            while (gi + 1 < lag_xs.size() && lag_xs[gi + 1] < col_lon) gi += 2;
            bool is_lagoon = (gi + 1 < lag_xs.size() && lag_xs[gi] <= col_lon && col_lon <= lag_xs[gi + 1]);

            if (is_lagoon) {
                cache_.terrain[i] = CELL_LAGOON;
                elev[i] = 0.0f;
            } else if (is_land) {
                float e = sample_elev_m(row_lat, col_lon);
                elev[i] = e;
                if (e >= 110.0f) {
                    cache_.terrain[i] = CELL_MOUNTAIN;
                } else {
                    float us = urban_score(row_lat, col_lon);
                    cache_.urban[i] = us;
                    cache_.terrain[i] = (us > 0.36f) ? CELL_URBAN : CELL_LAND;
                }
            } else if (in_guanabara_bay(row_lat, col_lon)) {
                cache_.terrain[i] = CELL_BAY;
                elev[i] = 0.0f;
            } else {
                cache_.terrain[i] = CELL_OCEAN;
                elev[i] = 0.0f;
            }
        }
    }

    float cell_m_y = static_cast<float>((cam.span_lat / std::max(rows, 1)) * 111195.0);
    float cell_m_x = cell_m_y * 0.5f;
    const float nlx = sun.lx, nly = sun.ly, nlz = sun.lz;
    float cstep = 200.0f;
    if (cam.span_lat < 0.09) cstep = 25.0f;
    else if (cam.span_lat < 0.18) cstep = 50.0f;
    else if (cam.span_lat < 0.42) cstep = 100.0f;
    const float exag = (cam.span_lat > 0.50) ? 2.6f : 3.2f;

    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            size_t i = static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c);
            uint8_t t = cache_.terrain[i];
            float h = hash01(c, r);

            if (t == CELL_OCEAN) {
                cache_.bg_r[i] = pal.ocean_bg.r;
                cache_.bg_g[i] = pal.ocean_bg.g;
                cache_.bg_b[i] = pal.ocean_bg.b;
            } else if (t == CELL_BAY) {
                cache_.bg_r[i] = pal.bay_bg.r;
                cache_.bg_g[i] = pal.bay_bg.g;
                cache_.bg_b[i] = pal.bay_bg.b;
            } else if (t == CELL_LAGOON) {
                cache_.bg_r[i] = pal.lagoon_bg.r;
                cache_.bg_g[i] = pal.lagoon_bg.g;
                cache_.bg_b[i] = pal.lagoon_bg.b;
            } else {
                float e = elev[i];
                int cl = std::max(0, c - 1), cr = std::min(cols - 1, c + 1);
                int ru = std::max(0, r - 1), rd = std::min(rows - 1, r + 1);
                float el = elev[static_cast<size_t>(r) * cols + cl];
                float er_v = elev[static_cast<size_t>(r) * cols + cr];
                float eu = elev[static_cast<size_t>(ru) * cols + c];
                float ed = elev[static_cast<size_t>(rd) * cols + c];
                float gx = (er_v - el) / ((cr - cl) * cell_m_x + 1e-3f);
                float gy = (ed - eu) / ((rd - ru) * cell_m_y + 1e-3f);

                float nx = -gx * exag;
                float ny = -gy * exag;
                float nz = 1.0f;
                float nlen = std::sqrt(nx * nx + ny * ny + nz * nz);
                nx /= nlen; ny /= nlen; nz /= nlen;
                float shade = std::clamp(nx * nlx + ny * nly + nz * nlz, 0.05f, 1.0f);
                float h_norm = std::clamp(e / 1100.0f, 0.0f, 1.0f);

                float u_mix = smoothstep(0.22f, 0.65f, cache_.urban[i]);
                Rgb base_col = lerp_rgb(pal.land_bg, pal.urban_bg, u_mix);

                if (e >= 35.0f) {
                    float h_blend = std::clamp((e - 35.0f) / 140.0f, 0.0f, 1.0f);
                    float lit = shade * (0.32f + 0.68f * h_norm);
                    float hi_tint = std::clamp((e - 700.0f) / 900.0f, 0.0f, 1.0f);
                    Rgb lit_col = lerp_rgb(pal.relief_shad_bg, pal.relief_lit_bg, lit);
                    float rel_r = lit_col.r + pal.relief_hi_tint.r * hi_tint * shade;
                    float rel_g = lit_col.g + pal.relief_hi_tint.g * hi_tint * shade;
                    float rel_b = lit_col.b + pal.relief_hi_tint.b * hi_tint * shade;
                    float shadow_k = std::clamp((shade - 0.14f) / 0.56f, 0.18f, 1.0f);
                    rel_r *= shadow_k;
                    rel_g *= shadow_k;
                    rel_b *= shadow_k;

                    cache_.bg_r[i] = base_col.r * (1.0f - h_blend) + rel_r * h_blend;
                    cache_.bg_g[i] = base_col.g * (1.0f - h_blend) + rel_g * h_blend;
                    cache_.bg_b[i] = base_col.b * (1.0f - h_blend) + rel_b * h_blend;
                } else {
                    cache_.bg_r[i] = base_col.r;
                    cache_.bg_g[i] = base_col.g;
                    cache_.bg_b[i] = base_col.b;
                }

                float min_nb = std::min({el, er_v, eu, ed});
                bool is_contour = (e >= cstep) &&
                                  (std::floor(e / cstep) > std::floor(min_nb / cstep));

                if (is_contour) {
                    cache_.glyph[i] = stroke_glyph(-gy, gx);
                    float cb = 0.75f + 0.25f * h_norm;
                    cache_.fg_r[i] = pal.relief_contour_fg.r * cb;
                    cache_.fg_g[i] = pal.relief_contour_fg.g * cb;
                    cache_.fg_b[i] = pal.relief_contour_fg.b * cb;
                    cache_.emit_r[i] = pal.relief_contour_fg.r * 0.25f;
                    cache_.emit_g[i] = pal.relief_contour_fg.g * 0.25f;
                    cache_.emit_b[i] = pal.relief_contour_fg.b * 0.25f;
                } else if (e >= 45.0f) {
                    if (shade < 0.38f) {
                        if (h < 0.26f) {
                            cache_.glyph[i] = (h < 0.10f) ? '.' : ((h < 0.20f) ? ':' : ',');
                            cache_.fg_r[i] = pal.relief_shad_fg.r;
                            cache_.fg_g[i] = pal.relief_shad_fg.g;
                            cache_.fg_b[i] = pal.relief_shad_fg.b;
                        }
                    } else if (shade < 0.68f) {
                        if (h < 0.44f) {
                            const char ramp[] = ":;/\\~";
                            int ri = std::min(4, static_cast<int>((h / 0.44f) * 5.0f));
                            cache_.glyph[i] = ramp[ri];
                            float s_k = 0.72f + 0.28f * shade;
                            cache_.fg_r[i] = pal.relief_mid_fg.r * s_k;
                            cache_.fg_g[i] = pal.relief_mid_fg.g * s_k;
                            cache_.fg_b[i] = pal.relief_mid_fg.b * s_k;
                        }
                    } else if (e >= 120.0f) {
                        float dens = 0.52f + 0.26f * h_norm;
                        if (h < dens) {
                            char ch_peak = '+';
                            if (e > 600.0f) ch_peak = (h < 0.22f) ? 'M' : ((h < 0.46f) ? '^' : '#');
                            else if (e > 280.0f) ch_peak = (h < 0.24f) ? '^' : ((h < 0.46f) ? 'A' : '=');
                            else ch_peak = (h < 0.28f) ? '+' : '^';
                            cache_.glyph[i] = ch_peak;
                            float lit_k = 0.72f + 0.28f * shade + 0.22f * h_norm;
                            Rgb pk = lerp_rgb(pal.relief_mid_fg, pal.relief_peak_fg, 0.55f + 0.45f * h_norm);
                            cache_.fg_r[i] = pk.r * lit_k;
                            cache_.fg_g[i] = pk.g * lit_k;
                            cache_.fg_b[i] = pk.b * lit_k;
                            cache_.emit_r[i] = pk.r * (0.16f + 0.14f * h_norm);
                            cache_.emit_g[i] = pk.g * (0.16f + 0.14f * h_norm);
                            cache_.emit_b[i] = pk.b * (0.16f + 0.14f * h_norm);
                        }
                    } else if (h < 0.28f) {
                        cache_.glyph[i] = (h < 0.14f) ? '.' : ':';
                        cache_.fg_r[i] = pal.relief_mid_fg.r * 0.85f;
                        cache_.fg_g[i] = pal.relief_mid_fg.g * 0.85f;
                        cache_.fg_b[i] = pal.relief_mid_fg.b * 0.85f;
                    }
                } else if (u_mix > 0.18f) {
                    float udens = 0.10f + 0.14f * u_mix;
                    if (h < udens) {
                        char uc = (h < 0.08f) ? '.' : ((h < 0.16f) ? ':' : ';');
                        Rgb ufg = lerp_rgb(pal.land_fg, pal.urban_fg, u_mix);
                        cache_.glyph[i] = uc;
                        cache_.fg_r[i] = ufg.r;
                        cache_.fg_g[i] = ufg.g;
                        cache_.fg_b[i] = ufg.b;
                    }
                } else {
                    if (h < 0.11f) {
                        cache_.glyph[i] = (h < 0.06f) ? '.' : ',';
                        cache_.fg_r[i] = pal.land_fg.r;
                        cache_.fg_g[i] = pal.land_fg.g;
                        cache_.fg_b[i] = pal.land_fg.b;
                    }
                }
            }
        }
    }

    // 2. Zoom-adaptive range rings around Bay or active zoomed airport
    double ring_lat = -22.860;
    double ring_lon = -43.207;
    double rings_nm[3] = {5.0, 10.0, 0.0};
    double d_gig = std::hypot(cam.center_lat - (-22.8099), cam.center_lon - (-43.2506));
    double d_sdu = std::hypot(cam.center_lat - (-22.9105), cam.center_lon - (-43.1631));
    if (kind == geo::SceneKind::GIG || (cam.span_lat < 0.14 && d_gig < d_sdu && d_gig < 0.08)) {
        ring_lat = -22.8099; ring_lon = -43.2506;
        rings_nm[0] = 2.0; rings_nm[1] = 5.0; rings_nm[2] = 0.0;
    } else if (kind == geo::SceneKind::SDU || (cam.span_lat < 0.14 && d_sdu < 0.08)) {
        ring_lat = -22.9105; ring_lon = -43.1631;
        rings_nm[0] = 2.0; rings_nm[1] = 5.0; rings_nm[2] = 0.0;
    } else if (cam.span_lat >= 0.65) {
        rings_nm[0] = 10.0; rings_nm[1] = 20.0; rings_nm[2] = 35.0;
    }
    for (int ri = 0; ri < 3 && rings_nm[ri] > 0.0; ri++) {
        double r_nm = rings_nm[ri];
        double r_cells = (r_nm / 60.0) / std::max(0.01, cam.span_lat) * rows * 1.5;
        int steps = std::clamp(static_cast<int>(std::lround(kPi * r_cells)), 140, 1200);
        for (int s = 0; s < steps; s++) {
            if ((s % 2) != 0) continue;
            double ang = (2.0 * kPi * s) / steps;
            auto pt = geo::dead_reckon(ring_lat, ring_lon, r_nm * 3600.0, ang * 180.0 / kPi, 1.0);
            auto gp = geo::latlon_to_grid(pt.lat, pt.lon, cam, cols, rows);
            int cc = static_cast<int>(std::floor(gp.col));
            int rr = static_cast<int>(std::floor(gp.row));
            plot_static(cc, rr, '.', 0.18f, 0.32f, 0.42f, 0.03f, 0.08f, 0.12f, false);
        }
    }

    // 3. Zoom-adaptive extended runway final approach centerlines
    double ext_nm = (cam.span_lat < 0.15) ? 6.0 : ((cam.span_lat >= 0.65) ? 8.0 : 4.2);
    int ext_segs = std::clamp(static_cast<int>(std::lround((ext_nm / 60.0) / std::max(0.01, cam.span_lat) * rows * 1.4)), 24, 240);
    for (const auto &rw : rio_map::RUNWAYS) {
        if (!rw.primary && cam.span_lat >= 0.65) continue;
        double brg12 = geo::bearing_deg(rw.lat1, rw.lon1, rw.lat2, rw.lon2);
        double brg21 = std::fmod(brg12 + 180.0, 360.0);
        auto draw_ext = [&](double lat, double lon, double brg) {
            for (int k = 1; k <= ext_segs; k++) {
                double d_nm = ext_nm * (static_cast<double>(k) / ext_segs);
                auto p = geo::dead_reckon(lat, lon, d_nm * 3600.0, brg, 1.0);
                auto gp = geo::latlon_to_grid(p.lat, p.lon, cam, cols, rows);
                int cc = static_cast<int>(std::floor(gp.col));
                int rr = static_cast<int>(std::floor(gp.row));
                if ((k % 2) == 0) {
                    char ch = (k % 4 == 0) ? '-' : '.';
                    plot_static(cc, rr, ch, 0.28f, 0.56f, 0.68f, 0.08f, 0.22f, 0.30f, true);
                }
            }
        };
        if (rw.primary) {
            draw_ext(rw.lat1, rw.lon1, brg21);
            draw_ext(rw.lat2, rw.lon2, brg12);
        }
    }

    // 3b. Progressive major roads LOD (only when zoomed inside TMA)
    if (cam.span_lat < 0.30) {
        Rgb road0_col = lerp_rgb({0.25f, 0.24f, 0.22f}, {0.56f, 0.42f, 0.22f}, pal.urban_lights);
        Rgb road1_col = lerp_rgb({0.19f, 0.20f, 0.21f}, {0.40f, 0.31f, 0.19f}, pal.urban_lights);
        bool show_tier1 = (cam.span_lat < 0.14);

        auto draw_road_seg = [&](geo::GridPt a, geo::GridPt b, Rgb col, float emit_k, bool gentle) {
            float dx = b.col - a.col, dy = b.row - a.row;
            if (!std::isfinite(dx) || !std::isfinite(dy)) return;
            float span = std::max(std::fabs(dx), std::fabs(dy));
            if (span > 4000.0f) return;
            if ((a.col < -4 && b.col < -4) || (a.col > cols + 4 && b.col > cols + 4) ||
                (a.row < -4 && b.row < -4) || (a.row > rows + 4 && b.row > rows + 4)) {
                return;
            }
            int ns = std::max(static_cast<int>(std::ceil(span)), 1);
            char g = stroke_glyph(dx, dy);
            for (int k = 0; k <= ns; k++) {
                float t = static_cast<float>(k) / static_cast<float>(ns);
                int cc = static_cast<int>(std::floor(a.col + dx * t));
                int rr = static_cast<int>(std::floor(a.row + dy * t));
                if (cc < 0 || rr < 0 || cc >= cols || rr >= rows) continue;
                size_t idx = static_cast<size_t>(rr) * static_cast<size_t>(cols) + static_cast<size_t>(cc);
                char cur = cache_.glyph[idx];
                bool replaceable = (cur == 0) || (gentle && (cur == '.' || cur == ',' || cur == ':' || cur == ';'));
                if (!replaceable) continue;
                cache_.glyph[idx] = g;
                cache_.fg_r[idx] = col.r;
                cache_.fg_g[idx] = col.g;
                cache_.fg_b[idx] = col.b;
                if (emit_k > 0.0f) {
                    cache_.emit_r[idx] = std::max(cache_.emit_r[idx], col.r * emit_k);
                    cache_.emit_g[idx] = std::max(cache_.emit_g[idx], col.g * emit_k);
                    cache_.emit_b[idx] = std::max(cache_.emit_b[idx], col.b * emit_k);
                }
            }
        };

        for (int pass = 1; pass >= 0; pass--) {
            if (pass == 1 && !show_tier1) continue;
            Rgb col = (pass == 0) ? road0_col : road1_col;
            float emit_k = (pass == 0) ? (0.14f * pal.urban_lights) : 0.0f;
            bool gentle = (pass == 0);
            for (int ri = 0; ri < rio_map::ROAD_COUNT; ri++) {
                const auto &sp = rio_map::ROAD_SPANS[ri];
                if (static_cast<int>(sp.tier) != pass || sp.count < 2) continue;
                if (!bbox_intersects(sp.min_lat, sp.max_lat, sp.min_lon, sp.max_lon, vp_s, vp_n, vp_w, vp_e)) continue;
                for (uint32_t k = 0; k + 1 < sp.count; k++) {
                    auto p1 = rio_map::ROAD_PTS[sp.offset + k];
                    auto p2 = rio_map::ROAD_PTS[sp.offset + k + 1];
                    draw_road_seg(geo::latlon_to_grid(p1.lat, p1.lon, cam, cols, rows),
                                  geo::latlon_to_grid(p2.lat, p2.lon, cam, cols, rows),
                                  col, emit_k, gentle);
                }
            }
        }
    }

    // 4. Lagoons shoreline
    for (int li = 0; li < rio_map::LAGOON_COUNT; li++) {
        const auto &sp = rio_map::LAGOON_SPANS[li];
        if (sp.count < 2) continue;
        if (!bbox_intersects(sp.min_lat, sp.max_lat, sp.min_lon, sp.max_lon, vp_s, vp_n, vp_w, vp_e)) continue;
        for (uint32_t k = 0; k < sp.count; k++) {
            uint32_t k2 = (k + 1) % sp.count;
            if (!sp.closed && k + 1 == sp.count) break;
            auto p1 = rio_map::LAGOON_PTS[sp.offset + k];
            auto p2 = rio_map::LAGOON_PTS[sp.offset + k2];
            stroke_static(geo::latlon_to_grid(p1.lat, p1.lon, cam, cols, rows),
                          geo::latlon_to_grid(p2.lat, p2.lon, cam, cols, rows),
                          0, pal.lagoon_fg.r, pal.lagoon_fg.g, pal.lagoon_fg.b,
                          pal.lagoon_fg.r * 0.45f, pal.lagoon_fg.g * 0.58f, pal.lagoon_fg.b * 0.67f);
        }
    }

    // 5. Coastlines & islands (zoom-adaptive sub-cell islet culling)
    for (const auto &sp : rio_map::COAST_SPANS) {
        if (sp.count < 2) continue;
        if (!bbox_intersects(sp.min_lat, sp.max_lat, sp.min_lon, sp.max_lon, vp_s, vp_n, vp_w, vp_e)) continue;
        if (sp.closed) {
            auto g_nw = geo::latlon_to_grid(sp.max_lat, sp.min_lon, cam, cols, rows);
            auto g_se = geo::latlon_to_grid(sp.min_lat, sp.max_lon, cam, cols, rows);
            if (std::fabs(g_se.col - g_nw.col) < 0.55f && std::fabs(g_se.row - g_nw.row) < 0.55f) {
                continue;
            }
        }
        for (uint32_t k = 0; k < sp.count; k++) {
            uint32_t k2 = (k + 1) % sp.count;
            if (!sp.closed && k + 1 == sp.count) break;
            auto p1 = rio_map::COAST_PTS[sp.offset + k];
            auto p2 = rio_map::COAST_PTS[sp.offset + k2];
            stroke_static(geo::latlon_to_grid(p1.lat, p1.lon, cam, cols, rows),
                          geo::latlon_to_grid(p2.lat, p2.lon, cam, cols, rows),
                          0, pal.coast_fg.r, pal.coast_fg.g, pal.coast_fg.b,
                          pal.coast_halo.r, pal.coast_halo.g, pal.coast_halo.b);
        }
    }

    // 5b. Airport ground LOD (aprons, taxiways, terminals) when zoomed near airports
    std::vector<double> poly_xs;
    if (cam.span_lat < 0.15) {
        for (int ai = 0; ai < rio_map::APRON_COUNT; ai++) {
            const auto &sp = rio_map::APRON_SPANS[ai];
            if (sp.count < 3) continue;
            if (!bbox_intersects(sp.min_lat, sp.max_lat, sp.min_lon, sp.max_lon, vp_s, vp_n, vp_w, vp_e)) continue;
            int r0 = std::max(0, static_cast<int>(std::floor(geo::latlon_to_grid(sp.max_lat, sp.min_lon, cam, cols, rows).row)));
            int r1 = std::min(rows - 1, static_cast<int>(std::ceil(geo::latlon_to_grid(sp.min_lat, sp.max_lon, cam, cols, rows).row)));
            for (int r = r0; r <= r1; r++) {
                double row_lat = geo::grid_to_latlon(0.5, r + 0.5, cam, cols, rows).lat;
                scanline_one_poly(row_lat, rio_map::APRON_PTS, sp.offset, sp.count, poly_xs);
                for (size_t xi = 0; xi + 1 < poly_xs.size(); xi += 2) {
                    int c0 = std::max(0, static_cast<int>(std::floor(geo::latlon_to_grid(row_lat, poly_xs[xi], cam, cols, rows).col)));
                    int c1 = std::min(cols - 1, static_cast<int>(std::ceil(geo::latlon_to_grid(row_lat, poly_xs[xi + 1], cam, cols, rows).col)));
                    for (int c = c0; c <= c1; c++) {
                        double col_lon = geo::grid_to_latlon(c + 0.5, r + 0.5, cam, cols, rows).lon;
                        if (col_lon < poly_xs[xi] || col_lon > poly_xs[xi + 1]) continue;
                        size_t idx = static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c);
                        cache_.bg_r[idx] = std::min(1.0f, cache_.bg_r[idx] + 0.032f);
                        cache_.bg_g[idx] = std::min(1.0f, cache_.bg_g[idx] + 0.028f);
                        cache_.bg_b[idx] = std::min(1.0f, cache_.bg_b[idx] + 0.024f);
                    }
                }
            }
            for (uint32_t k = 0; k < sp.count; k++) {
                uint32_t k2 = (k + 1) % sp.count;
                auto p1 = rio_map::APRON_PTS[sp.offset + k];
                auto p2 = rio_map::APRON_PTS[sp.offset + k2];
                stroke_static(geo::latlon_to_grid(p1.lat, p1.lon, cam, cols, rows),
                              geo::latlon_to_grid(p2.lat, p2.lon, cam, cols, rows),
                              '.', 0.38f, 0.34f, 0.28f, 0.05f, 0.04f, 0.02f, false);
            }
        }
    }

    if (cam.span_lat < 0.16) {
        for (int ti = 0; ti < rio_map::TAXIWAY_COUNT; ti++) {
            const auto &sp = rio_map::TAXIWAY_SPANS[ti];
            if (sp.count < 2) continue;
            if (!bbox_intersects(sp.min_lat, sp.max_lat, sp.min_lon, sp.max_lon, vp_s, vp_n, vp_w, vp_e)) continue;
            for (uint32_t k = 0; k < sp.count; k++) {
                uint32_t k2 = (k + 1) % sp.count;
                if (!sp.closed && k + 1 == sp.count) break;
                auto p1 = rio_map::TAXIWAY_PTS[sp.offset + k];
                auto p2 = rio_map::TAXIWAY_PTS[sp.offset + k2];
                stroke_static(geo::latlon_to_grid(p1.lat, p1.lon, cam, cols, rows),
                              geo::latlon_to_grid(p2.lat, p2.lon, cam, cols, rows),
                              0, 0.54f, 0.46f, 0.30f, 0.12f, 0.09f, 0.04f, true);
            }
        }
    }

    if (cam.span_lat < 0.14) {
        for (int ti = 0; ti < rio_map::TERMINAL_COUNT; ti++) {
            const auto &sp = rio_map::TERMINAL_SPANS[ti];
            if (sp.count < 3) continue;
            if (!bbox_intersects(sp.min_lat, sp.max_lat, sp.min_lon, sp.max_lon, vp_s, vp_n, vp_w, vp_e)) continue;
            int r0 = std::max(0, static_cast<int>(std::floor(geo::latlon_to_grid(sp.max_lat, sp.min_lon, cam, cols, rows).row)));
            int r1 = std::min(rows - 1, static_cast<int>(std::ceil(geo::latlon_to_grid(sp.min_lat, sp.max_lon, cam, cols, rows).row)));
            for (int r = r0; r <= r1; r++) {
                double row_lat = geo::grid_to_latlon(0.5, r + 0.5, cam, cols, rows).lat;
                scanline_one_poly(row_lat, rio_map::TERMINAL_PTS, sp.offset, sp.count, poly_xs);
                for (size_t xi = 0; xi + 1 < poly_xs.size(); xi += 2) {
                    int c0 = std::max(0, static_cast<int>(std::floor(geo::latlon_to_grid(row_lat, poly_xs[xi], cam, cols, rows).col)));
                    int c1 = std::min(cols - 1, static_cast<int>(std::ceil(geo::latlon_to_grid(row_lat, poly_xs[xi + 1], cam, cols, rows).col)));
                    for (int c = c0; c <= c1; c++) {
                        double col_lon = geo::grid_to_latlon(c + 0.5, r + 0.5, cam, cols, rows).lon;
                        if (col_lon < poly_xs[xi] || col_lon > poly_xs[xi + 1]) continue;
                        size_t idx = static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c);
                        cache_.bg_r[idx] = std::min(1.0f, cache_.bg_r[idx] + 0.055f);
                        cache_.bg_g[idx] = std::min(1.0f, cache_.bg_g[idx] + 0.062f);
                        cache_.bg_b[idx] = std::min(1.0f, cache_.bg_b[idx] + 0.070f);
                        plot_static(c, r, '#', 0.52f, 0.62f, 0.70f, 0.16f, 0.22f, 0.28f, true);
                        occupied[idx] = 1;
                    }
                }
            }
            for (uint32_t k = 0; k < sp.count; k++) {
                uint32_t k2 = (k + 1) % sp.count;
                auto p1 = rio_map::TERMINAL_PTS[sp.offset + k];
                auto p2 = rio_map::TERMINAL_PTS[sp.offset + k2];
                stroke_static(geo::latlon_to_grid(p1.lat, p1.lon, cam, cols, rows),
                              geo::latlon_to_grid(p2.lat, p2.lon, cam, cols, rows),
                              0, 0.78f, 0.86f, 0.92f, 0.26f, 0.34f, 0.42f, true);
            }
        }
    }

    // 6. Ponte Rio-Niteroi
    constexpr size_t bridge_n = sizeof(rio_map::BRIDGE_PTS) / sizeof(rio_map::BRIDGE_PTS[0]);
    for (size_t k = 0; k + 1 < bridge_n; k++) {
        auto p1 = rio_map::BRIDGE_PTS[k];
        auto p2 = rio_map::BRIDGE_PTS[k + 1];
        auto g1 = geo::latlon_to_grid(p1.lat, p1.lon, cam, cols, rows);
        auto g2 = geo::latlon_to_grid(p2.lat, p2.lon, cam, cols, rows);
        float dx = g2.col - g1.col, dy = g2.row - g1.row;
        int nsteps = std::max(static_cast<int>(std::ceil(std::max(std::fabs(dx), std::fabs(dy)))), 1);
        for (int s = 0; s <= nsteps; s++) {
            float t = static_cast<float>(s) / static_cast<float>(nsteps);
            int cc = static_cast<int>(std::floor(g1.col + dx * t));
            int rr = static_cast<int>(std::floor(g1.row + dy * t));
            char bch = (s % 2 == 0) ? '=' : '-';
            plot_static(cc, rr, bch, pal.bridge_fg.r, pal.bridge_fg.g, pal.bridge_fg.b,
                        pal.bridge_fg.r * 0.70f, pal.bridge_fg.g * 0.60f, pal.bridge_fg.b * 0.45f, true);
            if (cc >= 0 && rr >= 0 && cc < cols && rr < rows) {
                occupied[static_cast<size_t>(rr) * static_cast<size_t>(cols) + static_cast<size_t>(cc)] = 1;
            }
        }
    }

    // 7. Airport Runways (single stroke or multi-cell paved width at high zoom) + threshold beacons
    for (const auto &rw : rio_map::RUNWAYS) {
        auto g1 = geo::latlon_to_grid(rw.lat1, rw.lon1, cam, cols, rows);
        auto g2 = geo::latlon_to_grid(rw.lat2, rw.lon2, cam, cols, rows);
        float dx = g2.col - g1.col;
        float dy = g2.row - g1.row;
        float span = std::max(std::fabs(dx), std::fabs(dy));
        char rch = (std::fabs(dy) < 0.42f * std::fabs(dx)) ? '=' :
                   (std::fabs(dx) < 0.65f * std::fabs(dy) ? '|' : ((dx * dy < 0.0f) ? '/' : '\\'));
        double width_m = rw.primary ? 45.0 : 30.0;
        double width_cells = width_m / std::max(1.0f, cell_m_y);

        if (rw.primary) {
            if (cam.span_lat < 0.07 && width_cells >= 1.2) {
                double mid_lat = 0.5 * (rw.lat1 + rw.lat2);
                double clat_rw = std::cos(mid_lat * kPi / 180.0);
                double de = (rw.lon2 - rw.lon1) * 111195.0 * clat_rw;
                double dn = (rw.lat2 - rw.lat1) * 111195.0;
                double l_m = std::max(1.0, std::hypot(de, dn));
                double half_w = 0.5 * width_m;
                double dlat_o = (half_w * (de / l_m)) / 111195.0;
                double dlon_o = (half_w * (-dn / l_m)) / (111195.0 * clat_rw);
                auto g1p = geo::latlon_to_grid(rw.lat1 + dlat_o, rw.lon1 + dlon_o, cam, cols, rows);
                auto g2p = geo::latlon_to_grid(rw.lat2 + dlat_o, rw.lon2 + dlon_o, cam, cols, rows);
                auto g1m = geo::latlon_to_grid(rw.lat1 - dlat_o, rw.lon1 - dlon_o, cam, cols, rows);
                auto g2m = geo::latlon_to_grid(rw.lat2 - dlat_o, rw.lon2 - dlon_o, cam, cols, rows);
                stroke_static(g1p, g2p, 0, pal.runway_fg.r * 0.85f, pal.runway_fg.g * 0.85f, pal.runway_fg.b * 0.85f,
                              pal.runway_fg.r * 0.55f, pal.runway_fg.g * 0.45f, pal.runway_fg.b * 0.30f, true);
                stroke_static(g1m, g2m, 0, pal.runway_fg.r * 0.85f, pal.runway_fg.g * 0.85f, pal.runway_fg.b * 0.85f,
                              pal.runway_fg.r * 0.55f, pal.runway_fg.g * 0.45f, pal.runway_fg.b * 0.30f, true);
                int nsteps_c = std::max(static_cast<int>(std::ceil(span)), 1);
                char cl_ch = (std::fabs(dy) < 0.42f * std::fabs(dx)) ? '-' :
                             (std::fabs(dx) < 0.65f * std::fabs(dy) ? '|' : ((dx * dy < 0.0f) ? '/' : '\\'));
                for (int k = 0; k <= nsteps_c; k++) {
                    if ((k % 2) != 0) continue;
                    float t = static_cast<float>(k) / static_cast<float>(nsteps_c);
                    int cc = static_cast<int>(std::floor(g1.col + dx * t));
                    int rr = static_cast<int>(std::floor(g1.row + dy * t));
                    plot_static(cc, rr, cl_ch, pal.runway_fg.r, pal.runway_fg.g, pal.runway_fg.b,
                                pal.runway_fg.r * 0.70f, pal.runway_fg.g * 0.60f, pal.runway_fg.b * 0.40f, true);
                }
            } else {
                stroke_static(g1, g2, rch, pal.runway_fg.r, pal.runway_fg.g, pal.runway_fg.b,
                              pal.runway_fg.r * 0.90f, pal.runway_fg.g * 0.75f, pal.runway_fg.b * 0.50f, true);
            }
            // Warm airport glow pool on backdrop around runways
            int mid_c = static_cast<int>(std::round(0.5f * (g1.col + g2.col)));
            int mid_r = static_cast<int>(std::round(0.5f * (g1.row + g2.row)));
            for (int dr = -3; dr <= 3; dr++) {
                for (int dc = -6; dc <= 6; dc++) {
                    int cc = mid_c + dc, rr = mid_r + dr;
                    if (cc < 0 || rr < 0 || cc >= cols || rr >= rows) continue;
                    float dist = std::sqrt((dc / 6.0f) * (dc / 6.0f) + (dr / 3.0f) * (dr / 3.0f));
                    if (dist <= 1.0f) {
                        size_t idx = static_cast<size_t>(rr) * static_cast<size_t>(cols) + static_cast<size_t>(cc);
                        float f = 1.0f - dist;
                        cache_.bg_r[idx] += 0.06f * f;
                        cache_.bg_g[idx] += 0.04f * f;
                        cache_.bg_b[idx] += 0.015f * f;
                    }
                }
            }
            // Mark runway cells occupied so labels don't collide
            int nsteps = std::max(static_cast<int>(std::ceil(span)), 1);
            for (int k = 0; k <= nsteps; k++) {
                float t = static_cast<float>(k) / static_cast<float>(nsteps);
                int cc = static_cast<int>(std::floor(g1.col + dx * t));
                int rr = static_cast<int>(std::floor(g1.row + dy * t));
                if (cc >= 0 && rr >= 0 && cc < cols && rr < rows) {
                    occupied[static_cast<size_t>(rr) * static_cast<size_t>(cols) + static_cast<size_t>(cc)] = 1;
                }
            }
            // Mark threshold beacons
            auto mark_beacon = [&](geo::GridPt gp) {
                int cc = static_cast<int>(std::floor(gp.col));
                int rr = static_cast<int>(std::floor(gp.row));
                if (cc >= 0 && rr >= 0 && cc < cols && rr < rows) {
                    size_t idx = static_cast<size_t>(rr) * static_cast<size_t>(cols) + static_cast<size_t>(cc);
                    cache_.is_beacon[idx] = 1;
                    cache_.glyph[idx] = '*';
                    cache_.fg_r[idx] = 0.65f;
                    cache_.fg_g[idx] = 1.00f;
                    cache_.fg_b[idx] = 0.85f;
                    cache_.emit_r[idx] = 0.65f;
                    cache_.emit_g[idx] = 1.00f;
                    cache_.emit_b[idx] = 0.85f;
                }
            };
            mark_beacon(g1);
            mark_beacon(g2);
        } else {
            stroke_static(g1, g2, rch, 0.72f, 0.78f, 0.64f, 0.35f, 0.40f, 0.25f, true);
        }
    }

    // 8. Airport labels only (GIG/SBGL, SDU/SBRJ, SBJR + zoom-adaptive runway designators)
    if (show_labels) {
        int zoom_rank = (cam.span_lat > 0.60) ? 0 : ((cam.span_lat > 0.14) ? 1 : 2);
        for (const auto &lm : rio_map::LANDMARKS) {
            if (lm.kind != 0 && lm.kind != 1) continue;
            if (lm.min_zoom > zoom_rank) continue;
            auto gp = geo::latlon_to_grid(lm.lat, lm.lon, cam, cols, rows);
            int cc = static_cast<int>(std::round(gp.col));
            int rr = static_cast<int>(std::round(gp.row));
            if (lm.kind == 0) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%s/%s", lm.label, lm.sublabel);
                static const int gig_offs[][2] = {{-11, -1}, {0, -5}, {0, 4}, {11, -1}, {-10, 2}};
                static const int sdu_offs[][2] = {{9, 0}, {9, -2}, {9, 2}, {-9, 0}, {0, -4}};
                bool is_gig = (std::strcmp(lm.label, "GIG") == 0);
                const int (*offs)[2] = is_gig ? gig_offs : sdu_offs;
                for (int oi = 0; oi < 5; oi++) {
                    if (place_label(cc + offs[oi][0], rr + offs[oi][1], buf,
                                    1.00f, 0.92f, 0.60f, 0.80f, 0.60f, 0.25f, occupied)) {
                        break;
                    }
                }
            } else if (lm.kind == 1) {
                place_label(cc, rr - 2, lm.label, 0.74f, 0.78f, 0.66f, 0.28f, 0.32f, 0.18f, occupied);
            }
        }
        // In any zoomed view (< 0.16 deg span_lat), draw runway numbers near visible thresholds
        if (cam.span_lat < 0.16) {
            for (const auto &rw : rio_map::RUNWAYS) {
                if (std::strcmp(rw.airport, "SDU") == 0 &&
                    std::strcmp(rw.name, "02R/20L") != 0 &&
                    cam.span_lat >= 0.04) {
                    continue;
                }
                char n1[8] = {}, n2[8] = {};
                const char *slash = std::strchr(rw.name, '/');
                if (!slash) continue;
                size_t l1 = std::min<size_t>(slash - rw.name, 7);
                std::memcpy(n1, rw.name, l1);
                std::snprintf(n2, sizeof(n2), "%s", slash + 1);
                auto g1 = geo::latlon_to_grid(rw.lat1, rw.lon1, cam, cols, rows);
                auto g2 = geo::latlon_to_grid(rw.lat2, rw.lon2, cam, cols, rows);
                float dx = std::fabs(g2.col - g1.col);
                float dy = std::fabs(g2.row - g1.row);
                if (dy > 1.5f * dx) {
                    place_label(static_cast<int>(std::round(g1.col)), static_cast<int>(std::round(g1.row)) + 2,
                                n1, 0.90f, 0.88f, 0.70f, 0.40f, 0.35f, 0.20f, occupied);
                    place_label(static_cast<int>(std::round(g2.col)), static_cast<int>(std::round(g2.row)) - 2,
                                n2, 0.90f, 0.88f, 0.70f, 0.40f, 0.35f, 0.20f, occupied);
                } else {
                    place_label(static_cast<int>(std::round(g1.col)) - 3, static_cast<int>(std::round(g1.row)),
                                n1, 0.90f, 0.88f, 0.70f, 0.40f, 0.35f, 0.20f, occupied);
                    place_label(static_cast<int>(std::round(g2.col)) + 3, static_cast<int>(std::round(g2.row)),
                                n2, 0.90f, 0.88f, 0.70f, 0.40f, 0.35f, 0.20f, occupied);
                }
            }
        }
    }
    cache_.occupied = std::move(occupied);
}

void RioScene::render() {
    float cur_hr = active_hour();
    int cur_bucket = static_cast<int>(std::lround(cur_hr * 20.0f));
    if (!cache_.valid || cache_.cols != cols || cache_.rows != rows ||
        cache_.center_lat != cam.center_lat || cache_.center_lon != cam.center_lon ||
        cache_.span_lat != cam.span_lat || cache_.show_labels != show_labels ||
        cache_.hour_bucket != cur_bucket) {
        rebuild_static();
    }

    size_t n = static_cast<size_t>(cols) * static_cast<size_t>(rows);
    std::fill(cells.begin(), cells.end(), 0);
    std::fill(blur_a_.begin(), blur_a_.end(), 0.0f);

    // Radar sweep center & angle
    double radar_lat = (kind == geo::SceneKind::GIG) ? -22.8099 :
                       ((kind == geo::SceneKind::SDU) ? -22.9105 : -22.860);
    double radar_lon = (kind == geo::SceneKind::GIG) ? -43.2506 :
                       ((kind == geo::SceneKind::SDU) ? -43.1631 : -43.207);
    auto radar_center = geo::latlon_to_grid(radar_lat, radar_lon, cam, cols, rows);
    float sweep_ang = std::fmod(time * (2.0f * static_cast<float>(kPi) / 14.0f), 2.0f * static_cast<float>(kPi));

    float beacon_pulse = 0.65f + 0.35f * std::sin(time * 3.8f);

    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            size_t i = static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c);
            size_t p4 = i * 4;
            size_t p3 = i * 3;

            float bgr = cache_.bg_r[i];
            float bgg = cache_.bg_g[i];
            float bgb = cache_.bg_b[i];

            // Subtle radar sweep in backdrop
            if (show_radar) {
                float dx = (static_cast<float>(c) + 0.5f) - radar_center.col;
                float dy = ((static_cast<float>(r) + 0.5f) - radar_center.row) * 2.0f;
                float dist = std::sqrt(dx * dx + dy * dy);
                if (dist > 1.5f) {
                    float ang = std::atan2(dx, -dy); // clockwise from north
                    if (ang < 0.0f) ang += 2.0f * static_cast<float>(kPi);
                    float diff = sweep_ang - ang;
                    if (diff < 0.0f) diff += 2.0f * static_cast<float>(kPi);
                    if (diff < 0.85f) {
                        float trail = std::exp(-diff * 4.5f);
                        float rad_fade = std::exp(-dist / (static_cast<float>(rows) * 1.15f));
                        float intensity = trail * rad_fade * 0.14f;
                        bgr += 0.10f * intensity;
                        bgg += 0.85f * intensity;
                        bgb += 0.95f * intensity;
                    }
                }
            }

            backdrop[p4 + 0] = clamp_u8(bgr);
            backdrop[p4 + 1] = clamp_u8(bgg);
            backdrop[p4 + 2] = clamp_u8(bgb);
            backdrop[p4 + 3] = 255;

            char ch = cache_.glyph[i];
            float fr = cache_.fg_r[i];
            float fg = cache_.fg_g[i];
            float fb = cache_.fg_b[i];
            float er = cache_.emit_r[i];
            float eg = cache_.emit_g[i];
            float eb = cache_.emit_b[i];

            if (cache_.is_beacon[i]) {
                ch = (beacon_pulse > 0.72f) ? '*' : '+';
                fr *= beacon_pulse;
                fg *= beacon_pulse;
                fb *= beacon_pulse;
                er *= beacon_pulse;
                eg *= beacon_pulse;
                eb *= beacon_pulse;
            } else if (ch == 0) {
                uint8_t t = cache_.terrain[i];
                if (t == CELL_BAY || t == CELL_OCEAN) {
                    float w = std::sin(c * 0.17f + r * 0.31f - time * 0.95f) *
                              std::cos(c * 0.09f - r * 0.23f + time * 0.55f);
                    float h = hash01(c, r);
                    if (w > 0.62f && h < (t == CELL_BAY ? 0.32f : 0.20f)) {
                        ch = (w > 0.78f) ? '~' : '-';
                        float amp = (t == CELL_BAY ? 0.40f : 0.28f) * (0.6f + 0.4f * w);
                        fr = cache_.wave_rgb[0] * amp;
                        fg = cache_.wave_rgb[1] * amp;
                        fb = cache_.wave_rgb[2] * amp;
                    }
                } else if (t >= CELL_LAND && cache_.urban[i] > 0.25f && cache_.urban_lights > 0.02f) {
                    float h = hash01(c * 3 + 7, r * 5 + 11);
                    float prob = 0.032f * cache_.urban[i];
                    if (h < prob) {
                        float tw = (0.5f + 0.5f * std::sin(time * 1.4f + h * 400.0f)) *
                                   cache_.urban_lights * std::clamp(cache_.urban[i] * 1.15f, 0.25f, 1.0f);
                        if (tw > 0.24f) {
                            ch = (h < 0.008f) ? '+' : '.';
                            fr = 0.90f * tw;
                            fg = 0.65f * tw;
                            fb = 0.30f * tw;
                            er = 0.25f * tw;
                            eg = 0.16f * tw;
                            eb = 0.06f * tw;
                        }
                    }
                }
            }

            if (ch > 32 && ch < 127) {
                cells[p4 + 0] = clamp_u8(fr);
                cells[p4 + 1] = clamp_u8(fg);
                cells[p4 + 2] = clamp_u8(fb);
                cells[p4 + 3] = static_cast<uint8_t>(ch - 32);
            }

            blur_a_[p3 + 0] = er;
            blur_a_[p3 + 1] = eg;
            blur_a_[p3 + 2] = eb;
        }
    }

    // Dynamic aircraft trails, icons, heading vectors & datatags
    float df = cache_.day_factor;
    auto phase_color = [&](const AircraftView &ac, float &cr, float &cg, float &cb) {
        if (ac.squawk == "7500" || ac.squawk == "7600" || ac.squawk == "7700") {
            float p = 0.65f + 0.35f * std::sin(time * 7.0f);
            cr = 1.00f * p; cg = 0.26f * p; cb = 0.34f * p;
            return;
        }
        if (ac.phase == FlightPhase::GIG_APP || ac.phase == FlightPhase::SDU_APP || ac.vrate_fpm < -300.0f) {
            cr = 0.32f + 0.26f * df; cg = 0.98f + 0.02f * df; cb = 0.95f + 0.05f * df;
        } else if (ac.phase == FlightPhase::GIG_DEP || ac.phase == FlightPhase::SDU_DEP || ac.vrate_fpm > 300.0f) {
            cr = 1.00f; cg = 0.56f - 0.08f * df; cb = 0.22f - 0.10f * df;
        } else if (ac.phase == FlightPhase::CRUISE) {
            cr = 0.90f + 0.10f * df; cg = 0.94f + 0.04f * df; cb = 1.00f - 0.18f * df;
        } else {
            cr = 0.48f + 0.14f * df; cg = 0.95f + 0.05f * df; cb = 0.62f - 0.20f * df;
        }
    };

    auto plot_dyn = [&](int c, int r, char ch, float fr, float fg, float fb,
                        float er, float eg, float eb) {
        if (c < 0 || r < 0 || c >= cols || r >= rows) return;
        size_t i = static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c);
        size_t p4 = i * 4;
        size_t p3 = i * 3;
        if (ch > 32 && ch < 127) {
            cells[p4 + 0] = clamp_u8(fr);
            cells[p4 + 1] = clamp_u8(fg);
            cells[p4 + 2] = clamp_u8(fb);
            cells[p4 + 3] = static_cast<uint8_t>(ch - 32);
        } else {
            cells[p4 + 3] = 0;
        }
        blur_a_[p3 + 0] = std::max(blur_a_[p3 + 0], er);
        blur_a_[p3 + 1] = std::max(blur_a_[p3 + 1], eg);
        blur_a_[p3 + 2] = std::max(blur_a_[p3 + 2], eb);
    };

    // Pass A0: Long-exposure ghost trails (last 6 minutes of expired flights)
    auto color_for_phase = [](FlightPhase ph, float &cr, float &cg, float &cb) {
        if (ph == FlightPhase::GIG_APP || ph == FlightPhase::SDU_APP) {
            cr = 0.32f; cg = 0.98f; cb = 0.95f;
        } else if (ph == FlightPhase::GIG_DEP || ph == FlightPhase::SDU_DEP) {
            cr = 1.00f; cg = 0.56f; cb = 0.22f;
        } else if (ph == FlightPhase::CRUISE) {
            cr = 0.90f; cg = 0.94f; cb = 1.00f;
        } else {
            cr = 0.48f; cg = 0.95f; cb = 0.62f;
        }
    };

    if (show_trails && !ghosts_.empty()) {
        for (const auto &g : ghosts_) {
            if (g.pts.size() < 2) continue;
            double age_g = std::max(0.0, traffic_now_ - g.last_seen);
            float time_fade = static_cast<float>(std::clamp(1.0 - age_g / 360.0, 0.0, 1.0));
            if (time_fade <= 0.02f) continue;
            float cr = 0, cg = 0, cb = 0;
            color_for_phase(g.phase, cr, cg, cb);
            size_t total_g = g.pts.size();
            for (size_t k = 0; k < total_g; k++) {
                float u = static_cast<float>(k + 1) / static_cast<float>(total_g);
                auto gp = geo::latlon_to_grid(g.pts[k].lat, g.pts[k].lon, cam, cols, rows);
                int cc = static_cast<int>(std::round(gp.col));
                int rr = static_cast<int>(std::round(gp.row));
                if (cc < 0 || rr < 0 || cc >= cols || rr >= rows) continue;
                size_t tidx = static_cast<size_t>(rr) * static_cast<size_t>(cols) + static_cast<size_t>(cc);
                if (cache_.occupied.size() == n && cache_.occupied[tidx]) continue;
                float fade = (0.14f + 0.30f * u) * time_fade;
                char tch = (fade > 0.24f) ? ':' : '.';
                plot_dyn(cc, rr, tch, cr * fade, cg * fade, cb * fade, 0.0f, 0.0f, 0.0f);
            }
        }
    }

    // Pass A: Trails (drawn behind aircraft markers)
    if (show_trails) {
        for (const auto &ac : aircraft_) {
            if (ac.trail.size() < 2) continue;
            float cr = 0, cg = 0, cb = 0;
            phase_color(ac, cr, cg, cb);
            size_t total_t = ac.trail.size();
            for (size_t k = 0; k < total_t; k++) {
                float u = static_cast<float>(k + 1) / static_cast<float>(total_t);
                auto gp = geo::latlon_to_grid(ac.trail[k].lat, ac.trail[k].lon, cam, cols, rows);
                int cc = static_cast<int>(std::round(gp.col));
                int rr = static_cast<int>(std::round(gp.row));
                if (cc < 0 || rr < 0 || cc >= cols || rr >= rows) continue;
                size_t tidx = static_cast<size_t>(rr) * static_cast<size_t>(cols) + static_cast<size_t>(cc);
                if (cache_.occupied.size() == n && cache_.occupied[tidx]) continue;
                char tch = (u > 0.70f) ? 'o' : ((u > 0.35f) ? ':' : '.');
                float fade = 0.22f + 0.56f * u * u;
                float halo_k = (u > 0.55f) ? (0.35f * u) : 0.0f;
                plot_dyn(cc, rr, tch, cr * fade, cg * fade, cb * fade,
                         cr * halo_k, cg * halo_k, cb * halo_k);
            }
        }
    }

    // Reserve static labels/runways and all aircraft target cells in flight_occ
    std::vector<uint8_t> flight_occ = cache_.occupied;
    if (flight_occ.size() != n) flight_occ.assign(n, 0);

    static const int dir_dc[8] = {0, 1, 2, 1, 0, -1, -2, -1};
    static const int dir_dr[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    static const char dir_ch[8] = {'^', '/', '>', '\\', 'v', '/', '<', '\\'};

    struct PlacedTarget {
        int col = 0;
        int row = 0;
        float r = 0.0f, g = 0.0f, b = 0.0f;
        bool visible = false;
    };
    std::vector<PlacedTarget> placed(aircraft_.size());

    // Pass B: Draw aircraft target + heading nose + mark flight_occ
    for (size_t ai = 0; ai < aircraft_.size(); ai++) {
        const auto &ac = aircraft_[ai];
        auto gp = geo::latlon_to_grid(ac.lat, ac.lon, cam, cols, rows);
        int cc = static_cast<int>(std::round(gp.col));
        int rr = static_cast<int>(std::round(gp.row));
        if (cc < 0 || rr < 0 || cc >= cols || rr >= rows) continue;

        float cr = 0, cg = 0, cb = 0;
        phase_color(ac, cr, cg, cb);
        placed[ai] = {cc, rr, cr, cg, cb, true};

        char icon = '*';
        if (ac.squawk == "7500" || ac.squawk == "7600" || ac.squawk == "7700") icon = '@';
        else if (ac.phase == FlightPhase::CRUISE) icon = '+';

        plot_dyn(cc, rr, icon, cr, cg, cb, cr * 1.05f, cg * 1.05f, cb * 1.05f);
        flight_occ[static_cast<size_t>(rr) * static_cast<size_t>(cols) + static_cast<size_t>(cc)] = 1;

        // Subtle backdrop highlight pool under target
        for (int dr = -1; dr <= 1; dr++) {
            for (int dc = -2; dc <= 2; dc++) {
                int bc = cc + dc, br = rr + dr;
                if (bc < 0 || br < 0 || bc >= cols || br >= rows) continue;
                float dist = std::sqrt((dc * 0.5f) * (dc * 0.5f) + dr * dr);
                if (dist <= 1.25f) {
                    size_t p4 = (static_cast<size_t>(br) * static_cast<size_t>(cols) + static_cast<size_t>(bc)) * 4;
                    float f = (1.25f - dist) * 0.055f;
                    backdrop[p4 + 0] = clamp_u8(backdrop[p4 + 0] / 255.0f + cr * f);
                    backdrop[p4 + 1] = clamp_u8(backdrop[p4 + 1] / 255.0f + cg * f);
                    backdrop[p4 + 2] = clamp_u8(backdrop[p4 + 2] / 255.0f + cb * f);
                }
            }
        }

        if (!ac.on_ground && ac.gs_kt > 35.0f) {
            int oct = static_cast<int>(std::lround(std::fmod(ac.track_deg + 360.0f, 360.0f) / 45.0f)) & 7;
            int hc = cc + dir_dc[oct];
            int hr = rr + dir_dr[oct];
            if (hc >= 0 && hr >= 0 && hc < cols && hr < rows) {
                plot_dyn(hc, hr, dir_ch[oct], cr * 0.90f, cg * 0.90f, cb * 0.90f,
                         cr * 0.55f, cg * 0.55f, cb * 0.55f);
                flight_occ[static_cast<size_t>(hr) * static_cast<size_t>(cols) + static_cast<size_t>(hc)] = 1;
            }
        }
    }

    // Pass C: Collision-free flight labels
    if (show_labels) {
        for (size_t ai = 0; ai < aircraft_.size(); ai++) {
            if (!placed[ai].visible) continue;
            const auto &ac = aircraft_[ai];
            int cc = placed[ai].col;
            int rr = placed[ai].row;
            float lr = placed[ai].r * 0.86f + 0.14f;
            float lg = placed[ai].g * 0.86f + 0.14f;
            float lb = placed[ai].b * 0.86f + 0.14f;

            char tag_route[56] = {};
            char tag_short[40] = {};
            char trend = (ac.vrate_fpm > 250.0f) ? '^' : ((ac.vrate_fpm < -250.0f) ? 'v' : '\0');
            std::string route_part;
            if (!ac.origin.empty() && !ac.dest.empty()) route_part = ac.origin + ">" + ac.dest;
            else if (!ac.dest.empty()) route_part = ">" + ac.dest;
            else if (!ac.origin.empty()) route_part = ac.origin + ">";

            if (ac.on_ground) {
                std::snprintf(tag_short, sizeof(tag_short), "%s GND", ac.callsign.c_str());
                if (!route_part.empty()) {
                    std::snprintf(tag_route, sizeof(tag_route), "%s %s GND", ac.callsign.c_str(), route_part.c_str());
                }
            } else {
                int fl = std::clamp(static_cast<int>(std::lround(ac.alt_ft / 100.0f)), 0, 999);
                if (cam.span_lat < 0.14 && !ac.type_code.empty()) {
                    if (trend) std::snprintf(tag_short, sizeof(tag_short), "%s %s %03d%c", ac.callsign.c_str(), ac.type_code.c_str(), fl, trend);
                    else std::snprintf(tag_short, sizeof(tag_short), "%s %s %03d", ac.callsign.c_str(), ac.type_code.c_str(), fl);
                } else {
                    if (trend) std::snprintf(tag_short, sizeof(tag_short), "%s %03d%c", ac.callsign.c_str(), fl, trend);
                    else std::snprintf(tag_short, sizeof(tag_short), "%s %03d", ac.callsign.c_str(), fl);
                }
                if (!route_part.empty()) {
                    if (trend) std::snprintf(tag_route, sizeof(tag_route), "%s %s %03d%c", ac.callsign.c_str(), route_part.c_str(), fl, trend);
                    else std::snprintf(tag_route, sizeof(tag_route), "%s %s %03d", ac.callsign.c_str(), route_part.c_str(), fl);
                }
            }

            auto try_place_tag = [&](const char *tstr) -> bool {
                int len = static_cast<int>(std::strlen(tstr));
                if (len == 0) return false;
                const int cand_c[6] = {cc + 3, cc + 3, cc - len - 2, cc + 3, cc - len - 2, cc - len - 2};
                const int cand_r[6] = {rr, rr - 1, rr, rr + 1, rr - 1, rr + 1};

                for (int ci = 0; ci < 6; ci++) {
                    int sc = cand_c[ci];
                    int sr = cand_r[ci];
                    if (sc < 1 || sc + len >= cols - 1 || sr < 2 || sr >= rows - 1) continue;
                    bool clash = false;
                    for (int tc = sc - 1; tc <= sc + len && !clash; tc++) {
                        if (flight_occ[static_cast<size_t>(sr) * static_cast<size_t>(cols) + static_cast<size_t>(tc)]) {
                            clash = true;
                        }
                    }
                    if (clash) continue;

                    if (sc - 1 >= 0 && !flight_occ[static_cast<size_t>(sr) * static_cast<size_t>(cols) + static_cast<size_t>(sc - 1)]) {
                        plot_dyn(sc - 1, sr, ' ', 0, 0, 0, 0, 0, 0);
                    }
                    if (sc + len < cols && !flight_occ[static_cast<size_t>(sr) * static_cast<size_t>(cols) + static_cast<size_t>(sc + len)]) {
                        plot_dyn(sc + len, sr, ' ', 0, 0, 0, 0, 0, 0);
                    }

                    for (int k = 0; k < len; k++) {
                        int tc = sc + k;
                        flight_occ[static_cast<size_t>(sr) * static_cast<size_t>(cols) + static_cast<size_t>(tc)] = 1;
                        if (tstr[k] == ' ') {
                            plot_dyn(tc, sr, ' ', 0, 0, 0, 0, 0, 0);
                        } else {
                            plot_dyn(tc, sr, tstr[k], lr, lg, lb,
                                     placed[ai].r * 0.36f, placed[ai].g * 0.36f, placed[ai].b * 0.36f);
                        }
                    }
                    return true;
                }
                return false;
            };

            if (tag_route[0] == '\0' || !try_place_tag(tag_route)) {
                try_place_tag(tag_short);
            }
        }
    }

    // 2-pass separable box blur for luminous soft halo (radius 2 in X, 1 in Y)
    auto blur_pass = [&](const std::vector<float> &src, std::vector<float> &dst) {
        // Horizontal radius 2
        for (int r = 0; r < rows; r++) {
            for (int c = 0; c < cols; c++) {
                float sr = 0, sg = 0, sb = 0;
                for (int dc = -2; dc <= 2; dc++) {
                    int cc = std::clamp(c + dc, 0, cols - 1);
                    size_t idx = (static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(cc)) * 3;
                    sr += src[idx + 0];
                    sg += src[idx + 1];
                    sb += src[idx + 2];
                }
                size_t out = (static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c)) * 3;
                dst[out + 0] = sr * 0.2f;
                dst[out + 1] = sg * 0.2f;
                dst[out + 2] = sb * 0.2f;
            }
        }
    };
    auto blur_vert = [&](const std::vector<float> &src, std::vector<float> &dst) {
        for (int r = 0; r < rows; r++) {
            for (int c = 0; c < cols; c++) {
                float sr = 0, sg = 0, sb = 0;
                for (int dr = -1; dr <= 1; dr++) {
                    int rr = std::clamp(r + dr, 0, rows - 1);
                    size_t idx = (static_cast<size_t>(rr) * static_cast<size_t>(cols) + static_cast<size_t>(c)) * 3;
                    sr += src[idx + 0];
                    sg += src[idx + 1];
                    sb += src[idx + 2];
                }
                size_t out = (static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c)) * 3;
                dst[out + 0] = sr / 3.0f;
                dst[out + 1] = sg / 3.0f;
                dst[out + 2] = sb / 3.0f;
            }
        }
    };

    blur_pass(blur_a_, blur_b_);
    blur_vert(blur_b_, blur_a_);
    blur_pass(blur_a_, blur_b_);
    blur_vert(blur_b_, blur_a_);

    for (size_t i = 0; i < n; i++) {
        size_t p4 = i * 4;
        size_t p3 = i * 3;
        // Boost blurred halo slightly so edges have a rich ambient bloom like ascii-reef
        glow[p4 + 0] = clamp_u8(blur_a_[p3 + 0] * 1.45f);
        glow[p4 + 1] = clamp_u8(blur_a_[p3 + 1] * 1.45f);
        glow[p4 + 2] = clamp_u8(blur_a_[p3 + 2] * 1.45f);
        glow[p4 + 3] = 255;
    }

    if (show_hud) {
        int gig_cnt = 0, sdu_cnt = 0;
        for (const auto &ac : aircraft_) {
            if (ac.phase == FlightPhase::GIG_APP || ac.phase == FlightPhase::GIG_DEP ||
                (ac.on_ground && (ac.origin == "GIG" || ac.dest == "GIG" || ac.origin == "SBGL" || ac.dest == "SBGL"))) {
                gig_cnt++;
            } else if (ac.phase == FlightPhase::SDU_APP || ac.phase == FlightPhase::SDU_DEP ||
                       (ac.on_ground && (ac.origin == "SDU" || ac.dest == "SDU" || ac.origin == "SBRJ" || ac.dest == "SBRJ"))) {
                sdu_cnt++;
            }
        }
        std::string src_str;
        auto add_src = [&](const std::string &s) {
            if (!src_str.empty()) src_str += "+";
            src_str += s;
        };
        if (feed_stats_.demo_mode) {
            src_str = "demo";
        } else {
            if (feed_stats_.fr24_ok) add_src("fr24");
            if (feed_stats_.adsbfi_ok) add_src(feed_stats_.adsbfi_source);
            if (feed_stats_.opensky_ok) add_src("opensky");
            if (src_str.empty()) src_str = "connecting...";
        }
        int total_min = static_cast<int>(std::floor(cur_hr * 60.0f + 0.5f)) % (24 * 60);
        if (total_min < 0) total_min += 24 * 60;
        int hh = total_min / 60;
        int mm = total_min % 60;
        std::snprintf(hud_line, sizeof(hud_line),
                      "%-3s %02d:%02d  %d ac  gig %d  sdu %d  %s  %.0f fps",
                      geo::scene_name(kind),
                      hh, mm,
                      static_cast<int>(aircraft_.size()),
                      gig_cnt,
                      sdu_cnt,
                      src_str.c_str(),
                      static_cast<double>(fps));
    } else {
        hud_line[0] = '\0';
    }
}

std::string RioScene::to_text() const {
    std::string out;
    out.reserve(static_cast<size_t>(rows) * static_cast<size_t>(cols + 1));
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            size_t idx = (static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c)) * 4;
            uint8_t gi = cells[idx + 3];
            out.push_back((gi > 0 && gi < 95) ? static_cast<char>(32 + gi) : ' ');
        }
        out.push_back('\n');
    }
    return out;
}
