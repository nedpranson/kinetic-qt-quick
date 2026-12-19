# Build the app by calling pkg-config to find Qt 6 Widgets flags.
CXX ?= g++
QT6_CFLAGS := $(shell pkg-config --cflags Qt6Widgets)
QT6_LIBS   := $(shell pkg-config --libs Qt6Widgets)

TARGET := kinetic-qt-scroll
SOURCE := main.cpp
OBJECT := main.o

.PHONY: all clean

all: $(TARGET)

# -fPIC is needed to build against the system Qt libraries on this distro.
$(OBJECT): $(SOURCE)
	$(CXX) -std=c++17 -fPIC $(QT6_CFLAGS) -c $(SOURCE) -o $(OBJECT)

$(TARGET): $(OBJECT)
	$(CXX) $(OBJECT) -o $(TARGET) $(QT6_LIBS)

clean:
	rm -f $(TARGET) $(OBJECT)
