TARGET := bin/kinetic-qt-scroll
SOURCES := main.cpp kinetic.cpp
HEADERS := kinetic.h

QT6_CFLAGS := $(shell pkg-config --cflags Qt6Widgets)
QT6_LIBS := $(shell pkg-config --libs Qt6Widgets)

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	@mkdir -p $(@D)
	$(CXX) -std=c++17 -fPIC $(QT6_CFLAGS) $(SOURCES) -o $@ $(QT6_LIBS)

clean:
	rm -rf bin
