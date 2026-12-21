// Optional calibration target in the starting chamber of the fork fixture.
namespace dummy {
bool enabled,visible;
unsigned tick,flash;
int selected;
dcRates::Clock clock;
target::Rig rig;
Triangle faces[target::Zones*12];
visibility::Bounds boxes[(target::Zones*12+groupSize-1)/groupSize];

void build() {
    const unsigned colors[]={0xe9a332,0x459aaa,0x874934,0x466476,0x466476};
    for (int i=0;i<target::Zones;++i) {
        for (unsigned j=0;j<12;++j) {
            Triangle &t=faces[i*12+j];
            for (int k=0;k<3;++k) t.p[k]=rig.corners[i][target::boxFaces[j][k]];
            t.color=flash && selected==i ? 0xff4834 : colors[i];
        }
    }
    prepareFaces(faces,target::Zones*12,boxes);
}
void reset() {
    enabled=visible=false;
    tick=flash=0;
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
    bool changed=false;
    unsigned steps=clock.advance(unsigned(dt*1000+0.5f));
    while (steps--) {
        ++tick;
        if (flash && !--flash) changed=true;
        if (dcRates::due(tick,2)) {
            rig.pose(0.18f*sinf(tick*0.055f));
            changed=true;
        }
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
