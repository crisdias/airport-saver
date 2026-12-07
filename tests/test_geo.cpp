#include "geo.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

int main() {
    // 1. GIG <-> SDU distance (~7.4 - 7.8 NM)
    double dist = geo::haversine_nm(-22.8099, -43.2506, -22.9105, -43.1631);
    assert(dist > 7.0 && dist < 8.5);

    // 2. Bearing from GIG to SDU is roughly SE (~140 deg)
    double brg = geo::bearing_deg(-22.8099, -43.2506, -22.9105, -43.1631);
    assert(brg > 130.0 && brg < 150.0);

    // 3. Projection aspect ratio check: 1 NM north vs 1 NM east should occupy equal pixel distance
    // (1 row = 2 cols in pixels when cell_aspect = 2.0)
    auto cam = geo::camera_for_scene(geo::SceneKind::RIO);
    int cols = 200, rows = 60;
    auto c0 = geo::latlon_to_grid(cam.center_lat, cam.center_lon, cam, cols, rows, 2.0);
    auto p_n = geo::dead_reckon(cam.center_lat, cam.center_lon, 3600.0, 0.0, 1.0);   // 1 NM north
    auto p_e = geo::dead_reckon(cam.center_lat, cam.center_lon, 3600.0, 90.0, 1.0);  // 1 NM east
    auto gn = geo::latlon_to_grid(p_n.lat, p_n.lon, cam, cols, rows, 2.0);
    auto ge = geo::latlon_to_grid(p_e.lat, p_e.lon, cam, cols, rows, 2.0);
    double d_px_n = std::fabs(gn.row - c0.row) * 2.0;
    double d_px_e = std::fabs(ge.col - c0.col) * 1.0;
    assert(std::fabs(d_px_n - d_px_e) / d_px_n < 0.02);

    // 4. Round-trip latlon -> grid -> latlon
    auto back = geo::grid_to_latlon(ge.col, ge.row, cam, cols, rows, 2.0);
    assert(std::fabs(back.lat - p_e.lat) < 1e-6);
    assert(std::fabs(back.lon - p_e.lon) < 1e-6);

    std::printf("test_geo: all assertions passed (GIG-SDU=%.2f NM, brg=%.1f deg)\n", dist, brg);
    return 0;
}
