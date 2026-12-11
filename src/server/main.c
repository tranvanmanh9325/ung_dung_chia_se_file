#include "main.h"

Session* head = NULL;

pthread_mutex_t session_mutex = PTHREAD_MUTEX_INITIALIZER;