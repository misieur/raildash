# ----------------------------
# Makefile Options
# ----------------------------

NAME ?= RAILDASH
ICON ?= icon.png
DESCRIPTION ?= "Rail Dash"
COMPRESSED ?= YES
ARCHIVED ?= YES

CFLAGS ?= -Wall -Wextra -O2
CXXFLAGS ?= -Wall -Wextra -O2

# ----------------------------

# Toolchain: cedev-config on PATH, or pass CEDEV=/path/to/CEdev
CEDEV ?= $(shell cedev-config --prefix 2>/dev/null)
ifeq ($(strip $(CEDEV)),)
$(error CE toolchain not found: put CEdev/bin on PATH or run make CEDEV=/path/to/CEdev)
endif
CEDEV_TOOLCHAIN ?= $(CEDEV)
export PATH := $(CEDEV)/bin:$(PATH)

include $(CEDEV)/meta/makefile.mk
