#include "kinetic.h"

#include <QAbstractScrollArea>
#include <QElapsedTimer>
#include <QEvent>
#include <QScrollBar>
#include <QTimer>
#include <QVariant>
#include <QWheelEvent>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <utility>
#include <vector>

namespace {

constexpr double Epsilon = 1e-6;
constexpr auto EnabledProperty = "kinetic::Enabled";

struct ScrollSample {
    double T = 0.0;
    double Delta = 0.0;
};

struct ScrollState {
    KineticConfig Cfg;

    double Offset = 0.0;
    double MinOffset = -std::numeric_limits<double>::infinity();
    double MaxOffset =  std::numeric_limits<double>::infinity();

    std::vector<ScrollSample> Samples;
    bool GestureActive = false;

    bool Coasting = false;
    double CoastX0 = 0.0;
    double CoastV0 = 0.0;
    double CoastElapsedS = 0.0;

    double MemoryV = 0.0;
    double MemoryT = 0.0;

    bool WheelAnimating = false;
    double WheelFrom = 0.0;
    double WheelTarget = 0.0;
    double WheelElapsedMs = 0.0;
};

void SetBounds(ScrollState* s, double min_offset, double max_offset) {
    assert(min_offset <= max_offset);
    if (min_offset == s->MinOffset && max_offset == s->MaxOffset)
        return;

    const double OldOffset = s->Offset;
    s->MinOffset = min_offset;
    s->MaxOffset = max_offset;
    s->Offset = std::clamp(s->Offset, s->MinOffset, s->MaxOffset);

    if (s->Coasting && s->Offset != OldOffset)
        s->Coasting = false;
    if (s->WheelAnimating) {
        s->WheelFrom = std::clamp(s->WheelFrom, s->MinOffset, s->MaxOffset);
        s->WheelTarget = std::clamp(s->WheelTarget, s->MinOffset, s->MaxOffset);
    }
}

void Update(ScrollState* s, double displacement, double t_ms) {
    assert(std::isfinite(displacement));
    assert(std::isfinite(t_ms));
    if (displacement != 0.0)
        s->Offset = std::clamp(s->Offset - s->Cfg.Sensitivity * displacement, s->MinOffset, s->MaxOffset);
    s->Samples.push_back({ .T = t_ms, .Delta = displacement });
}

double EstimateVelocity(const std::vector<ScrollSample>& history, double release_t_ms, const KineticConfig& cfg) {
    if (history.size() < 2)
        return 0.0;

    const double cutoff = release_t_ms - cfg.ObservationWindowMs;

    double weighted_disp = 0.0;
    double weighted_time = 0.0;
    bool has_prev = false;
    double prev_t = 0.0;

    auto add_sample = [&](double t, double delta) {
        if (!has_prev) {
            prev_t = t;
            has_prev = true;
            return;
        }
        const double dt = t - prev_t;
        prev_t = t;
        if (dt <= 0.0)
            return;
        const double weight = std::exp(-(release_t_ms - t) / cfg.EstimatorTauMs);
        weighted_disp += weight * delta;
        weighted_time += weight * dt;
    };

    for (const ScrollSample& sample : history) {
        if (sample.T >= cutoff)
            add_sample(sample.T, sample.Delta);
    }
    add_sample(release_t_ms, 0.0);

    if (weighted_time <= 0.0)
        return 0.0;
    return 1000.0 * weighted_disp / weighted_time;
}

void End(ScrollState* s, double t_ms) {
    s->GestureActive = false;

    const double u = EstimateVelocity(s->Samples, t_ms, s->Cfg);
    s->Samples.clear();

    const double v_new = -s->Cfg.Sensitivity * u;
    const double age_s = (t_ms - s->MemoryT) / 1000.0;
    const double remembered = s->MemoryV * std::exp(-s->Cfg.MemoryFriction * age_s);

    double v0 = v_new;
    if (v_new != 0.0 && remembered != 0.0 && std::signbit(v_new) == std::signbit(remembered))
        v0 = v_new + remembered;

    if (std::abs(v0) >= s->Cfg.StopThreshold && v_new != 0.0) {
        s->Coasting = true;
        s->CoastX0 = s->Offset;
        s->CoastV0 = v0;
        s->CoastElapsedS = 0.0;
        s->MemoryV = v0;
        s->MemoryT = t_ms;
    } else {
        s->Coasting = false;
    }
}

bool Press(ScrollState* s) {
    return std::exchange(s->Coasting, false);
}

bool Wheel(ScrollState* s, int notches) {
    const double step = -static_cast<double>(notches) * s->Cfg.WheelStep;
    double base = s->Offset;
    if (s->WheelAnimating) {
        const double dir = s->WheelTarget - s->WheelFrom;
        if (dir == 0.0 || (dir > 0.0 && step > 0.0) || (dir < 0.0 && step < 0.0))
            base = s->WheelTarget;
    }

    const double target = std::clamp(base + step, s->MinOffset, s->MaxOffset);
    if (std::abs(target - s->Offset) < Epsilon) {
        s->WheelAnimating = false;
        return false;
    }

    s->WheelFrom = s->Offset;
    s->WheelTarget = target;
    s->WheelElapsedMs = 0.0;
    s->WheelAnimating = true;
    s->Coasting = false;
    return true;
}

void Tick(ScrollState* s, double dt_s) {
    assert(std::isfinite(dt_s));
    assert(dt_s >= 0.0);

    if (s->WheelAnimating) {
        s->WheelElapsedMs += dt_s * 1000.0;
        const double q = std::min(1.0, s->WheelElapsedMs / s->Cfg.WheelDurationMs);
        const double f = 1.0 - (1.0 - q) * (1.0 - q) * (1.0 - q);
        s->Offset = std::lerp(s->WheelFrom, s->WheelTarget, f);
        if (q >= 1.0) {
            s->Offset = s->WheelTarget;
            s->WheelAnimating = false;
        }
        return;
    }

    if (!s->Coasting)
        return;

    s->CoastElapsedS += dt_s;
    const double exp_term = std::exp(-s->Cfg.CoastFriction * s->CoastElapsedS);
    const double x = s->CoastX0 + (s->CoastV0 / s->Cfg.CoastFriction) * (1.0 - exp_term);
    const double v = s->CoastV0 * exp_term;

    if (x < s->MinOffset || x > s->MaxOffset) {
        s->Offset = std::clamp(x, s->MinOffset, s->MaxOffset);
        s->Coasting = false;
        return;
    }

    s->Offset = x;
    if (std::abs(v) < s->Cfg.StopThreshold)
        s->Coasting = false;
}

bool IsAnimating(const ScrollState* s) {
    return s->Coasting || s->WheelAnimating;
}

class KineticHost final : public QObject {
public:
    KineticHost(QAbstractScrollArea* area, const KineticConfig& config)
        : QObject(area), Area(area), Bar(area->verticalScrollBar()) {
        State.Cfg = config;
        SetBounds(&State, Bar->minimum(), Bar->maximum());
        State.Offset = static_cast<double>(Bar->value());
        LastAppliedBarValue = Bar->value();

        Clock.start();

        Timer.setInterval(static_cast<int>(std::lround(State.Cfg.FrameIntervalMs)));
        Timer.setTimerType(Qt::PreciseTimer);
        connect(&Timer, &QTimer::timeout, this, [this]() { TickFrame(); });

        EndTimer.setSingleShot(true);
        EndTimer.setInterval(static_cast<int>(std::lround(State.Cfg.GestureEndTimeoutMs)));
        connect(&EndTimer, &QTimer::timeout, this, [this]() { FinishGesture(); });

        Area->viewport()->installEventFilter(this);
        Area->installEventFilter(this);
        Bar->installEventFilter(this);

        connect(Bar, &QScrollBar::rangeChanged, this, [this](int min, int max) {
            SetBounds(&State, min, max);
        });
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Wheel)
            return HandleWheel(static_cast<QWheelEvent*>(event));

