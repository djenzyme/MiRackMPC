# 64-bit ARM (MPC Live III and similar): arch.mk only knows 32-bit ARM boards by their device tree.
# Treat aarch64 as ARM (GLES, ARM maths) and tune for the RK3588-class CPU (Cortex-A76 + A55).
ifneq (,$(findstring aarch64,$(CPU)))
	CPU := arm64-aarch64
	ARM_CPU_FLAGS := -march=armv8.2-a -mtune=cortex-a76
endif
