CC = gcc
BUILD := ../build
OUT := $(BUILD)/$(if $(filter 1,$(SAN)),san,$(if $(filter 1,$(COV)),cov,normal))
CFLAGS := -std=gnu11 -Wall -Wextra -Werror -g -pthread -D_FILE_OFFSET_BITS=64 -I/usr/include/postgresql
# Main mới có một hằng SQL chưa dùng trong user_repo.c.
CFLAGS += -Wno-error=unused-const-variable
LDLIBS := $(shell pkg-config --libs libpq libsodium)
ifeq ($(SAN),1)
CFLAGS += -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
endif
ifeq ($(COV),1)
CFLAGS += --coverage
COV_SERVER := fs_coverage_exit.c
COV_LDFLAGS := -Wl,--wrap=accept,--wrap=start_server
endif

SRC := $(shell find ../src/server -name '*.c')
TEST_SRC := $(wildcard unit/test_fs_*.c integration/test_fs_*.c)
ifeq ($(SKIP_LARGE),1)
TEST_SRC := $(filter-out integration/test_fs_large_transfer.c,$(TEST_SRC))
endif
TEST_BIN := $(addprefix $(OUT)/,$(notdir $(TEST_SRC:.c=)))
LIB_SRC := $(filter-out ../src/server/main.c ../src/server/handlers/client_handler.c ../src/server/handlers/file_handlers.c,$(SRC))
HEADERS := $(shell find ../src -name '*.h')
HEADERS += $(wildcard *.h)
HANDLER := ../src/server/handlers/client_handler.c
ifneq ($(wildcard ../src/server/handlers/fs_dispatch.c),)
SRC := $(filter-out $(HANDLER),$(SRC)) $(BUILD)/client_handler_fs.c
$(BUILD)/client_handler_fs.c: $(HANDLER) Makefile
	mkdir -p $(BUILD)
	sed 's|^#include "../../common/constants\.h"s|#include "../../common/constants.h"|' $< > $@
	if ! grep -q 'if (try_dispatch_fs_cmd(' $@; then \
		sed -i -e '1i\#include "fs_commands.h"' \
		    -e '/\/\/ File transfer commands/i\        if (try_dispatch_fs_cmd(client_fd, \&head, conn, \&session_mutex, command, buf)) continue;' $@; fi
endif
.DEFAULT_GOAL := server

.PHONY: server client test smoke coverage load clean
server: $(OUT)/server
	cp $< $(BUILD)/server

CLIENT_SRC := $(wildcard ../src/client/*.c ../src/client/util/*.c)
client: $(OUT)/client
	cp $< $(BUILD)/client

$(OUT)/client: $(CLIENT_SRC) $(HEADERS) Makefile | $(OUT)
	$(CC) $(CFLAGS) $(CLIENT_SRC) -o $@

$(OUT)/test_fs_client_cmd: integration/test_fs_client_cmd.c $(filter-out ../src/client/main.c,$(CLIENT_SRC)) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) -o $@

$(OUT)/server: $(SRC) fs_session_count.c $(COV_SERVER) $(HEADERS) Makefile | $(OUT)
	$(CC) $(CFLAGS) -I../src/server/handlers $(filter %.c,$^) -Wl,--wrap=count_sessions $(COV_LDFLAGS) $(LDLIBS) -o $@

$(OUT):
	mkdir -p $@

$(OUT)/test_fs_%: unit/test_fs_%.c $(LIB_SRC) $(HEADERS) Makefile | $(OUT)
	$(CC) $(CFLAGS) $< $(LIB_SRC) $(EXTRA_SRC) $(LDLIBS) -o $@

$(OUT)/test_fs_file_ops: EXTRA_SRC = ../src/server/handlers/file_handlers.c
$(OUT)/test_fs_file_ops: ../src/server/handlers/file_handlers.c

TRANSFER_WRAPS := statvfs64 setsockopt fclose recv_file send_file entry_create
$(OUT)/test_fs_transfer_faults: unit/test_fs_transfer_faults.c $(LIB_SRC) ../src/server/handlers/file_handlers.c $(HEADERS) Makefile | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) $(foreach sym,$(TRANSFER_WRAPS),-Wl,--wrap=$(sym)) $(LDLIBS) -o $@

$(OUT)/test_fs_%: integration/test_fs_%.c $(LIB_SRC) $(HEADERS) Makefile | $(OUT)
	$(CC) $(CFLAGS) $< $(LIB_SRC) $(LDLIBS) -o $@

smoke: $(OUT)/server
	bash integration/fs_smoke.sh "$(abspath $<)"

test: smoke $(TEST_BIN)
	@set -e; export FS_TEST_SERVER="$(abspath $(OUT)/server)"; for test in $(TEST_BIN); do "$$test"; done

$(OUT)/load_fs: load/load_fs.c $(LIB_SRC) $(HEADERS) Makefile | $(OUT)
	$(CC) $(CFLAGS) $< $(LIB_SRC) $(LDLIBS) -o $@

load: $(OUT)/server $(OUT)/load_fs
	FS_TEST_SERVER="$(abspath $(OUT)/server)" $(OUT)/load_fs $(N)

coverage:
	rm -rf $(BUILD)/cov
	$(MAKE) COV=1 test
	gcovr -j 4 --root .. --gcov-object-directory "$(CURDIR)" --filter '$(abspath ../src)/.*(fs_utils|entry_tree_repo|member_handlers|dir_handlers|file_ops_handlers|dir_ops_handlers|fs_commands|fs_dispatch|file_handlers)\.c' --txt - --json $(BUILD)/fs-coverage.json ../build/cov

clean:
	rm -rf $(BUILD)/normal $(BUILD)/san $(BUILD)/cov $(BUILD)/server $(BUILD)/client $(BUILD)/client_handler_fs.c
