WAMR_SRC = lib/wamr/core/iwasm/common/wasm_application.c \
           lib/wamr/core/iwasm/common/wasm_blocking_op.c \
           lib/wamr/core/iwasm/common/wasm_c_api.c \
           lib/wamr/core/iwasm/common/wasm_exec_env.c \
           lib/wamr/core/iwasm/common/wasm_loader_common.c \
           lib/wamr/core/iwasm/common/wasm_memory.c \
           lib/wamr/core/iwasm/common/wasm_native.c \
           lib/wamr/core/iwasm/common/wasm_runtime_common.c \
           lib/wamr/core/iwasm/common/wasm_shared_memory.c \
           lib/wamr/core/iwasm/interpreter/wasm_interp_fast.c \
           lib/wamr/core/iwasm/interpreter/wasm_loader.c \
           lib/wamr/core/iwasm/interpreter/wasm_runtime.c \
           lib/wamr/core/shared/mem-alloc/ems/ems_alloc.c \
           lib/wamr/core/shared/mem-alloc/ems/ems_gc.c \
           lib/wamr/core/shared/mem-alloc/ems/ems_hmu.c \
           lib/wamr/core/shared/mem-alloc/ems/ems_kfc.c \
           lib/wamr/core/shared/mem-alloc/mem_alloc.c \
           lib/wamr/core/shared/utils/bh_assert.c \
           lib/wamr/core/shared/utils/bh_bitmap.c \
           lib/wamr/core/shared/utils/bh_common.c \
           lib/wamr/core/shared/utils/bh_hashmap.c \
           lib/wamr/core/shared/utils/bh_leb128.c \
           lib/wamr/core/shared/utils/bh_list.c \
           lib/wamr/core/shared/utils/bh_log.c \
           lib/wamr/core/shared/utils/bh_queue.c \
           lib/wamr/core/shared/utils/bh_vector.c \
           lib/wamr/core/shared/utils/runtime_timer.c \
           lib/wamr/custom/platform.c \
           lib/wamr/custom/runtime.c

WAMR_CFLAGS = $(CFLAGS) -Wno-unused-parameter \
              -DBH_FREE=wasm_runtime_free \
              -DBH_MALLOC=wasm_runtime_malloc \
              -DWASM_ENABLE_FAST_INTERP=1 \
              -DWASM_ENABLE_INTERP=1 \
              -Ilib/wamr/core/iwasm/common \
              -Ilib/wamr/core/iwasm/include \
              -Ilib/wamr/core/iwasm/interpreter \
              -Ilib/wamr/core/shared/mem-alloc \
              -Ilib/wamr/core/shared/platform/include \
              -Ilib/wamr/core/shared/utils \
              -Ilib/wamr/custom

WAMR_OBJ = $(patsubst %.c,%.o,$(WAMR_SRC))

.PHONY: wamr
wamr: $(WAMR_OBJ) ;

lib/wamr/%.o: lib/wamr/%.c
	$(CC) -c -o $@ $< $(WAMR_CFLAGS) -DBH_DEBUG

.PHONY: clean-wamr
clean-wamr:
	rm -f $(WAMR_OBJ)
