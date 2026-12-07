#include "feeds.hpp"
#include "geo.hpp"
#include "json_mini.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

constexpr double kPi = 3.14159265358979323846;

std::string trim_copy(const std::string &s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

struct HttpResponse {
    long status = 0;
    std::string body;
    int rate_remaining = -1;
    int retry_after = -1;
    bool ok = false;
};

size_t write_cb(char *ptr, size_t size, size_t nmemb, void *userdata) {
    auto *out = static_cast<std::string *>(userdata);
    size_t n = size * nmemb;
    if (out->size() + n > 4 * 1024 * 1024) return 0;
    out->append(ptr, n);
    return n;
}

size_t header_cb(char *buffer, size_t size, size_t nitems, void *userdata) {
    size_t n = size * nitems;
    auto *resp = static_cast<HttpResponse *>(userdata);
    std::string line(buffer, n);
    std::string lower = line;
    for (char &ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));

    auto parse_hdr_int = [&](const char *prefix) -> int {
        size_t plen = std::strlen(prefix);
        if (lower.rfind(prefix, 0) == 0) {
            return std::atoi(trim_copy(line.substr(plen)).c_str());
        }
        return -1;
    };

    int rem = parse_hdr_int("x-rate-limit-remaining:");
    if (rem >= 0) resp->rate_remaining = rem;
    int ret = parse_hdr_int("x-rate-limit-retry-after-seconds:");
    if (ret >= 0) resp->retry_after = ret;
    int ret2 = parse_hdr_int("retry-after:");
    if (ret2 >= 0 && resp->retry_after < 0) resp->retry_after = ret2;
    return n;
}

int progress_cb(void *clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    auto *stop = static_cast<std::atomic<bool> *>(clientp);
    return stop->load(std::memory_order_relaxed) ? 1 : 0;
}

HttpResponse http_request(const std::string &url,
                          const std::string &post_body,
                          const std::vector<std::string> &headers,
                          std::atomic<bool> &stop_flag,
                          const char *user_agent = "airport-saver/0.2") {
    HttpResponse resp;
    CURL *curl = curl_easy_init();
    if (!curl) return resp;

    struct curl_slist *hdr_list = nullptr;
    for (const auto &h : headers) {
        hdr_list = curl_slist_append(hdr_list, h.c_str());
    }

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_USERAGENT, user_agent ? user_agent : "airport-saver/0.2");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 8L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp.body);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, header_cb);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &resp);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress_cb);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &stop_flag);
    if (hdr_list) curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdr_list);
    if (!post_body.empty()) {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(post_body.size()));
    }

    CURLcode rc = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &resp.status);
    resp.ok = (rc == CURLE_OK && resp.status >= 200 && resp.status < 300);

    if (hdr_list) curl_slist_free_all(hdr_list);
    curl_easy_cleanup(curl);
    return resp;
}

std::string url_encode(const std::string &s) {
    std::string out;
    out.reserve(s.size() * 3);
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", c);
            out.append(buf);
        }
    }
    return out;
}

} // namespace

double monotonic_now_sec() {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}

