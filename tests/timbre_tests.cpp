#include "Spectrogram.h"
#include "BrushPreview.h"
#include "CanvasSampling.h"
#include "EditHistory.h"
#include "GridProjectIO.h"
#include "SpectralImport.h"
#include "WaveOscillator.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <numbers>
using namespace drawdaw;
void check(bool value,const char* message) {if(!value) {std::cerr<<message<<'\n';std::exit(1);}}
bool near(float a,float b,float tolerance=.00001f) {return std::abs(a-b)<tolerance;}
bool sameColor(WaveMix a,WaveMix b) {return near(a.r,b.r) && near(a.g,b.g) && near(a.b,b.b);}
double harmonic(const std::vector<float>& samples,double hz) {
    double sine=0,cosine=0;
    for(size_t i=4410;i+4410<samples.size();++i) {
        double angle=2*std::numbers::pi*hz*i/Spectrogram::sampleRate;
        sine+=samples[i]*std::sin(angle);cosine+=samples[i]*std::cos(angle);
    }
    return std::hypot(sine,cosine);
}
Spectrogram tone(WaveMix wave,int row=int(Spectrogram::rowForMidi(69))) {
    Spectrogram image;
    for(int x=0;x<image.width;++x) image.energy[size_t(row)*image.width+x]=.5f;
    if(wave.r>0 || wave.g>0) {
        image.enableColor();
        for(int x=0;x<image.width;++x) image.timbre[size_t(row)*image.width+x]=wave.scaled(.5f);
    }
    return image;
}
int main() {
    constexpr WaveMix red{1,0,0},green{0,1,0},blue{0,0,1},cyan{0,.5f,.5f};
    check(WaveMix::triangle(.5f,0)==red && WaveMix::triangle(0,1)==blue && WaveMix::triangle(1,1)==green,
          "Triangle picker corners must map to red, blue, and green");
    check(WaveMix::triangle(.5f,1)==cyan && cyan.weights().triangle==1,"Cyan must produce a true triangle wave");
    auto even=WaveMix{1,1,1}.weights();
    check(near(even.saw,1.0f/3) && near(even.triangle,2.0f/3),"Equal RGB must follow the agreed cyan-triangle mapping");
    auto display=WaveMix{.2f,.3f,.5f}.display();
    check(display.b==1,"Picker colors must have fixed peak brightness");
    const auto& oscillator=WaveOscillator::instance();int table=WaveOscillator::levelFor(220);
    float triangleQuarter=oscillator.sample(cyan,.25f,1,table);
    float triangleEighth=oscillator.sample(cyan,.125f,std::sqrt(.5f),table);
    check(std::abs(triangleEighth/triangleQuarter-.5f)<.02f,"Cyan waveform must have a linear triangle slope");

    Spectrogram canvas;EditHistory history;
    auto stamp=[&](WaveMix wave,bool erase=false,float pressure=.8f) {
        canvas.stamp(180,190,383,397,12,.5f,pressure,erase,0,397,0,2,wave);
    };
    stamp(red);auto redCanvas=canvas;
    for(int i=0;i<50;++i) stamp(red);
    check(canvas==redCanvas,"Repeated colored stamps must not accumulate volume or change hue");
    history.begin(canvas);stamp(blue);history.commit(canvas);
    auto blend=canvas.colorAt(180,207).normalized();
    check(near(blend.r,.5f) && near(blend.b,.5f),"Equal-strength red/blue overlap must blend evenly");
    check(canvas.energy==redCanvas.energy,"Color blending must not increase stroke amplitude");
    auto blended=canvas;
    check(history.undo(canvas) && canvas==redCanvas && history.redo(canvas) && canvas==blended,"Undo/redo must restore waveform colors");
    canvas.clear();stamp(blue);stamp(red);
    check(canvas==blended,"Stroke color blending must be independent of order");
    canvas.clear();stamp(blue);stamp(green);
    check(canvas.colorAt(180,207).weights().triangle==1,"Blue and green overlap must become a triangle timbre");
    auto beforeErase=canvas.colorAt(180,207).normalized();
    stamp(red,true,.6f);
    check(sameColor(canvas.colorAt(180,207).normalized(),beforeErase),"Partial erasing must retain the waveform ratio");

    Brush brush;brush.radius=12;brush.softness=.5f;brush.wave=red;
    BrushPreview preview;
    for(bool erase:{false,true}) {
        brush.erase=erase;preview.update(canvas,180,190,383,397,brush,.7f,0,397,0,2);
        auto actual=canvas;actual.stamp(180,190,383,397,12,.5f,.7f,erase,0,397,0,2,red);
        for(int row=185;row<225;++row) for(float column=165;column<195;column+=.5f)
            check(near(preview.sample(column,row),actual.sample(column,row)) && sameColor(preview.sampleColor(column,row),actual.sampleColor(column,row)),
                  "Preview must predict both amplitude and color for drawing and erasing");
    }
    for(bool erase:{false,true}) {
        brush.erase=erase;preview.update(canvas,180,190,383,397,brush,.7f,0,397,0,16);
        auto actual=canvas;actual.stamp(180,190,383,397,12,.5f,.7f,erase,0,397,0,16,red);
        for(int row:{194,207,220}) for(float column=0;column<1800;column+=.5f)
            check(near(preview.sample(column,row),actual.sample(column,row)) && sameColor(preview.sampleColor(column,row),actual.sampleColor(column,row)),
                  "Zoomed-out preview must preserve unstamped cells and interpolate across stamp boundaries");
    }
    for(float span:{.25f,2.0f,16.0f}) for(float start:{0.0f,.137f,3.0f}) {
        preview.update(canvas,180,190,383,397,brush,.7f,0,397,start,span);
        for(bool withPreview:{false,true}) for(int row:{0,190,207,220,397}) for(int x=0;x<Spectrogram::columns;++x) {
            CanvasColumn column(start,span,x);
            auto sample=[&](float col) {return withPreview?preview.sample(col,row):canvas.sample(col,row);};
            float best=column.center,energy=sample(best);
            auto include=[&](float col) {float value=sample(col);if(value>energy) {energy=value;best=col;}};
            if(column.compressed) {
                include(column.left);include(column.right);
                for(int col=column.first;col<=column.last;++col) include(float(col));
            }
            auto color=withPreview?preview.sampleColor(best,row):canvas.sampleColor(best,row);
            auto actual=sampleCanvas(canvas,withPreview?&preview:nullptr,row,column);
            check(actual.energy==energy && actual.column==best && sameColor(actual.density,color),
                  "Optimized canvas sampling must preserve peaks and their colors");
            if(withPreview && !preview.affectsRow(row)) {
                auto unchanged=sampleCanvas(canvas,nullptr,row,column);
                check(unchanged.energy==actual.energy && unchanged.column==actual.column && sameColor(unchanged.density,actual.density),
                      "Rows outside the preview must use unchanged canvas sampling");
            }
        }
    }
    auto expanded=canvas;expanded.resizeWidth(800);
    check(expanded.colorAt(180,207)==canvas.colorAt(180,207) && expanded.colorAt(700,207)==WaveMix{0,0,0},
          "Growing a canvas must preserve colors and initialize blank cells");
    auto shifted=canvas;int cut=1234;
    float offset=float(cut)/Spectrogram::sampleRate*Spectrogram::columnsPerSecond;
    shifted.truncateBefore(cut);
    check(sameColor(shifted.colorAt(175,207),canvas.sampleColor(175+offset,207)),"Head trims must shift waveform colors with amplitude");
    shifted.truncateAfter(0);check(shifted.colorAt(0,207)==WaveMix{0,0,0},"Complete trimming must clear waveform colors");

    auto sine=synthesize(tone(blue)),saw=synthesize(tone(red)),square=synthesize(tone(green)),triangle=synthesize(tone(cyan));
    double fundamental=440;
    check(harmonic(sine,880)<harmonic(sine,fundamental)*.001,"Blue must remain a pure sine");
    check(harmonic(saw,880)>harmonic(saw,fundamental)*.45,"Red sawtooth must include its second harmonic");
    check(harmonic(square,1320)>harmonic(square,fundamental)*.3 && harmonic(square,880)<harmonic(square,fundamental)*.001,
          "Green square must have odd harmonics without even harmonics");
    double triangleThird=harmonic(triangle,1320)/harmonic(triangle,fundamental);
    check(triangleThird>.10 && triangleThird<.12,"Cyan triangle must have a 1/9 third harmonic, rather than a sine/square crossfade");
    int highRow=int(Spectrogram::rowForMidi(120));double high=Spectrogram::frequency(highRow);
    auto highSquare=synthesize(tone(green,highRow));
    check(harmonic(highSquare,Spectrogram::sampleRate-3*high)<harmonic(highSquare,high)*.002,
          "High square tones must omit upper harmonics that would fold below Nyquist");

    auto directory=std::filesystem::temp_directory_path()/("spectral-timbre-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(directory);auto path=directory/"color.ssk";std::string error;
    check(saveGridProject(path,blended,error),"Saving colored project failed");
    auto loaded=loadGridProject(path);
    check(loaded.image && *loaded.image==blended && synthesize(*loaded.image)==synthesize(blended),"Colored project must retain its exact sound and blend");
    {std::fstream file(path,std::ios::in|std::ios::out|std::ios::binary);
     file.seekp(std::streamoff(72+blended.layerName.size()+blended.energy.size()*sizeof(float)));char invalidDensity[4]{0,0,char(128),63};file.write(invalidDensity,4);}
    check(!loadGridProject(path).image,"Loading must reject a positive color density on a silent cell");
    check(saveGridProject(path,blended,error),"Restoring the valid colored project failed");
    auto invalid=blended;invalid.timbre[0]={1,0,0};
    check(!saveGridProject(path,invalid,error) && loadGridProject(path).image.has_value(),"Invalid color data must not replace an existing project");
    auto legacy=tone(blue);check(saveGridProject(path,legacy,error),"Saving legacy-compatible fixture failed");
    {std::fstream file(path,std::ios::in|std::ios::out|std::ios::binary);file.seekp(8);char version[4]{1,0,0,0};file.write(version,4);}
    loaded=loadGridProject(path);
    check(!loaded.image && !loaded.error.empty(),"Legacy projects must be rejected rather than played with the new pitch/sample layout");

    std::vector<float> pcm(22050);
    for(size_t i=0;i<pcm.size();++i) pcm[i]=float(.02*std::sin(2*std::numbers::pi*440*i/Spectrogram::sampleRate));
    auto imported=analyzeAudio(pcm);check(synthesize(imported)==pcm,"Untouched imported audio must remain exact");
    imported.stamp(80,265,383,397,10,0,1,false,0,397,0,2,red);
    check(saveGridProject(path,imported,error),"Saving an import with colored additions failed");
    loaded=loadGridProject(path);
    check(loaded.image && synthesize(*loaded.image)==synthesize(imported),"Imported PCM and colored additions must survive project reload");
    imported.stamp(92,265,383,397,9,0,1,true,0,397,0,2,red);
    imported.truncateBefore(777);
    check(saveGridProject(path,imported,error),"Fractional head trims across painted/erased imports must retain valid color densities");
    std::filesystem::remove(path);std::filesystem::remove(directory);
    std::cout<<"Timbre checks passed: RGB mapping, idempotent blending, amplitude, preview, erase, history, trims, harmonics, aliasing, project v3 and legacy rejection, and imports.\n";
}
