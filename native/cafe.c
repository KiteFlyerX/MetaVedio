#include "mesh.h"

enum { CAST_IRON=0x28312e|METAL, BRASS=0xc69552|METAL, CHINA=0xfff5dc };
static Vec move(Vec p,float x,float y,float z){return add(p,vec(x,y,z));}
// Lathed profiles use a sharp edge at each change of tangent. No buried
// cylinder caps, so a cup can have both an open rim and an inner surface.
typedef struct {float radius,z;U32 color;} Band;
static void lathe(Rig *r,Vec p,const Band *shape,int count,int n,int mat){
    for(int j=1;j<count;j++){
        Band lo=shape[j-1],hi=shape[j];
        Vertex a={0},b={0};
        for(int i=0;i<=n;i++){
            float u=(float)i/n,x=cosine(u*2*PI),y=sine(u*2*PI);
            Vec norm=vec(x*(hi.z-lo.z),y*(hi.z-lo.z),lo.radius-hi.radius);
            Vertex c=sample(r,move(p,x*lo.radius,y*lo.radius,lo.z),norm,u,lo.z);
            Vertex d=sample(r,move(p,x*hi.radius,y*hi.radius,hi.z),norm,u,hi.z);
            if(i){
                if(lo.radius>0)emit(r,a,c,d,hi.color,mat);
                if(hi.radius>0)emit(r,a,d,b,hi.color,mat);
            }
            a=c;b=d;
        }
    }
}
static void coffee(Rig *r,Vec p,float side,int n){
    static const Band cup[]={
        {.052f,0,0},{.079f,.009f,CHINA},{.082f,.013f,0xf6ddb4},
        {.071f,.013f,CHINA},{.04f,.006f,CHINA},{0,.006f,0xdad4c5},
        {.026f,.006f,CHINA},{.027f,.012f,CHINA},{.041f,.024f,0xe7dcc9},
        {.048f,.067f,CHINA},{.048f,.071f,BRASS},{.047f,.074f,CHINA},
        {.043f,.074f,CHINA},{.041f,.065f,0xd8c8a6},{.036f,.065f,0xbe8134},{0,.065f,0x542413}
    };
    lathe(r,p,cup,COUNT(cup),n,SOLID);
    Vec last={0};
    for(int i=0;i<=9;i++){
        float a=i*PI/9;
        Vec q=move(p,0,side*(.041f+.027f*sine(a)),.044f+.019f*cosine(a));
        if(i)rod(r,last,q,.005f,.005f,CHINA,SOLID,6);
        last=q;
    }
    oval(r,move(p,.059f,.019f,.015f),vec(.011f,.018f,.003f),BRASS,SOLID,8,4);
    rod(r,move(p,.059f,.018f,.016f),move(p,.069f,-.087f,.02f),.002f,.004f,BRASS,SOLID,5);
}
static void foliage(Rig *r,Vec at,float a,float length,float rise,U32 color){
    Vec axis=vec(cosine(a),sine(a),0),tangent=vec(-axis.y,axis.x,0);
    Vec mid=add(add(at,mul(axis,.49f*length)),vec(0,0,rise*.63f+length*.21f));
    Vec tip=add(add(at,mul(axis,length)),vec(0,0,rise));
    // Curved midrib with a fold on either side.
    Vec ridge=move(mid,0,0,length*.056f);
    for(int k=-1;k<=1;k+=2){
        Vec edge=add(mid,mul(tangent,k*length*.19f));
        Vec normal=add(vec(0,0,1),mul(tangent,k*.47f));
        Vertex u=sample(r,at,sub(normal,axis),0,0),v=sample(r,ridge,normal,.09f,.05f);
        Vertex w=sample(r,edge,normal,.13f,.1f),t=sample(r,tip,add(normal,axis),.21f,.05f);
        emit(r,u,v,w,color|LEAF,FOLIAGE);emit(r,v,t,w,color|LEAF,FOLIAGE);
    }
}
static void blossom(Rig *r,Vec p,float a,U32 color){
    Vec normal=unit(vec(cosine(a),sine(a),.86f));
    Vec u=vec(-sine(a),cosine(a),0),v=cross(normal,u);
    for(int i=0;i<5;i++){
        float b=i*2*PI/5;
        Vec tip=add(p,add(mul(u,.019f*cosine(b)),mul(v,.019f*sine(b))));
        tip=add(tip,mul(normal,.007f));
        Vec edge=mul(cross(normal,sub(tip,p)),.45f);
        Vec center=mixV(p,tip,.62f);
        quad(r,p,sub(center,edge),tip,add(center,edge),color|LEAF,SOLID,0,0);
    }
    rod(r,p,add(p,mul(normal,.006f)),.005f,.002f,0xffbd3e|LEAF,SOLID,5);
}
static void flowers(Rig *r,Vec p,int close,U32 seed){
    static const Band pot[]={
        {.047f,0,0},{.052f,.009f,0x873922},{.071f,.104f,0xc1653f},
        {.078f,.105f,0x94422c},{.079f,.112f,0xe68d59},{.078f,.124f,0xb85933},
        {.069f,.124f,0xe99667},{.067f,.117f,0x80351a},{0,.117f,0x38251a}
    };
    lathe(r,p,pot,COUNT(pot),close?24:12,SOLID);
    p.z+=.116f;
    for(int i=0;i<(close?21:12);i++){
        float a=i*2.4f,reach=.027f+.084f*random01(&seed);
        float rise=.16f-reach+.065f*random01(&seed);
        Vec start=move(p,.033f*cosine(a),.033f*sine(a),0);
        Vec end=move(p,reach*cosine(a),reach*sine(a),rise);
        rod(r,start,end,.0024f,.0012f,0x54712f,SOLID,4);
        for(int j=0;j<(close?5:3);j++){
            float b=a+.72f*j*(j%2?-1:1);
            U32 leaf=mixColor(0x244a28,0xabc544,(int)(random01(&seed)*184));
            foliage(r,mixV(start,end,j*.19f),b,.082f-j*.006f,.026f*j-.043f,leaf);
        }
        if(i%3!=0){
            U32 bloom=i%4==1?0xfff0cb:i%4==2?0xf68a69:0xce3545;
            blossom(r,end,a,bloom);
            if(close)blossom(r,move(end,.015f,.008f,.018f),a+.62f,bloom);
        }
    }
}
static void wallBasket(Rig *r,float y,U32 seed){
    Vec p=vec(-3.827f,y,1.54f);
    rod(r,move(p,-.344f,0,.46f),move(p,.025f,0,.46f),.015f,.012f,CAST_IRON,SOLID,6);
    rod(r,move(p,-.341f,0,.224f),move(p,-.061f,0,.46f),.011f,.011f,CAST_IRON,SOLID,6);
    for(int j=0;j<3;j++){
        float a=j*2*PI/3;
        rod(r,move(p,.118f*cosine(a),.118f*sine(a),0),move(p,0,0,.46f),.003f,.003f,CAST_IRON,SOLID,4);
    }
    static const Band basket[]={
        {0,-.118f,0},{.067f,-.106f,0x5b4227},{.12f,-.042f,0x895437},
        {.132f,-.018f,0x854029},{.135f,0,CAST_IRON},{0,0,0x483426}
    };
    lathe(r,p,basket,COUNT(basket),15,SOLID);
    for(int j=0;j<30;j++){
        float a=j*2.4f;
        Vec d=vec(cosine(a),sine(a),0);
        Vec stem=add(p,mul(d,.138f));
        stem.z+=.028f+.041f*random01(&seed);
        rod(r,p,stem,.009f,.005f,0x385721,SOLID,4);
        foliage(r,mixV(p,stem,.53f),a,.135f,.11f*random01(&seed),0x708339);
        foliage(r,stem,a,.097f,-.094f,0x456123);
        if(j%3==0){
            Vec tip=stem;
            for(int k=0;k<3+j%5;k++){
                Vec next=move(tip,.009f*sine(a+k),.014f*cosine(a-k),-.044f);
                rod(r,tip,next,.003f,.002f,0x364817,SOLID,4);
                foliage(r,next,a+(k%2?1:-1),.074f,-.052f,k%3?0x3a6535:0x88a140);
                tip=next;
            }
        }else{
            blossom(r,move(stem,0,0,.052f),a,0xff8067);
            blossom(r,move(stem,.014f,.026f,.037f),a,0xdc423e);
        }
    }
}
static void tableTop(Rig *r,Vec p){
    static const Band rim[]={
        {0,.725f,0},{.405f,.725f,0x5e3222},{.424f,.737f,0x724023},
        {.429f,.742f,BRASS},{.429f,.747f,0x67412c},{.433f,.753f,0x96613b},
        {.434f,.771f,0xb37847},{.43f,.777f,0xcd945d},{.422f,.779f,BRASS},
        {0,.779f,0x512d20}
    };
    lathe(r,p,rim,COUNT(rim),36,SOLID);
    for(int j=0;j<12;j++){
        float x=-.421f+j*.0702f;
        U32 grain=mixColor(0xa36336,0xe1ae79,(j*67)%135);
        for(int i=0;i<4;i++){
            float a=x+i*.0172f,b=a+.0172f;
            float u=root(.421f*.421f-a*a),v=root(.421f*.421f-b*b);
            quad(r,move(p,a,-u,.78f),move(p,b,-v,.78f),move(p,b,v,.78f),
                move(p,a,u,.78f),grain,WOOD,.032f,(u+v)*1.2f);
        }
    }
}
void buildCafe(Rig *r,int index){
    static const Band pedestal[]={
        {.254f,0,0},{.254f,.014f,CAST_IRON},{.244f,.026f,CAST_IRON},
        {.235f,.028f,BRASS},{.213f,.037f,CAST_IRON},{.13f,.047f,CAST_IRON},
        {.071f,.081f,CAST_IRON},{.073f,.095f,BRASS},{.061f,.106f,CAST_IRON},
        {.038f,.197f,CAST_IRON},{.042f,.209f,BRASS},{.035f,.222f,CAST_IRON},
        {.032f,.597f,CAST_IRON},{.043f,.609f,BRASS},{.041f,.626f,CAST_IRON},
        {.067f,.695f,CAST_IRON},{.168f,.724f,CAST_IRON},{.168f,.731f,CAST_IRON}
    };
    if(index<4)wallBasket(r,-1.4f+index*6.6f,703u+index);
    int close=index<2;
    Vec p=vec(-2.68f,cafeY(index),.093f);
    lathe(r,p,pedestal,COUNT(pedestal),close?24:12,SOLID);
    tableTop(r,p);
    for(int side=-1;side<=1;side+=2)
        coffee(r,move(p,.082f*side,.282f*side,.78f),(float)side,close?20:12);
    flowers(r,move(p,-.125f,.023f,.78f),close,3161u+index*5u);
}
// The interactive chair and the fixed seating share the same cushion top.
void buildChair(Rig *r,U32 wood){
    U32 pad=mixColor(wood,0x47271c,143);
    Band seat[]={
        {0,.406f,0},{.192f,.406f,wood},{.201f,.413f,wood},{.202f,.434f,wood},
        {.195f,.439f,BRASS},{.188f,.441f,pad},{.182f,.459f,pad},
        {.171f,.465f,pad},{0,.465f,pad}
    };
    lathe(r,vec(0,0,0),seat,COUNT(seat),20,LEATHER);
    for(int i=-1;i<=1;i+=2){
        for(int j=-1;j<=1;j+=2){
            Vec a=vec(.172f*i,.165f*j,0),b=vec(.123f*i,.121f*j,.427f);
            rod(r,a,b,.012f,.019f,CAST_IRON,SOLID,7);
            rod(r,a,mixV(a,b,.065f),.014f,.013f,BRASS,SOLID,6);
            rod(r,vec(.151f*i,.145f*j,.181f),vec(.151f*j,-.145f*i,.181f),.008f,.008f,CAST_IRON,SOLID,6);
        }
        rod(r,vec(.134f*i,-.134f,.425f),vec(.176f*i,-.171f,.878f),.014f,.012f,CAST_IRON,SOLID,7);
    }
    for(int i=-3;i<=3;i++){
        float x=i*.044f,y=-.194f+.003f*i*i;
        rod(r,vec(x,y+.021f,.545f),vec(x,y-.023f,.84f),.01f,.009f,wood,WOOD,7);
    }
    for(int i=-5;i<5;i++){
        float a=.036f*i,b=a+.036f;
        Vec l=vec(a,-.219f+1.38f*a*a,.841f-.64f*a*a);
        Vec q=vec(b,-.219f+1.38f*b*b,.841f-.64f*b*b);
        rod(r,l,q,.026f,.026f,wood,WOOD,8);
        rod(r,move(l,0,.035f,-.286f),move(q,0,.035f,-.286f),.014f,.014f,wood,WOOD,7);
    }
}
