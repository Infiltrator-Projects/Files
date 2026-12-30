# SPDX-License-Identifier: GPL-3.0-or-later
.DEFAULT_GOAL := all
.DELETE_ON_ERROR:
COMMON_REVISION := 40229eeab44333eb49039826aca43e6e70e5259b
COMMON_VERSION := 1.19.98
DEPENDENCIES :=
PROFILE ?= portable
OUT := build/$(PROFILE)
IDENTITY := -DFILES_VERSION='"$(strip $(file <VERSION))~rewrite1"' -DFILES_PROFILE='"$(PROFILE)"'
CXXFLAGS := $(IDENTITY) -std=c++20 -Wall -Wextra -Wpedantic -Wshadow -Werror -Wformat=2
BASE := -Icommon/include -Isrc -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-pie -ffunction-sections -fdata-sections -fstack-protector-strong -mstack-protector-guard=global -fvisibility=hidden -fno-unwind-tables -fno-asynchronous-unwind-tables
CXXFLAGS += $(BASE) -fno-rtti -fno-exceptions -fno-threadsafe-statics
LINK := -static -nostdlib -no-pie -Wl,-e,_start,--gc-sections,-z,defs,-z,noexecstack,--build-id=none
ifeq ($(PROFILE),portable)
TUNE := -march=x86-64 -mtune=generic -O2 -flto
else ifeq ($(PROFILE),native)
TUNE := -march=native -mtune=native -O3 -flto
else ifeq ($(PROFILE),aggressive)
TUNE := -march=native -mtune=native -O3 -flto
PGODIR := $(abspath $(OUT)/data)
ifeq ($(TRAIN),1)
INSTRUMENT := -fprofile-generate=$(PGODIR)
else
INSTRUMENT := -fprofile-use=$(PGODIR) -Werror=missing-profile -fprofile-correction
endif
else ifeq ($(PROFILE),debug)
TUNE := -O0 -g
else
$(error Unknown profile)
endif
SOURCES := $(wildcard src/*.cpp)
COMMON_UNITS := design arithmetic temporal config core timing i18n posix posix_io posix_path
COMMON_OBJECTS := $(addprefix $(OUT)/common-,$(addsuffix .o,$(COMMON_UNITS)))
OBJECTS := $(patsubst src/%.cpp,$(OUT)/%.o,$(SOURCES)) $(COMMON_OBJECTS)
.PHONY: all check common-check clean deb
all: $(OUT)/files
common-check:
	@test "$$(cat common/VERSION)" = "$(COMMON_VERSION)"
	@if test -e common/.git; then test "$$(git -C common rev-parse HEAD)" = "$(COMMON_REVISION)"; fi
$(OUT):
	mkdir -p $@
$(OUT)/common-%.o: common/src/%.c src/common_ascii.h Makefile | $(OUT) common-check
	$(CC) -std=c11 -D_GNU_SOURCE=1 $(BASE) $(TUNE) -include src/common_ascii.h -MMD -MP -c $< -o $@
$(OUT)/%.o: src/%.cpp Makefile VERSION | $(OUT) common-check
	$(CXX) $(CXXFLAGS) $(TUNE) $(if $(filter runtime,$*),,$(INSTRUMENT)) -MMD -MP -c $< -o $@
$(OUT)/files: $(OBJECTS) tools/audit.sh
	$(CXX) $(LINK) $(TUNE) $(OBJECTS) -o $@
	bash tools/audit.sh $@
$(OUT)/driver: $(filter-out $(OUT)/runtime.o,$(OBJECTS)) tests/driver.cpp
	$(CXX) $(CXXFLAGS) $(TUNE) $(INSTRUMENT) -no-pie -Wl,--gc-sections $^ -o $@
check: $(OUT)/files $(OUT)/driver
	bash tests/workspace.sh $(OUT)/driver
	bash tools/audit.sh $<
	bash tests/acceptance.sh $<
deb: check
	bash tools/package.sh $(OUT)/files $(PROFILE)
clean:
	rm -rf build dist
-include $(OBJECTS:.o=.d)


# Hosted diagnostics run outside the production and PGO object directories.
.PHONY: sanitise
sanitise: common-check
	mkdir -p build/diagnostics
	for unit in $(COMMON_UNITS); do $(CC) -std=c11 -D_GNU_SOURCE=1 -Icommon/include -include src/common_ascii.h -ffunction-sections -fdata-sections -fsanitize=address,undefined -c common/src/$$unit.c -o build/diagnostics/common-$$unit.o || exit 1; done
	$(CXX) $(IDENTITY) -std=c++20 -O0 -g -fno-omit-frame-pointer -no-pie -fsanitize=address,undefined -fno-sanitize-recover=all -Icommon/include -Isrc tests/driver.cpp $(filter-out src/runtime.cpp,$(SOURCES)) -Wl,--gc-sections $(addprefix build/diagnostics/common-,$(addsuffix .o,$(COMMON_UNITS))) -o build/diagnostics/driver
	bash tests/workspace.sh build/diagnostics/driver
	bash tests/acceptance.sh build/diagnostics/driver
	python3 tests/archives.py build/diagnostics/driver

.PHONY: native-deb
native-deb:
	rm -rf build/aggressive
	mkdir -p build/aggressive/data
	$(MAKE) PROFILE=aggressive TRAIN=1 build/aggressive/driver
	bash tests/workspace.sh build/aggressive/driver
	bash tests/acceptance.sh build/aggressive/driver
	test -n "$$(find build/aggressive/data -name '*.gcda' -size +0c -print -quit)"
	rm -f build/aggressive/*.o build/aggressive/driver
	$(MAKE) PROFILE=aggressive deb
