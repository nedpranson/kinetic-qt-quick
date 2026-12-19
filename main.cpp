#include "kinetic.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QFrame>
#include <QPointer>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>
#include <cmath>

static QFrame *makeColorBlock(QWidget *parent = nullptr) {
    QFrame *block = new QFrame(parent);
    block->setFixedHeight(120);
    block->setFrameShape(QFrame::StyledPanel);

    const int r = QRandomGenerator::global()->bounded(256);
    const int g = QRandomGenerator::global()->bounded(256);
    const int b = QRandomGenerator::global()->bounded(256);
    block->setStyleSheet(QString("background-color: rgb(%1, %2, %3);").arg(r).arg(g).arg(b));

    return block;
}

static void addMoreBlocks(QVBoxLayout *contentLayout, int count) {
    for (int i = 0; i < count; ++i) {
        contentLayout->addWidget(makeColorBlock());
    }
}

class KineticScroller : public QObject {
public:
    KineticScroller(QScrollArea *area, QObject *parent = nullptr)
        : QObject(area), area_(area), bar_(area->verticalScrollBar()) {
        scroll_.set_bounds(bar_->minimum(), bar_->maximum());
        scroll_.set_offset(bar_->value());
        lastAppliedBarValue_ = static_cast<double>(bar_->value());

        timer_.setInterval(16);
        timer_.setTimerType(Qt::PreciseTimer);
        connect(&timer_, &QTimer::timeout, this, [this]() { tick(); });

        endTimer_.setSingleShot(true);
        endTimer_.setInterval(60);
        connect(&endTimer_, &QTimer::timeout, this, [this]() { finishGestureFromTimeout(); });

        area_->viewport()->installEventFilter(this);
        area_->installEventFilter(this);
        bar_->installEventFilter(this);

        connect(bar_, &QScrollBar::rangeChanged, this, [this](int min, int max) {
            scroll_.set_bounds(min, max);
        });
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched == area_->viewport()) {
            if (event->type() == QEvent::MouseButtonPress ||
                event->type() == QEvent::MouseButtonDblClick) {
                if (scroll_.is_coasting() && scroll_.press()) {
                    syncFromModel();
                    stopTimerIfIdle();
                    return true;
                }
            } else if (event->type() == QEvent::Wheel) {
                return handleWheel(static_cast<QWheelEvent *>(event));
            }
        }

        if (watched == bar_) {
            if (event->type() == QEvent::MouseButtonPress) {
                if (scroll_.is_coasting()) {
                    scroll_.press();
                    syncFromModel();
                    stopTimerIfIdle();
                }
            } else if (event->type() == QEvent::Wheel) {
                return handleWheel(static_cast<QWheelEvent *>(event));
            }
        }

        if (watched == area_ && event->type() == QEvent::Wheel) {
            return handleWheel(static_cast<QWheelEvent *>(event));
        }

        return QObject::eventFilter(watched, event);
    }

