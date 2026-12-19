CC = gcc
CFLAGS = -std=gnu11 -Wall -Wextra -Werror -pthread -Isrc -I/usr/include/postgresql
BIN_DIR ?= bin

COMMON_SRCS = src/common/protocol.c src/common/net_io.c
SERVER_CORE_SRCS = src/server/util/server.c \
                   src/server/util/server_utils.c \
                   src/server/util/router.c \
                   src/server/util/session.c \
                   src/server/util/authz.c \
                   src/server/util/logger.c \
                   src/server/handlers/auth_handlers.c \
                   src/server/handlers/group_handlers.c \
                   src/server/handlers/dir_handlers.c \
                   src/server/handlers/file_handlers.c
SERVER_DB_SRCS = src/server/db/database.c \
                 src/server/db/repository/user_repo.c \
                 src/server/db/repository/group_repo.c \
                 src/server/db/repository/request_repo.c \
                 src/server/db/repository/invite_repo.c \
                 src/server/db/repository/entry_repo.c

SERVER_SRCS = src/server/main.c $(SERVER_CORE_SRCS) $(SERVER_DB_SRCS) $(COMMON_SRCS)
CLIENT_SRCS = src/client/main.c \
              src/client/util/client_utils.c \
              src/client/handlers/auth_handlers.c \
              src/client/handlers/group_handlers.c \
              src/client/handlers/dir_handlers.c \
              src/client/handlers/file_handlers.c \
              $(COMMON_SRCS)

UNIT_BINS = $(BIN_DIR)/client \
            $(BIN_DIR)/test_net_io \
            $(BIN_DIR)/test_session \
            $(BIN_DIR)/test_logger \
            $(BIN_DIR)/test_server_e2e

.PHONY: all test test-unit test-integration coverage clean

all: $(BIN_DIR)/server $(UNIT_BINS)

$(BIN_DIR)/server: $(SERVER_SRCS) | $(BIN_DIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SERVER_SRCS) -lpq -lsodium

$(BIN_DIR)/client: $(CLIENT_SRCS) | $(BIN_DIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(CLIENT_SRCS)

$(BIN_DIR)/test_net_io: tests/unit/test_net_io.c $(COMMON_SRCS) | $(BIN_DIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ tests/unit/test_net_io.c $(COMMON_SRCS)

$(BIN_DIR)/test_session: tests/unit/test_session.c src/server/util/session.c $(COMMON_SRCS) | $(BIN_DIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ tests/unit/test_session.c src/server/util/session.c $(COMMON_SRCS)

$(BIN_DIR)/test_logger: tests/unit/test_logger.c src/server/util/logger.c | $(BIN_DIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ tests/unit/test_logger.c src/server/util/logger.c

$(BIN_DIR)/test_server_e2e: tests/unit/test_server_e2e.c tests/unit/mock_repo.c $(SERVER_CORE_SRCS) $(COMMON_SRCS) | $(BIN_DIR)
	$(CC) $(CFLAGS) -DUSE_MOCK_DB $(LDFLAGS) -o $@ tests/unit/test_server_e2e.c tests/unit/mock_repo.c $(SERVER_CORE_SRCS) $(COMMON_SRCS)

$(BIN_DIR)/test_entry_repo: tests/integration/test_entry_repo.c src/server/db/database.c src/server/db/repository/entry_repo.c | $(BIN_DIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ -lpq

$(BIN_DIR)/test_db_repos: tests/integration/test_db_repos.c $(SERVER_DB_SRCS) | $(BIN_DIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ tests/integration/test_db_repos.c $(SERVER_DB_SRCS) -lpq -lsodium

$(BIN_DIR):
	mkdir -p $@

test-unit: $(UNIT_BINS)
	sh tests/unit/test_main.sh "$(BIN_DIR)" --unit-only

test-integration: $(BIN_DIR)/test_entry_repo $(BIN_DIR)/test_db_repos
	$(BIN_DIR)/test_entry_repo
	$(BIN_DIR)/test_db_repos

test: all test-integration
	sh tests/unit/test_main.sh "$(BIN_DIR)"

coverage:
	$(RM) -r build/coverage
	$(MAKE) BIN_DIR=build/coverage CFLAGS="$(CFLAGS) --coverage" test-unit test-integration
	gcovr --filter src/ build/coverage

clean:
	$(RM) -r bin build
