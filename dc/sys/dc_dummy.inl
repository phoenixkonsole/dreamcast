// Optional calibration target in the starting chamber of the fork fixture.
namespace dummy {
bool enabled,visible;
unsigned tick,flash,period,faceCount;
Point builtAt;
int selected;
dcRates::Clock clock;
target::Rig rig;
Triangle faces[target::Zones*12];
visibility::Bounds boxes[(target::Zones*12+groupSize-1)/groupSize];

void build() {
    builtAt=eye;
    faceCount=0;
    const unsigned colors[]={0xe9a332,0x459aaa,0x874934,0x466476,0x466476};
    for (int i=0;i<target::Zones;++i) {
        for (unsigned j=0;j<12;++j) {
            Triangle &t=faces[faceCount];
            for (int k=0;k<3;++k) t.p[k]=rig.corners[i][target::boxFaces[j][k]];
            if (period>2 && target::behind(t.p,eye)) continue;
            ++faceCount;
            t.color=flash && selected==i ? 0xff4834 : colors[i];
        }
    }
    prepareFaces(faces,faceCount,boxes);
}
void reset() {
    enabled=visible=false;
    tick=flash=0;
    period=2;
    clock.phase=0;
    selected=-1;
}
void start() {
    reset();
    FILE *f=fopen("/cd/target.flag","rb");
    if (!f) return;
    fclose(f);
    enabled=true;
    rig.pose(0);
    build();
    printf("[target] 2 bones 5 zones\n");
}
void update(float dt,bool fire,float c,float s,float cp,float sp) {
    visible=enabled && rooms::current==0;
    if (!visible) return;
    unsigned next=target::posePeriod(target::distance2(eye,{36,0,-16}),period);
    bool pose=fire || next!=period;
    period=next;
    bool changed=period>2 && target::distance2(eye,builtAt)>64;
    unsigned steps=clock.advance(unsigned(dt*1000+0.5f));
    while (steps--) {
        ++tick;
        if (flash && !--flash) changed=true;
        if (dcRates::due(tick,period)) pose=true;
    }
    // A shot always samples the current simulation tick before ray testing.
    if (pose) {
        rig.pose(0.18f*sinf(tick*0.055f));
        changed=true;
    }
    if (fire) {
        selected=rig.hit(eye,{c*cp,s*cp,sp});
        flash=selected<0 ? 0 : 12;
        printf("[target] hit zone %d\n",selected);
        changed=true;
    }
    if (changed) build();
}
}
