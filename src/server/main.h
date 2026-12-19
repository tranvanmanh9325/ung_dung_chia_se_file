#ifndef MAIN_H
#define MAIN_H

// THIS FILE DEFINES THE GLOBAL VARIABLES OF THE SERVER
#include "./util/server_utils.h"
#include <pthread.h>
#include <signal.h>

#define PORT 8001

extern Session* head;

extern pthread_mutex_t session_mutex;

/* Cờ điều khiển vòng lặp chính để dừng server an toàn khi nhận SIGINT/SIGTERM. */
extern volatile sig_atomic_t g_server_running;

#endif
