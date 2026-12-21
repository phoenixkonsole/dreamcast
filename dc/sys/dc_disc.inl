// One joinable reader for the single disc. Only the render thread schedules
// requests. The callback owns its staging data until completion is consumed.
namespace disc {
using Task=void (*)();
Task active;
kthread_t *reader;
semaphore_t request,complete;

void *run(void *) {
    for (;;) {
        sem_wait(&request);
        if (!active) return nullptr;
        active();
        sem_signal(&complete);
    }
}

bool start() {
    if (reader) return true;
    if (sem_init(&request,0)) return false;
    if (sem_init(&complete,0)) {
        sem_destroy(&request);
        return false;
    }
    reader=thd_create(false,run,nullptr);
    if (reader) return true;
    sem_destroy(&request);
    sem_destroy(&complete);
    return false;
}

void submit(Task task) {
    active=task;
    sem_signal(&request);
}

bool poll(Task task) {
    if (active!=task || sem_trywait(&complete)!=0) return false;
    active=nullptr;
    return true;
}

void drain(Task task) {
    if (active==task) {
        sem_wait(&complete);
        active=nullptr;
    }
}

// Both clients must drain their work before shutting down.
void stop() {
    if (!reader) return;
    sem_signal(&request);
    thd_join(reader,nullptr);
    reader=nullptr;
    sem_destroy(&request);
    sem_destroy(&complete);
}
}
