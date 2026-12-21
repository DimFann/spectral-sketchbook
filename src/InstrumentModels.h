#pragma once
// Shared C-compatible sample equations for the CPU and runtime-compiled kernels.
// PART advances one of six band-limited partials. AIR filters the current noise sample.
#define SKETCH_MODELS double touch=1-expression*(1-strength); \
double color=character*touch; \
double model=sine; \
double burst=white*noiseAmount*exp(-t/.009); \
if(engine==15 || engine==17) { \
    double age=t/(decayTime+.001); \
    double body=.72*sine; \
    if(engine==15) body=.46*sine+.26*PART(0,hz*(1+.009*spreadAmount)); \
    for(int n=2;n<=6;++n) { \
        double weight=engine==15 ? (.2+color)*exp(-n*.12) : touch*sin(3.141592653589793*n*(.065+.435*character)); \
        double ratio=engine==15 ? n*(1+.00018*(n*n-1)) : n; \
        body+=PART(n-1,hz*ratio)*weight*exp(-age*n*1.8)/n; \
    } \
    model=body*exp(-age*2.1)+burst*(.4+color); \
    envelope*=exp(-age*.9); \
} else if(engine==16) { \
    model=.68*sine+color*(.31*PART(0,hz*2)+.18*PART(1,hz*3)+.16*PART(2,hz*4)+.1*PART(3,hz*8)); \
    model+=noiseAmount*.32*AIR(500,4200)*(.3+exp(-t/.08)); \
} else if(engine==18) { \
    model=.72*sine+noiseAmount*.45*AIR(900,6500); \
    for(int n=2;n<=7;++n) model+=color*PART(n-2,hz*n)/n; \
} else if(engine==19) { \
    model=.8*sine+burst+.36*PART(0,hz*(4-1.2*character))*exp(-t*14)+.24*PART(1,hz*(9.2-3*character))*exp(-t*30); \
} else if(engine==20) { \
    double wash=AIR(hz*4,hz*36); \
    double ring=.32*sine; \
    for(int n=0;n<6;++n) ring+=.15*PART(n,hz*(2.31+n*1.73+n*n*.137))*exp(-n*t*.35); \
    model=metalAmount*ring+(1-metalAmount)*wash*1.6+burst; \
    cutoff=hz*(8+brightnessAmount*32); \
} else { \
    double depth=hz<1800 ? color*3.5*exp(-4*t/(decayTime+.001)) : 0; \
    model=sin(6.283185307179586*fundamentalPhase+depth*PART(0,hz*2)); \
} \
raw=(float)(model*(1-barrelMix)+raw*barrelMix);
#define SKETCH_SOURCE_IMPL(...) #__VA_ARGS__
#define SKETCH_SOURCE(...) SKETCH_SOURCE_IMPL(__VA_ARGS__)
