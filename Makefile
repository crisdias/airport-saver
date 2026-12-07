CC ?= gcc
CXX ?= g++
PKG_CONFIG ?= pkg-config

PACKAGES := sdl2 cairo glesv2 libcurl
PKG_CFLAGS := $(shell $(PKG_CONFIG) --cflags $(PACKAGES))
PKG_LIBS := $(shell $(PKG_CONFIG) --libs $(PACKAGES))

CFLAGS ?= -O2
CXXFLAGS ?= -O2
WARN := -Wall -Wextra -Wpedantic

BUILD := build
BIN := $(BUILD)/airport-saver
TEST_GEO := $(BUILD)/test-geo
TEST_TRACKER := $(BUILD)/test-tracker

.PHONY: all clean check previews

all: $(BIN)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/viewer.o: src/viewer.c src/viewer.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 $(WARN) $(PKG_CFLAGS) -c $< -o $@

$(BUILD)/geo.o: src/geo.cpp src/geo.hpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(WARN) -c $< -o $@

$(BUILD)/tracker.o: src/tracker.cpp src/tracker.hpp src/geo.hpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(WARN) -c $< -o $@

$(BUILD)/feeds.o: src/feeds.cpp src/feeds.hpp src/tracker.hpp src/geo.hpp src/json_mini.hpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(WARN) $(PKG_CFLAGS) -c $< -o $@

$(BUILD)/scene.o: src/scene.cpp src/scene.hpp src/geo.hpp src/tracker.hpp src/rio_map_data.h | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(WARN) -c $< -o $@

$(BUILD)/main.o: src/main.cpp src/scene.hpp src/geo.hpp src/tracker.hpp src/feeds.hpp src/json_mini.hpp src/viewer.h | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(WARN) -c $< -o $@

$(BIN): $(BUILD)/viewer.o $(BUILD)/geo.o $(BUILD)/tracker.o $(BUILD)/feeds.o $(BUILD)/scene.o $(BUILD)/main.o
	$(CXX) $^ $(PKG_LIBS) -lpthread -lm -o $@

$(TEST_GEO): tests/test_geo.cpp src/geo.cpp src/geo.hpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(WARN) -Isrc tests/test_geo.cpp src/geo.cpp -lm -o $@

$(TEST_TRACKER): tests/test_tracker.cpp src/tracker.cpp src/feeds.cpp src/geo.cpp src/tracker.hpp src/feeds.hpp src/geo.hpp src/json_mini.hpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(WARN) -Isrc $(PKG_CFLAGS) tests/test_tracker.cpp src/tracker.cpp src/feeds.cpp src/geo.cpp $(PKG_LIBS) -lpthread -lm -o $@

check: $(BIN) $(TEST_GEO) $(TEST_TRACKER)
	$(TEST_GEO)
	$(TEST_TRACKER)
	sh tests/check.sh $(BIN)

previews: $(BIN)
	SDL_VIDEODRIVER=offscreen $(BIN) --demo --scene rio --size 1920x1080 --seed 7 --time 20 --snapshot $(BUILD)/preview-rio-demo.png
	SDL_VIDEODRIVER=offscreen $(BIN) --demo --scene sdu --size 1920x1080 --seed 7 --time 20 --snapshot $(BUILD)/preview-sdu-demo.png
	SDL_VIDEODRIVER=offscreen $(BIN) --demo --scene gig --size 1920x1080 --seed 7 --time 20 --snapshot $(BUILD)/preview-gig-demo.png
	SDL_VIDEODRIVER=offscreen $(BIN) --demo --scene tma --size 1920x1080 --seed 7 --time 20 --snapshot $(BUILD)/preview-tma-demo.png

clean:
	rm -rf $(BUILD)/*.o $(BIN) $(TEST_GEO) $(TEST_TRACKER) $(BUILD)/preview-*.png $(BUILD)/check-*.png
