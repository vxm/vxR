#import "MeetingListener.h"
#import "StudioIO.h"
#include "SpeechFit.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace studio::voice {
namespace {
using Clock=SimulationClock;
static_assert(Clock::perSecond%sampleRate==0 && sampleRate%simulationHz==0);
constexpr auto units=Clock::perSecond/sampleRate;

int frame(NSNumber *value) {
    const auto t=value.longLongValue;
    if (t<0 || t>Clock::perSecond*60 || t%units)
        throw std::invalid_argument("Expected an exact speech boundary within one minute.");
    return int(t/units);
}

// Short spoken equivalents for this fixed eight-turn venue experiment.
// The free-form archive can contradict the evidence and has no timestamps.
// Never speak the drilling notice on Bea's turn unless she actually shares it.
NSString *line(int i,NSDictionary *turn) {
    const auto duration=[turn[@"spokenUnits"] longLongValue]/Clock::perMs;
    if (!duration) return @"";
    switch (i) {
        case 0: return @"We've got sixty guests coming.";
        case 1: return @"The garden seats eighty people.";
        case 2: return @"It's quiet in the atrium.";
        case 3: return @"They're drilling in the garden.";
        case 4:
            if ([turn[@"action"] isEqual:@"askToRepeat"])
                return duration<950?@"Sorry?":duration<1550?@"Could you repeat that?":@"Sorry, Nico. Could you say that again?";
            return duration<950?@"All right.":duration<1550?@"Let's move on.":@"All right, let's hear the others.";
        case 5: return duration<1800?@"What do you think?":@"I'd like to hear from Bea.";
        case 6:
            if ([turn[@"cards"] containsObject:@"notice"])
                return duration<1600?@"They're drilling.":duration<2350?@"They're drilling in the garden.":
                    @"Nico said they'll be drilling in the garden.";
            return duration<1600?@"Let me check.":duration<2350?@"Let me check my notes again.":
                @"Give me a moment to look through my notes.";
        default: return duration<3000?@"I think we need to decide.":@"I think it's time we made a decision together.";
    }
}

} // namespace

NSData *encodeWave(const std::vector<double> &stereo,double gain) {
    const std::uint32_t bytes=std::uint32_t(stereo.size()*2);
    NSMutableData *out=[NSMutableData dataWithLength:44+bytes];
    auto dst=static_cast<unsigned char *>(out.mutableBytes);
    auto word=[&](int i,std::uint32_t n) {
        for (int j=0;j<4;++j) dst[i+j]=static_cast<unsigned char>(n>>(8*j));
    };
    std::memcpy(dst,"RIFF",4); word(4,36+bytes);
    std::memcpy(dst+8,"WAVEfmt ",8); word(16,16); word(20,0x00020001);
    word(24,sampleRate); word(28,sampleRate*4); word(32,0x00100004);
    std::memcpy(dst+36,"data",4); word(40,bytes);
    for (size_t i=0;i<stereo.size();++i) {
        auto value=std::uint16_t(std::lround(stereo[i]*gain*32767.));
        dst[44+i*2]=value&255;
        dst[45+i*2]=value>>8;
    }
    return out;
}

