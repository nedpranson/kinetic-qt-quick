TARGET := bin/split-scroll
SOURCES := examples/split_scroll.cpp kinetic.cpp
HEADERS := kinetic.h

QT6_CFLAGS := $(shell pkg-config --cflags Qt6Widgets)
QT6_LIBS := $(shell pkg-config --libs Qt6Widgets)

CXXFLAGS := -std=c++20 -fPIC -Wall -Wextra -I.

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(QT6_CFLAGS) $(SOURCES) -o $@ $(QT6_LIBS)

clean:
	rm -rf bin