std::vector<AircraftReport> parse_fr24_json(const std::string &body, double now,
                                            double wall_epoch_sec) {
    std::vector<AircraftReport> out;
    json_mini::JsonValue root;
    if (!json_mini::parse_json(body, root) || !root.is_object()) return out;

    const auto *obj = root.as_object();
    out.reserve(obj->size());
    for (const auto &[key, val] : *obj) {
        const auto *arr = val.as_array();
        if (!arr || arr->size() < 17) continue;
        if (!(*arr)[0].is_string() || !(*arr)[1].is_number() || !(*arr)[2].is_number()) continue;

        AircraftReport r;
        r.icao24 = trim_copy((*arr)[0].as_string());
        if (r.icao24.empty()) continue;
        r.lat = (*arr)[1].as_number();
        r.lon = (*arr)[2].as_number();
        if ((*arr)[3].is_number()) r.track_deg = static_cast<float>((*arr)[3].as_number());
        if ((*arr)[4].is_number()) {
            r.alt_ft = static_cast<float>((*arr)[4].as_number());
            r.has_alt = true;
        }
        if ((*arr)[5].is_number()) r.gs_kt = static_cast<float>((*arr)[5].as_number());
        if ((*arr)[6].is_string()) r.squawk = trim_copy((*arr)[6].as_string());
        if ((*arr)[8].is_string()) r.type_code = trim_copy((*arr)[8].as_string());
        if ((*arr)[9].is_string()) r.registration = trim_copy((*arr)[9].as_string());
        if ((*arr)[11].is_string()) r.origin = trim_copy((*arr)[11].as_string());
        if ((*arr)[12].is_string()) r.dest = trim_copy((*arr)[12].as_string());

        std::string flt = (*arr)[13].is_string() ? trim_copy((*arr)[13].as_string()) : "";
        std::string cs = (*arr)[16].is_string() ? trim_copy((*arr)[16].as_string()) : "";
        r.callsign = cs.empty() ? flt : cs;

        if ((*arr)[14].is_number()) {
            r.on_ground = ((*arr)[14].as_number() != 0.0);
        } else if ((*arr)[14].is_bool()) {
            r.on_ground = (*arr)[14].as_bool();
        }
        if (r.on_ground) {
            r.alt_ft = 0.0f;
            r.has_alt = true;
        }
        if ((*arr)[15].is_number()) r.vrate_fpm = static_cast<float>((*arr)[15].as_number());

        double age = 2.0;
        if (wall_epoch_sec > 0.0 && (*arr)[10].is_number()) {
            age = std::clamp(wall_epoch_sec - (*arr)[10].as_number(), 0.0, 60.0);
        }
        r.contact_time = now - age;
        r.source = "fr24";
        out.push_back(std::move(r));
    }
    return out;
}

std::vector<AircraftReport> parse_adsbfi_json(const std::string &body, double now,
                                              const std::string &source) {
    std::vector<AircraftReport> out;
    json_mini::JsonValue root;
    if (!json_mini::parse_json(body, root) || !root.is_object()) return out;

    const json_mini::JsonValue *arr_val = root.get("ac");
    if (!arr_val) arr_val = root.get("aircraft");
    if (!arr_val || !arr_val->is_array()) return out;

    const auto *arr = arr_val->as_array();
    out.reserve(arr->size());
    for (const auto &item : *arr) {
        if (!item.is_object()) continue;
        const auto *v_hex = item.get("hex");
        const auto *v_lat = item.get("lat");
        const auto *v_lon = item.get("lon");
        if (!v_hex || !v_hex->is_string() || !v_lat || !v_lat->is_number() || !v_lon || !v_lon->is_number()) {
            continue;
        }

        AircraftReport r;
        r.icao24 = trim_copy(v_hex->as_string());
        if (!r.icao24.empty() && r.icao24[0] == '~') continue; // skip TIS-B pseudo hex if any
        r.lat = v_lat->as_number();
        r.lon = v_lon->as_number();
        r.source = source;

        if (const auto *v = item.get("flight"); v && v->is_string()) r.callsign = trim_copy(v->as_string());
        if (const auto *v = item.get("t"); v && v->is_string()) r.type_code = trim_copy(v->as_string());
        if (const auto *v = item.get("r"); v && v->is_string()) r.registration = trim_copy(v->as_string());
        if (const auto *v = item.get("squawk"); v && v->is_string()) r.squawk = trim_copy(v->as_string());

        if (const auto *v = item.get("alt_baro")) {
            if (v->is_string() && v->as_string() == "ground") {
                r.on_ground = true;
                r.alt_ft = 0.0f;
                r.has_alt = true;
            } else if (v->is_number()) {
                r.alt_ft = static_cast<float>(v->as_number());
                r.has_alt = true;
            }
        } else if (const auto *vg = item.get("alt_geom"); vg && vg->is_number()) {
            r.alt_ft = static_cast<float>(vg->as_number());
            r.has_alt = true;
        }

        if (const auto *v = item.get("gs"); v && v->is_number()) r.gs_kt = static_cast<float>(v->as_number());
        if (const auto *v = item.get("track"); v && v->is_number()) r.track_deg = static_cast<float>(v->as_number());
        if (const auto *v = item.get("baro_rate"); v && v->is_number()) {
            r.vrate_fpm = static_cast<float>(v->as_number());
        } else if (const auto *vg = item.get("geom_rate"); vg && vg->is_number()) {
            r.vrate_fpm = static_cast<float>(vg->as_number());
        }

        double seen = 0.0;
        if (const auto *v = item.get("seen_pos"); v && v->is_number()) {
            seen = std::clamp(v->as_number(), 0.0, 60.0);
        } else if (const auto *vs = item.get("seen"); vs && vs->is_number()) {
            seen = std::clamp(vs->as_number(), 0.0, 60.0);
        }
        r.contact_time = now - seen;
        out.push_back(std::move(r));
    }
    return out;
}

