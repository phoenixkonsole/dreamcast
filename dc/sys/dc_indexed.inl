// DCA2 follows the eight-byte room prefix with a vertex count and three
// signed grid origins, then 6-byte positions and 10-byte indexed faces.
// Two halfwords keep the colour naturally aligned on SH-4.
struct GridPoint { uint16_t x,y,z; };
struct IndexedFace {
    uint16_t index[3],lo,hi;
    unsigned color() const { return unsigned(lo)|(unsigned(hi)<<16); }
};
static_assert(sizeof(GridPoint)==6 && sizeof(IndexedFace)==10,"DCA2 records");

struct IndexedMesh {
    unsigned count=0;
    int32_t base[3]={};
    GridPoint *vertices=nullptr;
    IndexedFace *triangles=nullptr;
    uint16_t *lighting=nullptr;

    void clear() {
        delete[] vertices;
        delete[] triangles;
        delete[] lighting;
        *this=IndexedMesh();
    }

    bool begin(FILE *file,unsigned size,bool baked,bool lod,unsigned &farCount) {
        if (fread(&count,4,1,file)!=1 || count<3 || count>3*size ||
            fread(base,4,3,file)!=3) return false;
        constexpr int limit=65536*16;
        for (auto v:base) if (v < -limit || v>limit) return false;
        vertices=new(std::nothrow) GridPoint[count];
        triangles=new(std::nothrow) IndexedFace[size];
        if (!vertices || !triangles || fread(vertices,sizeof(GridPoint),count,file)!=count) return false;
        for (unsigned i=0;i<count;++i) {
            const GridPoint &v=vertices[i];
            if (base[0]+v.x>limit || base[1]+v.y>limit || base[2]+v.z>limit) return false;
        }
        if (lod) {
            uint32_t flags;
            if (fread(&farCount,4,1,file)!=1 || !farCount || farCount>=size ||
                fread(&flags,4,1,file)!=1 || flags>1) return false;
            baked=flags!=0;
        }
        // DCA3 inserts one unsigned Q1.15 static light sample per position.
        if (baked) {
            lighting=new(std::nothrow) uint16_t[count];
            if (!lighting || fread(lighting,sizeof(uint16_t),count,file)!=count) return false;
        }
        return true;
    }

    Point point(unsigned index) const {
        const GridPoint &v=vertices[index];
        return {(base[0]+v.x)*(1.f/16),(base[1]+v.y)*(1.f/16),(base[2]+v.z)*(1.f/16)};
    }

    // A strip starts with CAB, CBD. Further faces use the last edge
    // of the strip, reversing it on odd triangles to preserve winding.
    bool extendsStrip(unsigned i,unsigned length) const {
        const auto &prev=triangles[i-1];
        const auto &next=triangles[i];
        // Ignore the per-face reuse bits, but require identical projection,
        // emissive mode and RGB. Never trust a converter hint at a seam.
        if ((prev.color()^next.color())&0x07ffffffu) return false;
        return length&1
            ? next.index[0]==prev.index[2] && next.index[1]==prev.index[1]
            : next.index[0]==prev.index[0] && next.index[1]==prev.index[2];
    }

    void decode(unsigned i,Triangle &out) const {
        const IndexedFace &t=triangles[i];
        for (int j=0;j<3;++j) out.p[j]=point(t.index[j]);
        out.color=t.color();
    }

    bool read(FILE *file,unsigned start,unsigned n,visibility::Bounds *bounds) {
        if (fread(triangles+start,sizeof(IndexedFace),n,file)!=n) return false;
        // Preserve the legacy projection and vertex reuse flags. Only one
        // group is expanded at a time, never a second room-sized allocation.
        Triangle group[groupSize];
        for (unsigned i=0;i<n;i+=groupSize) {
            unsigned len=n-i<groupSize ? n-i : groupSize;
            for (unsigned j=0;j<len;++j) {
                unsigned k=start+i+j;
                const auto &idx=triangles[k].index;
                for (auto v:idx) if (v>=count) return false;
                if (idx[0]==idx[1] || idx[0]==idx[2] || idx[1]==idx[2]) return false;
                decode(k,group[j]);
            }
            prepareFaces(group,len,bounds+(start+i)/groupSize);
            for (unsigned j=0;j<len;++j) triangles[start+i+j].hi=group[j].color>>16;
        }
        return true;
    }
};
