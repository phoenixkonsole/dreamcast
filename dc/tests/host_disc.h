#pragma once
// Run the KOS reader with POSIX semaphores in the host regressions.
#include <thread>
#include <new>
#include <semaphore.h>
using semaphore_t=sem_t;
using kthread_t=std::thread;
int sem_init(sem_t *s,int n) { return sem_init(s,0,n); }
int sem_signal(sem_t *s) { return sem_post(s); }
kthread_t *thd_create(bool,void *(*fn)(void *),void *arg) {
    return new std::thread(fn,arg);
}
void thd_join(kthread_t *t,void *) { t->join(); delete t; }
#include "../sys/dc_disc.inl"

inline void awaitDisc() {
    if (disc::active) {
        sem_wait(&disc::complete);
        sem_post(&disc::complete);
    }
}