private:
    bool handleWheel(QWheelEvent *event) {
        syncBounds();

        if (event->phase() == Qt::ScrollMomentum) {
            // We implement our own kinetic coast; ignore platform momentum to avoid double/no momentum.
            endTimer_.stop();
            if (gestureActive_) {
                finishGesture();
            }
            event->accept();
            return true;
        }

        const QPoint pixel = event->pixelDelta();
        const QPoint angle = event->angleDelta();
        const bool beginPhase = event->phase() == Qt::ScrollBegin;
        const bool endPhase = event->phase() == Qt::ScrollEnd;
        const bool hasPhase = event->phase() != Qt::NoScrollPhase;
        const bool hasPixel = !pixel.isNull() && pixel.y() != 0;
        const bool hasAngle = !angle.isNull() && angle.y() != 0;
        const bool discrete = !hasPhase && !hasPixel && hasAngle && (angle.y() % 120 == 0);

        if (beginPhase && !gestureActive_) {
            beginGesture();
        }

        if (hasPixel || (gestureActive_ && (hasPhase || (!hasPixel && hasAngle)))) {
            double dy = 0.0;
            if (hasPixel) {
                dy = static_cast<double>(pixel.y());
            } else if (hasAngle) {
                dy = static_cast<double>(angle.y()) / 8.0;
            }

            const double t_ms = nowMs();
            if (!gestureActive_) {
                beginGesture();
            }
            if (dy != 0.0) {
                scroll_.update(dy, t_ms);
                applyOffset();
            } else {
                scroll_.update(0.0, t_ms);
            }

            if (endPhase) {
                finishGesture();
            } else if (!hasPhase) {
                endTimer_.start();
            } else {
                endTimer_.stop();
            }

            event->accept();
            return true;
        }

        if (beginPhase && gestureActive_) {
            // Gesture began but no delta in this event; wait for updates/end.
            endTimer_.stop();
            event->accept();
            return true;
        }

        if (endPhase && gestureActive_) {
            finishGesture();
            event->accept();
            return true;
        }

        if (hasAngle) {
            if (discrete) {
                int notches = angle.y() / 120;
                if (notches != 0) {
                    if (gestureActive_) {
                        finishGesture();
                    }
                    if (scroll_.wheel(notches)) {
                        ensureTimer();
                        applyOffset();
                        event->accept();
                        return true;
                    }
                    return false;
                }
            } else {
                const double dy = static_cast<double>(angle.y()) / 8.0;
                const double t_ms = nowMs();
                if (!gestureActive_) {
                    beginGesture();
                }
                scroll_.update(dy, t_ms);
                applyOffset();
                endTimer_.start();
                event->accept();
                return true;
            }
        }

        return false;
    }

    double nowMs() {
        if (!clock_.isValid()) clock_.start();
        return static_cast<double>(clock_.nsecsElapsed()) / 1000000.0;
    }

    void beginGesture() {
        endTimer_.stop();
        syncBounds();
        scroll_.offset = static_cast<double>(bar_->value());
        scroll_.wheel_animating = false;
        scroll_.begin(nowMs());
        gestureActive_ = true;
    }

    void finishGestureFromTimeout() {
        finishGestureInternal(nowMs());
    }

    void finishGesture() {
        finishGestureInternal(nowMs());
    }

    void finishGestureInternal(double t_ms) {
        if (!gestureActive_) return;
        endTimer_.stop();
        const bool consumed = scroll_.end(t_ms);
        gestureActive_ = false;
        syncFromModel();
        if (consumed) {
            stopTimerIfIdle();
            return;
        }
        if (scroll_.is_animating()) {
            ensureTimer();
        } else {
            stopTimerIfIdle();
        }
    }

    void tick() {
        if (gestureActive_) return;
        syncBounds();

        const double barValue = static_cast<double>(bar_->value());
        if (scroll_.is_animating()) {
            if (std::abs(barValue - lastAppliedBarValue_) > 1.5) {
                scroll_.coasting = false;
                scroll_.wheel_animating = false;
                scroll_.coast_v0 = 0.0;
                scroll_.offset = barValue;
                lastAppliedBarValue_ = barValue;
                stopTimerIfIdle();
                return;
            }
        } else {
            scroll_.offset = barValue;
        }

        scroll_.tick(0.016);
        applyOffset();

        if (!scroll_.is_animating()) {
            timer_.stop();
        }
    }

    void applyOffset() {
        syncBounds();
        const int minv = bar_->minimum();
        const int maxv = bar_->maximum();
        int value = static_cast<int>(std::lround(scroll_.offset));
        if (value < minv) value = minv;
        if (value > maxv) value = maxv;
        if (bar_->value() != value) {
            updatingBar_ = true;
            bar_->setValue(value);
            updatingBar_ = false;
        }
        lastAppliedBarValue_ = static_cast<double>(bar_->value());
        scroll_.offset = lastAppliedBarValue_;
        if (scroll_.is_coasting()) {
            scroll_.coast_last_offset = lastAppliedBarValue_;
        }
        scroll_.set_bounds(minv, maxv);
    }

    void syncFromModel() {
        applyOffset();
    }

    void syncBounds() {
        scroll_.set_bounds(bar_->minimum(), bar_->maximum());
    }

    void ensureTimer() {
        if (!timer_.isActive()) timer_.start();
    }

    void stopTimerIfIdle() {
        if (!scroll_.is_animating() && !gestureActive_) timer_.stop();
    }

    QPointer<QScrollArea> area_;
    QScrollBar *bar_ = nullptr;
    KineticScroll scroll_;
    QTimer timer_;
    QTimer endTimer_;
    QElapsedTimer clock_;
    bool gestureActive_ = false;
    bool updatingBar_ = false;
    double lastAppliedBarValue_ = 0.0;
};

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    QWidget window;
    window.setWindowTitle("Kinetic Qt Scroll");
    window.resize(500, 700);

    QScrollArea *scrollArea = new QScrollArea(&window);
    scrollArea->setWidgetResizable(true);

    QWidget *content = new QWidget();
    QVBoxLayout *contentLayout = new QVBoxLayout(content);
    contentLayout->setSpacing(8);
    contentLayout->setContentsMargins(8, 8, 8, 8);

    addMoreBlocks(contentLayout, 40);
    scrollArea->setWidget(content);

    QVBoxLayout *windowLayout = new QVBoxLayout(&window);
    windowLayout->setContentsMargins(0, 0, 0, 0);
    windowLayout->addWidget(scrollArea);

    QScrollBar *bar = scrollArea->verticalScrollBar();
    QObject::connect(bar, &QScrollBar::valueChanged, [bar, contentLayout](int value) {
        const int threshold = static_cast<int>(bar->maximum() * 0.75);
        if (value >= threshold) {
            addMoreBlocks(contentLayout, 10);
        }
    });

    KineticScroller scroller(scrollArea);

    window.show();
    return app.exec();
}
