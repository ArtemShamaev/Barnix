CC = gcc
LD = ld
OBJCOPY = objcopy

# Source directories: kernel core, filesystem, Linux ABI, shell and drivers.
KERNEL_DIRS = include/abi kernel kernel/fs kernel/linux kernel/shell drivers/input drivers/net drivers/sound drivers/storage drivers/usb drivers/video
INCLUDES = -I. $(addprefix -I,$(KERNEL_DIRS))

# WERROR=-Werror turns warnings into errors (CI uses it).
WERROR ?=
CFLAGS = -O2 -m32 -march=i386 -mno-sse -mno-mmx -msoft-float -ffreestanding -nostdlib -fno-pie -fno-pic -fno-stack-protector -U_FORTIFY_SOURCE -Wall $(WERROR) $(INCLUDES)
LDFLAGS = -m elf_i386 -T kernel/linker.ld

OBJS = $(addprefix build/,$(addsuffix .o,\
	boot \
	kernel \
	barnix \
	fs \
	elf \
	elf_format \
	elf_enter \
	disk \
	storage_pci \
	wifi_iwl \
	wifi_rtw8821ce \
	rtw8821c_tables \
	net \
	net_e1000 \
	net_pcnet \
	net_realtek \
	net_tcp \
	net_vwifi \
	wifi \
	wifi_crypto \
	linux_task \
	linux_tty \
	linux_net \
	linux_proc \
	linux_unix \
	linux_input \
	linux_memory \
	linux_pages \
	linux_exec \
	linux_syscall \
	linux_idt \
	linux_int80 \
	linux_tss \
	linux_user \
	usb_storage \
	usb_hid \
	usb_xhci \
	usb_legacy \
	bssh \
	bssh_runner \
	shell_parse \
	keyboard \
	timer \
	mouse \
	text \
	font \
	console_video \
	video_rgb \
	memory \
	smp \
	acpi \
	smp_entry \
	fault \
	fault_entry \
	irq \
	irq_entry \
	rtc \
	audio \
	system_sound \
	settings \
	lang \
	))

DEPS = $(OBJS:.o=.d)
CFLAGS += -MMD -MP

.PHONY: debug-net all rebuild apps usb-disk run run-net run-net-pcnet run-cd run-cd-gcc run_usb clean distclean test test-elf test-shell test-usb test-repo test-web test-gouse-web test-wifi test-wifi-qemu test-text test-lang test-install run-setup
.DELETE_ON_ERROR:

$(OBJS): makefile

.DEFAULT_GOAL := all

ISO_DIR = iso
BOOT_DIR = $(ISO_DIR)/boot
GRUB_DIR = $(BOOT_DIR)/grub

all: barnix.iso setup

rebuild:
	$(MAKE) clean
	$(MAKE) all

# Programs use SSE2 for float/double (as Windows 10 requires): Pentium 4 /
# Athlon 64 or newer. The kernel itself stays integer-only. Like Win32, the
# kernel only guarantees a 4-byte aligned stack when it calls into a program
# (entry, parallel() jobs on other cores), so programs realign it themselves
# where SSE spills need 16 bytes: movaps on a misaligned stack is a #GP.
APP_FP = -march=pentium4 -mfpmath=sse -mincoming-stack-boundary=2
APP_CFLAGS = -m32 $(APP_FP) -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector -U_FORTIFY_SOURCE -Wall -Wextra $(INCLUDES) -Iapps -Ibarnixiolib
LINUX_COMMANDS = echo pwd cat ls touch write append cp true false uname sleep
# bsracing and vexillum are built from Godot projects outside this repository (see GODOT_PROJECTS below);
# a checkout without them (CI) simply builds without those two games.
GODOT_PROJECTS ?= $(HOME)
EXTERNAL_GAMES = $(if $(wildcard $(GODOT_PROJECTS)/BS_Rasing/assets),bsracing) $(if $(wildcard $(GODOT_PROJECTS)/Vexillum_Sands_of_Egypt/scripts),vexillum)
COMMANDS = beep play df diskinfo devices clear rm mkdir cd rmdir stat mv panic sync mount format unmount help init macro bnm get git brm chmod su sudo whoami useradd theme snake pong fdisk paint execute bcc barnocraft gouse gldemo glrunner breachline skyforge barnocraft3 nocubecraft bscities generals spacegun timecheck java nova $(EXTERNAL_GAMES)
APPS = apps/hello.elf apps/fileio.elf apps/theme.elf apps/snake.elf apps/asciiart.elf apps/excuse.elf apps/fortune.elf apps/pong.elf $(addprefix apps/bin/,$(sort $(COMMANDS) $(LINUX_COMMANDS)))

apps: $(APPS)