namespace {
NSData *json(NSDictionary *object) {
    NSError *error=nil;
    auto data=[NSJSONSerialization dataWithJSONObject:object options:NSJSONWritingSortedKeys error:&error];
    if (!data) throw std::runtime_error(str(error.localizedDescription));
    return data;
}


std::shared_ptr<const Performance> record(InteractionComparison *run,const Source &source) {
    auto take=std::make_shared<Performance>();
    take->run=run;
    NSArray *turns=run.report[@"branches"][@"both"][@"turns"];
    if (turns.count!=8) throw std::invalid_argument("Select a complete meeting.");
    int total=0;
    for (NSDictionary *t in turns) total=std::max(total,frame(t[@"end"]));

    auto records=[NSMutableArray array];
    auto speakers=[NSMutableDictionary dictionary];
    constexpr int fade=sampleRate*4/1000;
    for (int i=0;i<8;++i) @autoreleasepool {
        NSDictionary *t=turns[i];
        NSString *name=t[@"speaker"], *text=line(i,t);
        auto parts=[NSMutableArray array];
        NSMutableDictionary *entry=[@{@"turn":@(i+1),@"speaker":name,@"text":text,@"action":t[@"action"],
            @"segments":parts,@"spoken":t[@"spoken"],@"spokenUnits":t[@"spokenUnits"]} mutableCopy];
        [records addObject:entry];
        if (![t[@"spoken"] boolValue]) continue;
        int first=frame(t[@"start"]), end=frame(t[@"end"]), frames=frame(t[@"spokenUnits"]);
        auto clip=source(i%4,text,frames);
        if (!clip.voice.length || (speakers[name] && ![speakers[name] isEqual:clip.voice]) ||
            (!speakers[name] && [speakers.allValues containsObject:clip.voice]))
            throw std::runtime_error("Each seat requires a distinct, consistent voice.");
        speakers[name]=clip.voice;
        auto &y=take->clips[i];
        y=fitSpeech(clip.samples,frames);
        double power=0;
        for (double x:y) power+=x*x;
        if (power<1e-12*frames) throw std::runtime_error("Speech service returned silent audio.");
        double rms=std::sqrt(power/frames);
        double pan=std::clamp(run.stage.seats[i%4].x*.5,-.8,.8);
        [entry addEntriesFromDictionary:@{@"voice":clip.voice,@"rate":@(clip.rate),@"sourceFrames":@(clip.samples.size()),
            @"frames":@(frames),@"fittedRms":@(rms),@"pan":@(pan)}];
        // Fit once, then split. The second part continues at the exact
        // source frame reached at the handback. Other voices keep going.
        int offset=0;
        auto add=[&](int a,int b) {
            if (b<=a || b>total || offset+b-a>frames) throw std::logic_error("Invalid speech segment.");
            [parts addObject:@{@"first":@(a),@"end":@(b),@"offset":@(offset)}];
            for (int f=a;f<b;++f) {
                double ramp=std::min({f-a,b-1-f,fade})/double(fade);
                y[offset++]*=ramp*ramp*(3.-2.*ramp);
            }
        };
        if (t[@"pauseStart"]==NSNull.null) add(first,end);
        else {
            add(first,frame(t[@"pauseStart"]));
            add(frame(t[@"resume"]),end);
        }
        if (offset!=frames) throw std::logic_error("Speech budget changed during a pause.");
    }
    take->report=@{@"format":@"vxRStudio.MeetingAudio.1",@"branch":@"both",
        @"performance":NSUUID.UUID.UUIDString,@"perspective":@"source stereo",
        @"script":@"venue action cues v1",@"voices":[speakers copy],@"frames":@(total),
        @"sampleRate":@(sampleRate),@"clockHz":@(simulationHz),@"unitsPerFrame":@(units),
        @"fadeFrames":@(fade),@"turns":[records copy]};
    return take;
}

Mix sourceMix(const Performance &take) {
    std::vector<double> stereo([take.report[@"frames"] intValue]*2);
    for (NSDictionary *t in take.report[@"turns"]) {
        if (![t[@"spoken"] boolValue]) continue;
        const auto &y=take.clips[[t[@"turn"] intValue]-1];
        const double rms=[t[@"fittedRms"] doubleValue],pan=[t[@"pan"] doubleValue];
        const double left=std::sqrt((1.-pan)/2.)/rms, right=std::sqrt((1.+pan)/2.)/rms;
        for (NSDictionary *p in t[@"segments"]) {
            int offset=[p[@"offset"] intValue],end=[p[@"end"] intValue];
            for (int f=[p[@"first"] intValue];f<end;++f) {
                const double value=y[offset++];
                stereo[2*f]+=left*value;
                stereo[2*f+1]+=right*value;
            }
        }
    }
    double peak=0;
    for (double x:stereo) peak=std::max(peak,std::abs(x));
    if (!std::isfinite(peak) || peak<=0) throw std::runtime_error("Empty or invalid speech mix.");
    double gain=.88/peak;
    NSMutableDictionary *doc=[take.report mutableCopy];
    doc[@"gain"]=@(gain);
    return {encodeWave(stereo,gain),[doc copy]};
}
}

