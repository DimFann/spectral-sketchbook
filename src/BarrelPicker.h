#pragma once
#include "SoundPalette.h"
#include <numbers>
#include <optional>

namespace drawdaw {
// Eight intervals cover all six waveform pairs; repeated landmarks have exactly
// the same sound/color. Rotation is view state, independent of brush selection.
struct BarrelPicker {
    inline static constexpr std::array route={0,1,2,3,0,2,1,3};
    inline static constexpr std::array shortNames={"SIN","TRI","SQR","SAW"};
    static constexpr double step=std::numbers::pi/4;
    double rotation=0,velocity=0;
    double markerLongitude=0;
    std::optional<WaveMix> markerWave;
    bool snapNearest=true,freeSpin=false,dragging=false,picking=false;
    static double wrap(double value) {return value-8*std::floor(value/8);}
    static double distance(double value) {return std::remainder(value,8.0);}
    static double snappedLongitude(double longitude,bool snap) {
        longitude=wrap(longitude);
        return snap && std::abs(longitude-std::round(longitude))<=.12?wrap(std::round(longitude)):longitude;
    }
    static WaveMix wave(double longitude,float pan,bool snap) {
        longitude=snappedLongitude(longitude,snap);
        int index=int(std::floor(longitude));float fraction=float(longitude-index);
        auto a=pickerWave(route[size_t(index)],(pan+1)*.5f).explicitDensities();
        auto b=pickerWave(route[size_t((index+1)%8)],(pan+1)*.5f).explicitDensities();
        return WaveMix::interpolate(a,b,fraction);
    }
    static double longitudeFor(WaveMix selected,double near) {
        auto w=selected.weights();std::array weights={w.sine,w.triangle,w.square,w.saw};
        double best=near,bestError=1e9,bestDistance=1e9;
        for(int i=0;i<8;++i) {
            int a=route[size_t(i)],b=route[size_t((i+1)%8)];
            float sum=weights[a]+weights[b],fraction=sum>0?weights[b]/sum:0;
            double value=i+fraction,error=1-sum,d=std::abs(distance(value-near));
            if(error<bestError-.00001 || (std::abs(error-bestError)<.00001 && d<bestDistance)) {best=value;bestError=error;bestDistance=d;}
        }
        return wrap(best);
    }
    void stop() {velocity=0;}
    void drag(double delta,float dt) {
        rotation=wrap(rotation+delta);
        double target=delta/std::max(.001f,dt),blend=1-std::exp(-18*std::clamp(double(dt),.001,.05));
        velocity=std::lerp(velocity,std::clamp(target,-24.0,24.0),blend);
    }
    void advance(float dt) {
        dt=std::clamp(dt,0.0f,.05f);
        if(freeSpin && std::abs(velocity)>.025) {
            double decay=std::exp(-4.5*dt);rotation=wrap(rotation+velocity*(1-decay)/4.5);velocity*=decay;
        } else {
            velocity=0;
            if(snapNearest && std::abs(rotation-std::round(rotation))<=.12) rotation=wrap(std::round(rotation));
        }
    }
    bool frontFacing(double longitude) const {return std::cos(distance(longitude-rotation)*step)>.16;}
    // Projection and inverse share the same gently bulging front surface.
    struct Geometry {
        float cx,top,radius,height,rim;
        struct Point {float x,y;};
        Point project(double relative,float v) const {
            double theta=relative*step;float bulge=.94f+.06f*std::sin(std::numbers::pi_v<float>*v);
            return {cx+radius*bulge*float(std::sin(theta)),top+height*v+rim*float(std::cos(theta))};
        }
        std::pair<double,float> closest(float x,float y) const {
            float v=std::clamp((y-top-rim*.5f)/height,0.0f,1.0f);double theta=0;
            for(int i=0;i<5;++i) {
                float extent=radius*(.94f+.06f*std::sin(std::numbers::pi_v<float>*v));
                theta=std::asin(std::clamp(double((x-cx)/extent),-1.0,1.0));
                v=std::clamp((y-top-rim*float(std::cos(theta)))/height,0.0f,1.0f);
            }
            return std::pair{theta/step,v};
        }
        std::optional<std::pair<double,float>> pick(float x,float y) const {
            auto hit=closest(x,y);auto p=project(hit.first,hit.second);
            if(std::abs(p.x-x)>1 || std::abs(p.y-y)>2) return {};
            return hit;
        }
    };
};
}
