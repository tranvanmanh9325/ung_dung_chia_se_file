#include <assert.h>
#include <pthread.h>
#include <stdio.h>

#include "../../src/server/util/server_utils.h"

static Session *head;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

static void *worker(void *arg)
{
    int fd=*(int *)arg;
    for (int i=0;i<20;++i) {
        assert(add_session(&head,fd,&mutex)==0);
        Session *s=get_session(&head,fd,&mutex);
        assert(s && !s->logged_in && s->user_id==-1);
        remove_session(&head,fd,&mutex);
        assert(get_session(&head,fd,&mutex)==NULL);
    }
    return NULL;
}

int main(void)
{
    assert(add_session(&head,11,&mutex)==0 && add_session(&head,12,&mutex)==0);
    assert(count_sessions(&head,&mutex)==2);
    remove_session(&head,11,&mutex);
    assert(count_sessions(&head,&mutex)==1 && get_session(&head,11,&mutex)==NULL);
    remove_session(&head,11,&mutex);
    remove_session(&head,12,&mutex);
    pthread_t threads[4];
    int fd[]={21,22,23,24};
    for (int i=0;i<4;++i) assert(pthread_create(&threads[i],NULL,worker,&fd[i])==0);
    for (int i=0;i<4;++i) assert(pthread_join(threads[i],NULL)==0);
    assert(count_sessions(&head,&mutex)==0 && pthread_mutex_destroy(&mutex)==0);
    puts("PASS: test_session");
}
