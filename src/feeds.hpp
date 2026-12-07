#pragma once

#include "tracker.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct FeedConfig {
    bool enable_fr24 = true;
    bool enable_adsbfi = true;
    bool enable_opensky = true;
    std::string opensky_client_id;
    std::string opensky_client_secret;
};

double monotonic_now_sec();

std::vector<AircraftReport> parse_fr24_json(const std::string &body, double now,
                                            double wall_epoch_sec = -1.0);
std::vector<AircraftReport> parse_adsbfi_json(const std::string &body, double now,
                                              const std::string &source = "adsb.fi");
std::vector<AircraftReport> parse_opensky_json(const std::string &body, double now);

class FeedManager {
public:
    FeedManager(AircraftTracker &tracker, FeedConfig cfg);
    ~FeedManager();

    FeedManager(const FeedManager &) = delete;
    FeedManager &operator=(const FeedManager &) = delete;

    void start();
    void stop();

private:
    AircraftTracker &tracker_;
    FeedConfig cfg_;
    std::atomic<bool> stop_flag_{false};
    std::mutex wait_mu_;
    std::condition_variable wait_cv_;
    std::thread fr24_thread_;
    std::thread adsbfi_thread_;
    std::thread opensky_thread_;
    bool started_ = false;

    void wait_for(double seconds);
    void run_fr24();
    void run_adsbfi();
    void run_opensky();
};

class DemoTraffic {
public:
    explicit DemoTraffic(uint64_t seed = 7);
    std::vector<AircraftView> snapshot(double time_sec) const;
    FeedStats stats(int count) const;

private:
    uint64_t seed_;
};
