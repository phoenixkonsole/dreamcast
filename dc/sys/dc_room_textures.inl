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
unsigned used,frame,retiring;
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

void readPanel() {
    // Keep sector reads aligned on the shared worker stack.
    alignas(32) char input[4096];
    char path[32];
    snprintf(path,sizeof(path),"/cd/r%02u.dt",job.id);
    FILE *f=fopen(path,"rb");
    if (f) setvbuf(f,input,_IOFBF,sizeof(input));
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
}

void discard() {
    free(job.data);
    job={};
}

pvr_poly_hdr_t *header(unsigned id) {
    Entry &e=entries[id];
    if (retiring&(1u<<id)) return &panelHeader;
    e.last=frame;
    return !e.failed && e.texture && !(job.phase==Uploading && job.id==id) ? &e.poly : &panelHeader;
}

void release(Entry &e) {
    pvr_mem_free(e.texture);
    e.texture=nullptr;
    used-=e.bytes;
}

void close() {
    disc::drain(readPanel);
    if (job.phase==Uploading) release(entries[job.id]);
    discard();
    if (used && pvr_wait_render_done()!=0) {
        // Keep allocations alive on timeout, but never reuse stale disc data.
        for (auto &e:entries) e.failed=true;
        return;
    }
    for (auto &e:entries) {
        if (e.texture) release(e);
        e={};
    }
    frame=retiring=0;
}

bool reserve(unsigned bytes,const bool *pinned) {
    if (used+bytes<=budget) return true;
    // KOS starts a new render only after the previous one has finished.
    // Once pvr_wait_ready admits the next scene, only last frame's bindings
    // can still be in use. Skip those headers for one scene and retry.
    unsigned remaining=used, victims=0;
    while (remaining+bytes>budget) {
        int victim=-1;
        for (unsigned i=0;i<portal::maxRooms;++i) {
            if (pinned[i] || (victims&(1u<<i)) || !entries[i].texture) continue;
            if (victim<0 || frame-entries[i].last>frame-entries[victim].last) victim=i;
        }
        if (victim<0) return false;
        victims|=1u<<victim;
        remaining-=entries[victim].bytes;
        if (frame-entries[victim].last<=1) retiring|=1u<<victim;
    }
    if (retiring) {
        printf("[pvr] defer mask=%x\n",retiring);
        return false;
    }
    for (unsigned i=0;i<portal::maxRooms;++i) {
        if (!(victims&(1u<<i))) continue;
        release(entries[i]);
        printf("[cache] evict room=%u used=%u\n",i,used);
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
    retiring=0;
    if (job.phase==Uploading) { advance(); return; }
    if (job.phase==Reading) {
        ++rooms::reads;
        if (!disc::poll(readPanel)) return;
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
        if (disc::active) return;
        if (!disc::start()) {
            e.failed=true;
            printf("[cache] reader unavailable room=%u\n",first);
            return;
        }
        if (first==ahead) printf("[stream] prefetch room=%u\n",first);
        job.id=first;
        job.phase=Reading;
        ++rooms::reads;
        disc::submit(readPanel);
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
