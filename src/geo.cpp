#include "geo.hpp"

#include <cmath>

namespace geo {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kEarthRadiusNm = 3440.065;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kRadToDeg = 180.0 / kPi;
} // namespace

Camera camera_for_scene(SceneKind kind) {
    switch (kind) {
        case SceneKind::RIO:
            return {-22.848, -43.210, 0.54};
        case SceneKind::TMA:
            return {-22.870, -43.260, 0.86};
        case SceneKind::GIG:
            return {-22.808, -43.246, 0.085};
        case SceneKind::SDU:
            return {-22.912, -43.164, 0.075};
    }
    return {-22.848, -43.210, 0.54};
}

const char *scene_name(SceneKind kind) {
    switch (kind) {
        case SceneKind::RIO: return "rio";
        case SceneKind::TMA: return "tma";
        case SceneKind::GIG: return "gig";
        case SceneKind::SDU: return "sdu";
    }
    return "rio";
}

bool parse_scene(const std::string &name, SceneKind &out) {
    if (name == "rio") { out = SceneKind::RIO; return true; }
    if (name == "tma") { out = SceneKind::TMA; return true; }
    if (name == "gig") { out = SceneKind::GIG; return true; }
    if (name == "sdu") { out = SceneKind::SDU; return true; }
    return false;
}

GridPt latlon_to_grid(double lat, double lon, const Camera &cam, int cols, int rows, double cell_aspect) {
    double cos_lat = std::cos(cam.center_lat * kDegToRad);
    double deg_per_row = cam.span_lat / static_cast<double>(rows);
    // 1 column is narrower than 1 row by cell_aspect (typically 2.0), so
    // equal physical pixel distance requires dividing by cell_aspect.
    double deg_lat_per_col = deg_per_row / cell_aspect;
    double deg_lon_per_col = deg_lat_per_col / cos_lat;

    double col = (cols * 0.5) + (lon - cam.center_lon) / deg_lon_per_col;
    double row = (rows * 0.5) - (lat - cam.center_lat) / deg_per_row;
    return {static_cast<float>(col), static_cast<float>(row)};
}

LatLon grid_to_latlon(double col, double row, const Camera &cam, int cols, int rows, double cell_aspect) {
    double cos_lat = std::cos(cam.center_lat * kDegToRad);
    double deg_per_row = cam.span_lat / static_cast<double>(rows);
    double deg_lat_per_col = deg_per_row / cell_aspect;
    double deg_lon_per_col = deg_lat_per_col / cos_lat;

    double lon = cam.center_lon + (col - cols * 0.5) * deg_lon_per_col;
    double lat = cam.center_lat - (row - rows * 0.5) * deg_per_row;
    return {lat, lon};
}

double haversine_nm(double lat1, double lon1, double lat2, double lon2) {
    double dlat = (lat2 - lat1) * kDegToRad;
    double dlon = (lon2 - lon1) * kDegToRad;
    double a = std::sin(dlat * 0.5) * std::sin(dlat * 0.5) +
               std::cos(lat1 * kDegToRad) * std::cos(lat2 * kDegToRad) *
               std::sin(dlon * 0.5) * std::sin(dlon * 0.5);
    double c = 2.0 * std::atan2(std::sqrt(a), std::sqrt(1.0 - a));
    return kEarthRadiusNm * c;
}

double bearing_deg(double lat1, double lon1, double lat2, double lon2) {
    double phi1 = lat1 * kDegToRad;
    double phi2 = lat2 * kDegToRad;
    double dlon = (lon2 - lon1) * kDegToRad;
    double y = std::sin(dlon) * std::cos(phi2);
    double x = std::cos(phi1) * std::sin(phi2) - std::sin(phi1) * std::cos(phi2) * std::cos(dlon);
    double b = std::atan2(y, x) * kRadToDeg;
    return std::fmod(b + 360.0, 360.0);
}

LatLon dead_reckon(double lat, double lon, double gs_kt, double track_deg, double dt_sec) {
    if (dt_sec == 0.0 || gs_kt <= 0.0) return {lat, lon};
    double dist_nm = gs_kt * (dt_sec / 3600.0);
    double ang = dist_nm / kEarthRadiusNm;
    double brng = track_deg * kDegToRad;
    double phi1 = lat * kDegToRad;
    double lam1 = lon * kDegToRad;

    double sin_phi2 = std::sin(phi1) * std::cos(ang) + std::cos(phi1) * std::sin(ang) * std::cos(brng);
    double phi2 = std::asin(sin_phi2);
    double lam2 = lam1 + std::atan2(std::sin(brng) * std::sin(ang) * std::cos(phi1),
                                    std::cos(ang) - std::sin(phi1) * sin_phi2);
    return {phi2 * kRadToDeg, lam2 * kRadToDeg};
}

} // namespace geo
