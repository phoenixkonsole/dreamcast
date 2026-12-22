// Optional calibration target in the starting chamber of the fork fixture.
namespace dummy {
struct Actor {
    Point origin={36,0,0},builtAt={};
    unsigned period=2,faceCount=0;
    target::Rig rig;
    Triangle faces[target::Zones*12];
    visibility::Bounds boxes[(target::Zones*12+groupSize-1)/groupSize];

    void build(int highlight=-1) {
        builtAt=eye;
        faceCount=0;
        const unsigned colors[]={0xe9a332,0x459aaa,0x874934,0x466476,0x466476};
        for (int i=0;i<target::Zones;++i) {
            for (unsigned j=0;j<12;++j) {
                Triangle &t=faces[faceCount];
                for (int k=0;k<3;++k) t.p[k]=rig.corners[i][target::boxFaces[j][k]];
                if (period>2 && target::behind(t.p,eye)) continue;
                ++faceCount;
                t.color=highlight==i ? 0xff4834 : colors[i];
            }
        }
        prepareFaces(faces,faceCount,boxes);
    }

    bool selectPeriod() {
        unsigned next=target::posePeriod(target::distance2(eye,{origin.x,origin.y,origin.z-16}),period);
        bool changed=next!=period;
        period=next;
        return changed;
    }

    void pose(unsigned tick,unsigned id=0) {
        rig.pose(0.18f*sinf(tick*0.055f+id*0.73f),origin);
    }
};

Actor actor;
bool enabled,visible;
unsigned tick,flash;
int selected;
dcRates::Clock clock;

void reset() {
    enabled=visible=false;
    tick=flash=0;
    actor.period=2;
    clock.phase=0;
    selected=-1;
}
void start() {
    reset();
    FILE *f=fopen("/cd/target.flag","rb");
    if (!f) return;
    fclose(f);
    enabled=true;
    actor.pose(0);
    actor.build();
    printf("[target] 2 bones 5 zones\n");
}
void update(float dt,bool fire,float c,float s,float cp,float sp) {
    visible=enabled && rooms::current==0;
    if (!visible) return;
    bool pose=actor.selectPeriod() || fire;
    bool changed=actor.period>2 && target::distance2(eye,actor.builtAt)>64;
    unsigned steps=clock.advance(unsigned(dt*1000+0.5f));
    while (steps--) {
        ++tick;
        if (flash && !--flash) changed=true;
        if (dcRates::due(tick,actor.period)) pose=true;
    }
    // A shot always samples the current simulation tick before ray testing.
    if (pose) actor.pose(tick);
    if (fire) {
        selected=actor.rig.hit(eye,{c*cp,s*cp,sp});
        flash=selected<0 ? 0 : 12;
        printf("[target] hit zone %d\n",selected);
    }
    if (pose || changed) actor.build(flash ? selected : -1);
}
}
