SRC = core/iwasm/common/arch/invokeNative_general.c \
      core/iwasm/common/wasm_application.c \
      core/iwasm/common/wasm_blocking_op.c \
      core/iwasm/common/wasm_c_api.c \
      core/iwasm/common/wasm_exec_env.c \
      core/iwasm/common/wasm_loader_common.c \
      core/iwasm/common/wasm_memory.c \
      core/iwasm/common/wasm_native.c \
      core/iwasm/common/wasm_runtime_common.c \
      core/iwasm/common/wasm_shared_memory.c \
      core/iwasm/interpreter/wasm_interp_fast.c \
      core/iwasm/interpreter/wasm_loader.c \
      core/iwasm/interpreter/wasm_runtime.c \
      core/shared/mem-alloc/ems/ems_alloc.c \
      core/shared/mem-alloc/ems/ems_gc.c \
      core/shared/mem-alloc/ems/ems_hmu.c \
      core/shared/mem-alloc/ems/ems_kfc.c \
      core/shared/mem-alloc/mem_alloc.c \
      core/shared/platform/stub/stubs.c \
      core/shared/utils/bh_assert.c \
      core/shared/utils/bh_bitmap.c \
      core/shared/utils/bh_common.c \
      core/shared/utils/bh_hashmap.c \
      core/shared/utils/bh_leb128.c \
      core/shared/utils/bh_list.c \
      core/shared/utils/bh_log.c \
      core/shared/utils/bh_queue.c \
      core/shared/utils/bh_vector.c \
      core/shared/utils/runtime_timer.c

CFLAGS = -DBH_FREE=wasm_runtime_free \
         -DBH_MALLOC=wasm_runtime_malloc \
         -DWASM_ENABLE_BULK_MEMORY=1 \
         -DWASM_ENABLE_FAST_INTERP=1 \
         -DWASM_ENABLE_INTERP=1 \
         -Icore/iwasm/common \
         -Icore/iwasm/include \
         -Icore/iwasm/interpreter \
         -Icore/shared/mem-alloc \
         -Icore/shared/platform/include \
         -Icore/shared/platform/stub \
         -Icore/shared/utils

LIB = libwamr.a
OBJ = $(patsubst %.c,%.o,$(SRC))

.PHONY: all
all: $(LIB) ;

$(LIB): $(OBJ)
	ar rcs $@ $^

%.o: %.c
	$(CC) -c -o $@ $< $(CFLAGS)

.PHONY: clean
clean:
	rm -f $(LIB) $(OBJ)

.PHONY: check
check: test/test.exe test/fibonacci.wasm
	(cd $(dir $<); ./$(notdir $<))

test/test.exe: test/main.c $(LIB)
	$(CC) -o $@ $< -Icore/iwasm/include -L. -lwamr

test/fibonacci.wasm: test/fibonacci.c
	clang -target wasm32 -nostdlib -Wl,--no-entry -Wl,--export=fibonacci -Wl,--allow-undefined -o $@ $<
