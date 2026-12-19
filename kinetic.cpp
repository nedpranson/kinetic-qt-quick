#include "kinetic.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace {
constexpr double kWindowMs = 150.0;
constexpr double kTauMs = 50.0;
constexpr double kSensitivity = 2.5;
constexpr double kCoastFriction = 4.0;
constexpr double kStopThreshold = 0.1;
constexpr double kMemoryFriction = 0.5;
constexpr double kWheelStep = 96.0;
constexpr double kWheelDurationMs = 110.0;
constexpr double kEpsilon = 1e-6;

double clamp(double v, double lo, double hi) {
    assert(lo <= hi);
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

int sign(double v) {
    if (v > 0.0) return 1;
    if (v < 0.0) return -1;
    return 0;
}
}

KineticScroll::KineticScroll(double min_offset_, double max_offset_, double offset_) {
    assert(min_offset_ <= max_offset_);
    min_offset = min_offset_;
    max_offset = max_offset_;
    offset = clamp(offset_, min_offset, max_offset);
}

void KineticScroll::set_bounds(double min_offset_, double max_offset_) {
    assert(min_offset_ <= max_offset_);
    if (min_offset_ == min_offset && max_offset_ == max_offset) return;

    const double old_offset = offset;
    min_offset = min_offset_;
    max_offset = max_offset_;
    offset = clamp(offset, min_offset, max_offset);

    if (coasting && offset != old_offset) {
        coasting = false;
        coast_v0 = 0.0;
    }
    if (wheel_animating) {
        wheel_from = clamp(wheel_from, min_offset, max_offset);
        wheel_target = clamp(wheel_target, min_offset, max_offset);
        if (std::abs(wheel_target - offset) < kEpsilon) {
            wheel_animating = false;
            offset = wheel_target;
        }
    }
}

void KineticScroll::set_offset(double value) {
    assert(min_offset <= max_offset);
    offset = clamp(value, min_offset, max_offset);
    coasting = false;
    wheel_animating = false;
    samples.clear();
    gesture_active = false;
    moved = false;
    tap_candidate = false;
}

void KineticScroll::begin(double t_ms) {
    assert(std::isfinite(t_ms));
    (void)t_ms;
    wheel_animating = false;
    tap_candidate = coasting;
    if (coasting) {
        coasting = false;
        coast_v0 = 0.0;
    }
    samples.clear();
    gesture_active = true;
    moved = false;
}

void KineticScroll::update(double displacement, double t_ms) {
    assert(std::isfinite(displacement));
    assert(std::isfinite(t_ms));
    if (!gesture_active) {
        begin(t_ms);
    }

    if (displacement != 0.0) {
        offset = clamp(offset - kSensitivity * displacement, min_offset, max_offset);
        moved = true;
    }
    samples.push_back({t_ms, displacement});
}

static double estimate_velocity(const std::vector<ScrollSample>& history, double release_t_ms) {
    if (history.size() < 2) return 0.0;

    std::vector<ScrollSample> samples = history;
    if (samples.empty() || release_t_ms < samples.back().t_ms) {
        if (!samples.empty()) release_t_ms = samples.back().t_ms;
    }
    samples.push_back({release_t_ms, 0.0});

    const double tL = samples.back().t_ms;
    const double cutoff = tL - kWindowMs;
    std::vector<ScrollSample> window;
    window.reserve(samples.size());
    for (const auto& s : samples) {
        if (s.t_ms >= cutoff) window.push_back(s);
    }
    if (window.size() < 2) return 0.0;

    double weighted_disp = 0.0;
    double weighted_time = 0.0;
    for (std::size_t i = 1; i < window.size(); ++i) {
        const double dt = window[i].t_ms - window[i - 1].t_ms;
        if (dt <= 0.0) continue;
        const double w = std::exp(-(tL - window[i].t_ms) / kTauMs);
        weighted_disp += w * window[i].d;
        weighted_time += w * dt;
    }
    if (weighted_time <= 0.0) return 0.0;
    return 1000.0 * weighted_disp / weighted_time;
}