std::vector<AircraftReport> parse_opensky_json(const std::string &body, double now) {
    std::vector<AircraftReport> out;
    json_mini::JsonValue root;
    if (!json_mini::parse_json(body, root) || !root.is_object()) return out;

    double payload_time = 0.0;
    if (const auto *vt = root.get("time"); vt && vt->is_number()) payload_time = vt->as_number();

    const auto *states_val = root.get("states");
    if (!states_val || !states_val->is_array()) return out;
    const auto *states = states_val->as_array();
    out.reserve(states->size());

    for (const auto &st_val : *states) {
        const auto *st = st_val.as_array();
        if (!st || st->size() < 12) continue;
        if (!(*st)[0].is_string() || !(*st)[5].is_number() || !(*st)[6].is_number()) continue;

        AircraftReport r;
        r.icao24 = trim_copy((*st)[0].as_string());
        if ((*st)[1].is_string()) r.callsign = trim_copy((*st)[1].as_string());
        r.lon = (*st)[5].as_number();
        r.lat = (*st)[6].as_number();
        r.on_ground = (*st)[8].as_bool(false);
        r.source = "opensky";

        if (r.on_ground) {
            r.alt_ft = 0.0f;
            r.has_alt = true;
        } else if ((*st)[7].is_number()) {
            r.alt_ft = static_cast<float>((*st)[7].as_number() * 3.28084);
            r.has_alt = true;
        } else if (st->size() > 13 && (*st)[13].is_number()) {
            r.alt_ft = static_cast<float>((*st)[13].as_number() * 3.28084);
            r.has_alt = true;
        }

        if ((*st)[9].is_number()) r.gs_kt = static_cast<float>((*st)[9].as_number() * 1.94384);
        if ((*st)[10].is_number()) r.track_deg = static_cast<float>((*st)[10].as_number());
        if ((*st)[11].is_number()) r.vrate_fpm = static_cast<float>((*st)[11].as_number() * 196.8504);
        if (st->size() > 14 && (*st)[14].is_string()) r.squawk = trim_copy((*st)[14].as_string());

        double age = 2.0;
        if (payload_time > 0.0 && (*st)[4].is_number()) {
            age = std::clamp(payload_time - (*st)[4].as_number(), 0.0, 90.0);
        }
        r.contact_time = now - age;
        out.push_back(std::move(r));
    }
    return out;
}

FeedManager::FeedManager(AircraftTracker &tracker, FeedConfig cfg)
    : tracker_(tracker), cfg_(std::move(cfg)) {
    static bool curl_inited = false;
    if (!curl_inited) {
        curl_global_init(CURL_GLOBAL_DEFAULT);
        curl_inited = true;
    }
}

FeedManager::~FeedManager() {
    stop();
}

void FeedManager::start() {
    if (started_) return;
    started_ = true;
    stop_flag_.store(false);
    if (cfg_.enable_fr24) {
        fr24_thread_ = std::thread(&FeedManager::run_fr24, this);
    }
    if (cfg_.enable_adsbfi) {
        adsbfi_thread_ = std::thread(&FeedManager::run_adsbfi, this);
    }
    if (cfg_.enable_opensky) {
        opensky_thread_ = std::thread(&FeedManager::run_opensky, this);
    }
}

