CXX = c++
CPPFLAGS += -Iinclude
CXXFLAGS = -std=c++23 -Wall -Wextra -Wpedantic -O0 -g -pthread

# Optional sanitizers, e.g. SANITIZE=address,undefined or SANITIZE=thread.
# Each choice gets its own directory so instrumented objects never mix.
SANITIZE =
SANITIZE_FLAGS := $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-omit-frame-pointer)
BUILD_DIR := build$(if $(SANITIZE),/$(SANITIZE))

TARGET := $(BUILD_DIR)/tcp-relay
SOURCES := $(wildcard src/*.cpp)
OBJECTS := $(patsubst src/%.cpp,$(BUILD_DIR)/%.o,$(SOURCES))
DEPS := $(OBJECTS:.o=.d)

.DELETE_ON_ERROR:
.PHONY: all run clean

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CXX) $(CXXFLAGS) $(SANITIZE_FLAGS) $(LDFLAGS) $^ $(LDLIBS) -o $@

# Depending on the Makefile rebuilds objects when the flags above change.
$(BUILD_DIR)/%.o: src/%.cpp Makefile | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(SANITIZE_FLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR):
	mkdir -p $@

run: $(TARGET)
	./$(TARGET) $(ARGS)

clean:
	$(RM) -r build

-include $(DEPS)
