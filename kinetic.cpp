#include "kinetic.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QMouseEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <QTouchEvent>
#include <QWheelEvent>

#include <algorithm>
#include <cassert>
#include <cmath>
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
    double MinOffset = 0.0;
    double MaxOffset = 0.0;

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
    s->WheelFrom = std::clamp(s->WheelFrom, s->MinOffset, s->MaxOffset);
    s->WheelTarget = std::clamp(s->WheelTarget, s->MinOffset, s->MaxOffset);
}

void Update(ScrollState* s, double displacement, double t_ms) {
    assert(std::isfinite(displacement));
    assert(std::isfinite(t_ms));
    if (displacement != 0.0)
        s->Offset = std::clamp(s->Offset - s->Cfg.Sensitivity * displacement, s->MinOffset, s->MaxOffset);
    s->Samples.push_back({ .T = t_ms, .Delta = displacement });
}

double EstimateVelocity(const std::vector<ScrollSample>& history, double release_t_ms, const KineticConfig& cfg) {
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

    s->Coasting = false;
    if (std::abs(v0) >= s->Cfg.StopThreshold && v_new != 0.0) {
        s->Coasting = true;
        s->CoastX0 = s->Offset;
        s->CoastV0 = v0;
        s->CoastElapsedS = 0.0;
        s->MemoryV = v0;
        s->MemoryT = t_ms;
    }
}

bool Press(ScrollState* s) {
    const bool was_active = s->Coasting || s->WheelAnimating;
    s->Coasting = false;
    s->WheelAnimating = false;
    return was_active;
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
        if (q >= 1.0)
            s->WheelAnimating = false;
        return;
    }

    if (!s->Coasting)
        return;

    s->CoastElapsedS += dt_s;
    const double exp_term = std::exp(-s->Cfg.CoastFriction * s->CoastElapsedS);
    const double x = s->CoastX0 + (s->CoastV0 / s->Cfg.CoastFriction) * (1.0 - exp_term);
    const double v = s->CoastV0 * exp_term;

    s->Offset = std::clamp(x, s->MinOffset, s->MaxOffset);
    if (s->Offset != x || std::abs(v) < s->Cfg.StopThreshold)
        s->Coasting = false;
}

bool IsAnimating(const ScrollState* s) {
    return s->Coasting || s->WheelAnimating;
}

class KineticHost final : public QObject {
public:
    KineticHost(QQuickItem* area, const KineticConfig& config)
        : QObject(area), Area(area) {
        State.Cfg = config;
        UpdateBounds();
        State.Offset = Value();
        LastAppliedValue = State.Offset;

        Clock.start();

        Timer.setInterval(static_cast<int>(std::lround(State.Cfg.FrameIntervalMs)));
        Timer.setTimerType(Qt::PreciseTimer);
        connect(&Timer, &QTimer::timeout, this, &KineticHost::TickFrame);

        EndTimer.setSingleShot(true);
        EndTimer.setInterval(static_cast<int>(std::lround(State.Cfg.GestureEndTimeoutMs)));
        connect(&EndTimer, &QTimer::timeout, this, &KineticHost::FinishGesture);

        QCoreApplication::instance()->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Wheel)
            return IsInArea(watched) && HandleWheel(static_cast<QWheelEvent*>(event));

        const bool is_press = event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick
            || event->type() == QEvent::TouchBegin;
        if (is_press && (IsInArea(watched) || IsPointerInArea(watched, event))) {
            if (Press(&State)) {
                CancelFlick();
                ApplyOffset();
                Timer.stop();
                event->accept();
                return true;
            }
        }

        return QObject::eventFilter(watched, event);
    }

