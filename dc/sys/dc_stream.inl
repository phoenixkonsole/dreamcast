// Included inside dc_area.cpp's private namespace. The active room and its
// immediate neighbours have distinct slots, even when travelling backwards.
namespace rooms {
struct Slot {
    int id=-1;
    FILE *file=nullptr;
    Triangle *faces=nullptr;
    visibility::Bounds *boxes=nullptr;
    unsigned size=0,used=0;
    bool ready() const { return size && used==size && !file; }
    void clear() {
        if (file) fclose(file);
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
        if (!file || fread(tag,1,4,file)!=4 || memcmp(tag,"DCA1",4) ||
            fread(&size,4,1,file)!=1 || !size || size>maxFaces) return fail();
        faces=new(std::nothrow) Triangle[size];
        boxes=new(std::nothrow) visibility::Bounds[(size+groupSize-1)/groupSize];
        if (!faces || !boxes) return fail();
        printf("[portal] reading room %d\n",room);
        return true;
    }
    bool step() {
        if (!file) return ready();
        unsigned n=size-used;
        if (n>64) n=64;
        if (fread(faces+used,sizeof(Triangle),n,file)!=n) return fail();
        for (unsigned i=used;i<used+n;++i)
            for (auto v:faces[i].p)
                if (!(fabsf(v.x)<=65536 && fabsf(v.y)<=65536 && fabsf(v.z)<=65536))
                    return fail();
        // Chunks end at group boundaries, so no shared vertex crosses a chunk.
        prepareFaces(faces+used,n,boxes+used/groupSize);
        used+=n;
        if (used==size) {
            if (fgetc(file)!=EOF || ferror(file)) return fail();
            fclose(file);
            file=nullptr;
            printf("[portal] ready room %d (%u faces)\n",id,size);
        }
        return true;
    }
};
Slot slots[3];
portal::Door doors[portal::maxDoors];
unsigned doorCount;
int current;
bool shown[2];
Slot &slot(int id) { return slots[id%3]; }
void close() {
    for (auto &s:slots) s.clear();
    current=0;
    doorCount=0;
}
bool open(FILE *f) {
    char tag[4];
    unsigned n=0;
    bool ok=fread(tag,1,4,f)==4 && !memcmp(tag,"DCP1",4) &&
        fread(&n,4,1,f)==1 && n && n<=portal::maxDoors &&
        fread(doors,sizeof(portal::Door),n,f)==n && fgetc(f)==EOF;
    fclose(f);
    for (unsigned i=0;ok && i<n;++i)
        ok=doors[i].valid(i ? doors[i-1].x+16 : 2);
    if (!ok || !initPanels() || !slot(0).begin(0)) return false;
    while (!slot(0).ready()) if (!slot(0).step()) return false;
    doorCount=n;
    return true;
}
bool reset() {
    if (current==0) return true;
    // Keep the active slot intact, including when its id is a multiple of 3.
    Slot &start=slot(0);
    if (start.id!=0 || !start.ready()) {
        Slot &staging=slot(current+1);
        if (!staging.begin(0)) return false;
        while (staging.file) if (!staging.step()) return false;
        if (&staging!=&start) {
            start.clear();
            start=staging;
            staging=Slot();
        }
    }
    current=0;
    return true;
}
void update(Point to,bool use,float c,float s,float cp,float sp) {
    int nearest=-1;
    float distance=80;
    for (int i=current-1;i<=current;++i) {
        if (i<0 || i>=int(doorCount)) continue;
        auto &door=doors[i];
        float d=fabsf(door.x-eye.x);
        if (d<distance && door.inside(eye)) { nearest=i; distance=d; }
    }
    if (use && nearest>=0) {
        auto &door=doors[nearest];
        door.closed^=1;
        printf("[portal] door %d %s\n",nearest,door.closed?"closed":"open");
    }
    int direction=to.x>eye.x ? 1 : -1;
    int index=direction>0 ? current : current-1;
    if (index>=0 && index<int(doorCount)) {
        auto &door=doors[index];
        if ((to.x-door.x)*direction>=0) {
            int target=current+direction;
            Slot &next=slot(target);
            if (door.crosses(eye,to) && next.id==target && next.ready()) {
                current=target;
                printf("[portal] entered room %d\n",current);
            } else to.x=eye.x;
        }
    }
    eye=to;
    for (auto &r:slots) if (r.id>=0 && abs(r.id-current)>1) r.clear();
    for (int side=0;side<2;++side) {
        int i=current+side-1;
        shown[side]=false;
        if (i<0 || i>=int(doorCount)) continue;
        auto &door=doors[i];
        int target=current+(side?1:-1);
        Slot &next=slot(target);
        if (door.closed) {
            if (next.id==target) next.clear();
            continue;
        }
        bool visible=door.visible(eye,c,s,cp,sp);
        // Walking backwards must also be able to cross an offscreen opening.
        if (!visible && !(fabsf(door.x-eye.x)<32 && door.inside(eye))) continue;
        if (next.id!=target) next.begin(target);
        if (next.file) next.step();
        shown[side]=visible && next.ready();
    }
}
}