        const bool is_press = event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick;
        if (is_press && (watched == Area->viewport() || watched == Bar) && Press(&State))
            return watched == Area->viewport();

        return QObject::eventFilter(watched, event);
    }

private:
    bool HandleWheel(QWheelEvent* event) {
        if (event->phase() == Qt::ScrollMomentum) {
            // Our own coast is in charge; drop platform momentum to avoid doubling it.
            FinishGesture();
            event->accept();
            return true;
        }

        const QPoint pixel = event->pixelDelta();
        const QPoint angle = event->angleDelta();
        const bool end_phase = event->phase() == Qt::ScrollEnd;
        const bool has_phase = event->phase() != Qt::NoScrollPhase;
        const bool has_pixel = pixel.y() != 0;
        const bool has_angle = angle.y() != 0;
        const bool discrete = !State.GestureActive && !has_phase && !has_pixel && has_angle && (angle.y() % 120 == 0);

        if (event->phase() == Qt::ScrollBegin && !State.GestureActive)
            BeginGesture();

        if (!discrete && (has_pixel || has_angle || (State.GestureActive && has_phase))) {
            const double dy = has_pixel ? static_cast<double>(pixel.y()) : static_cast<double>(angle.y()) / 8.0;
            if (!State.GestureActive)
                BeginGesture();
            Update(&State, dy, NowMs());
            ApplyOffset();

            if (end_phase)
                FinishGesture();
            else if (!has_phase)
                EndTimer.start();
            else
                EndTimer.stop();

            event->accept();
            return true;
        }

        if (discrete) {
            State.Offset = static_cast<double>(Bar->value());
            if (Wheel(&State, angle.y() / 120)) {
                EnsureTimer();
                ApplyOffset();
                event->accept();
                return true;
            }
        }

        return false;
    }