void FeedManager::stop() {
    if (!started_) return;
    stop_flag_.store(true);
    wait_cv_.notify_all();
    if (fr24_thread_.joinable()) fr24_thread_.join();
    if (adsbfi_thread_.joinable()) adsbfi_thread_.join();
    if (opensky_thread_.joinable()) opensky_thread_.join();
    started_ = false;
}

void FeedManager::wait_for(double seconds) {
    std::unique_lock<std::mutex> lock(wait_mu_);
    auto dur = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>(seconds));
    wait_cv_.wait_for(lock, dur, [this]() { return stop_flag_.load(); });
}

void FeedManager::run_fr24() {
    const std::string url =
        "https://data-cloud.flightradar24.com/zones/fcgi/feed.js"
        "?faa=1&satellite=1&mlat=1&flarm=1&adsb=1&gnd=1&air=1&vehicles=0"
        "&estimated=1&maxage=14400&gliders=1&stats=1&bounds=-22.25,-23.45,-44.05,-42.45";
    const char *ua =
        "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 "
        "(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";

    while (!stop_flag_.load()) {
        HttpResponse resp = http_request(url, "", {"Accept: application/json"}, stop_flag_, ua);
        if (stop_flag_.load()) break;

        double t_done = monotonic_now_sec();
        if (resp.ok) {
            double wall_now = std::chrono::duration<double>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            auto reps = parse_fr24_json(resp.body, t_done, wall_now);
            tracker_.ingest(reps, t_done);
            tracker_.set_fr24_status(true, static_cast<int>(reps.size()));
            wait_for(12.0);
        } else {
            tracker_.set_fr24_status(false, 0);
            double backoff = (resp.status == 403 || resp.status == 429) ? 180.0 : 30.0;
            wait_for(backoff);
        }
    }
}

void FeedManager::run_adsbfi() {
    const std::string fi_url = "https://opendata.adsb.fi/api/v3/lat/-22.86/lon/-43.21/dist/65";
    const std::string lol_url = "https://api.adsb.lol/v2/point/-22.86/-43.21/65";
    int fi_failures = 0;
    double lol_until = 0.0;

    while (!stop_flag_.load()) {
        double now = monotonic_now_sec();
        bool use_lol = (now < lol_until);
        const std::string &url = use_lol ? lol_url : fi_url;
        const std::string src = use_lol ? "adsb.lol" : "adsb.fi";

        HttpResponse resp = http_request(url, "", {}, stop_flag_);
        if (stop_flag_.load()) break;

        double t_done = monotonic_now_sec();
        if (resp.ok) {
            auto reps = parse_adsbfi_json(resp.body, t_done, src);
            tracker_.ingest(reps, t_done);
            tracker_.set_adsbfi_status(true, static_cast<int>(reps.size()), src);
            if (!use_lol) fi_failures = 0;
            wait_for(use_lol ? 15.0 : 4.0);
        } else {
            if (!use_lol) {
                fi_failures++;
                if (fi_failures >= 2 || resp.status == 429) {
                    lol_until = t_done + 60.0;
                }
            }
            tracker_.set_adsbfi_status(false, 0, src);
            double backoff = (resp.retry_after > 0) ? std::min(resp.retry_after, 60) : 6;
            wait_for(backoff);
        }
    }
}

