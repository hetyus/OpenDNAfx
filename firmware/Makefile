CROSS   ?= arm-none-eabi-
CC      = $(CROSS)gcc
OBJCOPY = $(CROSS)objcopy
SIZE    = $(CROSS)size
LD      = $(CROSS)ld

CFLAGS  = -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard -O2 -g \
          -ffunction-sections -fdata-sections -Wall -Wextra -std=gnu11 -ffp-contract=fast -ffreestanding \
          -fno-common -fno-math-errno -Isrc '-DNAM_HOT=__attribute__((section(".ramfunc")))' $(DEFS)
LDFLAGS = -T src/linker.ld -Wl,-u,bridge_inject -nostartfiles -nostdlib -Wl,--gc-sections -lc -lgcc

SRC = src/startup.c src/main.c src/audio.c src/nam_a2lite.c src/rtt.c src/chain.c src/fir.c src/bridge.c src/profiles.c src/qspi.c src/ota.c src/tuner.c

all: build/ge150_passthrough.bin build/ge150_nam_test.bin

src/boot_header_stock.bin:
	@echo "Boot-Header fehlt: aus der eigenen Flash-Sicherung holen mit  tools/extract_boot_header.py <qspi_sicherung.bin>"; exit 1

build/ge150_passthrough.elf: $(SRC) src/linker.ld src/boot_header_stock.bin src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DNAM_MODE=0 $(SRC) $(LDFLAGS) -Wl,-Map=build/ge150_passthrough.map -o $@
	$(SIZE) $@

build/ge150_nam_test.elf: $(SRC) src/linker.ld src/boot_header_stock.bin src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DNAM_MODE=1 $(SRC) $(LDFLAGS) -Wl,-Map=build/ge150_nam_test.map -o $@
	$(SIZE) $@

build/%.bin: build/%.elf
	$(OBJCOPY) -O binary $< $@
	@ls -l $@

clean:
	rm -rf build

