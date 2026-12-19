#include "kinetic.h"

#include <QApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QWidget>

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

static QScrollArea *makeScrollArea(QWidget *parent) {
    QScrollArea *area = new QScrollArea(parent);
    area->setWidgetResizable(true);

    QWidget *content = new QWidget();
    QVBoxLayout *contentLayout = new QVBoxLayout(content);
    contentLayout->setSpacing(8);
    contentLayout->setContentsMargins(8, 8, 8, 8);
    addMoreBlocks(contentLayout, 40);
    area->setWidget(content);

    QScrollBar *bar = area->verticalScrollBar();
    QObject::connect(bar, &QScrollBar::valueChanged, [bar, contentLayout](int value) {
        const int threshold = static_cast<int>(bar->maximum() * 0.75);
        if (value >= threshold) {
            addMoreBlocks(contentLayout, 10);
        }
    });

    kinetic::Enable(area);
    return area;
}

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    QWidget window;
    window.setWindowTitle("Kinetic Qt Scroll");
    window.resize(1000, 700);

    QHBoxLayout *windowLayout = new QHBoxLayout(&window);
    windowLayout->setContentsMargins(0, 0, 0, 0);
    windowLayout->setSpacing(0);
    windowLayout->addWidget(makeScrollArea(&window));
    windowLayout->addWidget(makeScrollArea(&window));

    window.show();
    return app.exec();
}
