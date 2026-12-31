# Compiles the SW_SHADER blocks of the apps in APPS. The Makefile includes
# this when the project has a swan-gpu folder (swan init --project --gpu).
# shaders.py wraps each block in an entry point, compiles it with slangc and
# embeds the SPIR-V in .build/gpu/NAME.c, so built apps need only
# Vulkan, which they load when they first draw a shader.

PYTHON ?= python3

gpu_sources = $(or $($(1)_MAIN),$(1).c) $(filter %.c,$($(1)_SOURCES))
GPU_APPS := $(foreach app,$(APPS),$(if $(shell grep -l SW_SHADER $(call gpu_sources,$(app)) 2>/dev/null),$(app)))
# Any .slang file may be named by SW_SHADER_FILE or imported by a shader.
GPU_SLANG := $(shell find . -name .build -prune -o -name '*.slang' -print)

define gpu_app
.build/gpu/$(1).c: $(call gpu_sources,$(1))
$(1)_SOURCES += .build/gpu/$(1).o .build/gpu/shader-runtime.o
endef
$(foreach app,$(GPU_APPS),$(eval $(call gpu_app,$(app))))

# Moved into place, so a shader error doesn't leave a file that looks built.
$(GPU_APPS:%=.build/gpu/%.c): .build/gpu/%.c: swan-gpu/shaders.py $(GPU_SLANG)
	@mkdir -p $(@D)
	$(PYTHON) swan-gpu/shaders.py $@.tmp $(call gpu_sources,$*)
	@mv $@.tmp $@

GPU_CFLAGS = -DSWAN_SHADER_RUNTIME_OBJECT -I. -Iswan-gpu $(shell $(PKG_CONFIG) --cflags vulkan)
$(GPU_APPS:%=.build/gpu/%.o): %.o: %.c swan.h $(wildcard swan-gpu/*.h) $(APP_FLAGS_FILE)
	$(CC) $(APP_CFLAGS) $(CFLAGS) $(GPU_CFLAGS) -c -o $@ $<

# The Vulkan code, the same for every app and slow to compile.
.build/gpu/shader-runtime.o: swan-gpu/shader-runtime.c swan.h $(wildcard swan-gpu/*.h) $(APP_FLAGS_FILE)
	@mkdir -p $(@D)
	$(CC) $(APP_CFLAGS) $(CFLAGS) $(GPU_CFLAGS) -c -o $@ $<

clean: clean-gpu
clean-gpu:
	rm -rf .build/gpu
.PHONY: clean-gpu
