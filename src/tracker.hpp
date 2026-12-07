#pragma once

#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct TrackSample {
    double lat = 0.0;
    double lon = 0.0;
    float alt_ft = 0.0f;
    double ts = 0.0;
};

enum class FlightPhase {
    UNKNOWN = 0,
    GROUND,
    GIG_APP,
    GIG_DEP,
    SDU_APP,
    SDU_DEP,
    TMA,
    CRUISE,
};

struct AircraftReport {
    std::string icao24;
    std::string callsign;
    std::string type_code;
    std::string registration;
    std::string squawk;
    std::string origin;
    std::string dest;
    double lat = 0.0;
    double lon = 0.0;
    float alt_ft = 0.0f;
    bool has_alt = false;
    bool on_ground = false;
    float gs_kt = 0.0f;
    float track_deg = 0.0f;
    float vrate_fpm = 0.0f;
    double contact_time = 0.0;
    std::string source;
};

struct AircraftView {
    std::string icao24;
    std::string callsign;
    std::string type_code;
    std::string registration;
    std::string squawk;
    std::string origin;
    std::string dest;
    double lat = 0.0;
    double lon = 0.0;
    float alt_ft = 0.0f;
    bool on_ground = false;
    float gs_kt = 0.0f;
    float track_deg = 0.0f;
    float vrate_fpm = 0.0f;
    FlightPhase phase = FlightPhase::UNKNOWN;
    double dist_gig_nm = 0.0;
    double dist_sdu_nm = 0.0;
    double age_sec = 0.0;
    std::string source;
    std::vector<TrackSample> trail;
};

struct GhostTrail {
    std::vector<TrackSample> pts;
    FlightPhase phase = FlightPhase::TMA;
    double last_seen = 0.0;
};

struct FeedStats {
    bool fr24_ok = false;
    int fr24_count = 0;
    bool adsbfi_ok = false;
    int adsbfi_count = 0;
    std::string adsbfi_source;
    bool opensky_ok = false;
    int opensky_count = 0;
    int opensky_remaining = -1;
    int opensky_backoff_sec = 0;
    bool demo_mode = false;
    int total_active = 0;
};

FlightPhase classify_phase(double lat, double lon, float alt_ft, bool on_ground,
                           float gs_kt, float track_deg, float vrate_fpm,
                           double *out_dist_gig_nm = nullptr, double *out_dist_sdu_nm = nullptr,
                           const std::string &origin = "", const std::string &dest = "");

class AircraftTracker {
public:
    void ingest(const std::vector<AircraftReport> &reports, double now);
    std::vector<AircraftView> snapshot(double now);
    std::vector<GhostTrail> ghost_trails(double now);

    void set_fr24_status(bool ok, int count);
    void set_adsbfi_status(bool ok, int count, const std::string &src);
    void set_opensky_status(bool ok, int count, int remaining, int backoff_sec);
    FeedStats stats() const;

private:
    struct Entry {
        AircraftReport latest;
        std::vector<TrackSample> trail;
        double smooth_dlat = 0.0;
        double smooth_dlon = 0.0;
        double smooth_t0 = 0.0;
    };

    mutable std::mutex mu_;
    std::unordered_map<std::string, Entry> entries_;
    std::vector<GhostTrail> ghosts_;
    FeedStats stats_;

    static void extrapolate_entry(const Entry &e, double now, double &out_lat, double &out_lon, float &out_alt);
};
