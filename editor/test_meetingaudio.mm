#import "MeetingAudio.h"
#import "StudioIO.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <utility>

using namespace studio;
namespace {
using Clock=SimulationClock;
constexpr int rate=voice::sampleRate;
constexpr int units=Clock::perSecond/rate;
static_assert(units*rate==Clock::perSecond && rate==24000);
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

int frame(NSNumber *time) {
    CHECK([time longLongValue]%units==0);
    return int([time longLongValue]/units);
}

// Distinct source positions have distinct amplitudes. A restart after a
// handback will produce the wrong signal even if the timeline looks right.
double ramp(int i,int count) { return .2+.4*i/count; }
struct Segment { int turn,first,end,offset,length; };

void checkWave(NSData *wave,int frames,const std::vector<Segment> &spans,bool interrupted) {
    CHECK(wave.length==44+4*size_t(frames));
    auto bytes=static_cast<const uint8_t *>(wave.bytes);
    CHECK(!std::memcmp(bytes,"RIFF",4) && !std::memcmp(bytes+8,"WAVEfmt ",8) && !std::memcmp(bytes+36,"data",4));
    auto u16=[&](int i){return int(bytes[i])+(int(bytes[i+1])<<8);};
    auto u32=[&](int i){return unsigned(u16(i))+(unsigned(u16(i+2))<<16);};
    CHECK(u16(20)==1 && u16(22)==2 && u32(24)==rate && u16(34)==16);
    CHECK(u32(4)==wave.length-8 && u32(40)==wave.length-44);
    auto pcm=[&](int t,int c){return int(int16_t(u16(44+t*4+c*2)));};
    std::vector<int> active(frames);
    for (auto s:spans) for (int i=s.first;i<s.end;++i) ++active[i];
    for (int i=0;i<frames;++i) for (int c=0;c<2;++c) {
        CHECK(std::abs(pcm(i,c))<32767);
        if (!active[i]) CHECK(!pcm(i,c));
    }
    // Calibrate each channel from one solo sample per turn, independent
    // of panning and normalization. Check the sum away from edge fades.
    double gain[8][2]{};
    for (auto s:spans) {
        if (gain[s.turn][0] || gain[s.turn][1]) continue;
        for (int i=s.end-200;i>=s.first+200;i-=100) if (active[i]==1) {
            for (int c=0;c<2;++c) gain[s.turn][c]=pcm(i,c)/ramp(s.offset+i-s.first,s.length);
            break;
        }
    }
    bool overlap=false;
    for (int i=100;i<frames;i+=200) {
        if (!active[i]) continue;
        double sum[2]{};
        bool edge=false;
        for (auto s:spans) if (i>=s.first && i<s.end) {
            if (i-s.first<200 || s.end-i<=200) edge=true;
            CHECK(gain[s.turn][0]>0 || gain[s.turn][1]>0);
            for (int c=0;c<2;++c) sum[c]+=gain[s.turn][c]*ramp(s.offset+i-s.first,s.length);
        }
        if (edge) continue;
        overlap|=active[i]==2;
        for (int c=0;c<2;++c) CHECK(std::abs(pcm(i,c)-sum[c])<5);
    }
    CHECK(overlap==interrupted);
}

NSArray *check(InteractionTrace *trace,InteractionSettings settings,int returned=-1) {
    auto run=[[InteractionComparison alloc] initWithTrace:trace settings:settings];
    auto lines=[NSMutableArray array];
    auto audio=voice::mix(run,[&](int seat,NSString *line,int frames) {
        CHECK(seat>=0 && seat<4 && line.length && frames>0);
        [lines addObject:@{@"speaker":trace.names[seat],@"text":line,@"frames":@(frames)}];
        std::vector<double> samples(frames);
        for (int i=0;i<frames;++i) samples[i]=ramp(i,frames);
        return voice::Speech{trace.names[seat],175,std::move(samples)};
    });
    NSArray *turns=audio.report[@"turns"];
    CHECK(turns.count==8);
    std::vector<Segment> spans;
    int last=0;
    NSUInteger calls=0;
    for (int i=0;i<8;++i) {
        NSDictionary *scheduled=[run turnAt:i branch:@"both"], *line=turns[i];
        NSArray *segments=line[@"segments"];
        CHECK([line[@"turn"] intValue]==i+1 && [line[@"speaker"] isEqual:scheduled[@"speaker"]]);
        CHECK([line[@"spoken"] isEqual:scheduled[@"spoken"]] && segments);
        if (![scheduled[@"spoken"] boolValue]) {
            CHECK(!segments.count && (line[@"text"]==NSNull.null || ![line[@"text"] length]));
            continue;
        }
        CHECK(calls<lines.count);
        NSDictionary *source=lines[calls++];
        CHECK([source[@"text"] isEqual:line[@"text"]] && [source[@"speaker"] isEqual:line[@"speaker"]]);
        int length=frame(scheduled[@"spokenUnits"]);
        CHECK([source[@"frames"] intValue]==length);
        bool paused=scheduled[@"pauseStart"]!=NSNull.null;
        CHECK(segments.count==(paused?2:1));
        if (i==returned) CHECK(paused);
        int offset=0;
        for (NSUInteger j=0;j<segments.count;++j) {
            NSDictionary *segment=segments[j];
            int a=frame(scheduled[j?@"resume":@"start"]);
            int b=frame(scheduled[!j && paused?@"pauseStart":@"end"]);
            CHECK([segment[@"first"] intValue]==a && [segment[@"end"] intValue]==b);
            CHECK([segment[@"offset"] intValue]==offset && a<b);
            spans.push_back({i,a,b,offset,length});
            for (int f:{a,b}) {
                for (int dt:{-1,0,1}) {
                    int tick=Clock::tick(Clock::Time(f)*units)+dt;
                    if (tick<0) continue;
                    NSArray *actual=[audio.active(Clock::seconds(Clock::ticks(tick))) valueForKey:@"speaker"];
                    CHECK([actual isEqual:[run sampleAtTick:tick branch:@"both"][@"speakers"]]);
                }
                // Half-open sample boundaries even for a non-tick duration.
                for (int n:{f-1,f}) if (n>=0)
                    CHECK([audio.active(double(n)/rate) containsObject:line]==(n>=a && n<b));
            }
            offset+=b-a;
            last=std::max(last,b);
        }
        CHECK(offset==length);
    }
    CHECK(calls==lines.count && last==[audio.report[@"frames"] intValue]);
    checkWave(audio.wave,last,spans,returned>=0);
    return turns;
}
}

