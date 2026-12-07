#include "feeds.hpp"
#include "geo.hpp"
#include "json_mini.hpp"
#include "tracker.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

int main() {
    // 1. Mini JSON parser tests
    {
        json_mini::JsonValue v;
        bool ok = json_mini::parse_json(R"({"a": 42.5, "b": "hi\n", "c": [true, null, false]})", v);
        assert(ok && v.is_object());
        assert(std::fabs(v.get("a")->as_number() - 42.5) < 1e-9);
        assert(v.get("b")->as_string() == "hi\n");
        const auto *arr = v.get("c")->as_array();
        assert(arr && arr->size() == 3);
        assert((*arr)[0].as_bool() == true);
        assert((*arr)[1].is_null());
        assert((*arr)[2].as_bool() == false);
    }

    // 2. adsb.fi JSON parser (including alt_baro == "ground" and seen_pos)
    {
        const std::string body = R"({
            "ac": [
                {"hex": "E48CE6", "flight": "TAM3786 ", "t": "A319", "r": "PR-MYL",
                 "lat": -22.888, "lon": -43.164, "alt_baro": 450, "gs": 135.0,
                 "track": 195.0, "baro_rate": -640, "squawk": "3214", "seen_pos": 1.5},
                {"hex": "e49000", "flight": "GLO1001", "lat": -22.810, "lon": -43.250,
                 "alt_baro": "ground", "gs": 12.0, "track": 100.0, "seen_pos": 0.5}
            ]
        })";
        auto reps = parse_adsbfi_json(body, 1000.0, "adsb.fi");
        assert(reps.size() == 2);
        assert(reps[0].callsign == "TAM3786");
        assert(reps[0].type_code == "A319");
        assert(reps[0].registration == "PR-MYL");
        assert(std::fabs(reps[0].alt_ft - 450.0f) < 1e-3f);
        assert(std::fabs(reps[0].contact_time - 998.5) < 1e-6);
        assert(reps[1].on_ground == true);
        assert(reps[1].alt_ft == 0.0f);
    }

    // 3. OpenSky JSON parser (metric -> aviation units)
    {
        const std::string body = R"({
            "time": 1700000100,
            "states": [
                ["e48ce6", "TAM3786 ", "Brazil", 1700000098, 1700000099,
                 -43.164, -22.888, 150.0, false, 70.0, 196.0, -3.5, null, 160.0, "3214", false, 0]
            ]
        })";
        auto reps = parse_opensky_json(body, 1000.0);
        assert(reps.size() == 1);
        assert(reps[0].icao24 == "e48ce6");
        assert(reps[0].callsign == "TAM3786");
        assert(std::fabs(reps[0].alt_ft - 150.0f * 3.28084f) < 1.0f);
        assert(std::fabs(reps[0].gs_kt - 70.0f * 1.94384f) < 0.5f);
        assert(std::fabs(reps[0].vrate_fpm - (-3.5f * 196.8504f)) < 2.0f);
        assert(std::fabs(reps[0].contact_time - 999.0) < 1e-6);
    }

    // 4. FR24 feed.js parser (origin, dest, on_ground, vrate, callsign fallback)
    {
        const std::string body = R"({
            "full_count": 1234,
            "version": 4,
            "384a1": ["E49A96", -22.8677, -43.2067, 160, 1450, 135, "3211", "T-SBRJ",
                      "E295", "PR-PJN", 1700000095, "VCP", "SDU", "AD4311", 0, -640, "AZU4311", 0],
            "384a2": ["E49522", -22.8141, -43.2549, 100, 0, 20, "", "T-SBGL",
                      "B38M", "PR-XMA", 1700000098, "GIG", "CNF", "G32082", 1, 0, "", 0]
        })";
        auto reps = parse_fr24_json(body, 1000.0, 1700000100.0);
        assert(reps.size() == 2);
        bool found_azu = false, found_glo = false;
        for (const auto &r : reps) {
            if (r.icao24 == "E49A96") {
                found_azu = true;
                assert(r.callsign == "AZU4311");
                assert(r.origin == "VCP" && r.dest == "SDU");
                assert(r.type_code == "E295" && r.registration == "PR-PJN");
                assert(std::fabs(r.contact_time - 995.0) < 1e-6);
                assert(!r.on_ground && r.vrate_fpm == -640.0f);
            } else if (r.icao24 == "E49522") {
                found_glo = true;
                assert(r.callsign == "G32082"); // fallback to flight number [13]
                assert(r.origin == "GIG" && r.dest == "CNF");
                assert(r.on_ground && r.alt_ft == 0.0f);
            }
        }
        assert(found_azu && found_glo);
    }

    // 5. Multi-feed merge + route-based phase classification + ghost trails
    {
        AircraftTracker tracker;
        const std::string fr = R"({
            "k1": ["E48CE6", -22.850, -43.150, 195, 1600, 140, "", "T-SBRJ",
                   "A319", "PR-MYL", 1700000090, "CGH", "SDU", "LA3786", 0, -600, "TAM3786", 0]
        })";
        const std::string os1 = R"({
            "time": 1700000100,
            "states": [
                ["e48ce6", "TAM3786 ", "Brazil", 1700000095, 1700000095,
                 -43.155, -22.865, 350.0, false, 72.0, 198.0, -3.3, null, 350.0, "3214", false, 0]
            ]
        })";
        const std::string os2 = R"({
            "time": 1700000105,
            "states": [
                ["e48ce6", "TAM3786 ", "Brazil", 1700000105, 1700000105,
                 -43.162, -22.885, 250.0, false, 72.0, 198.0, -3.3, null, 250.0, "3214", false, 0]
            ]
        })";
        tracker.ingest(parse_fr24_json(fr, 1000.0, 1700000100.0), 1000.0);
        tracker.ingest(parse_opensky_json(os1, 1005.0), 1005.0);
        tracker.ingest(parse_opensky_json(os2, 1010.0), 1010.0);

        auto snap = tracker.snapshot(1012.0);
        assert(snap.size() == 1);
        assert(snap[0].origin == "CGH" && snap[0].dest == "SDU"); // preserved from FR24
        assert(snap[0].type_code == "A319");
        assert(snap[0].phase == FlightPhase::SDU_APP);
        assert(snap[0].trail.size() == 3);

        // Expire after >90s -> moves into ghost_trails (kept for 360s)
        auto expired = tracker.snapshot(1110.0);
        assert(expired.empty());
        auto ghosts = tracker.ghost_trails(1200.0);
        assert(ghosts.size() == 1);
        assert(ghosts[0].pts.size() == 3);
        assert(tracker.ghost_trails(1500.0).empty()); // expired after 360s
    }

    // 6. Route-aware phase classification checks
    {
        assert(classify_phase(-22.600, -43.800, 12000.0f, false, 300.0f, 120.0f, -1200.0f,
                              nullptr, nullptr, "BSB", "GIG") == FlightPhase::GIG_APP);
        assert(classify_phase(-22.950, -43.300, 11000.0f, false, 310.0f, 245.0f, 1800.0f,
                              nullptr, nullptr, "SDU", "CGH") == FlightPhase::SDU_DEP);
        assert(classify_phase(-23.050, -43.400, 35000.0f, false, 510.0f, 48.0f, 0.0f,
                              nullptr, nullptr, "GRU", "MAD") == FlightPhase::CRUISE);
    }

    // 7. Demo traffic determinism
    {
        DemoTraffic d(7);
        auto a = d.snapshot(20.0);
        auto b = d.snapshot(20.0);
        assert(a.size() == 10);
        assert(a[0].origin == "CGH" || !a[0].origin.empty());
        assert(a[0].callsign == b[0].callsign);
        assert(std::fabs(a[0].lat - b[0].lat) < 1e-9);
    }

    std::printf("test_tracker: all assertions passed\n");
    return 0;
}