    double NowMs() {
        return static_cast<double>(Clock.nsecsElapsed()) / 1000000.0;
    }

    void BeginGesture() {
        State.Offset = static_cast<double>(Bar->value());
        State.WheelAnimating = false;
        State.Coasting = false;
        State.Samples.clear();
        State.GestureActive = true;
    }

    void FinishGesture() {
        if (!State.GestureActive)
            return;
        EndTimer.stop();
        End(&State, NowMs());
        ApplyOffset();
        if (IsAnimating(&State))
            EnsureTimer();
        else
            Timer.stop();
    }

    void TickFrame() {
        // Measured step: a late timer advances the animation further instead of slowing it.
        // Clamped so a stall (debugger, window drag) doesn't make the coast jump.
        const double now = NowMs();
        const double dt_s = std::min(now - LastTickMs, 4.0 * State.Cfg.FrameIntervalMs) / 1000.0;
        LastTickMs = now;

        const int bar_value = Bar->value();
        if (!IsAnimating(&State) || std::abs(bar_value - LastAppliedBarValue) > State.Cfg.ExternalMotionTolerance) {
            State.Coasting = false;
            State.WheelAnimating = false;
            State.Offset = bar_value;
            LastAppliedBarValue = bar_value;
        } else {
            Tick(&State, dt_s);
        }

        ApplyOffset();
        if (!IsAnimating(&State))
            Timer.stop();
    }

    void ApplyOffset() {
        Bar->setValue(static_cast<int>(std::lround(State.Offset)));
        LastAppliedBarValue = Bar->value();
        State.Offset = LastAppliedBarValue;
    }

    void EnsureTimer() {
        if (Timer.isActive())
            return;
        LastTickMs = NowMs();
        Timer.start();
    }

    QAbstractScrollArea* Area;
    QScrollBar* Bar = nullptr;
    ScrollState State;
    QTimer Timer;
    QTimer EndTimer;
    QElapsedTimer Clock;
    int LastAppliedBarValue = 0;
    double LastTickMs = 0.0;
};

}

namespace kinetic {

void Enable(QAbstractScrollArea* area, const KineticConfig& config) {
    assert(area);
    if (!area || area->property(EnabledProperty).toBool())
        return;
    assert(config.ObservationWindowMs > 0.0);
    assert(config.EstimatorTauMs > 0.0);
    assert(config.Sensitivity > 0.0);
    assert(config.CoastFriction > 0.0);
    assert(config.StopThreshold >= 0.0);
    assert(config.MemoryFriction >= 0.0);
    assert(config.WheelStep >= 0.0);
    assert(config.WheelDurationMs > 0.0);
    assert(config.GestureEndTimeoutMs >= 0.0);
    assert(config.FrameIntervalMs > 0.0);
    assert(config.ExternalMotionTolerance >= 0.0);
    area->setProperty(EnabledProperty, true);
    new KineticHost(area, config);
}

}
