# Called by build-win32.cmd and build-linux.bash with PLATFORM and CONFIG.
# Builds xo-app first, from ../xo-app, with the same platform and config.

PLATFORM ?= linux
CONFIG ?= debug

ROOT := ..
XA := $(ROOT)/../xo-app
# The line reader is paradise's, the one that reads what this tool writes.
PARADISE_SRC := $(ROOT)/../paradise/src
XA_OUT := $(XA)/out/$(PLATFORM)-$(CONFIG)
OUT := $(ROOT)/out/$(PLATFORM)-$(CONFIG)
OBJ := $(OUT)/obj

ifeq ($(PLATFORM),win32)
ifeq ($(OS),Windows_NT)
SHELL := cmd.exe
.SHELLFLAGS := /c
XA_SYSROOT ?= C:/msys64/mingw64
mkdir = if not exist "$(subst /,\,$1)" mkdir "$(subst /,\,$1)" 2>nul & if exist "$(subst /,\,$1)" (ver >nul) else exit /b 1
run = $(subst /,\,$1)
else
# Cross-built elsewhere with llvm-mingw's clang first on PATH.
ifndef XA_SYSROOT
$(error XA_SYSROOT should be llvm-mingw's x86_64-w64-mingw32 directory)
endif
mkdir = mkdir -p $1
# The tools the build runs are Windows exes too, so they go through Wine.
run = wine $1
endif
CC := clang --target=x86_64-w64-windows-gnu --sysroot=$(XA_SYSROOT)
LDFLAGS_PLATFORM := -fuse-ld=lld
EXE := .exe
SYSLIBS := -luser32 -lgdi32 -lwinmm -lshell32 -lole32 -luuid -lopengl32 -lwinhttp \
           -lcrypt32 -lbcrypt -lws2_32 -liphlpapi -lsecur32
else ifeq ($(PLATFORM),linux)
CC := clang
LDFLAGS_PLATFORM := -fuse-ld=lld
EXE :=
SYSLIBS := -lX11 -lXext -lXcursor -lGL -ldbus-1 -lpthread -ldl -lm
mkdir = mkdir -p $1
run = $1
else
$(error PLATFORM must be win32 or linux)
endif

CFLAGS := -std=c89 -pedantic -Wall -Wextra -Wno-comment -MMD -MP \
          -I$(XA)/src/inc -I. -I$(PARADISE_SRC)
LDFLAGS := $(LDFLAGS_PLATFORM)
TESTS :=

# Built for size, matching xo-app. test-release shares these so the tests run
# what ships.
RELEASE_CFLAGS := -Os -DNDEBUG -flto -ffunction-sections -fdata-sections
RELEASE_LDFLAGS := -flto -Wl,--gc-sections

ifeq ($(CONFIG),debug)
CFLAGS += -O0 -g -DXA_DEBUG -Werror
else ifeq ($(CONFIG),release)
CFLAGS += $(RELEASE_CFLAGS)
LDFLAGS += $(RELEASE_LDFLAGS) -s
else ifeq ($(CONFIG),test)
CFLAGS += -O0 -g -DXA_DEBUG -Werror
TESTS := 1
else ifeq ($(CONFIG),test-release)
CFLAGS += $(RELEASE_CFLAGS)
LDFLAGS += $(RELEASE_LDFLAGS)
TESTS := 1
else ifeq ($(CONFIG),asan)
SAN := -fsanitize=address,undefined -fno-omit-frame-pointer
CFLAGS += -O1 -g -DXA_DEBUG -Werror $(SAN)
LDFLAGS += $(SAN)
TESTS := 1
else ifeq ($(CONFIG),tsan)
SAN := -fsanitize=thread
CFLAGS += -O1 -g -DXA_DEBUG -Werror $(SAN)
LDFLAGS += $(SAN)
TESTS := 1
else
$(error unknown CONFIG $(CONFIG))
endif

XA_LIB := $(XA_OUT)/libxo-app.a
XA_TEST_LIB := $(XA_OUT)/libxo-app-test.a

# paradise's words, as paradise's makefile makes them: the table, and the ids
# catalog.c and update.c look them up by, from paradise's strings/en.po by
# xo-app's tools/strings, which xo-app's build makes. All the features, as
# paradise's tests have.
STRINGS_TOOL := $(XA_OUT)/tools/strings$(EXE)
STRINGS_PO := $(PARADISE_SRC)/../strings/en.po
XA_STRINGS_PO := $(XA)/strings/en.po
STRINGS_H := $(OBJ)/gen/paradise_strings.h
GEN_OBJ := $(OBJ)/gen/paradise_strings.o
CFLAGS += -I$(OBJ)/gen

# The index and paradise's line reader, shared by the tool and the tests.
# main.c is the tool alone.
LIB_SRC := index.c
LIB_OBJ := $(LIB_SRC:%.c=$(OBJ)/%.o) $(OBJ)/paradise/lines.o
MAIN_OBJ := $(OBJ)/main.o
# The tests also run what the tool writes through paradise's catalog.
PARADISE_TEST_OBJ := $(OBJ)/paradise/catalog.o $(OBJ)/paradise/update.o
TEST_SRC := $(wildcard $(ROOT)/test/*.c)
TEST_OBJ := $(TEST_SRC:$(ROOT)/test/%.c=$(OBJ)/test/%.o)

ifdef TESTS
ALL := $(OUT)/tests$(EXE)
else
ALL := $(OUT)/catalog-index$(EXE)
endif

.PHONY: all xo-app format format-check
all: $(ALL)

# xo-app decides for itself what needs rebuilding.
xo-app:
	$(MAKE) --no-print-directory -C $(XA)/src PLATFORM=$(PLATFORM) \
	    CONFIG=$(CONFIG)

$(XA_LIB) $(XA_TEST_LIB): xo-app

$(OBJ)/%.o: %.c
	@$(call mkdir,$(@D))
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ)/paradise/%.o: $(PARADISE_SRC)/%.c
	@$(call mkdir,$(@D))
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ)/test/%.o: $(ROOT)/test/%.c
	@$(call mkdir,$(@D))
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ)/gen/%.o: $(OBJ)/gen/%.c
	@$(call mkdir,$(@D))
	$(CC) $(CFLAGS) -c $< -o $@

# After xo-app's build, which makes the tool. A pattern, so make knows the
# one recipe makes the .c and the .h, and with the header's name as clang's
# .d files have it on Windows.
STRINGS_WIN_H := $(if $(filter Windows_NT,$(OS)),$(subst /,\,$(OBJ))\gen\paradise_%.h)
$(OBJ)/gen/paradise_%.c $(OBJ)/gen/paradise_%.h $(STRINGS_WIN_H): \
    $(STRINGS_PO) $(XA_STRINGS_PO) $(XA_LIB)
	@$(call mkdir,$(@D))
	$(call run,$(STRINGS_TOOL)) gen --name paradise_strings --prefix P \
	    --all-features --base $(XA_STRINGS_PO) $(STRINGS_PO) $(OBJ)/gen/paradise_$*.c \
	    $(OBJ)/gen/paradise_$*.h
.SECONDARY: $(OBJ)/gen/paradise_strings.c $(STRINGS_H) \
            $(subst %,strings,$(STRINGS_WIN_H))
$(OBJ)/gen/paradise_strings.d: ;
$(LIB_OBJ) $(MAIN_OBJ) $(TEST_OBJ) $(PARADISE_TEST_OBJ): | $(STRINGS_H)

$(OUT)/catalog-index$(EXE): $(MAIN_OBJ) $(LIB_OBJ) $(GEN_OBJ) xo-app
	$(CC) $(LDFLAGS) $(MAIN_OBJ) $(LIB_OBJ) $(GEN_OBJ) $(XA_LIB) $(SYSLIBS) -o $@

$(OUT)/tests$(EXE): $(TEST_OBJ) $(LIB_OBJ) $(PARADISE_TEST_OBJ) $(GEN_OBJ) xo-app
	$(CC) $(LDFLAGS) $(TEST_OBJ) $(LIB_OBJ) $(PARADISE_TEST_OBJ) $(GEN_OBJ) $(XA_TEST_LIB) $(XA_LIB) \
	    $(SYSLIBS) -o $@

-include $(LIB_OBJ:.o=.d) $(MAIN_OBJ:.o=.d) $(TEST_OBJ:.o=.d) $(PARADISE_TEST_OBJ:.o=.d)

FORMAT_FILES := $(wildcard *.c *.h $(ROOT)/test/*.c $(ROOT)/test/*.h)

# Pinned to clang-format 23, as xo-app is: 21 and 23 format some code
# differently. CLANG_FORMAT names another binary.
CLANG_FORMAT ?= clang-format
CLANG_FORMAT_VERSION = $(shell $(CLANG_FORMAT) --version)
check_clang_format = $(if $(findstring version 23.,$(CLANG_FORMAT_VERSION)),,\
    $(error clang-format 23 is needed, $(CLANG_FORMAT) is: \
    $(CLANG_FORMAT_VERSION)))

format:
	$(check_clang_format)
	$(CLANG_FORMAT) -i $(FORMAT_FILES)

format-check:
	$(check_clang_format)
	$(CLANG_FORMAT) --dry-run --Werror $(FORMAT_FILES)
