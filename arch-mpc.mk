# 64-bit ARM (MPC Live III and similar): arch.mk only knows 32-bit ARM boards by their device tree.
# Treat aarch64 as ARM (GLES, ARM maths) and tune for the RK3588-class CPU (Cortex-A76 + A55).
ifneq (,$(findstring aarch64,$(CPU)))
	CPU := arm64-aarch64
	ARM_CPU_FLAGS := -march=armv8.2-a -mtune=cortex-a76
endif
# 32-bit build for first-generation MPCs (MPC One, Live, X, Key...: RK3288, Cortex-A17, the same chip as
# the ASUS Tinker Board that miRack was made on). Set by ci/cross-arm32.sh.
ifdef MPC_ARM32
	CPU := armv7l
	ARM_CPU_FLAGS := -mcpu=cortex-a17 -mfpu=neon-vfpv4 -mfloat-abi=hard
endif
