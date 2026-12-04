# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
# nxdk build of the probe suite: make (NXDK_DIR set) -> bin/default.xbe and xbox-hw-probe.iso.
# EXTRA passes build options, e.g. make EXTRA='-DPROBE_NO_SOUND' (README.md lists them).
XBE_TITLE = Xbox\ HW\ Probe
GEN_XISO = xbox-hw-probe.iso
SRCS = $(CURDIR)/main.c
CFLAGS += -Wunused-function $(EXTRA)

include $(NXDK_DIR)/Makefile

# The section names for the progress count (harness/data.h), made from the sources before main.c is compiled.
$(OBJS): $(CURDIR)/sections.inc
$(CURDIR)/sections.inc: $(CURDIR)/tools/sections.sh $(wildcard $(CURDIR)/tests/*/*.h)
	sh $(CURDIR)/tools/sections.sh > $@
