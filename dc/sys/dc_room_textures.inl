// Optional per-room panels. The shared panel remains resident outside this budget.
namespace textures {
constexpr unsigned budget=96*1024;
struct Entry {
    pvr_poly_hdr_t poly;
    pvr_ptr_t texture;
    unsigned bytes,last;
    bool failed;
};
Entry entries[portal::maxRooms];
unsigned used,frame;
// One producer and one consumer. The reader owns layout and data between
// the request and completion signals. Only the render thread touches VRAM.
enum Phase { Idle, Reading, Staged, Uploading };
struct Transfer {
    unsigned id,pos;
    Phase phase;
    vq::Layout layout;
    uint8_t *data;
};
Transfer job;
kthread_t *reader;
semaphore_t request,complete;

void *readPanels(void *) {
    for (;;) {
        sem_wait(&request);
        if (job.id==portal::maxRooms) return nullptr;
        char path[32];
        snprintf(path,sizeof(path),"/cd/r%02u.dt",job.id);
        FILE *f=fopen(path,"rb");
        if (f && vq::readHeader(f,job.layout)) {
            job.data=static_cast<uint8_t *>(memalign(32,job.layout.allocation));
            if (job.data && !vq::upload(f,job.layout,[](uint8_t *block,unsigned pos,unsigned count) {
                memcpy(job.data+pos,block,count);
            })) {
                free(job.data);
                job.data=nullptr;
            }
        }
        if (f) fclose(f);
        sem_signal(&complete);
    }
}

bool startReader() {
    if (reader) return true;
    if (sem_init(&request,0)) return false;
    if (sem_init(&complete,0)) {
        sem_destroy(&request);
        return false;
    }
    reader=thd_create(false,readPanels,nullptr);
    if (reader) return true;
    sem_destroy(&request);
    sem_destroy(&complete);
    return false;
}

void discard() {
    free(job.data);
    job={};
}

pvr_poly_hdr_t *header(unsigned id) {
    Entry &e=entries[id];
    e.last=frame;
    return !e.failed && e.texture && !(job.phase==Uploading && job.id==id) ? &e.poly : &panelHeader;
}

void release(Entry &e) {
    pvr_mem_free(e.texture);
    e.texture=nullptr;
    used-=e.bytes;
}

void close() {
    if (reader) {
        if (job.phase==Reading) sem_wait(&complete);
        if (job.phase==Uploading) release(entries[job.id]);
        discard();
        job.id=portal::maxRooms;
        sem_signal(&request);
        thd_join(reader,nullptr);
        reader=nullptr;
        sem_destroy(&request);
        sem_destroy(&complete);
        job={};
    }
    if (used && pvr_wait_render_done()!=0) {
        // Keep allocations alive on timeout, but never reuse stale disc data.
        for (auto &e:entries) e.failed=true;
        return;
    }
    for (auto &e:entries) {
        if (e.texture) release(e);
        e={};
    }
    frame=0;
}

bool reserve(unsigned bytes,const bool *pinned) {
    if (used+bytes<=budget) return true;
    // Called before submitting any room headers for the new frame.
    if (pvr_wait_render_done()!=0) return false;
    while (used+bytes>budget) {
        int victim=-1;
        for (unsigned i=0;i<portal::maxRooms;++i) {
            if (pinned[i] || !entries[i].texture) continue;
            if (victim<0 || frame-entries[i].last>frame-entries[victim].last) victim=i;
        }
        if (victim<0) return false;
        release(entries[victim]);
        printf("[cache] evict room=%d used=%u\n",victim,used);
    }
    return true;
}

// Look up to 128 world units along actual movement, including backpedalling.
// Portal planes are perpendicular to X. Only the nearest open crossing counts.
unsigned predict(float dx,float dy) {
    unsigned result=portal::maxRooms;
    if (fabsf(dx)<0.001f) return result;
    float nearest=128*128;
    unsigned current=rooms::views[0].room;
    for (unsigned i=0;i<rooms::doorCount;++i) {
        auto link=rooms::links[i];
        if (link.from!=current && link.to!=current) continue;
        const auto &door=rooms::doors[i];
        float t=(door.x-eye.x)/dx;
        if (door.closed || t<=0) continue;
        float distance=t*t*(dx*dx+dy*dy);
        if (distance>nearest || !door.inside({door.x,eye.y+t*dy,eye.z})) continue;
        nearest=distance;
        result=link.from==current ? link.to : link.from;
    }
    return result;
}

void advance() {
    Entry &e=entries[job.id];
    unsigned count=e.bytes-job.pos;
    if (count>4096) count=4096;
    pvr_txr_load(job.data+job.pos,static_cast<uint8_t *>(e.texture)+job.pos,count);
    job.pos+=count;
    if (job.pos==e.bytes) {
        compilePanel(e.poly,e.texture,job.layout.side,true,job.layout.mipmaps);
        printf("[cache] ready room=%u used=%u limit=%u\n",job.id,used,budget);
        discard();
    }
}

void update(float dx,float dy) {
    ++frame;
    if (job.phase==Uploading) { advance(); return; }
    if (job.phase==Reading) {
        ++rooms::reads;
        if (sem_trywait(&complete)!=0) return;
        Entry &e=entries[job.id];
        if (!job.data) {
            e.failed=true;
            printf("[cache] fallback room=%u\n",job.id);
            discard();
            return;
        }
        e.bytes=job.layout.allocation;
        job.phase=Staged;
    }

    // Re-evaluate the whole working set after I/O. Never evict a protected
    // neighbour for a stale prediction or a panel that no longer fits.
    unsigned ahead=predict(dx,dy);
    bool pinned[portal::maxRooms]={};
    unsigned available=budget,first=portal::maxRooms;
    for (unsigned k=0;k<=rooms::viewCount;++k) {
        unsigned id=k==1 ? ahead : rooms::views[k ? k-1 : 0].room;
        if (id==portal::maxRooms || pinned[id]) continue;
        Entry &e=entries[id];
        if (e.failed || e.bytes>available) continue;
        pinned[id]=true;
        available-=e.bytes;
        if (!e.texture && first==portal::maxRooms) first=id;
    }
    if (job.phase==Staged && first!=job.id) discard();
    if (first==portal::maxRooms) return;
    Entry &e=entries[first];
    if (job.phase==Idle) {
        if (!startReader()) {
            e.failed=true;
            printf("[cache] reader unavailable room=%u\n",first);
            return;
        }
        if (first==ahead) printf("[stream] prefetch room=%u\n",first);
        job.id=first;
        job.phase=Reading;
        ++rooms::reads;
        sem_signal(&request);
        return;
    }
    if (!reserve(e.bytes,pinned)) return;
    e.texture=pvr_mem_malloc(e.bytes);
    if (!e.texture) {
        e.failed=true;
        printf("[cache] allocation failed room=%u\n",first);
        discard();
        return;
    }
    used+=e.bytes;
    job.phase=Uploading;
    advance();
}
}
