// The graph is indexed by room id. Only the selected rooms own geometry.
namespace rooms {
unsigned reads;
#include "dc_indexed.inl"
struct View {
    unsigned room;
    int direction;
    portal::Door window;
};
constexpr unsigned maxViews=64;
View views[maxViews];
unsigned viewCount;
struct Slot {
    int id=-1;
    FILE *file=nullptr;
    Triangle *faces=nullptr;
    IndexedMesh indexed;
    IndexedFace *farFaces=nullptr;
    visibility::Bounds *farBoxes=nullptr;
    unsigned farCount=0,farUsed=0;
    bool distant=false;

    // Non-owning view. Only indexed owns the shared positions and lighting.
    IndexedMesh farMesh() const {
        IndexedMesh view=indexed;
        view.triangles=farFaces;
        return view;
    }

    bool useDistant() {
        if (!farCount) return false;
        // A rejoining room can be seen through more than one opening.
        // Every visible path must be distant before reducing detail.
        float threshold=distant ? 128.f : 160.f;
        for (unsigned k=1;k<viewCount;++k)
            if (views[k].room==unsigned(id) && fabsf(views[k].window.x-eye.x)<threshold)
                return distant=false;
        if (!distant) printf("[lod] room=%d faces=%u distant=%u\n",id,size,farCount);
        return distant=true;
    }
    unsigned bytes() const {
        unsigned geometry=faces ? size*sizeof(Triangle) :
            indexed.count*(sizeof(GridPoint)+(indexed.lighting ? 2 : 0))+size*sizeof(IndexedFace);
        geometry+=farCount*sizeof(IndexedFace)+((farCount+groupSize-1)/groupSize)*sizeof(visibility::Bounds);
        return geometry+((size+groupSize-1)/groupSize)*sizeof(visibility::Bounds);
    }
    visibility::Bounds *boxes=nullptr;
    unsigned size=0,used=0;
    bool ready() const { return size && used==size && !file; }
    void clear() {
        if (file) fclose(file);
        indexed.clear();
        delete[] farFaces;
        delete[] farBoxes;
        delete[] faces;
        delete[] boxes;
        *this=Slot();
    }
    bool fail() {
        int failed=id;
        clear();
        id=failed; // No per-frame retries on a damaged disc.
        printf("[portal] unavailable room %d\n",id);
        return false;
    }
    bool begin(int room) {
        clear();
        id=room;
        char path[32],tag[4];
        snprintf(path,sizeof(path),"/cd/r%02d.bin",room);
        file=fopen(path,"rb");
        if (!file || fread(tag,1,4,file)!=4 ||
            fread(&size,4,1,file)!=1 || !size || size>maxFaces) return fail();
        bool baked=!memcmp(tag,"DCA3",4);
        bool lod=!memcmp(tag,"DCA4",4);
        if (lod || baked || !memcmp(tag,"DCA2",4)) {
            if (!indexed.begin(file,size,baked,lod,farCount)) return fail();
            if (farCount) {
                farFaces=new(std::nothrow) IndexedFace[farCount];
                farBoxes=new(std::nothrow) visibility::Bounds[(farCount+groupSize-1)/groupSize];
                if (!farFaces || !farBoxes) return fail();
            }
        } else if (!memcmp(tag,"DCA1",4)) {
            faces=new(std::nothrow) Triangle[size];
            if (!faces) return fail();
        } else return fail();
        boxes=new(std::nothrow) visibility::Bounds[(size+groupSize-1)/groupSize];
        if (!boxes) return fail();
        printf("[portal] reading room %d\n",room);
        return true;
    }
    bool step() {
        if (!file) return ready();
        unsigned n=size-used;
        if (n>64) n=64;
        if (used==size) {
            unsigned chunk=farCount-farUsed;
            if (chunk>64) chunk=64;
            if (!farMesh().read(file,farUsed,chunk,farBoxes)) return fail();
            farUsed+=chunk;
        } else if (indexed.triangles) {
            if (!indexed.read(file,used,n,boxes)) return fail();
        } else {
            if (fread(faces+used,sizeof(Triangle),n,file)!=n) return fail();
            for (unsigned i=used;i<used+n;++i)
                for (auto v:faces[i].p)
                    if (!(fabsf(v.x)<=65536 && fabsf(v.y)<=65536 && fabsf(v.z)<=65536))
                        return fail();
            // Chunks end at group boundaries, so no shared vertex crosses a chunk.
            prepareFaces(faces+used,n,boxes+used/groupSize);
        }
        used+=n;
        if (used==size && farUsed==farCount) {
            if (fgetc(file)!=EOF || ferror(file)) return fail();
            fclose(file);
            file=nullptr;
            printf("[portal] ready room %d (%u faces) bytes=%u\n",id,size,bytes());
        }
        return true;
    }
};
Slot slots[portal::maxRooms];
// A worker never mutates the live slots used by collision and drawing.
// Move the completed allocations into their slot without copying triangles.
Slot staging;
int pending=-1;
bool resetQueued;
void readRoom() {
    if (staging.begin(pending))
        while (staging.file && staging.step()) {}
}

void finishRoom(bool keep) {
    if (keep) {
        slots[pending].clear();
        slots[pending]=staging;
        staging=Slot();
    } else staging.clear();
    pending=-1;
}

void stream(const bool *wanted,const unsigned *order,unsigned count) {
    if (pending>=0) {
        ++reads;
        if (!disc::poll(readRoom)) return;
        finishRoom(wanted[pending]);
    }
    if (disc::active) return;
    for (unsigned i=1;i<count;++i) {
        unsigned id=order[i];
        if (slots[id].id>=0) continue;
        if (!disc::start()) {
            slots[id].id=id;
            slots[id].fail();
            return;
        }
        pending=id;
        ++reads;
        disc::submit(readRoom);
        return;
    }
}

portal::Door doors[portal::maxDoors];
portal::Link links[portal::maxDoors];
unsigned doorCount;
uint16_t pvs[portal::maxRooms];
bool hasPvs;
int current;
struct Motion {
    float velocity=0;
    bool grounded=false;
};
Motion motion;
constexpr float eyeHeight=48, stepHeight=16, gravity=800, jumpSpeed=220;
Slot &slot(int id) { return slots[id]; }

bool panel[portal::maxDoors];


bool hidden(unsigned room,const visibility::Bounds &box) {
    for (unsigned i=1;i<viewCount;++i)
        if (views[i].room==room && !views[i].window.hides(box,eye)) return false;
    return true;
}
void close() {
    disc::drain(readRoom);
    if (pending>=0) finishRoom(false);
    resetQueued=false;
    for (auto &s:slots) s.clear();
    current=0;
    motion=Motion();
    hasPvs=false;
    doorCount=viewCount=0;
}
bool open(FILE *f) {
    char tag[4];
    unsigned n=0;
    bool ok=fread(tag,1,4,f)==4 && fread(&n,4,1,f)==1 && n && n<=portal::maxDoors;
    hasPvs=ok && !memcmp(tag,"DCP3",4);
    if (ok && !memcmp(tag,"DCP1",4)) {
        ok=n<portal::maxRooms && fread(doors,sizeof(portal::Door),n,f)==n;
        for (unsigned i=0;i<n;++i) links[i]={i,i+1};
    } else if (ok && (hasPvs || !memcmp(tag,"DCP2",4))) {
        for (unsigned i=0;ok && i<n;++i)
            ok=fread(&links[i],sizeof(portal::Link),1,f)==1 &&
               fread(&doors[i],sizeof(portal::Door),1,f)==1;
    } else ok=false;
    if (ok && hasPvs) ok=fread(pvs,sizeof(pvs),1,f)==1;
    ok=ok && fgetc(f)==EOF && !ferror(f) && portal::validGraph(links,doors,n);
    fclose(f);
    if (ok && hasPvs) {
        for (unsigned i=0;i<portal::maxRooms;++i) {
            if (!(pvs[i]&(1u<<i))) return false;
            for (unsigned j=0;j<i;++j)
                if (bool(pvs[i]&(1u<<j))!=bool(pvs[j]&(1u<<i))) return false;
        }
        for (unsigned i=0;i<n;++i)
            if (!(pvs[links[i].from]&(1u<<links[i].to))) return false;
    }
    if (!ok || !initPanels() || !slot(0).begin(0)) return false;
    while (!slot(0).ready()) if (!slot(0).step()) return false;
    printf("[portal] pvs=%d baked=%d\n",hasPvs,slot(0).indexed.lighting!=nullptr);
    doorCount=n;
    return true;
}
bool reset() {
    if (!slot(0).ready()) {
        // Queue the spawn room ahead of neighbouring rooms. Keep playing
        // in the current room until the complete spawn mesh is available.
        if (slot(0).id>=0) {
            slot(0).clear();
            if (resetQueued) { resetQueued=false; return false; }
        }
        resetQueued=true;
        return false;
    }
    resetQueued=false;
    current=0;
    return true;
}

void traverse(float c,float s,float cp,float sp) {
    bool wanted[portal::maxRooms]={};
    unsigned order[portal::resident]={unsigned(current)};
    unsigned count=1;
    wanted[current]=true;
    if (resetQueued && current!=0) {
        wanted[0]=true;
        order[count++]=0;
    }
    // Reserve the aligned exit even when many branches compete for slots.
    for (unsigned i=0;i<doorCount;++i) {
        auto link=links[i];
        if (link.from!=unsigned(current) && link.to!=unsigned(current)) continue;
        if (doors[i].closed || fabsf(doors[i].x-eye.x)>=32 || !doors[i].inside(eye)) continue;
        unsigned dest=link.from==unsigned(current) ? link.to : link.from;
        if (!wanted[dest] && count<portal::resident) {
            wanted[dest]=true;
            order[count++]=dest;
        }
    }
    memset(panel,0,sizeof(panel));
    views[0]={unsigned(current),0,{}};
    viewCount=1;
    // Breadth first, keeping separate windows for paths which rejoin.
    for (unsigned k=0;k<viewCount;++k) {
        const View &parent=views[k];
        for (unsigned i=0;i<doorCount;++i) {
            auto link=links[i];
            int dir=parent.room==link.from ? 1 : parent.room==link.to ? -1 : 0;
            if (!dir || (k && dir!=parent.direction)) continue;
            unsigned dest=dir>0 ? link.to : link.from;
            if (hasPvs && !(pvs[current]&(1u<<dest))) continue;
            portal::Door window=doors[i];
            if (k && !window.narrow(parent.window,eye)) continue;
            bool visible=window.visible(eye,c,s,cp,sp);
            bool near=!k && fabsf(window.x-eye.x)<32 && window.inside(eye);
            if (!visible && !near) continue;
            if (window.closed || (!wanted[dest] && count==portal::resident) ||
                viewCount==maxViews) {
                panel[i]=true;
                continue;
            }
            if (!wanted[dest]) {
                wanted[dest]=true;
                order[count++]=dest;
            }
            if (!slots[dest].ready()) {
                panel[i]=true;
                continue;
            }
            if (visible) {
                views[viewCount++]={dest,dir,window};
            }
        }
    }
    // Keep completed rooms available for backtracking within the original
    // slot limit. Never retain failed or partial reads after losing sight.
    unsigned spare=portal::resident-count;
    // Obsolete work may still own one allocation until the reader returns.
    if (pending>=0 && !wanted[pending] && spare) --spare;
    unsigned budget=64*1024;
    for (unsigned i=0;i<portal::maxRooms;++i) {
        Slot &r=slots[i];
        if (wanted[i] || r.id<0) continue;
        unsigned bytes=r.bytes();
        if (r.ready() && spare && bytes<=budget) {
            --spare;
            budget-=bytes;
        } else r.clear();
    }
    stream(wanted,order,count);
}

bool blocked(const Slot &r,const visibility::Bounds &box) {
    for (unsigned i=0;i<r.size;i+=groupSize) {
        if (!collision::overlaps(box,r.boxes[i/groupSize])) continue;
        for (unsigned j=i;j<r.size && j<i+groupSize;++j) {
            Triangle decoded;
            if (!r.faces) r.indexed.decode(j,decoded);
            if (collision::intersects(box,r.faces ? r.faces[j].p : decoded.p)) return true;
        }
    }
    return false;
}

bool moveAxis(Point to) {
    if (eye.x==to.x && eye.y==to.y && eye.z==to.z) return false;
    auto box=collision::sweep(eye,to);
    box.lo.z-=eyeHeight-collision::radius;
    if (blocked(slots[current],box)) return false;
    int target=current;
    bool atPlane=false,pass=false;
    for (unsigned i=0;i<doorCount;++i) {
        const auto link=links[i];
        bool ahead=link.from==unsigned(current);
        if (!ahead && link.to!=unsigned(current)) continue;
        // A sweep through a short room can touch both planes. The opening
        // behind us must not override a closed door in front.
        if (ahead ? to.x<eye.x : to.x>eye.x) continue;
        const auto &d=doors[i];
        if (box.lo.x>=d.x || box.hi.x<=d.x) continue;
        atPlane=true;
        unsigned next=ahead ? link.to : link.from;
        if (d.closed || !slots[next].ready() || box.lo.y<d.y0 || box.hi.y>d.y1 ||
            box.lo.z<d.z0 || box.hi.z>d.z1 || blocked(slots[next],box)) continue;
        pass=true;
        if (to.x!=eye.x && (ahead ? to.x>=d.x : to.x<=d.x)) target=next;
        break;
    }
    if (atPlane && !pass) return false;
    eye=to;
    if (current!=target) {
        current=target;
        printf("[portal] entered room %d\n",current);
    }
    return true;
}

// Advance to the last clear position. Binary search only on contact.
bool vertical(float dz) {
    if (dz==0) return false;
    Point start=eye;
    if (moveAxis({eye.x,eye.y,eye.z+dz})) return false;
    float low=0,high=1;
    for (unsigned i=0;i<9;++i) {
        float mid=(low+high)*0.5f;
        eye=start;
        if (moveAxis({eye.x,eye.y,start.z+mid*dz})) low=mid;
        else high=mid;
    }
    eye.z=start.z+low*dz;
    return true;
}

void horizontal(Point target) {
    if (target.x==eye.x && target.y==eye.y) return;
    if (moveAxis(target) || !motion.grounded) return;
    // Retry above a low riser, respecting ceilings and door lintels.
    Point start=eye;
    vertical(stepHeight);
    target.z=eye.z;
    if (eye.z==start.z || !moveAxis(target)) {
        eye=start;
        return;
    }
    vertical(start.z-eye.z);
}

void walk(float dx,float dy,float dt,bool jump) {
    if (jump && motion.grounded) {
        motion.grounded=false;
        motion.velocity=jumpSpeed;
    }
    // Subdivide long frames so the jump apex and stair contacts are sampled.
    int n=1+int(dt/0.02f);
    float h=dt/n;
    dx/=n;
    dy/=n;
    while (n--) {
        horizontal({eye.x+dx,eye.y,eye.z});
        horizontal({eye.x,eye.y+dy,eye.z});
        if (motion.grounded) {
            if (dx==0 && dy==0) continue;
            Point before=eye;
            if (!moveAxis({eye.x,eye.y,eye.z-0.125f})) continue;
            eye=before;
            if (vertical(-stepHeight)) continue;
            eye=before;
            motion.grounded=false;
        }
        float dz=(motion.velocity-0.5f*gravity*h)*h;
        motion.velocity-=gravity*h;
        if (vertical(dz)) {
            motion.grounded=dz<0;
            motion.velocity=0;
        }
    }
}

void update(float dx,float dy,float dt,bool jump,bool use,float c,float s,float cp,float sp) {
    int nearest=-1;
    float distance=80;
    for (unsigned i=0;i<doorCount;++i) {
        if (links[i].from!=unsigned(current) && links[i].to!=unsigned(current)) continue;
        float d=fabsf(doors[i].x-eye.x);
        if (d<distance && doors[i].inside(eye)) { nearest=i; distance=d; }
    }
    if (use && nearest>=0 && (doors[nearest].closed || distance>=collision::radius)) {
        auto &door=doors[nearest];
        door.closed^=1;
        printf("[portal] door %d %s\n",nearest,door.closed?"closed":"open");
    }
    walk(dx,dy,dt,jump);
    traverse(c,s,cp,sp);
}
}