private:
    bool IsInArea(QObject* watched) const {
        for (auto* item = qobject_cast<QQuickItem*>(watched); item; item = item->parentItem()) {
            if (item == Area)
                return true;
        }
        return false;
    }

    bool IsPointerInArea(QObject* watched, QEvent* event) const {
        QPointF pos;
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) {
            pos = static_cast<QMouseEvent*>(event)->position();
        } else if (event->type() == QEvent::TouchBegin) {
            const auto* touch = static_cast<QTouchEvent*>(event);
            if (touch->points().isEmpty())
                return false;
            pos = touch->points().at(0).position();
        } else {
            return false;
        }

        if (auto* item = qobject_cast<QQuickItem*>(watched))
            pos = item->mapToScene(pos);
        else if (!qobject_cast<QQuickWindow*>(watched))
            return false;

        return Area->contains(Area->mapFromScene(pos));
    }

    double Value() const {
        return Area->property("contentY").toDouble();
    }

    void CancelFlick() {
        QMetaObject::invokeMethod(Area, "cancelFlick");
    }

    void UpdateBounds() {
        const double origin_y = Area->property("originY").toDouble();
        const double min_offset = origin_y - Area->property("topMargin").toDouble();
        const double max_offset = origin_y + Area->property("contentHeight").toDouble()
            - Area->height() + Area->property("bottomMargin").toDouble();
        SetBounds(&State, min_offset, std::max(min_offset, max_offset));
    }

    bool HandleWheel(QWheelEvent* event) {
        UpdateBounds();
        if (event->phase() == Qt::ScrollMomentum) {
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

        if (discrete) {
            State.Offset = Value();
            if (!Wheel(&State, angle.y() / 120))
                return false;
            CancelFlick();
            EnsureTimer();
            ApplyOffset();
        } else if (has_pixel || has_angle || (State.GestureActive && has_phase)) {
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
        } else {
            return false;
        }

        event->accept();
        return true;
    }

    double NowMs() {
        return static_cast<double>(Clock.nsecsElapsed()) / 1000000.0;
    }

    void BeginGesture() {
        State.Offset = Value();
        CancelFlick();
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
        const double now = NowMs();
        const double dt_s = std::min(now - LastTickMs, 4.0 * State.Cfg.FrameIntervalMs) / 1000.0;
        LastTickMs = now;

        UpdateBounds();
        const double value = Value();
        if (!IsAnimating(&State) || std::abs(value - LastAppliedValue) > State.Cfg.ExternalMotionTolerance) {
            Press(&State);
            State.Offset = value;
            LastAppliedValue = value;
        } else {
            Tick(&State, dt_s);
        }

        ApplyOffset();
        if (!IsAnimating(&State))
            Timer.stop();
    }

    void ApplyOffset() {
        Area->setProperty("contentY", State.Offset);
        State.Offset = LastAppliedValue = Value();
    }

    void EnsureTimer() {
        if (Timer.isActive())
            return;
        LastTickMs = NowMs();
        Timer.start();
    }

    QQuickItem* Area;
    ScrollState State;
    QTimer Timer;
    QTimer EndTimer;
    QElapsedTimer Clock;
    double LastAppliedValue = 0.0;
    double LastTickMs = 0.0;
};

}

namespace kinetic {

void Enable(QQuickItem* area, const KineticConfig& config) {
    if (!area || area->property(EnabledProperty).toBool())
        return;
    if (!area->inherits("QQuickFlickable")) {
        qWarning("kinetic::Enable expects a Flickable, ListView or GridView");
        return;
    }
    area->setProperty(EnabledProperty, true);
    new KineticHost(area, config);
}

}

namespace {

class KineticAttached final : public QObject, private KineticConfig {
    Q_OBJECT
    QML_ATTACHED(KineticAttached)
    Q_PROPERTY(bool enabled MEMBER Enabled WRITE SetEnabled)
    Q_PROPERTY(double observationWindowMs MEMBER ObservationWindowMs)
    Q_PROPERTY(double estimatorTauMs MEMBER EstimatorTauMs)
    Q_PROPERTY(double sensitivity MEMBER Sensitivity)
    Q_PROPERTY(double coastFriction MEMBER CoastFriction)
    Q_PROPERTY(double stopThreshold MEMBER StopThreshold)
    Q_PROPERTY(double memoryFriction MEMBER MemoryFriction)
    Q_PROPERTY(double wheelStep MEMBER WheelStep)
    Q_PROPERTY(double wheelDurationMs MEMBER WheelDurationMs)
    Q_PROPERTY(double gestureEndTimeoutMs MEMBER GestureEndTimeoutMs)
    Q_PROPERTY(double frameIntervalMs MEMBER FrameIntervalMs)
    Q_PROPERTY(double externalMotionTolerance MEMBER ExternalMotionTolerance)

public:
    explicit KineticAttached(QObject* parent) : QObject(parent) {}

    static KineticAttached* qmlAttachedProperties(QObject* object) {
        return new KineticAttached(object);
    }

    void SetEnabled(bool enabled) {
        if (!enabled || Enabled)
            return;
        Enabled = true;
        QTimer::singleShot(0, this, [this]() {
            if (auto* area = qobject_cast<QQuickItem*>(parent()))
                kinetic::Enable(area, *this);
        });
    }

private:
    bool Enabled = false;
};

void RegisterQmlTypes() {
    qmlRegisterUncreatableType<KineticAttached>("KineticQt", 1, 0, "Kinetic", "Kinetic is an attached property");
}

}

Q_COREAPP_STARTUP_FUNCTION(RegisterQmlTypes)

#include "kinetic.moc"
