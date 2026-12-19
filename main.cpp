#include <QApplication>
#include <QFrame>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QWidget>

// Creates one colored "content" block.
static QFrame *makeColorBlock(QWidget *parent = nullptr) {
    QFrame *block = new QFrame(parent);
    block->setFixedHeight(120);
    block->setFrameShape(QFrame::StyledPanel);

    // Pick a random color and apply it as the block's background.
    const int r = QRandomGenerator::global()->bounded(256);
    const int g = QRandomGenerator::global()->bounded(256);
    const int b = QRandomGenerator::global()->bounded(256);
    block->setStyleSheet(QString("background-color: rgb(%1, %2, %3);").arg(r).arg(g).arg(b));

    return block;
}

// Adds a batch of new blocks to the list.
static void addMoreBlocks(QVBoxLayout *contentLayout, int count) {
    for (int i = 0; i < count; ++i) {
        contentLayout->addWidget(makeColorBlock());
    }
}

int main(int argc, char *argv[]) {
    // QApplication manages the Qt application (event loop, global setup).
    QApplication app(argc, argv);

    // Main window.
    QWidget window;
    window.setWindowTitle("Kinetic Qt Scroll - Template");
    window.resize(500, 700);

    // QScrollArea gives us the default scrollable view.
    QScrollArea *scrollArea = new QScrollArea(&window);
    scrollArea->setWidgetResizable(true); // Let the content widget resize with the scroll area.

    // This widget holds all the scrollable content.
    QWidget *content = new QWidget();
    QVBoxLayout *contentLayout = new QVBoxLayout(content);
    contentLayout->setSpacing(8);
    contentLayout->setContentsMargins(8, 8, 8, 8);

    // Start with some content so there is something to scroll.
    addMoreBlocks(contentLayout, 20);

    // Put the content widget inside the scroll area.
    scrollArea->setWidget(content);

    // A simple layout for the window that just holds the scroll area.
    QVBoxLayout *windowLayout = new QVBoxLayout(&window);
    windowLayout->setContentsMargins(0, 0, 0, 0);
    windowLayout->addWidget(scrollArea);

    // When the user scrolls near the bottom, add more blocks.
    // This uses the default scroll bar behavior; no custom scrolling/kinetics.
    QScrollBar *bar = scrollArea->verticalScrollBar();
    QObject::connect(bar, &QScrollBar::valueChanged, [bar, contentLayout](int value) {
        // "Near bottom" means we've scrolled past 75% of the available range.
        const int threshold = static_cast<int>(bar->maximum() * 0.75);
        if (value >= threshold) {
            addMoreBlocks(contentLayout, 10);
        }
    });

    window.show();

    // Runs the Qt event loop until the window is closed.
    return app.exec();
}