Mix mix(InteractionComparison *run,const Source &source,Perspective view,Cache *cache) {
    if (view.listener < -1 || view.listener>=4 || (view.listener<0 && view.bypassDivider))
        throw std::invalid_argument("Choose a valid listening seat.");
    Cache local;
    auto &c=cache?*cache:local;
    if (!c.take || c.take->run!=run) {
        c={};
        c.take=record(run,source);
    }
    if (view.listener<0) return sourceMix(*c.take);
    if (c.seat!=view.listener) {
        c.pair=listenerMixes(*c.take,view.listener);
        c.seat=view.listener;
    }
    return c.pair[view.bypassDivider?1:0];
}

NSArray<NSDictionary *> *Mix::active(double seconds) const {
    auto playing=[NSMutableArray array];
    if (!std::isfinite(seconds) || seconds<0 || seconds>60.) return playing;
    const auto current=std::floor(std::nextafter(seconds*sampleRate,INFINITY));
    for (NSDictionary *t in report[@"turns"]) for (NSDictionary *s in t[@"segments"]) {
        if (current>=[s[@"first"] intValue] && current<[s[@"end"] intValue]) [playing addObject:t];
    }
    return playing;
}

void logEvent(NSString *folder,NSString *state,double seconds,NSString *message) {
    auto bytes=json(@{@"event":state,@"frame":@(std::llround(seconds*sampleRate)),@"message":message ?: @""});
    auto path=[folder stringByAppendingPathComponent:@"transport.jsonl"];
    std::FILE *f=std::fopen(path.fileSystemRepresentation,"ab");
    if (!f) throw std::runtime_error("Cannot open voice playback log.");
    bool ok=std::fwrite(bytes.bytes,1,bytes.length,f)==bytes.length && std::fputc('\n',f)!=EOF;
    if (std::fclose(f) || !ok) throw std::runtime_error("Could not save voice playback log.");
}

NSString *prepare(InteractionComparison *run,NSString *comparisonLog,NSString *parent,
                  const Cancel &cancel,Mix &result,const Source &source,Perspective view,Cache *cache) {
    const auto dir=std::filesystem::absolute(str(parent))/("voices-"+str(NSUUID.UUID.UUIDString));
    if (!std::filesystem::create_directories(dir)) throw std::runtime_error("Cannot create a fresh voice folder.");
    auto path=ns(dir.string());
    auto comparisonPath=ns(std::filesystem::absolute(str(comparisonLog)).string());
    logEvent(path,@"preparing",0.,comparisonPath);
    try {
        if (cancel()) throw std::runtime_error("Voice preparation cancelled.");
        const bool cached=cache && cache->take && cache->take->run==run;
        result=mix(run,cached || source?source:localVoices(cancel),view,cache);
        if (cancel()) throw std::runtime_error("Voice preparation cancelled.");
        NSMutableDictionary *doc=[result.report mutableCopy];
        doc[@"comparison"]=comparisonPath;
        doc[@"recording"]=run.trace.path;
        doc[@"wave"]=@"meeting.wav";
        NSError *error=nil;
        if (![result.wave writeToFile:ns((dir/"meeting.wav").string()) options:NSDataWritingAtomic error:&error] ||
            ![json(doc) writeToFile:ns((dir/"voices.json").string()) options:NSDataWritingAtomic error:&error])
            throw std::runtime_error(str(error.localizedDescription));
        logEvent(path,@"ready",0.,@"meeting.wav");
    } catch (const std::exception &e) {
        logEvent(path,cancel()?@"cancelled":@"error",0.,ns(e.what()));
        throw;
    }
    return path;
}
} // namespace studio::voice