void FeedManager::run_opensky() {
    const std::string states_url =
        "https://opensky-network.org/api/states/all?lamin=-23.45&lomin=-44.05&lamax=-22.25&lomax=-42.45";
    const std::string token_url =
        "https://auth.opensky-network.org/auth/realms/opensky-network/protocol/openid-connect/token";

    std::string access_token;
    double token_expiry = 0.0;
    bool has_creds = !cfg_.opensky_client_id.empty() && !cfg_.opensky_client_secret.empty();

    while (!stop_flag_.load()) {
        double now = monotonic_now_sec();
        std::vector<std::string> hdrs;

        if (has_creds && now >= token_expiry - 30.0) {
            std::string form = "grant_type=client_credentials&client_id=" + url_encode(cfg_.opensky_client_id) +
                               "&client_secret=" + url_encode(cfg_.opensky_client_secret);
            HttpResponse tok = http_request(
                token_url, form, {"Content-Type: application/x-www-form-urlencoded"}, stop_flag_);
            if (stop_flag_.load()) break;
            if (tok.ok) {
                json_mini::JsonValue tj;
                if (json_mini::parse_json(tok.body, tj)) {
                    if (const auto *at = tj.get("access_token"); at && at->is_string()) {
                        access_token = at->as_string();
                        double exp_in = 300.0;
                        if (const auto *ei = tj.get("expires_in"); ei && ei->is_number()) exp_in = ei->as_number();
                        token_expiry = monotonic_now_sec() + exp_in;
                    }
                }
            }
        }

        if (!access_token.empty() && monotonic_now_sec() < token_expiry) {
            hdrs.push_back("Authorization: Bearer " + access_token);
        }

        HttpResponse resp = http_request(states_url, "", hdrs, stop_flag_);
        if (stop_flag_.load()) break;

        double t_done = monotonic_now_sec();
        if (resp.ok) {
            auto reps = parse_opensky_json(resp.body, t_done);
            tracker_.ingest(reps, t_done);
            tracker_.set_opensky_status(true, static_cast<int>(reps.size()), resp.rate_remaining, 0);
            double interval = has_creds ? 12.0 : 30.0;
            if (resp.rate_remaining >= 0 && resp.rate_remaining < 40) interval = 60.0;
            wait_for(interval);
        } else if (resp.status == 429) {
            int backoff = (resp.retry_after > 0) ? std::clamp(resp.retry_after, 30, 3600) : 600;
            tracker_.set_opensky_status(false, 0, resp.rate_remaining, backoff);
            wait_for(static_cast<double>(backoff));
        } else {
            tracker_.set_opensky_status(false, 0, resp.rate_remaining, 25);
            wait_for(25.0);
        }
    }
}

DemoTraffic::DemoTraffic(uint64_t seed) : seed_(seed) {}