int main(int argc,char **argv) {
    @autoreleasepool {
        try {
            CHECK(argc==2);
            auto trace=[InteractionTrace read:ns(argv[1]) error:nil];
            CHECK(trace);
            InteractionSettings s{142,0,true,true,{600,250,500,1000},ConversationMode::repair,{2100,3000,99500073}};
            auto request=check(trace,s,5);
            s.speech={1200,3000,99500042};
            check(trace,s,7);
            s={};
            auto masked=check(trace,s);
            CHECK(![masked[4][@"text"] isEqual:request[4][@"text"]]);
            CHECK(![masked[6][@"text"] isEqual:request[6][@"text"]]);
            CHECK(![masked[6][@"text"] localizedCaseInsensitiveContainsString:@"drill"]);
            s.timing={3000,3000,1000,1000};
            auto lost=check(trace,s);
            CHECK(![lost[4][@"spoken"] boolValue] && ![lost[6][@"spoken"] boolValue]);
            s.timing={};
            s.speech={713,1137,1};
            check(trace,s);
            bool rejected=false;
            try {
                auto run=[[InteractionComparison alloc] initWithTrace:trace settings:s];
                voice::mix(run,[&](int seat,NSString *,int n){
                    return voice::Speech{trace.names[seat],175,std::vector<double>(n)};
                });
            } catch (const std::exception &) { rejected=true; }
            CHECK(rejected);
            std::cout<<"Meeting PCM, speaker visibility, interruptions, resumption and lost turns passed\n";
        } catch (const std::exception &e) {
            std::cerr<<e.what()<<'\n';
            return 1;
        }
    }
}
