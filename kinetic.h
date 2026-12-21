#pragma once

class QQuickItem;

struct KineticConfig {
    double ObservationWindowMs     = 150.0; // Sample window used for release velocity
    double EstimatorTauMs          = 50.0;  // Time constant weighting recent samples
    double Sensitivity             = 2.5;   // Scroll pixels per input unit
    double CoastFriction           = 4.0;   // Coast decay rate, 1/s
    double StopThreshold           = 40.0;  // Speed below which motion stops, px/s
    double MemoryFriction          = 0.5;   // Decay of remembered velocity, 1/s
    double WheelStep               = 96.0;  // Pixels per wheel notch
    double WheelDurationMs         = 110.0; // Wheel animation length
    double GestureEndTimeoutMs     = 60.0;  // Quiet time before a gesture ends
    double FrameIntervalMs         = 16.0;  // Animation tick interval
    double ExternalMotionTolerance = 1.5;   // Scrollbar jump that cancels animation, px
};

namespace kinetic {

// Enables kinetic scrolling on a Qt Quick Flickable (or ListView, GridView).
void Enable(QQuickItem* area, const KineticConfig& config = {});

}
