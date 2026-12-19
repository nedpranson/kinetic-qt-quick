#pragma once

#include <cstddef>
#include <limits>
#include <vector>

struct ScrollSample {
    double t_ms;
    double d;
};

struct KineticScroll {
    double offset = 0.0;
    double min_offset = -std::numeric_limits<double>::infinity();
    double max_offset = std::numeric_limits<double>::infinity();

    std::vector<ScrollSample> samples;
    bool gesture_active = false;
    bool moved = false;
    bool tap_candidate = false;

    bool coasting = false;
    double coast_x0 = 0.0;
    double coast_v0 = 0.0;
    double coast_elapsed_s = 0.0;
    double coast_last_offset = 0.0;

    bool has_memory = false;
    double memory_v = 0.0;
    double memory_t_ms = 0.0;

    bool wheel_animating = false;
    double wheel_from = 0.0;
    double wheel_target = 0.0;
    double wheel_elapsed_ms = 0.0;

    KineticScroll() = default;
    KineticScroll(double min_offset, double max_offset, double offset);

    void set_bounds(double min_offset, double max_offset);
    void set_offset(double value);

    void begin(double t_ms);
    void update(double displacement, double t_ms);
    bool end(double t_ms);
    bool press();

    void platform_momentum();

    bool wheel(int notches);

    void tick(double dt_s);

    double velocity() const;
    bool is_coasting() const;
    bool is_animating() const;
};
