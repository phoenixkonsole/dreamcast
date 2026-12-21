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
struct Transfer {
    FILE *file;
    vq::Layout layout;
    unsigned id,pos;
};
Transfer job;

pvr_poly_hdr_t *header(unsigned id) {
    Entry &e=entries[id];
    e.last=frame;
    return !e.failed && e.texture && !(job.file && job.id==id) ? &e.poly : &panelHeader;
}

void release(Entry &e) {
    pvr_mem_free(e.texture);
    e.texture=nullptr;
    used-=e.bytes;
}

void close() {
    if (job.file) {
        fclose(job.file);
        release(entries[job.id]); // Never submitted.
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

void begin(unsigned id,unsigned available,bool *pinned) {
    Entry &e=entries[id];
    char path[32];
    snprintf(path,sizeof(path),"/cd/r%02u.dt",id);
    ++rooms::reads;
    FILE *f=fopen(path,"rb");
    vq::Layout layout;
    if (!f || !vq::readHeader(f,layout)) {
        if (f) fclose(f);
        e.failed=true;
        printf("[cache] fallback room=%u\n",id);
        return;
    }
    e.bytes=layout.allocation;
    if (e.bytes>available) {
        fclose(f);
        return;
    }
    // Include later views before choosing victims. Otherwise a new current
    // room could evict a visible neighbour and trigger a chain of reloads.
    available-=e.bytes;
    pinned[id]=true;
    for (unsigned k=0;k<rooms::viewCount;++k) {
        unsigned other=rooms::views[k].room;
        Entry &next=entries[other];
        if (pinned[other] || next.failed || next.bytes>available) continue;
        pinned[other]=true;
        available-=next.bytes;
    }
    if (!reserve(e.bytes,pinned)) {
        fclose(f);
        return;
    }
    e.texture=pvr_mem_malloc(e.bytes);
    if (!e.texture) {
        fclose(f);
        e.failed=true;
        printf("[cache] allocation failed room=%u\n",id);
        return;
    }
    used+=e.bytes;
    job={f,layout,id,0};
}

void advance() {
    Entry &e=entries[job.id];
    ++rooms::reads;
    for (unsigned i=0;i<4;++i) {
        bool ok=vq::step(job.file,job.layout,job.pos,[&](uint8_t *block,unsigned pos,unsigned count) {
            pvr_txr_load(block,static_cast<uint8_t *>(e.texture)+pos,count);
        });
        if (ok && job.pos<job.layout.allocation) continue;
        fclose(job.file);
        job.file=nullptr;
        if (!ok) {
            release(e);
            e.failed=true;
            printf("[cache] invalid room=%u\n",job.id);
        } else {
            compilePanel(e.poly,e.texture,job.layout.side,true,job.layout.mipmaps);
            printf("[cache] ready room=%u used=%u limit=%u\n",job.id,used,budget);
        }
        break;
    }
}

void update() {
    ++frame;
    if (job.file) { advance(); return; }
    // View zero is the current room. Pin the visible set in breadth-first
    // order, skipping lower-priority panels that cannot fit together.
    bool pinned[portal::maxRooms]={};
    unsigned available=budget;
    for (unsigned k=0;k<rooms::viewCount;++k) {
        unsigned id=rooms::views[k].room;
        Entry &e=entries[id];
        if (e.failed || pinned[id] || e.bytes>available) continue;
        e.last=frame;
        if (!e.texture) {
            begin(id,available,pinned);
            if (job.file) advance();
            return;
        }
        pinned[id]=true;
        available-=e.bytes;
    }
}
}
