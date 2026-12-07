#pragma once

#include <string>

namespace geo {

enum class SceneKind {
    RIO,
    TMA,
    GIG,
    SDU,
};

struct Camera {
    double center_lat = -22.885;
    double center_lon = -43.200;
    double span_lat = 0.34;
};

struct GridPt {
    float col = 0.0f;
    float row = 0.0f;
};

struct LatLon {
    double lat = 0.0;
    double lon = 0.0;
};

Camera camera_for_scene(SceneKind kind);
const char *scene_name(SceneKind kind);
bool parse_scene(const std::string &name, SceneKind &out);

GridPt latlon_to_grid(double lat, double lon, const Camera &cam, int cols, int rows, double cell_aspect = 2.0);
LatLon grid_to_latlon(double col, double row, const Camera &cam, int cols, int rows, double cell_aspect = 2.0);

double haversine_nm(double lat1, double lon1, double lat2, double lon2);
double bearing_deg(double lat1, double lon1, double lat2, double lon2);
LatLon dead_reckon(double lat, double lon, double gs_kt, double track_deg, double dt_sec);

} // namespace geo
