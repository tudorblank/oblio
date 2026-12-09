# Oblio glass Plugin

CXX ?= g++
CXXFLAGS = -fPIC -g -O2 -std=c++23 -Wall -Wextra -Wpedantic -Wshadow
# Never ask for an executable stack, whatever an object or the linker defaults to:
# glibc 2.41+ refuses to load such a library.
LDFLAGS = -shared -Wl,-z,noexecstack
INCLUDES = $(shell pkg-config --cflags hyprland pixman-1 libdrm)
LIBS = $(shell pkg-config --libs hyprland) -ldl

# Shown by `hyprctl plugin list`. Release builds pass OBLIO_GLASS_VERSION; other
# builds describe their own checkout (never an enclosing repository), keeping
# only characters safe in a C string. Changing it needs `make clean`.
ifndef OBLIO_GLASS_VERSION
OBLIO_GLASS_VERSION := $(shell [ -e .git ] && git describe --tags --dirty 2>/dev/null | sed 's/^v//' | tr -cd 'A-Za-z0-9._+-')
endif
ifeq ($(OBLIO_GLASS_VERSION),)
OBLIO_GLASS_VERSION := dev
endif
CXXFLAGS += -DOBLIO_GLASS_VERSION='"$(OBLIO_GLASS_VERSION)"'

# Keeps two loaded copies from sharing their globals. GCC only, whatever CXX calls it: clang has no such flag.
ifneq ($(shell $(CXX) --version 2>/dev/null | grep -c 'Free Software Foundation'),0)
	CXXFLAGS += --no-gnu-unique
endif

TARGET = oblio-glass.so
# one line: tools/lint reads it
SOURCES = src/BackgroundDamageObserver.cpp src/Config.cpp src/Diagnostics.cpp src/GlassDecoration.cpp src/GlassLayerSurface.cpp src/GlassRenderer.cpp src/GlobalState.cpp src/LoadGuard.cpp src/LuaApi.cpp src/main.cpp src/Notify.cpp src/PassElements.cpp src/RenderLayerHook.cpp src/Shaders.cpp src/WindowGlass.cpp
OBJ = $(SOURCES:.cpp=.o)
HEADERS = $(wildcard src/*.hpp)

all: $(TARGET)

%.o : %.cpp $(HEADERS)
	@echo "[$(CXX)] $<"
	@$(CXX) -c $(CXXFLAGS) $(INCLUDES) $< -o $@

$(TARGET): $(OBJ)
	@echo "Linking $(TARGET)..."
	@$(CXX) $(LDFLAGS) $(OBJ) -o $@ $(LIBS)
	@echo "Done!"

clean:
	rm -f $(OBJ) $(TARGET)

# The parts that need no Hyprland, twice: as they are, then with the address and undefined-behaviour
# sanitizers. Needs hyprutils only.
TEST_DIR ?= $(if $(XDG_CACHE_HOME),$(XDG_CACHE_HOME),$(HOME)/.cache)/oblio-glass-check
TEST_FLAGS = -std=c++23 -g -O1 -Wall -Wextra -Wpedantic -Wshadow -Werror $(shell pkg-config --cflags hyprutils)
TEST_LIBS = $(shell pkg-config --libs hyprutils)

test: $(TEST_DIR)/normal $(TEST_DIR)/sanitize
	@$(TEST_DIR)/normal
	@ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=1 $(TEST_DIR)/sanitize

$(TEST_DIR)/normal: tests/main.cpp $(HEADERS)
	@mkdir -p $(@D)
	@$(CXX) $(TEST_FLAGS) $< -o $@ $(TEST_LIBS)

$(TEST_DIR)/sanitize: tests/main.cpp $(HEADERS)
	@mkdir -p $(@D)
	@$(CXX) $(TEST_FLAGS) -fsanitize=address,undefined -fno-sanitize-recover=all $< -o $@ $(TEST_LIBS)

.PHONY: all clean test
