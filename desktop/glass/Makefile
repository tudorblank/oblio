# Oblio glass Plugin

CXX ?= g++
CXXFLAGS = -fPIC -g -O2 -std=c++23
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
SOURCES = src/main.cpp src/LoadGuard.cpp src/GlassDecoration.cpp src/GlassPassElement.cpp src/GlassRenderer.cpp src/GlassLayerSurface.cpp src/GlassLayerPassElement.cpp src/GlassLayerCompositeElement.cpp src/BackgroundDamageObserver.cpp src/PluginConfig.cpp src/ShaderManager.cpp src/Diagnostics.cpp src/GlassSnapshotElement.cpp src/Frost.cpp src/Contour.cpp src/GeometryEvents.cpp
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

.PHONY: all clean