# Core M1 only compiles standalone objects. No stock header, link or binary.
.PHONY: core-m1-check core-m1-host-test core-m1-layout-check
CORE_M1_FLAGS = -DOPEN_DNAFX_CORE=1 -DCORE_M1_COMPILE_ONLY=1 -DNAM_MODE=0 -fstack-usage
core-m1-check:
	@mkdir -p build/core-m1
	rm -f build/core-m1/*.su
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/main.c -o build/core-m1/main.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1.c -o build/core-m1/core_m1.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_i2c.c -o build/core-m1/core_m1_i2c.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_sai.c -o build/core-m1/core_m1_sai.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_sai_bridge.c -o build/core-m1/core_m1_sai_bridge.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_supervisor.c -o build/core-m1/core_m1_supervisor.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_codec.c -o build/core-m1/core_m1_codec.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_audio_diag.c -o build/core-m1/core_m1_audio_diag.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_stream.c -o build/core-m1/core_m1_stream.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_rx.c -o build/core-m1/core_m1_rx.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_params.c -o build/core-m1/core_m1_params.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_controls.c -o build/core-m1/core_m1_controls.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_eq.c -o build/core-m1/core_m1_eq.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_signal.c -o build/core-m1/core_m1_signal.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_session.c -o build/core-m1/core_m1_session.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_blocks.c -o build/core-m1/core_m1_blocks.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_timing.c -o build/core-m1/core_m1_timing.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_budget.c -o build/core-m1/core_m1_budget.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_ram_init.c -o build/core-m1/core_m1_ram_init.o
	$(CC) $(CFLAGS) $(CORE_M1_FLAGS) -c src/core_m1_irq_runtime.c -o build/core-m1/core_m1_irq_runtime.o
	@echo "Core M1 compile-only; no bootable firmware produced."

# Relocatable only: audit section budgets, no executable or boot header.
core-m1-layout-check: core-m1-check
	$(LD) -r -T src/core_m1_layout.ld -Map=build/core-m1/layout.map -o build/core-m1/layout.o build/core-m1/main.o build/core-m1/core_m1.o build/core-m1/core_m1_i2c.o build/core-m1/core_m1_sai.o build/core-m1/core_m1_sai_bridge.o build/core-m1/core_m1_supervisor.o build/core-m1/core_m1_codec.o build/core-m1/core_m1_audio_diag.o build/core-m1/core_m1_stream.o build/core-m1/core_m1_rx.o build/core-m1/core_m1_params.o build/core-m1/core_m1_controls.o build/core-m1/core_m1_eq.o build/core-m1/core_m1_signal.o build/core-m1/core_m1_session.o build/core-m1/core_m1_blocks.o build/core-m1/core_m1_timing.o build/core-m1/core_m1_budget.o build/core-m1/core_m1_ram_init.o build/core-m1/core_m1_irq_runtime.o
	python3 ../tools/check_core_layout.py build/core-m1/layout.o
	python3 ../tools/check_core_stack.py build/core-m1
	$(CROSS)nm -S --size-sort build/core-m1/core_m1_budget.o

# Isolated non-executable reset/vector prototype. Never add to runtime link.
.PHONY: core-m1-startup-check
core-m1-startup-check:
	@mkdir -p build/core-m1
	$(CC) -mcpu=cortex-m7 -mthumb -DOPEN_DNAFX_CORE=1 -DCORE_M1_COMPILE_ONLY=1 -c src/core_m1_startup_hold.S -o build/core-m1/startup-hold.o
	python3 ../tools/check_core_startup.py build/core-m1/startup-hold.o
	@if $(CC) -mcpu=cortex-m7 -mthumb -c src/core_m1_startup_hold.S -o build/core-m1/unapproved-startup.o >build/core-m1/startup-guard.log 2>&1; then echo "Missing compile-only guard"; exit 1; fi
	grep -F "Core M1 startup hold is compile-only" build/core-m1/startup-guard.log
	@if $(LD) -r -T src/core_m1_layout.ld -o build/core-m1/forbidden-startup.o build/core-m1/startup-hold.o >build/core-m1/startup-layout-guard.log 2>&1; then echo "Startup must remain outside core-m1 layout"; exit 1; fi
	grep -F "Core audit forbids boot/vectors/external RAM" build/core-m1/startup-layout-guard.log

	$(CC) -mcpu=cortex-m7 -mthumb -c src/core_dsp_ram_loop.S -o build/core-m1/ram-loop.o
	$(OBJCOPY) -O binary --only-section=.text.core_dsp_ram_loop build/core-m1/ram-loop.o build/core-m1/ram-loop.bin
	python3 ../tools/check_core_dsp_ram_loop.py ../tools/core_dsp_ram_loop.cfg build/core-m1/ram-loop.bin
	rm -f build/core-m1/ram-loop.bin
	$(CC) -mcpu=cortex-m7 -mthumb -c src/core_dsp_audio_overlay.S -o build/core-m1/audio-overlay.o
	$(OBJCOPY) -O binary --only-section=.text.core_dsp_audio_overlay build/core-m1/audio-overlay.o build/core-m1/audio-overlay.bin
	python3 ../tools/check_core_dsp_audio_overlay.py ../tools/core_dsp_audio_overlay.cfg build/core-m1/audio-overlay.bin
	rm -f build/core-m1/audio-overlay.bin
	$(CC) -mcpu=cortex-m7 -mthumb -mfloat-abi=soft -Os -ffreestanding -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-stack-protector -Wall -Wextra -Werror -DCORE_DSP_SAI_BENCH -c src/core_dsp_sai_irq.c -o build/core-m1/sai-irq.o
	$(CROSS)objdump -r -j .text.core_dsp_sai_irq build/core-m1/sai-irq.o > build/core-m1/sai-irq-relocations.txt
	$(CROSS)nm -u build/core-m1/sai-irq.o > build/core-m1/sai-irq-undefined.txt
	$(OBJCOPY) -O binary --only-section=.text.core_dsp_sai_irq build/core-m1/sai-irq.o build/core-m1/sai-irq.bin
	python3 ../tools/check_core_dsp_sai_irq.py build/core-m1/sai-irq.bin build/core-m1/sai-irq-relocations.txt build/core-m1/sai-irq-undefined.txt ../tools/core_dsp_sai_irq_live.cfg
	rm -f build/core-m1/sai-irq.bin
	$(CC) -mcpu=cortex-m7 -mthumb -mfloat-abi=soft -c src/core_dsp_ram_start.S -o build/core-m1/ram-start.o
	$(CC) -mcpu=cortex-m7 -mthumb -mfloat-abi=soft -Os -ffreestanding -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-stack-protector -Wall -Wextra -Werror -DCORE_DSP_RAM_RUNTIME -c src/core_dsp_ram_runtime.c -o build/core-m1/ram-runtime.o
	$(LD) -T src/core_dsp_ram_runtime.ld -o build/core-m1/ram-runtime.elf build/core-m1/ram-start.o build/core-m1/ram-runtime.o build/core-m1/sai-irq.o
	$(CROSS)nm -n build/core-m1/ram-runtime.elf > build/core-m1/ram-runtime-symbols.txt
	$(CROSS)nm -u build/core-m1/ram-runtime.elf > build/core-m1/ram-runtime-undefined.txt
	$(CROSS)objdump -r build/core-m1/ram-runtime.elf > build/core-m1/ram-runtime-relocations.txt
	$(OBJCOPY) -O binary build/core-m1/ram-runtime.elf build/core-m1/ram-runtime.bin
	python3 ../tools/check_core_dsp_ram_runtime.py build/core-m1/ram-runtime.bin build/core-m1/ram-runtime-symbols.txt build/core-m1/ram-runtime-undefined.txt build/core-m1/ram-runtime-relocations.txt
	rm -f build/core-m1/ram-runtime.elf build/core-m1/ram-runtime.bin

HOST_CC ?= cc
core-m1-host-test:
	@mkdir -p build/core-m1
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DCORE_DSP_SAI_HOST_TEST src/core_dsp_sai_irq.c tests/core_dsp_sai_irq_test.c -o build/core-m1/host-sai-irq-bench
	build/core-m1/host-sai-irq-bench
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -Isrc src/core_m1.c tests/core_m1_test.c -o build/core-m1/host-test
	build/core-m1/host-test

	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -Isrc src/core_m1.c tests/core_m1_boot_test.c -o build/core-m1/host-boot-test
	build/core-m1/host-boot-test

	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1_i2c.c tests/core_m1_i2c_test.c -o build/core-m1/host-i2c-test
	build/core-m1/host-i2c-test
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1_sai.c tests/core_m1_sai_test.c -o build/core-m1/host-sai-test
	build/core-m1/host-sai-test
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1_codec.c tests/core_m1_codec_test.c -o build/core-m1/host-codec-test
	build/core-m1/host-codec-test
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1_codec.c src/core_m1_sai.c src/core_m1_audio_diag.c tests/core_m1_audio_diag_test.c -o build/core-m1/host-audio-diag-test
	build/core-m1/host-audio-diag-test
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1.c src/core_m1_stream.c tests/core_m1_stream_test.c -o build/core-m1/host-stream-test
	build/core-m1/host-stream-test
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -pthread -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1.c src/core_m1_stream.c src/core_m1_rx.c tests/core_m1_rx_test.c -o build/core-m1/host-rx-test
	build/core-m1/host-rx-test

	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1.c src/core_m1_stream.c src/core_m1_rx.c src/core_m1_params.c tests/core_m1_params_test.c -o build/core-m1/host-params-test
	build/core-m1/host-params-test

	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1.c src/core_m1_params.c src/core_m1_controls.c tests/core_m1_controls_test.c -o build/core-m1/host-controls-test
	build/core-m1/host-controls-test

	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1.c src/core_m1_params.c src/core_m1_controls.c src/core_m1_eq.c tests/core_m1_eq_test.c -lm -o build/core-m1/host-eq-test
	build/core-m1/host-eq-test

	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1.c src/core_m1_params.c src/core_m1_controls.c src/core_m1_eq.c src/core_m1_signal.c tests/core_m1_signal_test.c -lm -o build/core-m1/host-signal-test
	build/core-m1/host-signal-test

	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -pthread -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1.c src/core_m1_stream.c src/core_m1_rx.c src/core_m1_params.c src/core_m1_controls.c src/core_m1_eq.c src/core_m1_signal.c src/core_m1_session.c tests/core_m1_session_test.c -lm -o build/core-m1/host-session-test
	build/core-m1/host-session-test

	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -pthread -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1.c src/core_m1_stream.c src/core_m1_rx.c src/core_m1_params.c src/core_m1_controls.c src/core_m1_eq.c src/core_m1_signal.c src/core_m1_session.c src/core_m1_blocks.c src/core_m1_timing.c tests/core_m1_blocks_test.c -lm -o build/core-m1/host-blocks-test
	build/core-m1/host-blocks-test

	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1.c src/core_m1_stream.c src/core_m1_rx.c src/core_m1_params.c src/core_m1_controls.c src/core_m1_eq.c src/core_m1_signal.c src/core_m1_session.c src/core_m1_blocks.c src/core_m1_timing.c tests/core_m1_timing_test.c -lm -o build/core-m1/host-timing-test
	build/core-m1/host-timing-test

	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1.c src/core_m1_stream.c src/core_m1_rx.c src/core_m1_params.c src/core_m1_controls.c src/core_m1_eq.c src/core_m1_signal.c src/core_m1_session.c src/core_m1_blocks.c src/core_m1_timing.c src/core_m1_sai.c src/core_m1_sai_bridge.c tests/core_m1_sai_bridge_test.c -lm -o build/core-m1/host-sai-bridge-test
	build/core-m1/host-sai-bridge-test

	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1.c src/core_m1_stream.c src/core_m1_rx.c src/core_m1_params.c src/core_m1_controls.c src/core_m1_eq.c src/core_m1_signal.c src/core_m1_session.c src/core_m1_blocks.c src/core_m1_timing.c src/core_m1_sai.c src/core_m1_sai_bridge.c src/core_m1_codec.c src/core_m1_audio_diag.c src/core_m1_supervisor.c tests/core_m1_supervisor_test.c -lm -o build/core-m1/host-supervisor-test
	build/core-m1/host-supervisor-test

	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1_ram_init.c tests/core_m1_ram_init_test.c -o build/core-m1/host-ram-init-test
	build/core-m1/host-ram-init-test

	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DCORE_M1_HOST_TEST=1 -Isrc src/core_m1.c src/core_m1_ram_init.c src/core_m1_irq_runtime.c src/core_m1_stream.c src/core_m1_rx.c src/core_m1_params.c src/core_m1_controls.c src/core_m1_eq.c src/core_m1_signal.c src/core_m1_session.c src/core_m1_blocks.c src/core_m1_timing.c src/core_m1_sai.c src/core_m1_sai_bridge.c src/core_m1_codec.c src/core_m1_audio_diag.c src/core_m1_supervisor.c tests/core_m1_irq_runtime_test.c -lm -o build/core-m1/host-irq-runtime-test
	build/core-m1/host-irq-runtime-test

	python3 ../tools/test_core_dsp_snapshot.py

