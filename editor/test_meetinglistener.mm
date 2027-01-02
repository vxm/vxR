#import "MeetingAudio.h"
#import "StudioIO.h"
#include "MeetingNoise.h"
#include <cmath>
#include <cstring>
#include <iostream>

using namespace studio;
using namespace studio::voice;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

namespace {
double db(double power) { return 10*std::log10(power); }

// Subtract the known ambience from PCM, then measure the complete
// first-round report from Nico, including the sub-sample path delay.
double measure(const Mix &m) {
    NSDictionary *d=m.report;
    auto amplitude=[&](NSString *key){ return std::pow(10.,([d[key] doubleValue]-60.)/20.); };
    const int frames=[d[@"frames"] intValue];
    std::vector<double> noise(frames*2);
    addNoise(noise,[d[@"trolleyFirst"] intValue],[d[@"trolleyEnd"] intValue],
             amplitude(@"roomDb"),amplitude(@"trolleyDb"));
    NSDictionary *p=d[@"turns"][3][@"segments"][0];
    const int start=[p[@"first"] intValue],end=[p[@"end"] intValue];
    const double gain=[d[@"gain"] doubleValue];
    const auto bytes=static_cast<const uint8_t *>(m.wave.bytes)+44;
    double sum=0;
    for (int i=start*2;i<end*2;++i) {
        auto sample=std::int16_t(bytes[2*i]+256*bytes[2*i+1]);
        CHECK(std::abs(sample)<32767);
        const double x=double(sample)/(gain*32767.)-noise[i];
        sum+=x*x;
    }
    return 60.+db(sum/(end-start));
}

void test(InteractionTrace *trace) {
    InteractionSettings s{178,0,false,true,{600,250,500,1000},ConversationMode::anticipate,{1200,3000,99500042}};
    auto run=[[InteractionComparison alloc] initWithTrace:trace settings:s];
    Cache cache;
    int calls=0;
    Source src=[&](int seat,NSString *,int frames) {
        ++calls;
        std::vector<double> samples(frames);
        for (int i=0;i<frames;++i) samples[i]=.28*std::sin((.11+.006*seat)*i);
        return Speech{trace.names[seat],.5,std::move(samples)};
    };
    auto master=mix(run,src,{},&cache);
    for (int seat=0;seat<4;++seat) @autoreleasepool {
        auto a=mix(run,src,{seat,false},&cache),b=mix(run,src,{seat,true},&cache);
        CHECK(calls==8 && [a.report[@"performance"] isEqual:master.report[@"performance"]]);
        CHECK([a.report[@"voices"] isEqual:b.report[@"voices"]]);
        CHECK([a.report[@"listener"] isEqual:trace.names[seat]]);
        CHECK([a.report[@"gain"] isEqual:b.report[@"gain"]] && a.wave.length==b.wave.length);
        CHECK(([a.report[@"trolleyEnd"] intValue]>0)==(seat==0));
        CHECK([a.report[@"trolleyFirst"] isEqual:b.report[@"trolleyFirst"]]);
        for (int i=0;i<8;++i) {
            NSDictionary *x=a.report[@"turns"][i],*y=b.report[@"turns"][i];
            CHECK([x[@"text"] isEqual:y[@"text"]]);
            if (i%4==seat) {
                CHECK([x isEqual:y] && [x[@"path"] isEqual:@"self"] && [x[@"pan"] doubleValue]==0);
                CHECK([x[@"delayUnits"] intValue]==0 && !x[@"heard"]);
            } else {
                NSDictionary *ear=[run turnAt:i branch:@"both"][@"listeners"][trace.names[seat]];
                CHECK([x[@"heard"] isEqual:ear[@"heard"]] && [x[@"clearUnits"] isEqual:ear[@"clear"]]);
                CHECK([x[@"snrDb"] isEqual:ear[@"snrDb"]] && [y[@"snrDb"] isEqual:ear[@"openSnrDb"]]);
                CHECK([y[@"path"] isEqual:@"direct"]);
                CHECK([x[@"segments"][0][@"arrivalUnits"] isEqual:ear[@"arrival"]]);
            }
            for (NSDictionary *seg in x[@"segments"]) {
                const auto f=[seg[@"first"] longLongValue],z=[seg[@"end"] longLongValue];
                CHECK(f*125>=[seg[@"arrivalUnits"] longLongValue] && (f-1)*125<[seg[@"arrivalUnits"] longLongValue]);
                CHECK([a.active(double(f)/sampleRate) containsObject:x]);
                CHECK(![a.active(double(f-1)/sampleRate) containsObject:x]);
                CHECK(![a.active(double(z)/sampleRate) containsObject:x]);
                CHECK(44+4*z<=(long long)a.wave.length);
            }
        }
        if (!seat) {
            CHECK([a.report[@"turns"][1][@"pan"] doubleValue]>0 && [a.report[@"turns"][2][@"pan"] doubleValue]<0);
            CHECK([a.report[@"turns"][6][@"heard"] boolValue] && ![b.report[@"turns"][6][@"heard"] boolValue]);
            CHECK([a.report[@"turns"][6][@"overlapSnrDb"] doubleValue]>14.);
            CHECK([b.report[@"turns"][6][@"overlapSnrDb"] doubleValue]<4.);
            CHECK(std::abs(measure(b)-51.70)<.01);
            CHECK(std::abs(measure(b)-measure(a)-13.6392)<.01);
            // Until Nico's report, all contributions are identical.
            CHECK(!std::memcmp(a.wave.bytes,b.wave.bytes,44+7500*24*4));
        }
    }
    CHECK([master.wave isEqual:mix(run,src,{},&cache).wave] && calls==8);
    s.dividerCm=0;
    s.trolley=false;
    s.policy=ConversationMode::repair;
    run=[[InteractionComparison alloc] initWithTrace:trace settings:s];
    auto open=mix(run,src,{0,false},&cache),bypass=mix(run,src,{0,true},&cache);
    CHECK([open.wave isEqual:bypass.wave] && calls==16);
    CHECK(std::abs(measure(open)-51.70)<.01 && [open.report[@"trolleyEnd"] intValue]==0);
    NSArray *parts=open.report[@"turns"][7][@"segments"];
    CHECK(parts.count==2 && [parts[1][@"offset"] intValue]==4800);
    CHECK([parts[1][@"first"] intValue]-[parts[0][@"end"] intValue]==925*24);
    CHECK(![[open.active(16.) valueForKey:@"speaker"] containsObject:@"Nico"]);
    s.noiseDb=24;
    s.trolley=true;
    s.timing={3000,3000,1000,1000};
    run=[[InteractionComparison alloc] initWithTrace:trace settings:s];
    auto loud=mix(run,src,{0,false},&cache);
    CHECK(![loud.report[@"turns"][4][@"spoken"] boolValue] && ![loud.report[@"turns"][6][@"spoken"] boolValue]);
    CHECK(std::abs(measure(loud)-51.70)<.05);
    bool rejected=false;
    try { mix(run,src,{4,false}); } catch (const std::invalid_argument &) { rejected=true; }
    CHECK(rejected);
}
}
int main(int argc,char **argv) {
    @autoreleasepool {
        try {
            CHECK(argc==2);
            auto trace=[InteractionTrace read:ns(argv[1]) error:nil];
            CHECK(trace);
            test(trace);
            std::cout<<"Four seats, PCM levels, delays, held timing, overlapping speech and divider A/B passed\n";
        } catch (const std::exception &e) {
            std::cerr<<e.what()<<'\n';
            return 1;
        }
    }
}