bool KineticScroll::end(double t_ms) {
    assert(std::isfinite(t_ms));
    if (!gesture_active) return false;
    gesture_active = false;

    if (!moved && tap_candidate) {
        samples.clear();
        tap_candidate = false;
        moved = false;
        coasting = false;
        coast_v0 = 0.0;
        return true;
    }

    double release_t = t_ms;
    if (!samples.empty() && release_t < samples.back().t_ms) {
        release_t = samples.back().t_ms;
    }

    const double u = estimate_velocity(samples, release_t);
    samples.clear();
    tap_candidate = false;
    moved = false;

    const double v_new = -kSensitivity * u;

    double remembered = 0.0;
    if (has_memory) {
        const double age_s = std::max(0.0, release_t - memory_t_ms) / 1000.0;
        remembered = memory_v * std::exp(-kMemoryFriction * age_s);
    }

    double v0 = v_new;
    if (sign(v_new) != 0 && sign(v_new) == sign(remembered)) {
        v0 = v_new + remembered;
    }

    if (std::abs(v0) >= kStopThreshold && v_new != 0.0) {
        coasting = true;
        coast_x0 = offset;
        coast_v0 = v0;
        coast_elapsed_s = 0.0;
        coast_last_offset = offset;
        has_memory = true;
        memory_v = v0;
        memory_t_ms = release_t;
    } else {
        coasting = false;
        coast_v0 = 0.0;
    }

    return false;
}

bool KineticScroll::press() {
    if (coasting) {
        coasting = false;
        coast_v0 = 0.0;
        return true;
    }
    return false;
}

void KineticScroll::platform_momentum() {
    coasting = false;
    coast_v0 = 0.0;
    wheel_animating = false;
    samples.clear();
    gesture_active = false;
    moved = false;
    tap_candidate = false;
    has_memory = false;
    memory_v = 0.0;
    memory_t_ms = 0.0;
}

bool KineticScroll::wheel(int notches) {
    if (notches == 0) return false;

    const double step = -static_cast<double>(notches) * kWheelStep;
    double base = offset;
    if (wheel_animating) {
        const double dir = wheel_target - wheel_from;
        if (dir == 0.0 || (dir > 0.0 && step > 0.0) || (dir < 0.0 && step < 0.0)) {
            base = wheel_target;
        } else {
            base = offset;
        }
    }

    const double target = clamp(base + step, min_offset, max_offset);
    if (std::abs(target - offset) < kEpsilon) {
        wheel_animating = false;
        wheel_target = offset;
        wheel_from = offset;
        return false;
    }

    wheel_from = offset;
    wheel_target = target;
    wheel_elapsed_ms = 0.0;
    wheel_animating = true;
    coasting = false;
    coast_v0 = 0.0;
    return true;
}

void KineticScroll::tick(double dt_s) {
    assert(std::isfinite(dt_s));
    assert(dt_s >= 0.0);

    if (wheel_animating) {
        wheel_elapsed_ms += dt_s * 1000.0;
        const double q = std::min(1.0, wheel_elapsed_ms / kWheelDurationMs);
        const double f = 1.0 - (1.0 - q) * (1.0 - q) * (1.0 - q);
        offset = wheel_from + (wheel_target - wheel_from) * f;
        if (q >= 1.0 || std::abs(wheel_target - offset) < kEpsilon) {
            offset = wheel_target;
            wheel_animating = false;
        }
        return;
    }

    if (!coasting) return;

    if (std::abs(offset - coast_last_offset) > 0.5) {
        coasting = false;
        coast_v0 = 0.0;
        return;
    }

    coast_elapsed_s += dt_s;
    const double exp_term = std::exp(-kCoastFriction * coast_elapsed_s);
    const double c1 = coast_x0 + coast_v0 / kCoastFriction;
    const double c2 = -coast_v0 / kCoastFriction;
    double x = c1 + c2 * exp_term;
    double v = -kCoastFriction * c2 * exp_term;

    if (x < min_offset) {
        offset = min_offset;
        coasting = false;
        coast_v0 = 0.0;
        coast_last_offset = offset;
        return;
    }
    if (x > max_offset) {
        offset = max_offset;
        coasting = false;
        coast_v0 = 0.0;
        coast_last_offset = offset;
        return;
    }

    offset = x;
    coast_last_offset = offset;
    if (std::abs(v) < kStopThreshold) {
        coasting = false;
        coast_v0 = 0.0;
    }
}

double KineticScroll::velocity() const {
    if (wheel_animating) {
        const double q = std::min(1.0, wheel_elapsed_ms / kWheelDurationMs);
        const double dq_dt = 1.0 / (kWheelDurationMs / 1000.0);
        const double df_dq = 3.0 * (1.0 - q) * (1.0 - q);
        return (wheel_target - wheel_from) * df_dq * dq_dt;
    }
    if (!coasting) return 0.0;
    const double exp_term = std::exp(-kCoastFriction * coast_elapsed_s);
    return coast_v0 * exp_term;
}

bool KineticScroll::is_coasting() const {
    return coasting;
}

bool KineticScroll::is_animating() const {
    return coasting || wheel_animating;
}
