#include "tracker.hpp"
#include "geo.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace {

constexpr double kGigLat = -22.8099;
constexpr double kGigLon = -43.2506;
constexpr double kSduLat = -22.9105;
constexpr double kSduLon = -43.1631;

constexpr double kExpirySec = 90.0;
constexpr double kGhostExpirySec = 360.0;
constexpr size_t kMaxGhosts = 30;
constexpr double kMaxExtrapSec = 35.0;
constexpr size_t kMaxTrailPts = 120;

std::string to_lower(std::string s) {
    for (char &ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

double angle_diff_deg(double a, double b) {
    double d = std::fmod(a - b + 540.0, 360.0) - 180.0;
    return std::fabs(d);
}

bool is_gig_code(const std::string &c) { return c == "GIG" || c == "SBGL"; }
bool is_sdu_code(const std::string &c) { return c == "SDU" || c == "SBRJ"; }

} // namespace

FlightPhase classify_phase(double lat, double lon, float alt_ft, bool on_ground,
                           float gs_kt, float track_deg, float vrate_fpm,
                           double *out_dist_gig_nm, double *out_dist_sdu_nm,
                           const std::string &origin, const std::string &dest) {
    double dgig = geo::haversine_nm(lat, lon, kGigLat, kGigLon);
    double dsdu = geo::haversine_nm(lat, lon, kSduLat, kSduLon);
    if (out_dist_gig_nm) *out_dist_gig_nm = dgig;
    if (out_dist_sdu_nm) *out_dist_sdu_nm = dsdu;

    if (on_ground) return FlightPhase::GROUND;

    if (is_gig_code(dest) && (alt_ft < 18000.0f || dgig <= 45.0)) return FlightPhase::GIG_APP;
    if (is_gig_code(origin) && (alt_ft < 18000.0f || dgig <= 45.0)) return FlightPhase::GIG_DEP;
    if (is_sdu_code(dest) && (alt_ft < 18000.0f || dsdu <= 45.0)) return FlightPhase::SDU_APP;
    if (is_sdu_code(origin) && (alt_ft < 18000.0f || dsdu <= 45.0)) return FlightPhase::SDU_DEP;

    if (alt_ft >= 18000.0f) return FlightPhase::CRUISE;

    auto check_airport = [&](double ap_lat, double ap_lon, double dist_nm, double max_dist, float max_alt,
                             FlightPhase app_p, FlightPhase dep_p) -> FlightPhase {
        if (dist_nm > max_dist || alt_ft > max_alt) return FlightPhase::UNKNOWN;
        if (vrate_fpm < -250.0f) return app_p;
        if (vrate_fpm > 250.0f) return dep_p;
        if (gs_kt > 40.0f) {
            double to_ap = geo::bearing_deg(lat, lon, ap_lat, ap_lon);
            double from_ap = std::fmod(to_ap + 180.0, 360.0);
            if (angle_diff_deg(track_deg, to_ap) <= 45.0) return app_p;
            if (angle_diff_deg(track_deg, from_ap) <= 55.0) return dep_p;
        }
        if (dist_nm <= 4.0 && alt_ft <= 2500.0f) return app_p;
        return FlightPhase::UNKNOWN;
    };

    if (dsdu < dgig) {
        FlightPhase p = check_airport(kSduLat, kSduLon, dsdu, 12.0, 7500.0f,
                                      FlightPhase::SDU_APP, FlightPhase::SDU_DEP);
        if (p != FlightPhase::UNKNOWN) return p;
        p = check_airport(kGigLat, kGigLon, dgig, 14.0, 9500.0f,
                          FlightPhase::GIG_APP, FlightPhase::GIG_DEP);
        if (p != FlightPhase::UNKNOWN) return p;
    } else {
        FlightPhase p = check_airport(kGigLat, kGigLon, dgig, 14.0, 9500.0f,
                          FlightPhase::GIG_APP, FlightPhase::GIG_DEP);
        if (p != FlightPhase::UNKNOWN) return p;
        p = check_airport(kSduLat, kSduLon, dsdu, 12.0, 7500.0f,
                          FlightPhase::SDU_APP, FlightPhase::SDU_DEP);
        if (p != FlightPhase::UNKNOWN) return p;
    }

    return FlightPhase::TMA;
}

void AircraftTracker::extrapolate_entry(const Entry &e, double now,
                                        double &out_lat, double &out_lon, float &out_alt) {
    double dt = std::clamp(now - e.latest.contact_time, 0.0, kMaxExtrapSec);
    if (!e.latest.on_ground && e.latest.gs_kt > 15.0f && dt > 0.0) {
        auto pos = geo::dead_reckon(e.latest.lat, e.latest.lon, e.latest.gs_kt, e.latest.track_deg, dt);
        out_lat = pos.lat;
        out_lon = pos.lon;
    } else {
        out_lat = e.latest.lat;
        out_lon = e.latest.lon;
    }
    double sdt = std::max(0.0, now - e.smooth_t0);
    double decay = std::exp(-sdt / 0.5);
    out_lat += e.smooth_dlat * decay;
    out_lon += e.smooth_dlon * decay;

    out_alt = e.latest.alt_ft;
    if (!e.latest.on_ground && std::fabs(e.latest.vrate_fpm) > 30.0f) {
        out_alt = std::max(0.0f, e.latest.alt_ft + e.latest.vrate_fpm * static_cast<float>(dt / 60.0));
    }
}

void AircraftTracker::ingest(const std::vector<AircraftReport> &reports, double now) {
    std::lock_guard<std::mutex> lock(mu_);
    for (const auto &raw : reports) {
        std::string key = to_lower(raw.icao24);
        if (key.empty() || !std::isfinite(raw.lat) || !std::isfinite(raw.lon)) continue;
        if (raw.lat < -90.0 || raw.lat > 90.0 || raw.lon < -180.0 || raw.lon > 180.0) continue;

        auto it = entries_.find(key);
        if (it == entries_.end()) {
            Entry e;
            e.latest = raw;
            e.latest.icao24 = key;
            e.smooth_t0 = now;
            e.trail.push_back({raw.lat, raw.lon, raw.alt_ft, raw.contact_time});
            entries_.emplace(key, std::move(e));
            continue;
        }

        Entry &e = it->second;
        if (!raw.callsign.empty()) e.latest.callsign = raw.callsign;
        if (!raw.type_code.empty()) e.latest.type_code = raw.type_code;
        if (!raw.registration.empty()) e.latest.registration = raw.registration;
        if (!raw.squawk.empty()) e.latest.squawk = raw.squawk;
        if (!raw.origin.empty()) e.latest.origin = raw.origin;
        if (!raw.dest.empty()) e.latest.dest = raw.dest;

        if (raw.contact_time >= e.latest.contact_time - 1.0) {
            double prev_lat = 0.0, prev_lon = 0.0;
            float prev_alt = 0.0f;
            extrapolate_entry(e, now, prev_lat, prev_lon, prev_alt);

            e.latest.lat = raw.lat;
            e.latest.lon = raw.lon;
            if (raw.has_alt || !e.latest.has_alt) {
                e.latest.alt_ft = raw.alt_ft;
                e.latest.has_alt = raw.has_alt;
            }
            e.latest.on_ground = raw.on_ground;
            if (raw.gs_kt > 0.0f || raw.on_ground) e.latest.gs_kt = raw.gs_kt;
            e.latest.track_deg = raw.track_deg;
            if (raw.vrate_fpm != 0.0f || raw.source == "adsb.fi" || raw.source == "adsb.lol" || raw.source == "fr24") {
                e.latest.vrate_fpm = raw.vrate_fpm;
            }
            e.latest.contact_time = raw.contact_time;
            if (!raw.source.empty()) e.latest.source = raw.source;

            double next_lat = 0.0, next_lon = 0.0;
            float next_alt = 0.0f;
            e.smooth_dlat = 0.0;
            e.smooth_dlon = 0.0;
            extrapolate_entry(e, now, next_lat, next_lon, next_alt);
            double dlat = prev_lat - next_lat;
            double dlon = prev_lon - next_lon;
            if (std::fabs(dlat) < 0.08 && std::fabs(dlon) < 0.08) {
                e.smooth_dlat = dlat;
                e.smooth_dlon = dlon;
                e.smooth_t0 = now;
            }

            if (e.trail.empty()) {
                e.trail.push_back({raw.lat, raw.lon, raw.alt_ft, raw.contact_time});
            } else {
                const auto &last_pt = e.trail.back();
                double d_nm = geo::haversine_nm(last_pt.lat, last_pt.lon, raw.lat, raw.lon);
                if (d_nm >= 0.08 || (raw.contact_time - last_pt.ts) >= 3.0) {
                    e.trail.push_back({raw.lat, raw.lon, raw.alt_ft, raw.contact_time});
                    if (e.trail.size() > kMaxTrailPts) {
                        e.trail.erase(e.trail.begin());
                    }
                }
            }
        }
    }
}

std::vector<AircraftView> AircraftTracker::snapshot(double now) {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<AircraftView> out;
    out.reserve(entries_.size());

    for (auto it = entries_.begin(); it != entries_.end();) {
        double age = now - it->second.latest.contact_time;
        if (age > kExpirySec) {
            if (it->second.trail.size() >= 3) {
                const auto &lat_e = it->second.latest;
                GhostTrail g;
                g.pts = std::move(it->second.trail);
                g.last_seen = lat_e.contact_time;
                g.phase = classify_phase(lat_e.lat, lat_e.lon, lat_e.alt_ft, lat_e.on_ground,
                                         lat_e.gs_kt, lat_e.track_deg, lat_e.vrate_fpm,
                                         nullptr, nullptr, lat_e.origin, lat_e.dest);
                ghosts_.push_back(std::move(g));
                if (ghosts_.size() > kMaxGhosts) {
                    ghosts_.erase(ghosts_.begin());
                }
            }
            it = entries_.erase(it);
            continue;
        }
        const Entry &e = it->second;
        AircraftView v;
        v.icao24 = e.latest.icao24;
        v.callsign = e.latest.callsign.empty() ? e.latest.registration : e.latest.callsign;
        if (v.callsign.empty()) v.callsign = e.latest.icao24;
        v.type_code = e.latest.type_code;
        v.registration = e.latest.registration;
        v.squawk = e.latest.squawk;
        v.origin = e.latest.origin;
        v.dest = e.latest.dest;
        v.on_ground = e.latest.on_ground;
        v.gs_kt = e.latest.gs_kt;
        v.track_deg = e.latest.track_deg;
        v.vrate_fpm = e.latest.vrate_fpm;
        v.age_sec = std::max(0.0, age);
        v.source = e.latest.source;
        v.trail = e.trail;

        extrapolate_entry(e, now, v.lat, v.lon, v.alt_ft);
        v.phase = classify_phase(v.lat, v.lon, v.alt_ft, v.on_ground, v.gs_kt, v.track_deg,
                                 v.vrate_fpm, &v.dist_gig_nm, &v.dist_sdu_nm, v.origin, v.dest);
        out.push_back(std::move(v));
        ++it;
    }

    ghosts_.erase(
        std::remove_if(ghosts_.begin(), ghosts_.end(),
                       [now](const GhostTrail &g) { return (now - g.last_seen) > kGhostExpirySec; }),
        ghosts_.end());

    stats_.total_active = static_cast<int>(out.size());
    std::sort(out.begin(), out.end(), [](const AircraftView &a, const AircraftView &b) {
        return std::min(a.dist_gig_nm, a.dist_sdu_nm) < std::min(b.dist_gig_nm, b.dist_sdu_nm);
    });
    return out;
}

std::vector<GhostTrail> AircraftTracker::ghost_trails(double now) {
    std::lock_guard<std::mutex> lock(mu_);
    ghosts_.erase(
        std::remove_if(ghosts_.begin(), ghosts_.end(),
                       [now](const GhostTrail &g) { return (now - g.last_seen) > kGhostExpirySec; }),
        ghosts_.end());
    return ghosts_;
}

void AircraftTracker::set_fr24_status(bool ok, int count) {
    std::lock_guard<std::mutex> lock(mu_);
    stats_.fr24_ok = ok;
    stats_.fr24_count = count;
}

void AircraftTracker::set_adsbfi_status(bool ok, int count, const std::string &src) {
    std::lock_guard<std::mutex> lock(mu_);
    stats_.adsbfi_ok = ok;
    stats_.adsbfi_count = count;
    stats_.adsbfi_source = src;
}

void AircraftTracker::set_opensky_status(bool ok, int count, int remaining, int backoff_sec) {
    std::lock_guard<std::mutex> lock(mu_);
    stats_.opensky_ok = ok;
    stats_.opensky_count = count;
    if (remaining >= 0) stats_.opensky_remaining = remaining;
    stats_.opensky_backoff_sec = backoff_sec;
}

FeedStats AircraftTracker::stats() const {
    std::lock_guard<std::mutex> lock(mu_);
    return stats_;
}