apps/%.elf: apps/%.c apps/start.c apps/runtime.c kernel/text.c barnixiolib/stdio.c barnixiolib/stdio.h apps/barnix_app.h include/abi/app_abi.h apps/app.ld scripts/mark_barnix_elf.py makefile
	$(CC) $(APP_CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,apps/app.ld apps/start.c apps/runtime.c kernel/text.c barnixiolib/stdio.c $< -o $@
	python3 scripts/mark_barnix_elf.py $@

apps/bin/%: apps/%.c apps/command.h apps/start.c apps/runtime.c kernel/text.c barnixiolib/stdio.c barnixiolib/stdio.h apps/barnix_app.h include/abi/app_abi.h apps/app.ld scripts/mark_barnix_elf.py makefile
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,apps/app.ld apps/start.c apps/runtime.c kernel/text.c barnixiolib/stdio.c $< -o $@
	python3 scripts/mark_barnix_elf.py $@

# Execute shares the SDK graphics implementation, without a packaged SDK dependency.
apps/bin/execute: apps/execute.c apps/start.c apps/runtime.c kernel/text.c BDK/runtime/graphics.c BDK/include/barnix_graphics.h BDK/include/barnix_api.h apps/barnix_app.h include/abi/app_abi.h apps/app.ld makefile
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -DBARNIX_IN_TREE -IBDK/include -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,apps/app.ld apps/start.c apps/runtime.c kernel/text.c BDK/runtime/graphics.c apps/execute.c -o $@
	python3 scripts/mark_barnix_elf.py $@

apps/bin/bcc: apps/bcc.c apps/bcc_template.inc apps/start.c apps/runtime.c kernel/text.c barnixiolib/stdio.c barnixiolib/stdio.h apps/barnix_app.h include/abi/app_abi.h apps/app.ld makefile
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,apps/app.ld apps/start.c apps/runtime.c kernel/text.c barnixiolib/stdio.c apps/bcc.c -o $@
	python3 scripts/mark_barnix_elf.py $@

# Barnocraft: mipmapped textures and the sine table are generated from the PNG;
# graphics and input come from the BDK Barnix Graphics library.
apps/barnocraft_assets.h: apps/barnocraft_textures.png scripts/barnocraft_assets.py
	python3 scripts/barnocraft_assets.py $< $@
# Sound effects: sounds/*.wav (CC0, see sounds/LICENSE.txt) become mu-law
# tables, one header per program; the name prefix picks the clips.
sound_args = $(foreach f,$(sort $(wildcard sounds/$(1)_*.wav)),$(patsubst $(1)_%,%,$(notdir $(basename $(f))))=$(f))
apps/barnocraft_sounds.h: $(wildcard sounds/bc_*.wav) scripts/sound_assets.py
	python3 scripts/sound_assets.py $@ bcs $(call sound_args,bc)
apps/gouse/gouse_sounds.h: $(wildcard sounds/g_*.wav) scripts/sound_assets.py
	python3 scripts/sound_assets.py $@ gs $(call sound_args,g)
apps/arcade_sounds.h: $(wildcard sounds/arc_*.wav) scripts/sound_assets.py
	python3 scripts/sound_assets.py $@ arc $(call sound_args,arc)
drivers/sound/system_sounds.h: $(wildcard sounds/sys_*.wav) scripts/sound_assets.py
	python3 scripts/sound_assets.py $@ sys $(call sound_args,sys)
BARNOCRAFT_CORE = apps/barnocraft_game.c apps/barnocraft_game.h apps/barnocraft_assets.h apps/barnocraft_sounds.h
# The raycaster runs per pixel: -O3 on top of the SSE2 program flags.
apps/barnocraft_game.o: $(BARNOCRAFT_CORE) BDK/include/barnix_gfx.h BDK/include/barnix_sound.h include/abi/app_abi.h include/abi/audio.h makefile
	$(CC) $(APP_CFLAGS) -O3 -DBARNIX_IN_TREE -IBDK/include -c apps/barnocraft_game.c -o $@
APP_GFX_DEPS = apps/command.h apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c BDK/include/barnix_gfx.h BDK/include/barnix_sound.h include/abi/audio.h BDK/include/barnix_api.h apps/barnix_app.h include/abi/app_abi.h include/abi/keyboard.h include/abi/mouse.h apps/app.ld scripts/mark_barnix_elf.py makefile
# Sound commands use the BDK Barnix Sound library.
APP_SOUND_DEPS = apps/command.h apps/start.c apps/runtime.c kernel/text.c BDK/runtime/sound.c BDK/include/barnix_sound.h BDK/include/barnix_api.h apps/barnix_app.h include/abi/app_abi.h include/abi/audio.h apps/app.ld scripts/mark_barnix_elf.py makefile
apps/bin/beep apps/bin/play: apps/bin/%: apps/%.c $(APP_SOUND_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -DBARNIX_IN_TREE -IBDK/include -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,apps/app.ld apps/start.c apps/runtime.c kernel/text.c BDK/runtime/sound.c $< -o $@
	python3 scripts/mark_barnix_elf.py $@

# Network commands use the BDK Barnix Net library (HTTP, TLS, inflate).
BNET_RUNTIME = BDK/runtime/net.c BDK/runtime/http.c BDK/runtime/tls.c BDK/runtime/x509.c BDK/runtime/pk.c BDK/runtime/crypto.c BDK/runtime/inflate.c
BNET_DEPS = $(BNET_RUNTIME) BDK/runtime/bnet.h BDK/runtime/tls.h BDK/include/barnix_net.h include/abi/netinfo.h apps/command.h apps/start.c apps/runtime.c kernel/text.c apps/barnix_app.h include/abi/app_abi.h apps/app.ld scripts/mark_barnix_elf.py makefile
apps/bin/get apps/bin/git: apps/bin/%: apps/%.c $(BNET_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -DBARNIX_IN_TREE -IBDK/include -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,apps/app.ld apps/start.c apps/runtime.c kernel/text.c $(BNET_RUNTIME) $< -o $@
	python3 scripts/mark_barnix_elf.py $@
# brm also unpacks Debian packages: xz-embedded (apps/xz, 0BSD).
XZ_SOURCES = apps/xz/xz_crc32.c apps/xz/xz_crc64.c apps/xz/xz_dec_lzma2.c apps/xz/xz_dec_stream.c apps/xz/xz_dec_bcj.c
apps/bin/brm: apps/brm.c apps/brm_debian.inc $(XZ_SOURCES) apps/xz/xz_config.h $(BNET_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -DBARNIX_IN_TREE -IBDK/include -Iapps/xz -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,apps/app.ld apps/start.c apps/runtime.c kernel/text.c $(BNET_RUNTIME) $(XZ_SOURCES) $< -o $@
	python3 scripts/mark_barnix_elf.py $@

# Snake and Pong play arcade sounds.
apps/snake.elf apps/pong.elf: apps/%.elf: apps/%.c apps/game.h apps/arcade_sounds.h $(APP_SOUND_DEPS)
	$(CC) $(APP_CFLAGS) -DBARNIX_IN_TREE -IBDK/include -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,apps/app.ld apps/start.c apps/runtime.c kernel/text.c BDK/runtime/sound.c $< -o $@
	python3 scripts/mark_barnix_elf.py $@
apps/bin/snake apps/bin/pong: apps/bin/%: apps/%.c apps/game.h apps/arcade_sounds.h $(APP_SOUND_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -DBARNIX_IN_TREE -IBDK/include -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,apps/app.ld apps/start.c apps/runtime.c kernel/text.c BDK/runtime/sound.c $< -o $@
	python3 scripts/mark_barnix_elf.py $@

# Barnix OpenGL: the BDK software OpenGL 1.1, float math in SSE2 registers.
BXGL_RUNTIME = BDK/runtime/gl.c BDK/runtime/gl_raster.c BDK/runtime/glu.c BDK/runtime/math.c
BXGL_DEPS = $(BXGL_RUNTIME) BDK/runtime/gl_internal.h BDK/include/GL/gl.h BDK/include/GL/glu.h BDK/include/barnix_opengl.h BDK/include/math.h
apps/bin/gldemo: apps/gldemo.c $(BXGL_DEPS) $(APP_GFX_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -DBARNIX_IN_TREE -IBDK/include -IBDK/runtime -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,apps/app.ld -ffunction-sections -fdata-sections apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c $(BXGL_RUNTIME) $< -o $@
	python3 scripts/mark_barnix_elf.py $@

BREACHLINE_SOURCES = apps/breachline.c apps/breachline_data.inc apps/breachline_game.inc apps/breachline_ai.inc apps/breachline_maps.h apps/breachline_textures.h apps/breachline_models.inc apps/breachline_models.bin apps/breachline_arms.bin
apps/breachline_maps.h: scripts/breachline_maps.js
	@test -f $@ || { echo "apps/breachline_maps.h is generated: node scripts/breachline_maps.js <Breachline>/maps.js $@"; exit 1; }
apps/bin/breachline: $(BREACHLINE_SOURCES) $(BXGL_DEPS) $(APP_GFX_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -O3 -DBXGL_NO_SMALL_ARENA -DBARNIX_IN_TREE -IBDK/include -IBDK/runtime -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,apps/app.ld -ffunction-sections -fdata-sections apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c $(BXGL_RUNTIME) apps/breachline.c -lgcc -o $@
	python3 scripts/mark_barnix_elf.py $@

SKYFORGE_SOURCES = apps/skyforge.c apps/skyforge_world.inc apps/skyforge_phys.inc apps/skyforge_specs.inc apps/skyforge_missions.inc apps/skyforge_gfx.inc
apps/bin/skyforge: $(SKYFORGE_SOURCES) $(BXGL_DEPS) $(APP_GFX_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -O3 -DBXGL_NO_SMALL_ARENA -DBARNIX_IN_TREE -IBDK/include -IBDK/runtime -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,apps/app.ld -ffunction-sections -fdata-sections apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c $(BXGL_RUNTIME) apps/skyforge.c -lgcc -o $@
	python3 scripts/mark_barnix_elf.py $@

BARNOCRAFT3_SOURCES = apps/barnocraft3.c apps/bc3_play.inc apps/bc3_data.inc apps/bc3_atlas.bin
apps/bin/barnocraft3: $(BARNOCRAFT3_SOURCES) $(BXGL_DEPS) $(APP_GFX_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -O3 -DBXGL_NO_SMALL_ARENA -DBARNIX_IN_TREE -IBDK/include -IBDK/runtime -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,apps/app.ld -ffunction-sections -fdata-sections apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c $(BXGL_RUNTIME) apps/barnocraft3.c -lgcc -o $@
	python3 scripts/mark_barnix_elf.py $@

NOCUBECRAFT_SOURCES = apps/nocubecraft.c apps/ncc_data.inc apps/ncc_world.inc apps/ncc_mesh.inc apps/ncc_play.inc apps/ncc_atlas.bin
apps/bin/nocubecraft: $(NOCUBECRAFT_SOURCES) $(BXGL_DEPS) $(APP_GFX_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -O3 -DBXGL_NO_SMALL_ARENA -DBARNIX_IN_TREE -IBDK/include -IBDK/runtime -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,apps/app.ld -ffunction-sections -fdata-sections apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c $(BXGL_RUNTIME) apps/nocubecraft.c -lgcc -o $@
	python3 scripts/mark_barnix_elf.py $@

BSCITIES_SOURCES = apps/bscities.c apps/bsc_defs.inc apps/bsc_sim.inc apps/bsc_draw.inc
apps/bin/bscities: $(BSCITIES_SOURCES) $(BXGL_DEPS) $(APP_GFX_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -O3 -DBXGL_NO_SMALL_ARENA -DBARNIX_IN_TREE -IBDK/include -IBDK/runtime -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,apps/app.ld -ffunction-sections -fdata-sections apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c $(BXGL_RUNTIME) apps/bscities.c -lgcc -o $@
	python3 scripts/mark_barnix_elf.py $@

GENERALS_SOURCES = apps/generals.c apps/gen_defs.inc apps/gen_sim.inc apps/gen_game.inc
apps/bin/generals: $(GENERALS_SOURCES) $(BXGL_DEPS) $(APP_GFX_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -O3 -DBXGL_NO_SMALL_ARENA -DBARNIX_IN_TREE -IBDK/include -IBDK/runtime -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,apps/app.ld -ffunction-sections -fdata-sections apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c $(BXGL_RUNTIME) apps/generals.c -lgcc -o $@
	python3 scripts/mark_barnix_elf.py $@

SPACEGUN_SOURCES = apps/spacegun.c apps/sg_common.inc apps/sg_space.inc apps/sg_station.inc
apps/bin/spacegun: $(SPACEGUN_SOURCES) $(BXGL_DEPS) $(APP_GFX_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -O3 -DBXGL_NO_SMALL_ARENA -DBARNIX_IN_TREE -IBDK/include -IBDK/runtime -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,apps/app.ld -ffunction-sections -fdata-sections apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c $(BXGL_RUNTIME) apps/spacegun.c -lgcc -o $@
	python3 scripts/mark_barnix_elf.py $@

apps/bin/glrunner: apps/glrunner.c $(BXGL_DEPS) $(APP_GFX_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -DBARNIX_IN_TREE -IBDK/include -IBDK/runtime -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,apps/app.ld -ffunction-sections -fdata-sections apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c $(BXGL_RUNTIME) $< -o $@
	python3 scripts/mark_barnix_elf.py $@

# BJVM: a Java 8 virtual machine with LWJGL 2 on Barnix OpenGL. The class
# library (apps/java/lib) is compiled by the host javac into rt.jar and
# linked into the program; tools/gen_gl.py writes the GL bindings.
JAVA_DIR = apps/java
JAVA_SOURCES = $(addprefix $(JAVA_DIR)/,vm.c heap.c class.c interp.c thread.c natives.c natives_core.c natives_io.c natives_lwjgl.c natives_gl.c main.c platform_barnix.c libc_barnix.c)
JAVA_LIB = $(shell find $(JAVA_DIR)/lib -name '*.java' 2>/dev/null)
$(JAVA_DIR)/obj/rt.jar: $(JAVA_LIB) $(JAVA_DIR)/build_rt.py
	mkdir -p $(JAVA_DIR)/obj
	python3 $(JAVA_DIR)/build_rt.py $@
$(JAVA_DIR)/natives_gl.c: $(JAVA_DIR)/tools/gen_gl.py $(JAVA_DIR)/tools/gl_ext.py BDK/include/GL/gl.h
	python3 $(JAVA_DIR)/tools/gen_gl.py
apps/bin/java: $(JAVA_SOURCES) $(JAVA_DIR)/jvm.h $(JAVA_DIR)/lwjgl_gl.h $(JAVA_DIR)/rt.S $(JAVA_DIR)/obj/rt.jar BDK/runtime/inflate.c $(BXGL_DEPS) $(APP_GFX_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -DBARNIX_IN_TREE -IBDK/include -IBDK/runtime -I$(JAVA_DIR) -DRT_JAR='"$(JAVA_DIR)/obj/rt.jar"' -Wno-unused-parameter -Wno-override-init -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,apps/app.ld -ffunction-sections -fdata-sections apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/inflate.c $(BXGL_RUNTIME) $(JAVA_SOURCES) $(JAVA_DIR)/rt.S -lgcc -o $@
	python3 scripts/mark_barnix_elf.py $@

# Nova is a host-side compiler. Its Java 8 output runs on BJVM in Barnix.
NOVA_SOURCES = $(wildcard tools/nova/src/main/java/nova/*.java)
NOVA_EXAMPLES = $(patsubst tools/nova/examples/%.nova,tools/nova/build/examples/%.jar,$(wildcard tools/nova/examples/*.nova))
.PHONY: nova nova-check nova-image
nova: $(NOVA_EXAMPLES)
tools/nova/build/nova.jar: $(NOVA_SOURCES) tools/nova/build.sh
	bash tools/nova/build.sh
tools/nova/build/examples/%.jar: tools/nova/examples/%.nova tools/nova/build/nova.jar
	mkdir -p tools/nova/build/examples
	java -jar tools/nova/build/nova.jar build $< -o $@
nova-check: tools/nova/build/nova.jar
	bash tools/nova/tests/run.sh
nova-image: live-ext2.img nova
	python3 scripts/install_nova.py live-ext2.img tools/nova/build/examples

apps/bin/barnocraft: apps/barnocraft.c apps/barnocraft_game.o $(BARNOCRAFT_CORE) $(APP_GFX_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -DBARNIX_IN_TREE -IBDK/include -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,apps/app.ld apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c apps/barnocraft_game.o apps/barnocraft.c -o $@
	python3 scripts/mark_barnix_elf.py $@

# Happy Gouse: the windowed environment and its built-in applications.
# The browser engine and Gouse Web are built for size (-Os), so Happy Gouse
# stays compact alongside the JavaScript engine.
GOUSE_WEB_SOURCES = $(wildcard apps/gouse/web_*.c) apps/gouse/app_browser.c
GOUSE_WEB_OBJECTS = $(patsubst apps/gouse/%.c,apps/gouse/obj/%.o,$(GOUSE_WEB_SOURCES))
GOUSE_SOURCES = $(filter-out apps/gouse/js_platform.c $(GOUSE_WEB_SOURCES),$(wildcard apps/gouse/*.c))
# QuickJS is built with SSE2 math and a pinned, freestanding musl support archive.
WEB_LIBC = apps/gouse/obj/musl/lib/libc.a
WEB_JS_FLAGS = -m32 $(APP_FP) -Os -ffreestanding -fno-pie -fno-pic -fno-stack-protector -U_FORTIFY_SOURCE -ffunction-sections -fdata-sections -D_GNU_SOURCE -DBARNIX_JS -DCONFIG_VERSION='"2025-09-13"' -nostdinc -isystem apps/gouse/obj/musl/obj/include -isystem apps/gouse/obj/musl/include -isystem apps/gouse/obj/musl/arch/i386 -isystem apps/gouse/obj/musl/arch/generic -isystem $(shell $(CC) -print-file-name=include)
WEB_JS_NAMES = quickjs dtoa libregexp libunicode cutils
WEB_JS_HOST_OBJECTS = $(addprefix apps/gouse/obj/host_,$(addsuffix .o,$(WEB_JS_NAMES)))
apps/gouse/obj/host_%.o: apps/gouse/vendor/quickjs/%.c
	mkdir -p apps/gouse/obj
	$(CC) -O1 -g -fsanitize=address,undefined -D_GNU_SOURCE -DBARNIX_JS -DCONFIG_VERSION=\"2025-09-13\" -c $< -o $@
WEB_JS_OBJECTS = $(addprefix apps/gouse/obj/js_,$(addsuffix .o,$(WEB_JS_NAMES))) apps/gouse/obj/js_platform.o
$(WEB_LIBC): scripts/build_web_libc.py apps/gouse/vendor/musl-1.2.5.tar.gz
	python3 scripts/build_web_libc.py > /tmp/barnix-web-libc-build.log 2>&1
apps/gouse/obj/js_%.o: apps/gouse/vendor/quickjs/%.c $(WEB_LIBC)
	$(CC) $(WEB_JS_FLAGS) -DNDEBUG -c $< -o $@
apps/gouse/obj/js_platform.o: apps/gouse/js_platform.c $(WEB_LIBC)
	$(CC) $(WEB_JS_FLAGS) -Iapps/gouse/obj/musl/src/internal -Iapps/gouse/obj/musl/obj/src/internal -c $< -o $@
apps/gouse/obj/web_js.o apps/gouse/obj/web_canvas.o: apps/gouse/obj/%.o: apps/gouse/%.c apps/gouse/web.h apps/gouse/web_js.h $(WEB_LIBC)
	$(CC) $(WEB_JS_FLAGS) -Wall -Wextra -c $< -o $@
apps/gouse/obj/%.o: apps/gouse/%.c apps/gouse/web.h apps/gouse/gouse.h apps/gouse/gouse_assets.h $(APP_GFX_DEPS)
	mkdir -p apps/gouse/obj
	$(CC) $(filter-out -O2,$(APP_CFLAGS)) -Os -DBARNIX_IN_TREE -IBDK/include -c $< -o $@
apps/gouse/web.bwf: scripts/web_font.py
	python3 scripts/web_font.py $@

apps/gouse/gouse_assets.h: scripts/gouse_assets.py
	python3 scripts/gouse_assets.py $@
# Happy Gouse with Gouse Web: the browser engine (apps/gouse/web_*.c) and
# Barnix Net for HTTP/HTTPS. Its fonts are a data file (scripts/web_font.py).
apps/bin/gouse: $(WEB_JS_OBJECTS) $(WEB_LIBC) $(GOUSE_SOURCES) $(GOUSE_WEB_OBJECTS) apps/gouse/gouse.h apps/gouse/gouse_ru.h apps/gouse/gouse_assets.h apps/gouse/gouse_sounds.h apps/gouse/web.h apps/barnocraft_game.o $(BARNOCRAFT_CORE) $(APP_GFX_DEPS) $(BNET_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -DBARNIX_IN_TREE -IBDK/include -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,apps/app.ld apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c $(BNET_RUNTIME) apps/barnocraft_game.o $(GOUSE_SOURCES) $(GOUSE_WEB_OBJECTS) $(WEB_JS_OBJECTS) $(WEB_LIBC) -lgcc -Wl,--gc-sections -o $@
	@size=$$(stat -c %s $@); if [ $$size -gt 16777216 ]; then echo "$@ is $$size bytes: more than the 16 MiB Barnix file limit"; exit 1; fi
	python3 scripts/mark_barnix_elf.py $@

apps/bin/%.elf: apps/%.elf makefile
	mkdir -p apps/bin
	cp $< $@

USER_CFLAGS = -m32 $(APP_FP) -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector -U_FORTIFY_SOURCE -Wall -Wextra

$(addprefix apps/bin/,$(LINUX_COMMANDS)): apps/bin/%: userland/commands.c userland/start.S userland/syscall.h include/uapi/unistd.h makefile
	mkdir -p apps/bin
	$(CC) $(USER_CFLAGS) -DCOMMAND='"$*"' -nostdlib -static -no-pie -Wl,--build-id=none userland/start.S userland/commands.c -o $@

USB_DISK ?= barnix-usb.img
NET_MODEL ?= e1000
QEMU_NET = -netdev user,id=net0 -device $(NET_MODEL),netdev=net0
# KVM when available, every core (up to 8), an SDL window that locks the
# mouse after a click (Ctrl+Alt+G releases it; QEMU's GTK window cannot hold
# the pointer on Wayland), and Intel HD Audio plus the PC speaker through
# PipeWire/PulseAudio. See scripts/qemu_host.py; QEMU_HOST= disables it all.
QEMU_HOST ?= $(shell python3 scripts/qemu_host.py qemu-system-i386)
# A Wi-Fi card and the WPA2 network "Quemu-Password-root" (password "root")
# for every run target: scripts/virtual_wifi.py starts the access point and
# QEMU with it. QEMU_WIFI= runs without Wi-Fi.
QEMU_WIFI ?= python3 scripts/virtual_wifi.py --

usb-disk: apps scripts/make_usb_disk.py
	python3 scripts/make_usb_disk.py --force $(USB_DISK) $(APPS)

test-elf: apps
	$(CC) -Wall -Wextra $(INCLUDES) tests/elf_test.c -o tests/elf_test
	./tests/elf_test $(APPS)

test:
	$(CC) -ffreestanding -fno-builtin -Wall -Wextra $(INCLUDES) tests/fs_test.c -o tests/fs_test
	python3 tests/ext2_test.py

test-shell: barnix.iso
	python3 tests/shell_test.py

test-usb: barnix.iso
	python3 tests/usb_test.py

test-wifi:
	$(CC) -O2 -Wall -Wextra $(INCLUDES) tests/wifi_crypto_test.c drivers/net/wifi_crypto.c -o tests/wifi_crypto_test
	python3 tests/wifi_crypto_test.py tests/wifi_crypto_test
	$(CC) -O2 -ffreestanding -fno-builtin -Wall -Wextra $(INCLUDES) -Dmemcpy=vw_memcpy -Dmemset=vw_memset -Dmemcmp=vw_memcmp -Dstrcpy=vw_strcpy -c drivers/net/net_vwifi.c -o tests/net_vwifi_host.o
	$(CC) -O2 -Wall -Wextra $(INCLUDES) tests/wifi_test.c drivers/net/wifi.c drivers/net/wifi_crypto.c tests/net_vwifi_host.o -o tests/wifi_test
	python3 tests/wifi_test.py tests/wifi_test

test-web: apps/gouse/web.bwf apps/gouse/web_bootstrap.h $(WEB_JS_HOST_OBJECTS)
	$(CC) -O1 -g -fsanitize=address,undefined -Wall -Wextra $(INCLUDES) -D_GNU_SOURCE -DBARNIX_JS -DCONFIG_VERSION=\"2025-09-13\" tests/web_render.c apps/gouse/web_*.c $(WEB_JS_HOST_OBJECTS) -lm -lz -o tests/web_render
	python3 tests/web_test.py tests/web_render apps/gouse/web.bwf
	$(CC) -O1 -g -fsanitize=address,undefined -Wall -Wextra $(INCLUDES) tests/web_jar_test.c apps/gouse/web_jar.c apps/gouse/web_util.c -o tests/web_jar_test
	./tests/web_jar_test

test-gouse-web: barnix.iso
	python3 tests/gouse_web_qemu_test.py

test-wifi-qemu: barnix.iso
	python3 tests/wifi_qemu_test.py

# One command for the whole suite. `check` runs host-only tests (seconds, no
# QEMU); `check-all` adds the QEMU boot tests (minutes, headless).
CHECK_HOST = test test-text test-shell-parse test-vfs test-font test-elf test-wifi test-permissions test-usb-hid test-mouse test-gl
CHECK_QEMU = test-faults test-timer test-shell test-lang test-linux test-pipe test-pipeline test-exec test-linux-commands test-linux-shell test-process-shell test-preempt test-stop test-install test-execute test-add-elf
.PHONY: check check-all
check: $(CHECK_HOST)
	@echo "check: all host tests passed"
check-all: check $(CHECK_QEMU)
	@echo "check-all: all host and QEMU tests passed"

test-repo:
	bash -n scripts/update-repo.sh
	python3 tests/update_repo_test.py

# =========================
# Compile
# =========================

# Kernel objects go to build/; vpath finds each source in its directory.
vpath %.c $(KERNEL_DIRS)
vpath %.S $(KERNEL_DIRS)

build/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

build/%.o: %.S
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

build/system_sound.o build/k64/drivers/sound/system_sound.o build/k64e/drivers/sound/system_sound.o: drivers/sound/system_sounds.h
build/bssh_runner.o: userland/bssh-run.elf
build/linux_probe.o: userland/linux-probe.elf

userland/bssh-run.elf: userland/bssh-run.c userland/start.S userland/syscall.h kernel/shell/shell_parse.c kernel/shell/shell_parse.h include/uapi/unistd.h makefile
	$(CC) $(USER_CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-Ttext-segment=0x0b000000 userland/start.S userland/bssh-run.c kernel/shell/shell_parse.c -o $@

# =========================
# Kernel
# =========================

kernel.elf: $(OBJS) kernel/linker.ld
	$(LD) $(LDFLAGS) -o kernel.elf $(OBJS)

# =========================
# HDD image
# =========================

# The working disk: the live image grown to 1 GiB (sparse), room for GCC.
barnix-ext2.img: | live-ext2.img
	cp live-ext2.img $@
	truncate -s 1G $@ && resize2fs -p $@ >/dev/null && fallocate --dig-holes $@

live-ext2.img: $(APPS) $(NOVA_EXAMPLES) scripts/make_live_image.py scripts/install_apps.py scripts/install_nova.py scripts/install_minecraft.py scripts/install_firmware.py scripts/system_packages.py certs/roots.bin apps/gouse/web.bwf $(wildcard apps/gouse/examples/*) $(wildcard docs/manual/*)
	python3 scripts/make_live_image.py $@ $(APPS)

GCC_BUILD ?= /tmp/barnix-gcc-port/build2/gcc
BINUTILS_BUILD ?= /tmp/barnix-binutils-port/build

live-ext2-gcc.img: $(APPS) scripts/make_live_image.py scripts/install_apps.py scripts/install_gcc_toolchain.py certs/roots.bin apps/gouse/web.bwf $(wildcard apps/gouse/examples/*)
	python3 scripts/make_live_image.py --gcc-build $(GCC_BUILD) --binutils-build $(BINUTILS_BUILD) $@ $(APPS)

# =========================
# ISO
# =========================

# Hybrid: Legacy BIOS (i386-pc) and UEFI (x86_64-efi), also on a USB stick.
barnix.iso: kernel.elf kernel-efi.elf live-ext2.img kernel/grub.cfg
	mkdir -p $(GRUB_DIR)
	cp -f kernel.elf kernel-efi.elf $(BOOT_DIR)/
	cp -f live-ext2.img $(BOOT_DIR)/
	cp -f kernel/grub.cfg $(GRUB_DIR)/
	grub-mkrescue -o barnix.iso $(ISO_DIR) -- -volid BARNIX

GCC_ISO_DIR = $(ISO_DIR)-gcc
barnix-gcc.iso: kernel.elf kernel-efi.elf live-ext2-gcc.img kernel/grub.cfg
	mkdir -p $(GCC_ISO_DIR)/boot/grub
	cp -f kernel.elf kernel-efi.elf $(GCC_ISO_DIR)/boot/
	cp -f live-ext2-gcc.img $(GCC_ISO_DIR)/boot/live-ext2.img
	cp -f kernel/grub.cfg $(GCC_ISO_DIR)/boot/grub/
	grub-mkrescue -o $@ $(GCC_ISO_DIR) -- -volid BARNIX

# =========================
# Run
# =========================

ifeq ($(FIRMWARE),efi)
run: run-installed
else
# 2 GiB: GCC (brm -S gcc) needs about 1.5 GiB to run from Happy Gouse.
run: barnix.iso barnix-ext2.img
	$(QEMU_WIFI) python3 scripts/managed_disks.py run $(QEMU_HOST) \
		-m 2048M \
		-boot d \
		-drive file=barnix.iso,media=cdrom,if=ide,index=3 \
		-drive file=barnix-ext2.img,format=raw,if=ide \
		$(QEMU_NET)

endif

run-net: barnix.iso barnix-ext2.img
	$(QEMU_WIFI) python3 scripts/managed_disks.py run $(QEMU_HOST) -m 2048M -boot d -drive file=barnix.iso,media=cdrom,if=ide,index=3 \
		-drive file=barnix-ext2.img,format=raw,if=ide \
		$(QEMU_NET)

run-net-pcnet: barnix.iso barnix-ext2.img
	$(QEMU_WIFI) python3 scripts/managed_disks.py run $(QEMU_HOST) -m 512M -boot d -drive file=barnix.iso,media=cdrom,if=ide,index=3 \
		-drive file=barnix-ext2.img,format=raw,if=ide \
		-netdev user,id=net0 -device pcnet,netdev=net0

run-cd: barnix.iso
	$(QEMU_WIFI) python3 scripts/managed_disks.py run $(QEMU_HOST) -m 512M -boot d -drive file=barnix.iso,media=cdrom,if=ide,index=3 $(QEMU_NET)

run-cd-gcc: barnix-gcc.iso
	$(QEMU_WIFI) python3 scripts/managed_disks.py run $(QEMU_HOST) -m 2048M -boot d -drive file=barnix-gcc.iso,media=cdrom,if=ide,index=3 $(QEMU_NET)

run_usb: barnix.iso apps
	@if test ! -f "$(USB_DISK)"; then \
		python3 scripts/make_usb_disk.py "$(USB_DISK)" $(APPS); \
	fi
	$(QEMU_WIFI) python3 scripts/managed_disks.py run $(QEMU_HOST) \
		-m 512M -boot d \
		-drive file=barnix.iso,media=cdrom,if=ide,index=3 \
		$(QEMU_NET) \
		-device piix3-usb-uhci,id=uhci \
		-drive if=none,id=flashfile,file=$(USB_DISK),format=raw \
		-device usb-storage,bus=uhci.0,drive=flashfile,id=flash

# =========================
# Clean
# =========================

clean:
	rm -rf build
	rm -f tests/fs_test tests/fat_test tests/ext4_test tests/vfs_test tests/text_test tests/shell_parse_test
	rm -rf apps/gouse/obj
	rm -f tests/elf_test $(APPS) apps/barnocraft_assets.h apps/gouse/gouse_assets.h apps/barnocraft_game.o apps/barnocraft_sounds.h apps/gouse/gouse_sounds.h apps/arcade_sounds.h drivers/sound/system_sounds.h
	rm -f kernel.elf kernel-test.elf userland/linux-probe.elf userland/exec-parent.elf userland/exec-child.elf userland/fork-probe.elf userland/preempt-probe.elf userland/signal-probe.elf
	rm -f userland/bssh-run.elf userland/pipe-probe.elf
	rm -f barnix.iso barnix-setup.iso kernel-efi.elf
	rm -f Setup/kernel.elf Setup/kernel-efi.elf
	rm -f live-ext2.img
	rm -rf iso
	rm -rf Setup/build

distclean: clean
	rm -f barnix-ext2.img

-include $(DEPS)

.PHONY: install-apps add-programm add-program
install-apps: apps
	python3 scripts/install_apps.py barnix-ext2.img $(APPS)

# Install one or more user-built programs. The positional form is intentional:
# `make add-programm apps/calc.elf` first builds the ELF target, then imports it.
PROGRAM_GOALS = $(filter apps/%.elf,$(MAKECMDGOALS))
PROGRAM_GOALS += $(PROGRAM)
add-programm: $(PROGRAM_GOALS) barnix-ext2.img
	@test -n "$(strip $(PROGRAM_GOALS))" || (echo "usage: make add-programm apps/program.elf"; exit 2)
	python3 scripts/install_apps.py barnix-ext2.img $(PROGRAM_GOALS)
add-program: add-programm

.PHONY: test-install
test-install: apps
	python3 tests/install_test.py

.PHONY: test-text test-lang
test-text:
	$(CC) -m32 -fno-builtin -Wall -Wextra $(INCLUDES) tests/text_test.c kernel/text.c drivers/input/keyboard.c kernel/timer.c drivers/input/mouse.c kernel/lang.c -o tests/text_test
	./tests/text_test

test-lang: barnix.iso
	python3 tests/lang_test.py

userland/linux-probe.elf: userland/linux-probe.S userland/linux-file-probe.c
	$(CC) $(APP_CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none userland/linux-probe.S userland/linux-file-probe.c -o $@


.PHONY: test-linux
test-linux: kernel-test.elf live-ext2.img
	python3 tests/linux_test.py

.PHONY: test-linux-large-loader
test-linux-large-loader: kernel-test.elf live-ext2.img userland/linux-probe.elf
	python3 tests/linux_large_loader_test.py

userland/linux-high-probe.elf: userland/linux-probe.S userland/linux-file-probe.c
	$(CC) $(USER_CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-Ttext-segment=0x80000000 $^ -o $@

.PHONY: test-linux-large-window
test-linux-large-window: kernel-test.elf live-ext2.img userland/linux-high-probe.elf
	python3 tests/linux_large_window_test.py

.PHONY: test-linux-big-file
test-linux-big-file: kernel-test.elf userland/linux-probe.elf
	python3 tests/linux_big_file_test.py

.PHONY: test-linux-shell
test-linux-shell: barnix.iso userland/linux-probe.elf
	python3 tests/linux_shell_test.py

# A Debian game (LTris) installed by brm runs full screen with sound (slow:
# about 300 MB of packages; Debian's mirror once, then the local cache).
.PHONY: test-linux-games
test-linux-games: all
	python3 tests/linux_games_test.py

.PHONY: test-linux-commands
test-linux-commands: apps
	python3 tests/linux_commands_test.py

# The normal kernel contains neither the ABI probe nor its test boot entry.
# The boot screen's Barnix mark, rendered by Happy Gouse's asset script.
build/boot_logo.h: scripts/boot_logo.py scripts/gouse_assets.py
	@mkdir -p build
	python3 scripts/boot_logo.py $@
build/kernel.o build/kernel-efi.o build/kernel-test.o: build/boot_logo.h

build/kernel-test.o: kernel/kernel.c makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DBARNIX_LINUX_SELFTEST -c $< -o $@

build/linux_selftest.o: tests/linux_selftest.c kernel/linux/linux_exec.h kernel/fs/fs.h kernel/barnix.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

kernel-test.elf: $(filter-out build/kernel.o,$(OBJS)) build/kernel-test.o build/linux_selftest.o build/linux_probe.o kernel/linker.ld
	$(LD) $(LDFLAGS) -o $@ $(filter-out build/kernel.o,$(OBJS)) build/kernel-test.o build/linux_selftest.o build/linux_probe.o

-include build/kernel-test.d build/linux_selftest.d

userland/exec-parent.elf: userland/exec-parent.c userland/start.S userland/syscall.h
	$(CC) $(USER_CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none userland/start.S $< -o $@

userland/exec-child.elf: userland/exec-child.c userland/start.S userland/syscall.h
	$(CC) $(USER_CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-Ttext-segment=0x09000000 userland/start.S $< -o $@

.PHONY: test-exec
test-exec: kernel-test.elf live-ext2.img userland/exec-parent.elf userland/exec-child.elf userland/fork-probe.elf
	python3 tests/exec_test.py

userland/fork-probe.elf: userland/fork-probe.c userland/start.S userland/syscall.h include/uapi/unistd.h
	$(CC) $(USER_CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none userland/start.S $< -o $@

.PHONY: test-process-shell
test-process-shell: barnix.iso userland/exec-parent.elf userland/exec-child.elf userland/fork-probe.elf
	python3 tests/process_shell_test.py

userland/preempt-probe.elf: userland/preempt-probe.c userland/start.S userland/syscall.h include/uapi/unistd.h
	$(CC) $(USER_CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none userland/start.S $< -o $@

userland/signal-probe.elf: userland/signal-probe.c userland/start.S userland/syscall.h include/uapi/unistd.h
	$(CC) $(USER_CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none userland/start.S $< -o $@

.PHONY: test-preempt
test-preempt: barnix.iso userland/preempt-probe.elf userland/signal-probe.elf
	python3 tests/preempt_test.py

.PHONY: test-preempt64
test-preempt64: barnix64-disk.iso userland/preempt-probe.elf userland/signal-probe.elf
	BARNIX_TEST_64=1 python3 tests/preempt_test.py

userland/pipe-probe.elf: userland/pipe-probe.c userland/start.S userland/syscall.h include/uapi/unistd.h makefile
	$(CC) $(USER_CFLAGS) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-Ttext-segment=0x0a000000 userland/start.S $< -o $@

.PHONY: test-pipe
test-pipe: kernel-test.elf barnix.iso userland/pipe-probe.elf
	python3 tests/pipe_test.py

.PHONY: test-shell-parse test-pipeline
# Barnix OpenGL on the host: off-screen rendering, pixel checks, PPM images in tests/gl.
test-gl:
	mkdir -p tests/gl
	for f in gl gl_raster glu math; do $(CC) -std=c11 -O2 -Wall -Wextra -Werror -DBXGL_HOST -ffreestanding -fno-builtin -nostdinc -isystem $$($(CC) -print-file-name=include) -IBDK/include -IBDK/runtime -c BDK/runtime/$$f.c -o tests/gl/$$f.o || exit 1; done
	$(CC) -std=gnu11 -O2 -fno-builtin -Wall -Wextra -Werror -idirafter BDK/include tests/gl_test.c tests/gl/gl.o tests/gl/gl_raster.o tests/gl/glu.o tests/gl/math.o -o tests/gl/gl_test
	./tests/gl/gl_test tests/gl

test-shell-parse:
	$(CC) -Wall -Wextra -Werror $(INCLUDES) tests/shell_parse_test.c kernel/shell/shell_parse.c -o tests/shell_parse_test
	./tests/shell_parse_test

test-pipeline: test-shell-parse barnix.iso userland/linux-probe.elf
	python3 tests/pipeline_test.py

# Positional image name: make img work (also accepts NAME=work).
ifneq ($(filter img,$(MAKECMDGOALS)),)
export IMG_SIZE_MIB := $(if $(SIZE_MIB),$(SIZE_MIB),2)
export IMG_REQUEST := $(if $(NAME),$(NAME),$(filter-out img,$(MAKECMDGOALS)))
IMG_POSITIONAL := $(filter-out img,$(MAKECMDGOALS))
ifneq ($(strip $(IMG_POSITIONAL)),)
.PHONY: $(IMG_POSITIONAL)
$(IMG_POSITIONAL): img
	@:
endif
endif
.PHONY: img
img:
	python3 scripts/managed_disks.py create

.PHONY: test-fat
test-fat:
	$(CC) -ffreestanding -fno-builtin -Wall -Wextra $(INCLUDES) tests/fat_test.c -o tests/fat_test
	python3 tests/fat_test.py

.PHONY: test-ext4
test-ext4:
	$(CC) -ffreestanding -fno-builtin -Wall -Wextra $(INCLUDES) tests/ext4_test.c -o tests/ext4_test
	python3 tests/ext4_test.py

.PHONY: test-vfs
test-vfs:
	$(CC) -ffreestanding -fno-builtin -Wall -Wextra $(INCLUDES) tests/vfs_test.c -o tests/vfs_test
	python3 tests/vfs_test.py

.PHONY: test-disks
test-disks: barnix.iso
	python3 tests/disks_test.py

.PHONY: test-img
test-img:
	python3 tests/managed_disks_test.py

.PHONY: test-font
test-font:
	$(CC) -Wall -Wextra $(INCLUDES) tests/font_test.c kernel/text.c -o /tmp/barnix-font-test
	/tmp/barnix-font-test

# Separate LiveCD installer; the regular kernel does not contain the wizard.
build/setup/kernel.o: kernel/kernel.c Setup/setup.h makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DBARNIX_SETUP -c $< -o $@
Setup/build/profiles.h: Setup/profiles.json Setup/build.py
	python3 Setup/build.py --header
build/setup/wizard.o: Setup/wizard.c Setup/setup.h Setup/build/profiles.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/setup/package.o: Setup/package.c Setup/package.h Setup/sha256.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/setup/sha256.o: Setup/sha256.c Setup/sha256.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
SETUP_EXTRA = build/setup/package.o build/setup/sha256.o
Setup/kernel.elf: $(filter-out build/kernel.o,$(OBJS)) build/setup/kernel.o build/setup/wizard.o $(SETUP_EXTRA) kernel/linker.ld
	$(LD) $(LDFLAGS) -o $@ $(filter-out build/kernel.o,$(OBJS)) build/setup/kernel.o build/setup/wizard.o $(SETUP_EXTRA)
.PHONY: setup setup-build setup-build-gcc run-setup run-setup-gcc test-setup
FIRMWARE ?= legacy
comma := ,
export SETUP_DISK
setup: setup-build
SETUP_ISOS = barnix-setup.iso
setup-build: $(SETUP_ISOS)
$(SETUP_ISOS) &: kernel.elf kernel-efi.elf live-ext2.img $(NOVA_EXAMPLES) Setup/kernel.elf Setup/kernel-efi.elf Setup/build.py Setup/packages.py Setup/profiles.json scripts/install_apps.py scripts/install_nova.py scripts/add_elf.py $(wildcard Setup/extra-apps Setup/extra-apps/*.elf)
	python3 Setup/packages.py $(if $(wildcard live-ext2-gcc.img),--gcc-image live-ext2-gcc.img)
	python3 Setup/build.py
run-setup: setup-build
	python3 Setup/run.py --firmware $(FIRMWARE)
GCC_SETUP_ISOS = barnix-setup-gcc.iso
setup-build-gcc: $(GCC_SETUP_ISOS)
$(GCC_SETUP_ISOS) &: $(SETUP_ISOS) live-ext2-gcc.img Setup/build.py Setup/packages.py scripts/install_gcc_toolchain.py Setup/build/packages/sha256sums Setup/build/packages/network.bpk Setup/build/packages/games.bpk Setup/build/packages/gcc.bpk
	python3 Setup/packages.py --gcc-build $(GCC_BUILD) --binutils-build $(BINUTILS_BUILD)
	python3 Setup/build.py --gcc-iso
run-setup-gcc: setup-build-gcc
	python3 Setup/run.py --gcc --firmware $(FIRMWARE)
.PHONY: test-setup-gcc
test-setup-gcc: setup-build-gcc
	python3 tests/setup_gcc_install_test.py
	python3 tests/setup_gcc_efi_boot_test.py
.PHONY: run-installed test-setup-launcher
run-installed:
	python3 Setup/run.py --installed --firmware $(FIRMWARE)
test-setup-launcher:
	python3 tests/setup_launcher_test.py
.PHONY: test-setup-boot
test-setup-boot: setup-build
	python3 tests/setup_boot_test.py
test-setup: setup-build
	python3 Setup/test_setup.py
-include build/setup/kernel.d build/setup/wizard.d build/setup/package.d build/setup/sha256.d

.PHONY: test-large-fs
test-large-fs:
	$(CC) -O2 -ffreestanding -fno-builtin -Wall -Wextra $(INCLUDES) tests/large_fs_test.c -o tests/large_fs_test
	python3 tests/large_fs_test.py

.PHONY: test-2tb-fs
test-2tb-fs:
	$(CC) -O2 -ffreestanding -fno-builtin -Wall -Wextra $(INCLUDES) tests/large_fs_test.c -o tests/large_fs_test
	python3 tests/two_tb_fs_test.py

.PHONY: test-storage-pci
test-storage-pci: barnix.iso
	python3 tests/storage_pci_test.py

.PHONY: test-setup-storage
test-setup-storage: setup-build
	python3 Setup/test_storage.py

# UEFI keeps the 32-bit kernel ABI; GRUB supplies a GOP framebuffer.
build/boot-efi.o: kernel/boot.S makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DBARNIX_EFI -c $< -o $@
build/kernel-efi.o: kernel/kernel.c makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DBARNIX_EFI -c $< -o $@
kernel-efi.elf: $(filter-out build/kernel.o build/boot.o,$(OBJS)) build/boot-efi.o build/kernel-efi.o kernel/linker.ld
	$(LD) $(LDFLAGS) -o $@ $(filter-out build/kernel.o build/boot.o,$(OBJS)) build/boot-efi.o build/kernel-efi.o
build/setup/kernel-efi.o: kernel/kernel.c Setup/setup.h makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DBARNIX_SETUP -DBARNIX_EFI -c $< -o $@
build/setup/wizard-efi.o: Setup/wizard.c Setup/setup.h Setup/build/profiles.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DBARNIX_EFI -c $< -o $@
Setup/kernel-efi.elf: $(filter-out build/kernel.o build/boot.o,$(OBJS)) build/boot-efi.o build/setup/kernel-efi.o build/setup/wizard-efi.o $(SETUP_EXTRA) kernel/linker.ld
	$(LD) $(LDFLAGS) -o $@ $(filter-out build/kernel.o build/boot.o,$(OBJS)) build/boot-efi.o build/setup/kernel-efi.o build/setup/wizard-efi.o $(SETUP_EXTRA)
-include build/boot-efi.d build/kernel-efi.d build/setup/kernel-efi.d build/setup/wizard-efi.d

.PHONY: test-setup-efi test-setup-gpt
test-setup-gpt: setup-build
	python3 tests/setup_gpt_test.py
test-setup-efi: setup-build
	python3 Setup/test_efi.py

# The same installations with the 64-bit installer and kernels (make setup64)
.PHONY: test-setup64
test-setup64: setup64
	SETUP64=1 python3 Setup/test_setup.py
	cd Setup && SETUP64=1 python3 test_efi.py

# brm replaces the kernel from a local repository and keeps the old one (64-bit guest)
.PHONY: test-brm-kernel
test-brm-kernel: barnix64-disk.iso kernel64-main.elf kernel64-main-efi.elf live-ext2.img
	python3 tests/brm_kernel_test.py

# crashing Barnix programs are stopped on the 64-bit kernel (also on an extra core), the shell stays
.PHONY: test-x86_64-faults
test-x86_64-faults: barnix64-disk.iso tests/fault_probe.elf live-ext2.img
	python3 tests/x86_64_fault_test.py

# ACPI tables, power-off and restart on BIOS and OVMF, machines pc and q35 (headless QEMU)
.PHONY: test-acpi test-acpi32 test-acpi64
test-acpi: test-acpi64 test-acpi32
test-acpi32: barnix.iso live-ext2.img
	python3 tests/acpi_test.py 32
test-acpi64: barnix64-main.iso barnix64-disk.iso live-ext2.img
	python3 tests/acpi_test.py 64

.PHONY: test-rtw8821ce-emulator
# Wi-Fi bring-up: talks to `bnm debug` on a Barnix machine on this network
# (turn a VPN off first); answers go into wifi-debug.log. CMD="r32 608; ping"
# replaces the default commands.
debug-net:
	python3 scripts/wifi_debug.py session wifi-debug.log "$(CMD)"

test-rtw8821ce-emulator:
	gcc -O2 -std=gnu11 -Wall -Wextra tests/rtw8821ce_emulator.c -o /tmp/rtw8821ce_emulator
	/tmp/rtw8821ce_emulator

.PHONY: test-permissions
test-permissions:
	$(CC) -O2 -ffreestanding -fno-builtin -Wall -Wextra $(INCLUDES) tests/permissions_test.c -o tests/permissions_test
	python3 tests/permissions_test.py

.PHONY: test-system-permissions
test-system-permissions: all
	python3 tests/system_permissions.py

.PHONY: test-partitions
test-partitions: barnix.iso
	python3 tests/partition_shell_test.py

.PHONY: test-mouse
test-mouse:
	$(CC) -Wall -Wextra $(INCLUDES) tests/mouse_test.c drivers/input/mouse.c -o /tmp/barnix-mouse-test
	/tmp/barnix-mouse-test

.PHONY: test-mouse-paint
test-mouse-paint: all
	python3 tests/mouse_paint_test.py

.PHONY: test-usb-mouse
test-usb-mouse: all
	python3 tests/mouse_paint_test.py --usb

.PHONY: bdk test-bdk test-bdk-qemu
bdk:
	python3 BDK/package.py

test-bdk: bdk apps/hello.elf
	python3 tests/bdk_test.py

test-bdk-qemu: test-bdk barnix.iso
	python3 tests/bdk_qemu_test.py

.PHONY: test-bdk-setup
test-bdk-setup: bdk
	python3 tests/bdk_setup_test.py

# Import an existing ELF; positional arguments are not independent make targets.
ifneq ($(filter add_elf,$(MAKECMDGOALS)),)
ADD_ELF_POSITIONAL := $(filter-out add_elf,$(MAKECMDGOALS))
ifneq ($(strip $(ADD_ELF_POSITIONAL)),)
ifneq ($(words $(ADD_ELF_POSITIONAL)),1)
$(error usage: make add_elf /path/to/app.elf; do not combine with other targets)
endif
ifeq ($(filter %.elf,$(ADD_ELF_POSITIONAL)),)
$(error add_elf expects a path ending in .elf)
endif
ifneq ($(strip $(ELF)),)
$(error choose a positional path or ELF=, not both)
endif
endif
export ADD_ELF_REQUEST := $(if $(ELF),$(ELF),$(ADD_ELF_POSITIONAL))
ifneq ($(strip $(ADD_ELF_POSITIONAL)),)
.PHONY: $(ADD_ELF_POSITIONAL)
$(ADD_ELF_POSITIONAL): add_elf
	@:
endif
endif
.PHONY: add_elf test-add-elf
add_elf:
	python3 scripts/add_elf.py

test-add-elf: apps/hello.elf
	python3 tests/add_elf_test.py

# One explicit host block device; never expand /dev/* into formatting operations.
ifneq ($(filter format,$(MAKECMDGOALS)),)
FORMAT_POSITIONAL := $(filter-out format,$(MAKECMDGOALS))
ifneq ($(words $(FORMAT_POSITIONAL)),1)
$(error usage: sudo make format /dev/device; specify exactly one device)
endif
ifeq ($(filter /dev/%,$(FORMAT_POSITIONAL)),)
$(error format expects one /dev/device)
endif
export FORMAT_REQUEST := $(FORMAT_POSITIONAL)
.PHONY: $(FORMAT_POSITIONAL)
$(FORMAT_POSITIONAL): format
	@:
endif
.PHONY: format test-format-device
format:
	python3 scripts/format_device.py

test-format-device:
	python3 tests/format_device_test.py

.PHONY: test-execute
test-execute: barnix.iso
	python3 tests/execute_test.py

.PHONY: test-execute-setup
test-execute-setup: setup-build
	python3 tests/execute_setup_test.py

.PHONY: bcc bcc-demo
bcc: bcc-demo
bcc-demo: BDK/tools/bcc.py BDK/examples/bccdemo.c BDK/include/barnix_graphics.h BDK/runtime/graphics.c
	python3 BDK/tools/bcc.py BDK/examples/bccdemo.c -o BDK/bccdemo.elf

.PHONY: test-bcc-native
test-bcc-native: barnix.iso
	python3 tests/bcc_native_test.py

# Deliberate CPU exceptions: each must show a KERNEL PANIC with its cause.
tests/fault_probe.elf: tests/fault_probe.c apps/command.h apps/start.c apps/runtime.c kernel/text.c apps/barnix_app.h include/abi/app_abi.h apps/app.ld makefile
	$(CC) $(APP_CFLAGS) -O1 -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,apps/app.ld apps/start.c apps/runtime.c kernel/text.c tests/fault_probe.c -o $@
	python3 scripts/mark_barnix_elf.py $@
.PHONY: test-faults test-timer
test-faults: barnix.iso tests/fault_probe.elf
	python3 tests/fault_test.py

.PHONY: test-stop
test-stop: barnix.iso tests/fault_probe.elf userland/signal-probe.elf
	python3 tests/stop_test.py

test-timer: barnix.iso
	python3 tests/timer_irq_test.py

.PHONY: test-usb-hid test-usb-xhci
test-usb-hid:
	$(CC) -Wall -Wextra $(INCLUDES) tests/usb_hid_test.c drivers/usb/usb_hid.c drivers/input/mouse.c -o /tmp/barnix-usb-hid-test
	/tmp/barnix-usb-hid-test

test-usb-xhci: barnix.iso
	USB_HOST=xhci python3 tests/usb_test.py

.PHONY: test-usb-ohci test-usb-ehci test-usb-hub test-usb-pointer test-usb-all
test-usb-ohci: barnix.iso
	USB_HOST=ohci python3 tests/usb_test.py

test-usb-ehci: barnix.iso
	USB_HOST=ehci python3 tests/usb_test.py

test-usb-hub: barnix.iso
	USB_HOST=xhci USB_HUB=1 python3 tests/usb_test.py

test-usb-pointer: barnix.iso
	python3 tests/usb_pointer_test.py
	USB_HOST=ohci python3 tests/usb_pointer_test.py
	USB_HOST=xhci python3 tests/usb_pointer_test.py
	USB_HOST=xhci USB_HUB=1 python3 tests/usb_pointer_test.py

test-usb-all: test-usb-hid test-mouse test-usb-companion test-usb test-usb-ohci test-usb-ehci test-usb-xhci test-usb-hub test-usb-pointer

.PHONY: test-usb-companion test-usb-boot
test-usb-companion: barnix.iso
	USB_HOST=ehci-companion python3 tests/usb_test.py
	USB_HOST=ehci-companion python3 tests/usb_pointer_test.py

test-usb-boot: all
	python3 Setup/test_usb.py

.PHONY: add-drive
DRIVE_IMG ?= drives/usb_drive.img
DRIVE_MOUNT ?= /mnt/barnix_drive

add-drive:
	@mkdir -p drives
	@if [ ! -f "$(DRIVE_IMG)" ]; then \
		python3 scripts/make_usb_disk.py --force $(DRIVE_IMG); \
	fi
	@echo "Drive image created at $(DRIVE_IMG)"
	@mkdir -p $(DRIVE_MOUNT)
	@if ! mountpoint -q $(DRIVE_MOUNT); then \
		sudo mount -o loop $(DRIVE_IMG) $(DRIVE_MOUNT) || echo "Warning: Could not mount $(DRIVE_IMG). Try running with sudo."; \
	fi
	@echo "Drive mounted at $(DRIVE_MOUNT)"

apps/gouse/web_bootstrap.h: apps/gouse/web_bootstrap.js scripts/web_bootstrap.py
	python3 scripts/web_bootstrap.py
apps/gouse/obj/web_js.o: apps/gouse/web_bootstrap.h

.PHONY: test-web-js
test-web-js: apps/gouse/web_bootstrap.h $(WEB_JS_HOST_OBJECTS)
	$(CC) -O1 -g -fsanitize=address,undefined $(INCLUDES) -D_GNU_SOURCE -DBARNIX_JS -DCONFIG_VERSION=\"2025-09-13\" tests/web_js_test.c apps/gouse/web_*.c $(WEB_JS_HOST_OBJECTS) -lm -lz -o tests/web_js_test
	./tests/web_js_test

.PHONY: test-bulk-fs
test-bulk-fs:
	$(CC) -O2 -ffreestanding -fno-builtin -Wall -Wextra $(INCLUDES) tests/bulk_fs_test.c -o tests/bulk_fs_test
	rm -f tests/bulk_fs_test.img && truncate -s 128M tests/bulk_fs_test.img
	./tests/bulk_fs_test tests/bulk_fs_test.img
	e2fsck -fn tests/bulk_fs_test.img
	rm -f tests/bulk_fs_test.img

# =========================
# x86_64 port (branch x86_64), stage 0: long-mode boot on BIOS and UEFI
# =========================
CFLAGS64 = -O2 -m64 -Ikernel/arch/x86_64 -mcmodel=small -mno-red-zone -mgeneral-regs-only -ffreestanding -nostdlib -fno-pie -fno-pic -fno-stack-protector -U_FORTIFY_SOURCE -fno-asynchronous-unwind-tables -Wall -Wextra $(WERROR) $(INCLUDES) $(EXTRA64) -MMD -MP
LDFLAGS64 = -m elf_x86_64 -z max-page-size=0x1000 -T kernel/arch/x86_64/linker.ld
OBJS64 = build/x86_64/boot.o build/x86_64/cpu_entry.o build/x86_64/cpu.o build/x86_64/memory64.o build/x86_64/stage0.o

build/x86_64/%.o: kernel/arch/x86_64/%.S makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -c $< -o $@
build/x86_64/%.o: kernel/arch/x86_64/%.c makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -c $< -o $@
kernel64.elf: $(OBJS64) kernel/arch/x86_64/linker.ld
	$(LD) $(LDFLAGS64) -o $@ $(OBJS64)
-include $(OBJS64:.o=.d)

barnix64.iso: kernel64.elf
	mkdir -p build/iso64/boot/grub
	cp kernel64.elf build/iso64/boot/
	printf 'set timeout=0\nmenuentry "Barnix x86_64" {\n    multiboot /boot/kernel64.elf\n    boot\n}\n' > build/iso64/boot/grub/grub.cfg
	grub-mkrescue -o $@ build/iso64 -- -volid BARNIX64 2>/dev/null

# Stage 2: the main kernel sources linked 64-bit (identity-mapped, programs come in stage 3)
K64_SRCS = kernel/barnix.c kernel/memory.c kernel/acpi.c kernel/text.c kernel/lang.c kernel/settings.c kernel/rtc.c kernel/timer.c \
	kernel/fs/fs.c kernel/fs/disk.c \
	kernel/shell/bssh.c kernel/shell/shell_parse.c drivers/input/keyboard.c drivers/input/mouse.c drivers/storage/storage_pci.c \
	drivers/usb/usb_storage.c drivers/usb/usb_hid.c drivers/usb/usb_xhci.c drivers/usb/usb_legacy.c \
	drivers/net/net.c drivers/net/net_e1000.c drivers/net/net_pcnet.c drivers/net/net_realtek.c drivers/net/net_tcp.c drivers/net/net_vwifi.c \
	drivers/net/wifi.c drivers/net/wifi_crypto.c drivers/net/wifi_iwl.c drivers/net/wifi_rtw8821ce.c drivers/net/rtw8821c_tables.c \
	drivers/sound/audio.c drivers/sound/system_sound.c \
	drivers/video/font.c drivers/video/console_video.c drivers/video/video_rgb.c \
	kernel/elf.c kernel/elf_format.c kernel/arch/x86_64/api32.c \
	kernel/linux/linux_exec.c kernel/linux/linux_task.c kernel/linux/linux_syscall.c kernel/linux/linux_unix.c kernel/linux/linux_proc.c \
	kernel/linux/linux_input.c kernel/linux/linux_tty.c kernel/linux/linux_net.c kernel/linux/linux_pages.c kernel/linux/linux_idt.c kernel/linux/linux_tss.c \
	kernel/arch/x86_64/linux64_memory.c kernel/arch/x86_64/linux64_cpu.c kernel/arch/x86_64/smp64.c \
	kernel/arch/x86_64/kmain.c kernel/arch/x86_64/irq64.c kernel/arch/x86_64/stubs64.c
K64_OBJS = $(patsubst %.c,build/k64/%.o,$(K64_SRCS)) build/k64/boot.o build/k64/cpu_entry.o build/k64/cpu.o build/k64/memory64.o build/k64/irq_entry64.o build/k64/compat.o build/k64/linux64_entry.o build/k64/smp_entry.o build/k64/smp_ap64.o
build/k64/%.o: %.c makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -DBARNIX_X86_64 -c $< -o $@
build/k64/boot.o build/k64/cpu_entry.o build/k64/irq_entry64.o build/k64/compat.o build/k64/linux64_entry.o build/k64/smp_ap64.o: build/k64/%.o: kernel/arch/x86_64/%.S makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -c $< -o $@
build/k64/smp_entry.o: kernel/smp_entry.S makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -c $< -o $@
build/k64/cpu.o: kernel/arch/x86_64/cpu.c makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -c $< -o $@
build/k64/memory64.o: kernel/arch/x86_64/memory64.c makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -c $< -o $@
kernel64-main.elf: $(K64_OBJS) kernel/arch/x86_64/linker.ld
	$(LD) $(LDFLAGS64) -o $@ $(K64_OBJS)
-include $(K64_OBJS:.o=.d)

# The same kernel for UEFI machines: the Multiboot header asks GRUB for a framebuffer
K64E_OBJS = $(patsubst %.c,build/k64e/%.o,$(K64_SRCS)) build/k64e/boot.o build/k64e/cpu_entry.o build/k64e/cpu.o build/k64e/memory64.o build/k64e/irq_entry64.o build/k64e/compat.o build/k64e/linux64_entry.o build/k64e/smp_entry.o build/k64e/smp_ap64.o
build/k64e/%.o: %.c makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -DBARNIX_X86_64 -DBARNIX_EFI -c $< -o $@
build/k64e/boot.o build/k64e/cpu_entry.o build/k64e/irq_entry64.o build/k64e/compat.o build/k64e/linux64_entry.o build/k64e/smp_ap64.o: build/k64e/%.o: kernel/arch/x86_64/%.S makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -c $< -o $@
build/k64e/smp_entry.o: kernel/smp_entry.S makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -c $< -o $@
build/k64e/cpu.o: kernel/arch/x86_64/cpu.c makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -c $< -o $@
build/k64e/memory64.o: kernel/arch/x86_64/memory64.c makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -c $< -o $@
kernel64-main-efi.elf: $(K64E_OBJS) kernel/arch/x86_64/linker.ld
	$(LD) $(LDFLAGS64) -o $@ $(K64E_OBJS)
-include $(K64E_OBJS:.o=.d)

# The installer on the 64-bit kernels: make setup64 -> barnix64-setup.iso (the installed system boots kernel64-main*.elf)
build/k64s/kmain.o: kernel/arch/x86_64/kmain.c Setup/setup.h makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -DBARNIX_X86_64 -DBARNIX_SETUP -c $< -o $@
build/k64s/wizard.o: Setup/wizard.c Setup/setup.h Setup/build/profiles.h makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -DBARNIX_X86_64 -c $< -o $@
build/k64s/package.o: Setup/package.c Setup/package.h Setup/sha256.h makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -DBARNIX_X86_64 -c $< -o $@
build/k64s/sha256.o: Setup/sha256.c Setup/sha256.h makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -DBARNIX_X86_64 -c $< -o $@
build/k64se/kmain.o: kernel/arch/x86_64/kmain.c Setup/setup.h makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -DBARNIX_X86_64 -DBARNIX_SETUP -DBARNIX_EFI -c $< -o $@
build/k64se/wizard.o: Setup/wizard.c Setup/setup.h Setup/build/profiles.h makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS64) -DBARNIX_X86_64 -DBARNIX_EFI -c $< -o $@
SETUP64_EXTRA = build/k64s/package.o build/k64s/sha256.o
Setup/kernel64.elf: $(filter-out build/k64/kernel/arch/x86_64/kmain.o,$(K64_OBJS)) build/k64s/kmain.o build/k64s/wizard.o $(SETUP64_EXTRA) kernel/arch/x86_64/linker.ld
	$(LD) $(LDFLAGS64) -o $@ $(filter-out build/k64/kernel/arch/x86_64/kmain.o,$(K64_OBJS)) build/k64s/kmain.o build/k64s/wizard.o $(SETUP64_EXTRA)
Setup/kernel64-efi.elf: $(filter-out build/k64e/kernel/arch/x86_64/kmain.o,$(K64E_OBJS)) build/k64se/kmain.o build/k64se/wizard.o $(SETUP64_EXTRA) kernel/arch/x86_64/linker.ld
	$(LD) $(LDFLAGS64) -o $@ $(filter-out build/k64e/kernel/arch/x86_64/kmain.o,$(K64E_OBJS)) build/k64se/kmain.o build/k64se/wizard.o $(SETUP64_EXTRA)
-include build/k64s/kmain.d build/k64s/wizard.d build/k64se/kmain.d build/k64se/wizard.d
.PHONY: setup64 run-setup64
setup64: kernel64-main.elf kernel64-main-efi.elf Setup/kernel64.elf Setup/kernel64-efi.elf live-ext2.img $(NOVA_EXAMPLES) Setup/build.py Setup/packages.py Setup/profiles.json
	python3 Setup/packages.py $(if $(wildcard live-ext2-gcc.img),--gcc-image live-ext2-gcc.img)
	BARNIX_KERNELS=64 python3 Setup/build.py
run-setup64: setup64
	python3 Setup/run.py --iso barnix64-setup.iso --firmware $(FIRMWARE)

# Release images: the 64-bit system by default (make release), the 32-bit one with ARCH=32.
#   64: barnix64-setup.iso (installer, BIOS and UEFI) and barnix64-main.iso (live CD)
#   32: barnix-setup.iso and barnix.iso
ARCH ?= 64
.PHONY: release
ifeq ($(ARCH),32)
release: barnix.iso setup-build
	@echo "Release (32-bit): barnix-setup.iso barnix.iso"
else
release: barnix64-main.iso setup64
	@echo "Release (64-bit): barnix64-setup.iso barnix64-main.iso"
endif

barnix64-main.iso: kernel64-main.elf kernel64-main-efi.elf live-ext2.img
	mkdir -p build/iso64m/boot/grub
	cp -f kernel64-main.elf build/iso64m/boot/kernel64.elf
	cp -f kernel64-main-efi.elf build/iso64m/boot/kernel64-efi.elf
	cp -f live-ext2.img build/iso64m/boot/
	printf 'set timeout=0\nif [ "$$grub_platform" = "efi" ]; then\n    insmod efi_gop\n    insmod efi_uga\n    set gfxpayload=auto\n    set kernel=/boot/kernel64-efi.elf\nelse\n    set kernel=/boot/kernel64.elf\nfi\nmenuentry "Barnix x86_64" {\n    multiboot $$kernel live\n    module /boot/live-ext2.img\n    boot\n}\n' > build/iso64m/boot/grub/grub.cfg
	grub-mkrescue -o $@ build/iso64m -- -volid BARNIX64M 2>/dev/null

# The 64-bit live CD in QEMU; FIRMWARE=efi boots it under OVMF (UEFI) instead of the BIOS; RAM is in MiB
RAM ?= 2048
.PHONY: run-cd64
run-cd64: barnix64-main.iso
	$(if $(filter efi,$(FIRMWARE)),test -f build/OVMF_VARS64.fd || { mkdir -p build; cp /usr/share/edk2/x64/OVMF_VARS.4m.fd build/OVMF_VARS64.fd; })
	$(QEMU_WIFI) qemu-system-x86_64 $(shell python3 scripts/qemu_host.py qemu-system-x86_64) -m $(RAM)M $(QEMU_NET) \
		$(if $(filter efi,$(FIRMWARE)),-drive if=pflash$(comma)format=raw$(comma)readonly=on$(comma)file=/usr/share/edk2/x64/OVMF_CODE.4m.fd -drive if=pflash$(comma)format=raw$(comma)file=build/OVMF_VARS64.fd) \
		-boot d -drive file=barnix64-main.iso,media=cdrom,if=ide,index=3

# Same kernel, but it takes an ATA disk first (the live image is only the fallback)
barnix64-disk.iso: barnix64-main.iso
	mkdir -p build/iso64d/boot/grub
	cp -f build/iso64m/boot/kernel64.elf build/iso64m/boot/kernel64-efi.elf build/iso64m/boot/live-ext2.img build/iso64d/boot/
	sed 's/ live$$//' build/iso64m/boot/grub/grub.cfg > build/iso64d/boot/grub/grub.cfg
	grub-mkrescue -o $@ build/iso64d -- -volid BARNIX64D 2>/dev/null

.PHONY: test-x86_64 run64
test-x86_64: barnix64.iso
	python3 tests/x86_64_boot_test.py
run64: barnix64.iso
	qemu-system-x86_64 -m 2048M -cdrom barnix64.iso

# Breachline on the host: the bots play every mode on several maps without a window.
.PHONY: test-breachline
test-breachline:
	sh tests/breachline_host.sh /tmp/barnix-breachline-test
	for m in 0 1 2 3; do /tmp/barnix-breachline-test auto mode=$$m map=$$((m * 3)) sim=8 frames=1500 2>&1 | grep -q '^breachline: round' || exit 1; done
	@echo "Breachline host test OK"

# Skyforge on the host: the autopilot takes off with every aircraft and must not crash on the runway.
.PHONY: test-skyforge
test-skyforge:
	sh tests/skyforge_host.sh /tmp/barnix-skyforge-test
	for p in 0 2 3 4 5 6 7 9 10 11 12; do /tmp/barnix-skyforge-test auto plane=$$p sim=3 frames=1200 2>&1 | tail -1 | grep -q 'crashed 0' || exit 1; done
	@echo "Skyforge host test OK"

.PHONY: assets-spacegun assets-generals
# the asset packs come from the Godot projects (~/SpaceGun, ~/Generals); needs ffmpeg and python3 with numpy and Pillow
assets-spacegun:
	python3 tools/pack_spacegun.py
assets-generals:
	python3 tools/pack_generals.py

.PHONY: test-spacegun
test-spacegun:
	sh tests/spacegun_host.sh /tmp/barnix-sg-test
	/tmp/barnix-sg-test auto2 frames=700 2>&1 | tail -1 | grep -q 'ended 1'
	/tmp/barnix-sg-test auto1 frames=300 2>&1 | tail -1 | grep -q 'spacegun: state'

.PHONY: test-generals
test-generals:
	sh tests/generals_host.sh /tmp/barnix-gen-test
	/tmp/barnix-gen-test auto frames=1500 2>&1 | tail -1 | grep -q 'generals: t'

.PHONY: test-bscities
test-bscities:
	sh tests/bscities_host.sh /tmp/barnix-bsc-test
	/tmp/barnix-bsc-test auto frames=60 2>&1 | tail -1 | grep -q 'bscities: day'

.PHONY: test-nocubecraft
test-nocubecraft:
	sh tests/nocubecraft_host.sh /tmp/barnix-ncc-test
	rm -f /tmp/barnix-ncc-test.sav
	NCC_SAVE=/tmp/barnix-ncc-test.sav /tmp/barnix-ncc-test auto demo save frames=150 2>&1 | tail -1 | grep -q 'health 20'
	NCC_SAVE=/tmp/barnix-ncc-test.sav /tmp/barnix-ncc-test auto load frames=20 2>&1 | tail -1 | grep -q 'edits [1-9]'
	rm -f /tmp/barnix-ncc-test.sav
	@echo "NoCubeCraft host test OK"

.PHONY: test-barnocraft3
test-barnocraft3:
	sh tests/barnocraft3_host.sh /tmp/barnix-bc3-test
	/tmp/barnix-bc3-test auto frames=200 2>&1 | tail -1 | grep -q 'health 20'
	@echo "Barnocraft 3D host test OK"

# Gouse Web's JPEG decoder against Pillow (baseline, progressive, 4:4:4, gray).
.PHONY: test-web-jpeg
test-web-jpeg:
	gcc -O2 -Wall -o /tmp/barnix-web-jpeg tests/web_jpeg_test.c -lm
	python3 tests/web_jpeg_test.py /tmp/barnix-web-jpeg

# bwine runs Barnix executables (BE) on a Linux PC: `bwine apps/bin/barnocraft3`.
# 32-bit host program (needs lib32 X11 and ALSA); see tools/bwine/bwine.c.
tools/bwine/bwine: tools/bwine/bwine.c drivers/video/font.c kernel/text.c include/abi/app_abi.h
	gcc -m32 -O2 -no-pie -Wall -Wextra -Wno-unused-parameter -idirafter include/abi -idirafter kernel -idirafter include tools/bwine/bwine.c drivers/video/font.c kernel/text.c -o $@ -lX11 -lasound -lpthread
.PHONY: bwine
bwine: tools/bwine/bwine

# Games exported from Godot projects by bgodot (the projects live in $(GODOT_PROJECTS), default ~).
BSRACING_SOURCES = apps/bsracing.c apps/bsr_sim.inc apps/bsr_main.inc apps/bsr_city.inc apps/bsr_career.inc apps/bpak.inc
build/bsracing.bpk: tools/pack_bsracing.py tools/bpaklib.py $(wildcard $(GODOT_PROJECTS)/BS_Rasing/assets/*/*)
	python3 tools/pack_bsracing.py $(GODOT_PROJECTS)/BS_Rasing/assets $@
.PHONY: assets-bsracing
assets-bsracing: build/bsracing.bpk
apps/bin/bsracing: $(BSRACING_SOURCES) build/bsracing.bpk $(BXGL_DEPS) $(APP_GFX_DEPS)
	mkdir -p apps/bin
	$(CC) $(APP_CFLAGS) -O3 -DBXGL_NO_SMALL_ARENA -DBARNIX_IN_TREE -IBDK/include -IBDK/runtime -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,apps/app.ld -ffunction-sections -fdata-sections apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c $(BXGL_RUNTIME) apps/bsracing.c -lgcc -o $@
	python3 scripts/mark_barnix_elf.py $@
build/vexillum.bpk apps/bin/vexillum: build/bgodot-rt.elf tools/bgodot/gdc.py tools/bgodot/bgodot.py $(wildcard $(GODOT_PROJECTS)/Vexillum_Sands_of_Egypt/scripts/*.gd $(GODOT_PROJECTS)/Vexillum_Sands_of_Egypt/scripts/*/*.gd)
	mkdir -p apps/bin build
	python3 tools/bgodot/bgodot.py $(GODOT_PROJECTS)/Vexillum_Sands_of_Egypt apps/bin vexillum --sidecar build/vexillum.bpk

# bgodot: the libgd runtime (GDScript interpreter and engine on the BDK). A Godot project is turned into one
# executable by `python3 tools/bgodot/bgodot.py PROJECT OUTDIR`, which appends the compiled game to this program.
BGODOT_RT = $(wildcard tools/bgodot/rt/*.c) $(wildcard tools/bgodot/rt/*.inc) $(wildcard tools/bgodot/rt/*.h)
BGODOT_SRC = tools/bgodot/rt/gd_core.c tools/bgodot/rt/gd_interp.c tools/bgodot/rt/gd_builtin.c tools/bgodot/rt/gd_engine.c tools/bgodot/rt/gd_res.c tools/bgodot/rt/gd_ui.c tools/bgodot/rt/gd_render.c tools/bgodot/rt/gd_main.c tools/bgodot/rt/gd_str.c
build/bgodot-rt.elf: $(BGODOT_RT) $(BXGL_DEPS) $(APP_GFX_DEPS)
	python3 tools/bgodot/rt/gen_names.py
	@mkdir -p build
	$(CC) $(APP_CFLAGS) -O2 -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-sign-compare -DBXGL_NO_SMALL_ARENA -DBARNIX_IN_TREE -IBDK/include -IBDK/runtime -Itools/bgodot/rt -Ikernel -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,apps/app.ld -ffunction-sections -fdata-sections apps/start.c apps/runtime.c kernel/text.c BDK/runtime/gfx.c BDK/runtime/sound.c $(BXGL_RUNTIME) $(BGODOT_SRC) -lgcc -o $@
	python3 scripts/mark_barnix_elf.py $@
.PHONY: bgodot-rt
bgodot-rt: build/bgodot-rt.elf
