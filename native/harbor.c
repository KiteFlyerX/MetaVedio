#include "mesh.h"

enum { IRON=0x253032|METAL, STUCCO=0xf3dfb7, WALNUT=0x74482e, SAND=0xd6c3ab };
static Vec along(Vec a,float x,float y,float z){return add(a,vec(x,y,z));}
static void post(Rig *r,Vec a,float height,float ra,float rb,U32 color,int n){
    rod(r,a,along(a,0,0,height),ra,rb,color,METAL&color?SOLID:WOOD,n);
}
static void strut(Rig *r,Vec a,Vec b,float width,U32 color){
    rod(r,a,b,width,width,color,SOLID,5);
}
static void arch(Rig *r,float x,float y,float z,float radius,U32 glass){
    Vec center=vec(x,y,z);
    for(int j=0;j<18;j++){
        float a=PI*j/18,b=PI*(j+1)/18;
        Vec d=vec(0,cosine(a),sine(a)),e=vec(0,cosine(b),sine(b));
        Vec p=add(center,mul(d,radius)),q=add(center,mul(e,radius));
        Vertex m=sample(r,center,vec(1,0,0),.5f,0);
        emit(r,m,sample(r,p,vec(1,0,0),.5f+d.y*.5f,d.z),sample(r,q,vec(1,0,0),.5f+e.y*.5f,e.z),glass,GLASS);
        quad(r,p,add(p,mul(d,.125f)),add(q,mul(e,.125f)),q,STUCCO,STONE,.1f,.1f);
        if(j%3==0)strut(r,along(center,.02f,0,0),along(p,.02f,0,0),.016f,IRON);
    }
}
static void upperWindow(Rig *r,float y,float z,U32 blind,U32 glass,int balcony,int close){
    box(r,vec(-4.18f,y,z),vec(.065f,1.27f,1.83f),STUCCO,PLASTER);
    box(r,vec(-4.119f,y,z),vec(.06f,1.09f,1.65f),0x302820,SOLID);
    box(r,vec(-4.081f,y,z),vec(.035f,.99f,1.57f),glass,GLASS);
    box(r,vec(-4.037f,y,z),vec(.042f,.053f,1.58f),0xe4d8be,WOOD);
    box(r,vec(-4.032f,y,z+.26f),vec(.052f,1,.046f),0xe4d8be,WOOD);
    for(int k=-1;k<=1;k+=2){
        float v=y+.836f*k;
        box(r,vec(-4.086f,v,z),vec(.104f,.48f,1.72f),blind,WOOD);
        if(close)for(int j=0;j<13;j++){
            float t=z-.73f+.117f*j;
            quad(r,vec(-4.015f,v-.196f,t),vec(-4.015f,v+.196f,t),
                vec(-4.03f,v+.196f,t+.09f),vec(-4.03f,v-.196f,t+.09f),mixColor(blind,0xb8bd8c,41),WOOD,.3f,.1f);
        }
    }
    box(r,vec(-4.05f,y,z+.97f),vec(.32f,1.5f,.135f),STUCCO,STONE);
    box(r,vec(-4.04f,y,z-.94f),vec(.35f,1.58f,.14f),STUCCO,STONE);
    if(!balcony)return;
    box(r,vec(-3.81f,y,z-.97f),vec(.88f,2.01f,.18f),SAND,STONE);
    float base=z-.88f;
    for(int i=0;i<=12;i++){
        Vec foot=vec(-3.42f,y-.936f+.156f*i,base);
        strut(r,foot,along(foot,0,0,.86f),.015f,IRON);
        if(close&&i%2==1)oval(r,along(foot,0,0,.39f),vec(.038f,.038f,.094f),IRON,SOLID,6,4);
    }
    for(int j=0;j<2;j++){
        float h=base+(j?.83f:.13f);
        strut(r,vec(-3.42f,y-.965f,h),vec(-3.42f,y+.965f,h),.031f,IRON);
        for(int k=-1;k<=1;k+=2)
            strut(r,vec(-3.42f,y+k*.94f,h),vec(-4.1f,y+k*.94f,h),.026f,IRON);
    }
}
static void awning(Rig *r,float y,U32 cloth){
    for(int i=0;i<18;i++){
        float start=y-2.88f+.32f*i;
        U32 color=i%2?0xf4dfb2:cloth;
        quad(r,vec(-4.17f,start,3.16f),vec(-2.49f,start,2.57f),
            vec(-2.49f,start+.32f,2.57f),vec(-4.17f,start+.32f,3.16f),color,CLOTH,.7f,1);
        for(int j=0;j<5;j++){
            float a=start+.064f*j;
            quad(r,vec(-2.49f,a,2.43f-.075f*sine(j*PI/5)),vec(-2.49f,a+.064f,2.43f-.075f*sine((j+1)*PI/5)),
                vec(-2.49f,a+.064f,2.57f),vec(-2.49f,a,2.57f),color,CLOTH,.15f,.12f);
        }
    }
    for(int k=-1;k<=1;k+=2)strut(r,vec(-4.15f,y+k*2.8f,1.94f),vec(-2.51f,y+k*2.8f,2.52f),.018f,IRON);
}
// Ground-floor bays have real depth. Keep all geometry behind the existing
// facade except for the exterior trim so paths and chair anchors remain valid.
static void room(Rig *r,float y,int variant,int close){
    const U32 oak=0x764326|INTERIOR,black=0x231c1c|INTERIOR;
    U32 paint=(variant%2?0xba8160:0xc2965e)|INTERIOR;
    box(r,vec(-5.53f,y,1.39f),vec(.11f,2.11f,1.86f),paint,PLASTER);
    box(r,vec(-4.8f,y,2.237f),vec(1.4f,2.14f,.13f),black,WOOD);
    box(r,vec(-4.78f,y,.531f),vec(1.41f,2.09f,.10f),oak,WOOD);
    if(!close)return;
    // Back bar with timber shelving, coloured glass and labelled jars.
    U32 seed=9842u+variant;
    int bakery=(variant/3)%2==0;
    for(int k=0;k<3;k++){
        float z=.898f+k*.352f;
        box(r,vec(-5.377f,y,z),vec(.224f,1.99f,.051f),oak,WOOD);
        box(r,vec(-5.26f,y,z-.012f),vec(.014f,1.99f,.013f),0xc8934c|INTERIOR,SOLID);
        if(bakery){
            for(int i=-2;i<=2;i++){
                Vec plate=vec(-5.35f,y+i*.318f,z+.026f);
                if(k==1){
                    // Bread arranged in pairs on a wooden board.
                    for(int j=0;j<2;j++){
                        Vec roll=along(plate,0,j*.112f-.055f,.048f);
                        oval(r,roll,vec(.092f,.063f,.049f),0xdc8c38|INTERIOR,SOLID,8,4);
                    }
                }else{
                    int stack=2+(int)(random01(&seed)*3);
                    for(int j=0;j<stack;j++){
                        Vec base=along(plate,0,0,j*.031f);
                        post(r,base,.047f,.058f,.091f,(k?0xeed6a3:0x9bb8a7)|INTERIOR,8);
                    }
                }
            }
            continue;
        }
        for(int i=0;i<12;i++){
            float x=y-.87f+i*.152f;
            float h=.092f+random01(&seed)*.124f;
            if(random01(&seed)>.78f)continue;
            Vec base=vec(-5.354f,x,z+.027f);
            U32 jar=(i%3==1?0x814223:i%3==0?0x344531:0x4b2522)|INTERIOR;
            post(r,base,h,.049f,.044f,jar,6);
            post(r,along(base,0,0,h),.034f,.044f,.018f,jar,6);
            post(r,along(base,0,0,h+.034f),.051f,.018f,.016f,jar,6);
            if(i%3!=2)post(r,along(base,0,0,h*.33f),.052f,.05f,.049f,0xe5c582|INTERIOR,6);
        }
    }
    for(int i=-1;i<=1;i++)box(r,vec(-5.32f,y+i*.964f,1.37f),vec(.219f,.047f,1.63f),oak,WOOD);
    box(r,vec(-4.96f,y,.742f),vec(.34f,2,.45f),black,WOOD);
    box(r,vec(-4.96f,y,.963f),vec(.43f,2,.064f),0xc99561|INTERIOR,WOOD);
    for(int i=bakery?0:-1;i<=1;i+=2){
        // A flared brass shade over an opal lamp, in front of the shelves.
        Vec p=vec(-4.65f,y+i*.404f,1.706f+(bakery?.099f:0)+.057f*sine((float)(variant+i)));
        post(r,p,.56f,.008f,.008f,black,6);
        post(r,p,.073f,.046f,.031f,0xba7a31|INTERIOR,8);
        post(r,along(p,0,0,-.084f),.096f,.161f,.043f,oak,12);
        post(r,along(p,0,0,-.092f),.015f,.164f,.164f,0xe2ac4d|INTERIOR,12);
        oval(r,along(p,0,0,-.093f),vec(.092f,.092f,.066f),0xffda8c|UNLIT|INTERIOR,SOLID,10,5);
    }
}
static void storefront(Rig *r,float y,U32 paint,int variant,int door,int close){
    U32 frame=mixColor(paint,0x251b13,97),inlay=mixColor(paint,0xe4cb8f,56);
    room(r,y,variant,close);
    for(int k=-1;k<=1;k+=2){
        float v=y+k*.895f;
        box(r,vec(-4.83f,v,1.384f),vec(1.29f,.33f,1.72f),0x443226|INTERIOR,PLASTER);
        box(r,vec(-4.151f,v,1.374f),vec(.121f,.331f,1.799f),0xcea477,PLASTER);
        box(r,vec(-4.059f,y+k*.816f,1.366f),vec(.135f,.14f,1.751f),0xe8cda2,STONE);
        box(r,vec(-3.996f,y+k*.794f,1.409f),vec(.039f,.065f,1.694f),STUCCO,PLASTER);
    }
    box(r,vec(-4.036f,y,.367f),vec(.114f,1.558f,.606f),paint,WOOD);
    box(r,vec(-4.012f,y,2.176f),vec(.128f,1.69f,.116f),frame,WOOD);
    box(r,vec(-3.978f,y,.661f),vec(.158f,1.605f,.061f),frame,WOOD);
    box(r,vec(-3.968f,y,.703f),vec(.186f,1.66f,.029f),inlay,WOOD);
    box(r,vec(-3.977f,y,.139f),vec(.132f,1.56f,.09f),frame,WOOD);
    for(int i=-1;i<=1;i++){
        float v=y+i*.74f;
        box(r,vec(-4.009f,v,1.104f),vec(.104f,i||door?.079f:.04f,2.042f),frame,WOOD);
        if(close)box(r,vec(-3.954f,v,1.407f),vec(.015f,.018f,1.423f),inlay,WOOD);
    }
    box(r,vec(-4.025f,y,1.838f),vec(.062f,1.47f,.042f),frame,WOOD);
    for(int k=-1;k<=1;k+=2){
        float v=y+.37f*k;
        box(r,vec(-4.018f,v,1.979f),vec(.049f,.029f,.283f),frame,WOOD);
        if(!close)continue;
        box(r,vec(-3.973f,v,.402f),vec(.035f,.609f,.356f),frame,WOOD);
        box(r,vec(-3.954f,v,.402f),vec(.018f,.558f,.302f),inlay,WOOD);
        box(r,vec(-3.944f,v,.402f),vec(.018f,.535f,.278f),paint,WOOD);
        if(door){
            float latch=y+.083f*k;
            box(r,vec(-3.993f,latch,1.397f),vec(.043f,.096f,1.431f),frame,WOOD);
            box(r,vec(-3.968f,latch,1.125f),vec(.024f,.048f,.391f),0x684323|METAL,SOLID);
            U32 brass=0xd7a151|METAL;
            for(int j=-1;j<=1;j+=2){
                Vec pivot=vec(-3.959f,latch,1.125f+j*.136f);
                rod(r,pivot,along(pivot,.073f,0,0),.025f,.015f,brass,SOLID,7);
            }
            post(r,vec(-3.891f,latch,.977f),.296f,.014f,.014f,brass,8);
        }else{
            box(r,vec(-4.021f,v,1.038f),vec(.052f,.723f,.031f),frame,WOOD);
        }
    }
}
static void buildings(Rig *r,U32 wall){
    const U32 paint[]={0xe0c292,0xc58363,wall,0xefd6ae,0xc69076,0xc5af84,0xd7986f,0xc1c0a9};
    U32 seed=3451;
    for(int j=0;j<9;j++){
        float y=-11.3f+j*6.6f,h=6.28f+2.75f*(int)(random01(&seed)*3);
        U32 blind=j%2?0x355d53:0x41505c;
        box(r,vec(-7.21f,y,(h+2.18f)*.5f),vec(6,6.6f,h-2.18f),paint[j%8],PLASTER);
        box(r,vec(-7.91f,y,1.11f),vec(4.6f,6.6f,2.22f),paint[j%8],PLASTER);
        for(int side=-1;side<=1;side+=2)
            box(r,vec(-4.88f,y+side*3.238f,1.11f),vec(1.36f,.128f,2.22f),paint[j%8],PLASTER);
        box(r,vec(-4.19f,y,.27f),vec(.24f,6.6f,.54f),0xa6957b,STONE);
        box(r,vec(-4.15f,y,3.34f),vec(.26f,6.62f,.19f),STUCCO,PLASTER);
        box(r,vec(-4.15f,y,h-.18f),vec(.34f,6.62f,.23f),STUCCO,PLASTER);
        for(int roof=0;roof<2;roof++){
            float x=roof?-10.62f:-3.78f;
            float dy=roof?3.42f:-3.42f;
            quad(r,vec(x,y+dy,h),vec(x,y-dy,h),vec(-7.2f,y-dy,h+1.9f),vec(-7.2f,y+dy,h+1.9f),0xb9623f,TILE,4,2);
        }
        box(r,vec(-5.1f,y+1.87f,h+.68f),vec(.53f,.59f,1.7f),0xbc866b,STONE);
        box(r,vec(-5.1f,y+1.87f,h+1.55f),vec(.71f,.75f,.14f),STUCCO,STONE);
        post(r,vec(-4.01f,y-3.15f,.08f),h,.049f,.049f,0x5d5148|METAL,8);
        for(int i=-1;i<=1;i++){
            float wy=y+2.12f*i;
            U32 glass=random01(&seed)>.32f&&r->night?0x1ffc26b:0x34515d;
            storefront(r,wy,blind,3*j+i+1,i==0,j<5);
            arch(r,-4.06f,wy,2.18f,.762f,glass);
            for(int k=0;4.73f+k*2.74f<h;k++){
                int isLit=random01(&seed)>.47f&&r->night;
                upperWindow(r,wy,4.73f+k*2.74f,blind,isLit?0x1f9c184:0x516374,
                    (j+i+k)%2==0,j<5);
            }
        }
        if(j%3!=0)awning(r,y,j%2?0x476956:0xa84533);
    }
}
static void lantern(Rig *r,float y){
    Vec base=vec(2.98f,y,0);
    post(r,base,.18f,.224f,.163f,IRON,12);
    post(r,along(base,0,0,.18f),.51f,.126f,.074f,IRON,12);
    post(r,along(base,0,0,.61f),1.79f,.073f,.042f,IRON,10);
    for(int i=0;i<3;i++){
        float z=i==0?.24f:i==1?.69f:2.28f;
        post(r,along(base,0,0,z),.063f,.108f,.095f,0x887148|METAL,10);
    }
    post(r,along(base,0,0,2.34f),.105f,.069f,.191f,IRON,8);
    post(r,along(base,0,0,2.445f),.429f,.16f,.237f,r->night?0x1ffe7ac:0xd8d9c1,8);
    for(int k=0;k<8;k++){
        float a=PI*k/4;
        strut(r,along(base,.16f*sine(a),.16f*cosine(a),2.443f),
            along(base,.24f*sine(a),.24f*cosine(a),2.89f),.013f,IRON);
    }
    post(r,along(base,0,0,2.874f),.052f,.292f,.267f,IRON,8);
    post(r,along(base,0,0,2.926f),.224f,.27f,.02f,IRON,8);
    oval(r,along(base,0,0,3.16f),vec(.043f,.043f,.082f),IRON,SOLID,8,5);
}
static void leafCluster(Rig *r,Vec center,U32 *seed,U32 green,int count,float spread){
    for(int j=0;j<count;j++){
        float a=6.28f*random01(seed),b=2*random01(seed)-1;
        float h=root(1-b*b);
        Vec d=vec(cosine(a)*h,sine(a)*h,b);
        Vec pos=add(center,mul(d,spread*root(random01(seed))));
        float rad=.059f+.068f*random01(seed);
        Vec alongLeaf=mul(vec(cosine(a),sine(a),random01(seed)-.44f),rad);
        Vec across=mul(vec(-sine(a),cosine(a),b),rad*.53f);
        U32 color=mixColor(green,0xd6b94d,(int)(random01(seed)*95))|LEAF;
        Vec n=add(d,vec(.03f,.1f,.5f));
        Vertex p=sample(r,sub(pos,alongLeaf),n,0,0),q=sample(r,add(pos,across),n,.1f,.1f);
        Vertex k=sample(r,add(pos,alongLeaf),n,.22f,0),l=sample(r,sub(pos,across),n,.1f,.2f);
        emit(r,p,q,k,color,FOLIAGE);emit(r,p,k,l,color,FOLIAGE);
    }
}
static void sidewalk(Rig *r){
    // The tops of the paving stones coincide with the existing walk surface.
    box(r,vec(-3.18f,13,.029f),vec(2.38f,64,.12f),0x756553,PLASTER);
    U32 seed=1341;
    for(int row=0;row<5;row++){
        float x=-2.071f-.414f*row;
        float start=-19;
        for(int i=0;start<44.99f;i++){
            float length=.586f+.112f*random01(&seed);
            if(!i&&row%2)length*=.5f;
            if(start+length>45)length=45-start;
            if(length<.012f)break;
            U32 stone=mixColor(0xb5a693,0xf0e3c9,59+(int)(random01(&seed)*145));
            Vec p[]={vec(x,start+.002f,.089f),vec(x,start+length-.002f,.089f),
                vec(x-.41f,start+length-.002f,.089f),vec(x-.41f,start+.002f,.089f)};
            Vec q[4];
            for(int k=0;k<4;k++)q[k]=along(p[k],k>1?.003f:-.003f,k==0||k==3?.003f:-.003f,.004f);
            quad(r,q[0],q[1],q[2],q[3],stone|TERRACE,PAVER,.133f+random01(&seed)*.25f,.124f+random01(&seed)*.24f);
            for(int k=0;k<4;k++){
                int n=(k+1)%4;
                quad(r,p[k],p[n],q[n],q[k],stone|TERRACE,PLASTER,.2f,.02f);
            }
            start+=length;
        }
    }
}
static void trunk(Rig *r,Vec foot,Vec crown,U32 bark){
    // Flared roots taper into shallow vertical flutes around the trunk.
    static const float height[]={0,.045f,.087f,.18f,.42f,.75f,1};
    static const float radius[]={.243f,.207f,.184f,.167f,.158f,.144f,.127f};
    Vertex ring[25];
    for(int j=0;j<COUNT(height);j++){
        Vertex left={0},corner={0};
        for(int i=0;i<=24;i++){
            float t=i/24.f,a=t*2*PI+.26f*height[j];
            Vec n=vec(cosine(a),sine(a),0);
            float flute=sine(7*a)+.51f*cosine(9*a);
            float h=radius[j]+flute*(.006f+.035f/(1+8*j));
            Vec p=add(mixV(foot,crown,height[j]),mul(n,h));
            Vec norm=add(n,vec(-n.y*flute*.22f,n.x*flute*.22f,j<2?.41f:.035f));
            Vertex v=sample(r,p,norm,t,height[j]*1.5f);
            if(i&&j){
                emit(r,corner,ring[i],v,bark,BARK);emit(r,corner,v,left,bark,BARK);
            }
            if(j)corner=ring[i];
            ring[i]=v;left=v;
        }
    }
}
static void tree(Rig *r,float x,float y,int season,U32 *seed,int nearTree){
    static const U32 colors[]={0x708338,0x346039,0xbd6221,0x616544};
    Vec foot=vec(x,y,0);
    float height=2.07f+random01(seed)*.44f;
    float dy=.17f*(random01(seed)-.5f);
    Vec crown=along(foot,.28f*(random01(seed)-.5f),dy,height);
    U32 bark=0x634c36;
    if(nearTree)trunk(r,foot,crown,bark);
    else rod(r,foot,crown,.186f,.127f,bark,BARK,11);
    for(int i=0;i<8;i++){
        float a=i*2.4f+random01(seed);
        Vec base=mixV(foot,crown,.75f+.25f*random01(seed));
        Vec fork=along(crown,cosine(a)*.94f,sine(a)*.94f,.56f+1.1f*random01(seed));
        Vec elbow=mixV(base,fork,.5f);
        elbow.x+=.36f*(random01(seed)-.5f);
        elbow.y+=.32f*(random01(seed)-.5f);
        rod(r,base,elbow,.094f,.072f,bark,BARK,8);
        rod(r,elbow,fork,.075f,.046f,bark,BARK,8);
        for(int j=0;j<5;j++){
            float theta=a+1.95f*(random01(seed)-.5f);
            float rise=.33f+1.17f*random01(seed);
            float depth=sine(theta)*(random01(seed)+.3f);
            Vec end=along(fork,cosine(theta)*(.23f+random01(seed)),depth,rise);
            rod(r,fork,end,.036f,.008f,bark,WOOD,5);
            for(int twig=0;twig<3;twig++){
                float yaw=a+2.1f*twig;
                strut(r,mixV(fork,end,.74f),along(end,.53f*cosine(yaw),.49f*sine(yaw),.25f),.012f,bark);
            }
            // Leaf count and season must not change the branches or neighboring trees.
            U32 foliage=(*seed)^0x89ac9d07u;
            if(season!=3){
                int count=nearTree?115:47;
                leafCluster(r,end,&foliage,colors[season],count,.678f);
            }else{
                for(int k=0;k<3;k++){
                    float yOffset=random01(&foliage)-.5f;
                    strut(r,end,along(end,random01(&foliage)-.5f,yOffset,.38f),.009f,bark);
                }
            }
        }
    }
}
static Vec hullPoint(float t,float side,float level){
    float beam=.84f*(1-t*t)*(.96f-.18f*t);
    return vec(t*3.1f,side*beam*(.72f+.28f*level),-.16f+level*(.67f+.19f*t*t));
}
static void sailboat(Rig *parent,float x,float y,float scale){
    Rig boat=*parent;
    boat.origin=world(parent,vec(x,y,-.82f));
    boat.scale=mul(parent->scale,scale);
    Rig *r=&boat;
    U32 paint=scale>.88f?0x203e55:0x884634;
    for(int i=0;i<16;i++){
        float a=i*.125f-1,b=a+.125f;
        for(int s=-1;s<=1;s+=2){
            float side=(float)s;
            Vec first=hullPoint(a,side,1),last=hullPoint(b,side,1);
            Vec lo=hullPoint(a,side,.76f),hi=hullPoint(b,side,.76f);
            quad(r,first,last,hi,lo,paint,SOLID,0,0);
            quad(r,lo,hi,hullPoint(b,side,0),hullPoint(a,side,0),0xe5e0d4,SOLID,0,0);
            if(i%2==0)strut(r,first,along(first,0,0,.31f),.014f,IRON);
            strut(r,along(first,0,0,.31f),along(last,0,0,.31f),.009f,IRON);
        }
        quad(r,hullPoint(a,-1,1),hullPoint(b,-1,1),hullPoint(b,1,1),hullPoint(a,1,1),0xd4b482,WOOD,1,1);
    }
    oval(r,vec(-.38f,0,.56f),vec(1.42f,.61f,.44f),0xfff3d5,SOLID,16,8);
    for(int s=-1;s<=1;s+=2)for(int i=0;i<3;i++)
        oval(r,vec(-.95f+i*.51f,.543f*s,.705f),vec(.18f,.046f,.087f),0x243e43,GLASS,10,5);
    Vec mast=vec(.17f,0,.86f),peak=vec(.17f,0,7.71f);
    rod(r,mast,peak,.044f,.021f,0xd5cfbd,SOLID,8);
    strut(r,hullPoint(1,1,1),peak,.012f,IRON);
    strut(r,hullPoint(-1,1,1),peak,.012f,IRON);
    for(int s=-1;s<=1;s+=2){
        Vec head=along(peak,0,0,s<0?-.38f:-1.56f);
        Vec base=along(mast,s<0?-.06f:.52f,0,s<0?.55f:.36f);
        Vec end=along(base,s<0?-2.7f:1.98f,.36f,.15f);
        if(s<0)strut(r,base,end,.038f,WALNUT);
        for(int j=0;j<8;j++){
            float t=j*.125f,u=t+.125f;
            Vec p=along(mixV(base,end,t),0,-.25f*sine(PI*t),0);
            Vec q=along(mixV(base,end,u),0,-.25f*sine(PI*u),0);
            Vec n=unit(vec(.31f*s*cosine(PI*t),-1,.14f));
            U32 shade=s>0&&j==1?paint:0xfffadd;
            emit(r,sample(r,p,n,t,0),sample(r,q,n,u,0),sample(r,head,n,0,1),shade,CLOTH);
        }
    }
}
void buildHarbor(Rig *r,U32 wall,int season){
    // Cobblestones run along the quay. Actual water and moored boats lie below it.
    quad(r,vec(-6,-19,0),vec(3.88f,-19,0),vec(3.88f,46,0),vec(-6,46,0),0xc2b5a5,STONE,4.6f,30);
    quad(r,vec(-35,-80,-.82f),vec(480,-80,-.82f),vec(480,530,-.82f),vec(-35,530,-.82f),0x427988|WATER,SOLID,0,0);
    sidewalk(r);
    for(int i=0;i<52;i++){
        float y=-16+i*1.2f;
        box(r,vec(-1.98f,y,.057f),vec(.18f,1.187f,.111f),SAND,PLASTER);
        box(r,vec(3.62f,y,-.42f),vec(.556f,1.188f,.977f),0xb8a68b,STONE);
    }
    buildings(r,wall);
    for(int j=0;j<CAFE_TABLES;j++)buildCafe(r,j);
    for(int j=0;j<CAFE_TABLES*2;j++){
        Rig chair=*r;
        chair.origin=world(r,cafeChair(j));
        if(chairYaw(j)!=0){chair.cs=-r->cs;chair.sn=-r->sn;}
        buildChair(&chair,WALNUT);
    }
    for(int j=0;j<8;j++)lantern(r,-5.4f+j*8);
    U32 seed=2571;
    for(int i=0;i<6;i++)tree(r,2.8f,-2.26f+8.05f*i,season,&seed,i<3);
    for(int i=0;i<4;i++)tree(r,-2.19f,1.32f+8.8f*i,season,&seed,i<2);
    for(int j=0;j<27;j++){
        float y=-12.4f+j*2;
        Vec a=vec(3.54f,y,.09f);
        post(r,a,.79f,.071f,.056f,IRON,8);
        post(r,a,.123f,.112f,.076f,IRON,8);
        oval(r,along(a,0,0,.84f),vec(.076f,.076f,.083f),IRON,SOLID,8,5);
        for(int i=0;i<8;i++){
            float t=i/8.f,v=(i+1)/8.f;
            strut(r,along(a,0,2*t,.741f-.21f*sine(t*PI)),along(a,0,2*v,.741f-.21f*sine(v*PI)),.019f,IRON);
        }
    }
    sailboat(r,8.9f,9.7f,.78f);sailboat(r,10.2f,19,1);sailboat(r,19,29,.9f);
    sailboat(r,6.6f,26,.72f);sailboat(r,17,41,1.31f);
}
