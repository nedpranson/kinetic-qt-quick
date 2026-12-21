TARGET := bin/split-scroll
SOURCES := examples/split_scroll.cpp kinetic.cpp
HEADERS := kinetic.h

QT6_CFLAGS := $(shell pkg-config --cflags Qt6Quick Qt6Qml)
QT6_LIBS := $(shell pkg-config --libs Qt6Quick Qt6Qml)
MOC ?= $(shell qmake6 -query QT_HOST_LIBEXECS)/moc

CXXFLAGS := -std=c++20 -fPIC -Wall -Wextra -I. -Ibin

.PHONY: all clean run

all: $(TARGET)

bin/kinetic.moc: kinetic.cpp $(HEADERS)
	@mkdir -p $(@D)
	$(MOC) $(QT6_CFLAGS) kinetic.cpp -o $@

$(TARGET): $(SOURCES) $(HEADERS) bin/kinetic.moc
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(QT6_CFLAGS) $(SOURCES) -o $@ $(QT6_LIBS)

run: $(TARGET)
	./$(TARGET)

clean:
	rm -rf bin
