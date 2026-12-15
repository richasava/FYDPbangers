# ALIVE Host-Compilable Native DLL + Python Test Suite Makefile
# Compiles REAL firmware/Core/Src/*.c and src_game/Source/ALIVEGame/Private/*.cpp
# into build/libalive_native.dll (with thin HAL/UE5 mocks), then runs Python unittest.

CC       := gcc
CXX      := g++
PYTHON   := python
CFLAGS   := -std=c11 -O2 -Wall -Wextra -Werror -DWCL_DEBUG_DUMP=0
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Werror

ROOT     := ..
FW_INC   := $(ROOT)/firmware/Core/Inc
FW_SRC   := $(ROOT)/firmware/Core/Src
AGE_PUB  := $(ROOT)/src_game/Source/ALIVEGame/Public
AGE_PRIV := $(ROOT)/src_game/Source/ALIVEGame/Private

HAL_MOCK := mocks/stm32_hal
UE5_SHIM := mocks/ue5_shim
BUILD    := build
DLL      := $(BUILD)/libalive_native.dll

C_SRCS := $(FW_SRC)/cobs.c \
          $(FW_SRC)/alive.pb.c \
          $(FW_SRC)/pb_common.c \
          $(FW_SRC)/pb_encode.c \
          $(FW_SRC)/pb_decode.c \
          $(FW_SRC)/wcl.c \
          $(FW_SRC)/bau_imu.c \
          $(FW_SRC)/bau_ppg.c \
          $(FW_SRC)/bau_gsr.c \
          $(FW_SRC)/bau_haptics.c \
          $(FW_SRC)/bau_scheduler.c \
          $(HAL_MOCK)/hal_mock.c

CPP_SRCS := $(AGE_PRIV)/AliveProto.cpp \
            $(AGE_PRIV)/Core/AliveBiometricCalibration.cpp \
            $(AGE_PRIV)/Core/AliveEngagementFsm.cpp \
            $(AGE_PRIV)/Core/AliveHapticDispatcher.cpp \
            native/alive_ffi.cpp

C_OBJS   := $(patsubst %.c,$(BUILD)/%.o,$(notdir $(C_SRCS)))
CPP_OBJS := $(patsubst %.cpp,$(BUILD)/%.o,$(notdir $(CPP_SRCS)))

.PHONY: all native unit e2e sim clean

all: unit e2e sim

native: $(DLL)

$(BUILD):
	@if not exist "$(BUILD)" mkdir "$(BUILD)"

# Compile real C firmware sources + thin STM32 HAL mock
$(BUILD)/%.o: $(FW_SRC)/%.c | $(BUILD)
	$(CC) $(CFLAGS) -I$(HAL_MOCK) -I$(FW_INC) -c $< -o $@

$(BUILD)/hal_mock.o: $(HAL_MOCK)/hal_mock.c | $(BUILD)
	$(CC) $(CFLAGS) -I$(HAL_MOCK) -c $< -o $@

# Compile real C++ UE5 / AGE sources + FFI bridge
$(BUILD)/AliveProto.o: $(AGE_PRIV)/AliveProto.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(UE5_SHIM) -I$(AGE_PUB) -c $< -o $@

$(BUILD)/%.o: $(AGE_PRIV)/Core/%.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(AGE_PUB) -c $< -o $@

$(BUILD)/alive_ffi.o: native/alive_ffi.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(UE5_SHIM) -I$(HAL_MOCK) -I$(FW_INC) -I$(AGE_PUB) -c $< -o $@

# Self-contained Windows DLL (statically links MinGW C/C++/winpthread runtimes for MSVC Python ctypes)
$(DLL): $(C_OBJS) $(CPP_OBJS)
	$(CXX) -shared -O2 $(C_OBJS) $(CPP_OBJS) -o $@ \
		-static-libgcc -static-libstdc++ -Wl,-Bstatic -lstdc++ -lpthread -Wl,-Bdynamic -lm

unit: $(DLL)
	@echo --- Running Phase 2 Python Unit Test Library against REAL compiled C/C++ DLL ---
	$(PYTHON) -m unittest discover -s unit -p "test_*.py" -v

e2e: $(DLL)
	@echo --- Running Phase 3 Virtual-Time E2E Suite (F1-F8, N1-N7) against REAL compiled C/C++ DLL ---
	$(PYTHON) -m unittest discover -s e2e -p "test_*.py" -v

sim: $(DLL)
	@echo --- Running Phase 4 CLI Simulator and Live MQTT Loopback Tests ---
	$(PYTHON) -m unittest discover -s sim -p "test_*.py" -v

clean:
	@if exist "$(BUILD)" rmdir /s /q "$(BUILD)"
