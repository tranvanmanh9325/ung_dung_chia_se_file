#include "../src/server/util/server_utils.h"

/* Main mới chưa chuyển sang session tiếp theo trong vòng đếm. */
int __wrap_count_sessions(Session **head, pthread_mutex_t *mutex)
{
    int count = 0;
    pthread_mutex_lock(mutex);
    for (Session *session = *head; session; session = session->next) ++count;
    pthread_mutex_unlock(mutex);
    return count;
}