std::vector<AircraftView> DemoTraffic::snapshot(double time_sec) const {
    struct Spec {
        const char *icao;
        const char *callsign;
        const char *type;
        const char *reg;
        const char *origin;
        const char *dest;
        double lat0, lon0;
        float alt0;
        float gs_kt;
        float track_deg;
        float vrate_fpm;
        double turn_rate_dps;
        double period_sec;
    };

    // 10 realistic Rio de Janeiro traffic scenarios (approaches, departures, TMA & overflight)
    const Spec specs[] = {
        // SDU final approach curving into Guanabara Bay -> RWY 20L
        {"e48ce6", "TAM3786", "A319", "PR-MYL", "CGH", "SDU", -22.8720, -43.1490, 1400.0f, 138.0f, 198.0f, -650.0f, 0.35, 95.0},
        // SDU departure off RWY 02R turning slightly toward Sugarloaf/east
        {"e49012", "GLO1042", "B738", "PR-GXB", "SDU", "CGH", -22.9000, -43.1600, 950.0f, 165.0f, 35.0f, 1850.0f, 0.85, 95.0},
        // GIG final approach RWY 10 from west
        {"0ac9c2", "AVA147", "A20N", "N762AV", "MVD", "GIG", -22.7980, -43.3320, 2400.0f, 148.0f, 99.0f, -720.0f, 0.0, 100.0},
        // GIG final approach RWY 15 from northwest
        {"4952a1", "TAP075", "A339", "CS-TUI", "LIS", "GIG", -22.7350, -43.2920, 4600.0f, 162.0f, 148.0f, -820.0f, 0.0, 120.0},
        // GIG departure off RWY 28 climbing west
        {"e495b1", "AZU2916", "E295", "PR-PJN", "GIG", "VCP", -22.8120, -43.3050, 3800.0f, 235.0f, 278.0f, 2200.0f, -0.35, 110.0},
        // Ponte Aerea climbing SW toward Sao Paulo
        {"e47f70", "GLO1807", "B737", "PR-VBH", "SDU", "CGH", -22.9650, -43.3100, 11800.0f, 310.0f, 248.0f, 1900.0f, 0.0, 140.0},
        // TMA arrival from north descending toward Rio
        {"e49764", "TAM4692", "A320", "PR-TYI", "BSB", "GIG", -22.6400, -43.1100, 15200.0f, 320.0f, 192.0f, -1400.0f, 0.25, 130.0},
        // High international cruise overflying NE
        {"347643", "AEA042", "B789", "EC-MTI", "GRU", "MAD", -23.0600, -43.4200, 35000.0f, 515.0f, 48.0f, 0.0f, 0.0, 180.0},
        // Local helicopter along Barra / Zona Sul coast
        {"e49177", "PR-RIO", "H145", "PR-RIO", "", "", -22.9940, -43.3150, 1200.0f, 115.0f, 76.0f, 0.0f, -0.25, 130.0},
        // Executive jet descending from SP along coast
        {"e4974b", "PS-NTS", "E55P", "PS-NTS", "CGH", "GIG", -23.0250, -43.5900, 9600.0f, 285.0f, 68.0f, -1350.0f, 0.0, 140.0},
    };

    double phase_off = static_cast<double>(seed_ % 100) * 0.17;
    std::vector<AircraftView> out;
    out.reserve(sizeof(specs) / sizeof(specs[0]));

    for (size_t idx = 0; idx < sizeof(specs) / sizeof(specs[0]); idx++) {
        const auto &sp = specs[idx];
        double loop_t = std::fmod(time_sec + phase_off + idx * 7.3, sp.period_sec);

        auto state_at = [&](double t_val, double &lat, double &lon, float &alt, float &hdg) {
            // Integrate small steps from t=0 to loop_t for accurate curved paths
            lat = sp.lat0;
            lon = sp.lon0;
            alt = sp.alt0;
            hdg = sp.track_deg;
            double dt = 2.0;
            double rem = t_val;
            while (rem > 0.0) {
                double step = std::min(dt, rem);
                auto p = geo::dead_reckon(lat, lon, sp.gs_kt, hdg, step);
                lat = p.lat;
                lon = p.lon;
                alt = std::max(150.0f, alt + sp.vrate_fpm * static_cast<float>(step / 60.0));
                hdg = static_cast<float>(std::fmod(hdg + sp.turn_rate_dps * step + 360.0, 360.0));
                rem -= step;
            }
        };

        AircraftView v;
        v.icao24 = sp.icao;
        v.callsign = sp.callsign;
        v.type_code = sp.type;
        v.registration = sp.reg;
        v.origin = sp.origin;
        v.dest = sp.dest;
        v.gs_kt = sp.gs_kt;
        v.vrate_fpm = sp.vrate_fpm;
        v.source = "demo";

        // Build 36-point trail behind current position (covering ~144s back)
        for (int k = 36; k >= 1; k--) {
            double bt = std::max(0.0, loop_t - k * 4.0);
            double tlat = 0.0, tlon = 0.0;
            float talt = 0.0f, thdg = 0.0f;
            state_at(bt, tlat, tlon, talt, thdg);
            v.trail.push_back({tlat, tlon, talt, bt});
        }

        state_at(loop_t, v.lat, v.lon, v.alt_ft, v.track_deg);
        v.phase = classify_phase(v.lat, v.lon, v.alt_ft, false, v.gs_kt, v.track_deg,
                                 v.vrate_fpm, &v.dist_gig_nm, &v.dist_sdu_nm, v.origin, v.dest);
        out.push_back(std::move(v));
    }

    std::sort(out.begin(), out.end(), [](const AircraftView &a, const AircraftView &b) {
        return std::min(a.dist_gig_nm, a.dist_sdu_nm) < std::min(b.dist_gig_nm, b.dist_sdu_nm);
    });
    return out;
}

FeedStats DemoTraffic::stats(int count) const {
    FeedStats s;
    s.demo_mode = true;
    s.total_active = count;
    return s;
}
