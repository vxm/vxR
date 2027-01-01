#import "InteractionComparison.h"
#import "StudioIO.h"
#include "InteractionSight.h"
#include "InteractionSound.h"
#include <array>
#include <cmath>

using namespace studio;
namespace fs=std::filesystem;
namespace {

// See editor/meeting/beliefs.py. Combine independent origins once in log
// odds, then apply the same ordered venue rule to the agent's own file.
NSDictionary *beliefs(NSDictionary *start,NSArray *origins) {
    auto probabilities=[NSMutableDictionary dictionary];
    for (NSString *fact in start[@"facts"]) {
        double odds=0;
        for (NSString *key in origins) {
            NSDictionary *source=start[@"sources"][key];
            if (![source[@"fact"] isEqual:fact]) continue;
            const double p=[source[@"reliability"] doubleValue];
            const double weight=std::log(p)-std::log1p(-p);
            odds+=[source[@"supports"] boolValue]?weight:-weight;
        }
        const double tail=std::exp(-std::abs(odds));
        probabilities[fact]=@((odds>=0?1.0:tail)/(1.0+tail));
    }
    const double threshold=[start[@"threshold"] doubleValue];
    auto unmet=[NSMutableDictionary dictionary];
    NSString *choice=nil;
    for (NSString *venue in @[@"Garden",@"Atrium"]) {
        auto missing=[NSMutableArray array];
        for (NSString *fact in @[@"guests",[venue.lowercaseString stringByAppendingString:@"_seats"],
                                  [venue.lowercaseString stringByAppendingString:@"_quiet"]])
            if ([probabilities[fact] doubleValue]<threshold) [missing addObject:fact];
        unmet[venue]=[missing copy];
        if (!choice && !missing.count) choice=venue;
    }
    return @{@"sources":origins,@"probabilities":[probabilities copy],
             @"recommendation":choice ?: @"Wait",@"belowThreshold":[unmet copy]};
}

struct Path {
    InteractionSound sound;
    int visible=0,samples=0;
};
using Paths=std::array<std::array<Path,4>,4>;

// The meeting keeps the same positions on both rounds. Each directed pair
// needs one head test and one mouth-to-ear query for the entire experiment.
Paths measure(InteractionStage stage) {
    Paths paths{};
    for (int i=0;i<4;++i) {
        stage.speaker=i;
        for (int j=0;j<4;++j) if (j!=i) {
            const auto sight=interactionSight(stage,j);
            paths[i][j]={interactionSound(stage,j),sight.visible,sight.samples};
        }
    }
    return paths;
}

constexpr double trolleyDb=59.-37.; // Noise floors in meeting.py, reception().
NSDictionary *simulate(InteractionTrace *trace,InteractionSettings settings,const Paths &paths,
                       bool applySound,bool applySight) {
    auto events=[NSMutableArray array];
    auto states=[NSMutableDictionary dictionary];
    for (NSString *name in trace.names)
        states[name]=beliefs(trace.start,trace.start[@"states"][name][@"sources"]);
    const double threshold=[trace.start[@"hearing_threshold_db"] doubleValue];
    NSDictionary *mask=trace.start[@"masked"], *relay=trace.start[@"relay"];
    NSString *chair=mask[@"listener"], *helper=relay[@"speaker"];
    bool noticedMiss=false, requested=false, received=false, relayed=false;
    for (NSDictionary *row in trace.turns) {
        NSString *speaker=row[@"speaker"];
        NSUInteger from=[trace.names indexOfObject:speaker];
        const int turn=[row[@"turn"] intValue];
        const bool report=turn==[mask[@"turn"] intValue];
        const bool request=turn==[mask[@"turn"] intValue]+1 && [speaker isEqual:chair];
        const bool response=turn==[relay[@"turn"] intValue];
        NSString *action=@"speech";
        if (request) {
            // Ask only about a missed turn. The listener has no knowledge
            // of its contents, or even whether there was an attachment.
            requested=settings.onRequest && noticedMiss;
            action=requested?@"askToRepeat":@"noRequest";
        }
        NSArray *cards=row[@"cards"];
        if (response) {
            bool hasSource=[states[helper][@"sources"] containsObject:relay[@"source"]];
            relayed=hasSource && (!settings.onRequest || received);
            cards=relayed?@[relay[@"source"]]:@[];
            action=relayed?@"relay":!hasSource?@"noSource":requested?@"requestMissed":@"notRequested";
        }
        auto listeners=[NSMutableDictionary dictionary];
        for (NSUInteger j=0;j<trace.names.count;++j) {
            if (j==from) continue;
            NSString *name=trace.names[j];
            const auto &path=paths[from][j];
            const auto &sound=path.sound;
            const bool masked=report && [name isEqual:chair];
            const double open=[row[@"levels"][name] doubleValue]-settings.noiseDb+
                (masked && !settings.trolley?trolleyDb:0.);
            const double loss=applySound?sound.lossDb:0.;
            const double snr=open-loss;
            const bool heard=snr>=threshold;
            const int visible=applySight?path.visible:path.samples;
            // The face is a cue that someone spoke, never the payload.
            const bool seen=visible*2>=path.samples;
            if (masked) {
                noticedMiss=!heard && seen;
                action=heard?@"heardReport":seen?@"noticedMiss":@"unnoticed";
            }
            if (request && [name isEqual:helper]) received=requested && heard;

            // No recorded downstream states, guesses from dialogue, or
            // historical ballots enter this branch. A relay needs custody.
            NSString *status=@"none";
            for (NSString *key in cards) {
                if (![states[speaker][@"sources"] containsObject:key])
                    throw std::invalid_argument("Speaker lacks the proposed evidence.");
                NSArray *known=states[name][@"sources"];
                if (!heard) status=@"missed";
                else if ([known containsObject:key]) status=@"duplicate";
                else {
                    states[name]=beliefs(trace.start,[known arrayByAddingObject:key]);
                    status=@"added";
                }
            }
            const bool blocked=applySound && sound.blocked;
            listeners[name]=@{@"openSnrDb":@(open),@"snrDb":@(snr),@"lossDb":@(loss),@"heard":@(heard),
                @"distanceM":@(sound.distance),@"detourM":@(blocked?sound.detour:0.),
                @"pathTimeMs":@(1000*(sound.distance+(blocked?sound.detour:0.))/soundSpeed),
                @"path":blocked?(sound.overTop?@"top":@"side"):@"direct",
                @"visible":@(visible),@"samples":@(path.samples),@"seen":@(seen),@"evidence":status};
        }
        [events addObject:@{@"turn":row[@"turn"],@"speaker":speaker,@"listeners":[listeners copy],
            @"action":action,@"cards":cards,@"states":[states copy]}];
    }
    return @{@"applySound":@(applySound),@"applySight":@(applySight),@"turns":[events copy],
             @"noticedMiss":@(noticedMiss),@"requested":@(requested),@"requestReceived":@(received),
             @"relayed":@(relayed)};
}
} // namespace

@implementation InteractionComparison {
    InteractionSettings _settings;
    InteractionStage _stage;
}
- (instancetype)initWithTrace:(InteractionTrace *)trace settings:(InteractionSettings)s {
    if (!(self=[super init])) return nil;
    if (trace.names.count!=4 || trace.turns.count!=8 ||
        (s.dividerCm && (s.dividerCm<90 || s.dividerCm>178)) || s.noiseDb<0 || s.noiseDb>24)
        throw std::invalid_argument("Expected a four-seat meeting, 90–178 cm divider or open table, and 0–24 dB extra noise.");
    _trace=trace;
    _settings=s;
    _stage.dividerCm=s.dividerCm;
    constexpr unsigned colors[]={0xd7794d,0x619fc9,0x5ac1a5,0xe8c474};
    for (NSUInteger i=0;i<trace.names.count;++i) {
        auto name=trace.names[i];
        NSArray *position=trace.start[@"agents"][name][@"position"];
        _stage.seats.push_back({str(name),[position[0] doubleValue],[position[1] doubleValue],colors[i]});
    }
    const auto paths=measure(_stage);
    auto branches=@{@"open":simulate(trace,s,paths,false,false),
                    @"soundOnly":simulate(trace,s,paths,true,false),
                    @"sightOnly":simulate(trace,s,paths,false,true),
                    @"both":simulate(trace,s,paths,true,true)};
    auto schedule=[NSMutableArray array];
    for (NSDictionary *row in trace.turns)
        [schedule addObject:@{@"turn":row[@"turn"],@"speaker":row[@"speaker"],@"levels":row[@"levels"],
                              @"scheduledCards":row[@"cards"]}];
    _report=@{@"format":@"vxRStudio.InteractionComparison.1",@"recording":trace.path,
              @"clock":@"turns",@"initial":trace.start,@"schedule":[schedule copy],@"branches":branches,
              @"settings":@{@"dividerCm":@(s.dividerCm),@"noiseDb":@(s.noiseDb),
                  @"onRequest":@(s.onRequest),@"trolley":@(s.trolley),@"trolleyDb":@(trolleyDb),
                  @"headCueFraction":@0.5,@"mouthM":@(stageMouthY),@"eyeM":@(stageEyeY),
                  @"headRadiusM":@(stageHeadRadius),@"dividerWidthM":@(stageScreenHalfWidth*2),
                  @"dividerDepthM":@(stageScreenHalfDepth*2),@"dividerBottomM":@(stageScreenBottom),
                  @"speedMps":@(soundSpeed),@"frequencyHz":@(speechProxyHz),
                  @"leakEnergy":@(soundLeakEnergy),@"fresnelScale":@(soundFresnelScale)}};
    return self;
}
- (InteractionSettings)settings { return _settings; }
- (const InteractionStage &)stage { return _stage; }
- (NSDictionary *)turnAt:(NSUInteger)index branch:(NSString *)branch {
    return _report[@"branches"][branch][@"turns"][index];
}
- (NSString *)saveLogIn:(NSString *)parent {
    auto dir=fs::path(str(parent));
    fs::create_directories(dir);
    auto file=dir/("comparison-"+str(NSUUID.UUID.UUIDString)+".json");
    NSError *error=nil;
    auto bytes=[NSJSONSerialization dataWithJSONObject:_report options:NSJSONWritingSortedKeys error:&error];
    if (!bytes || ![bytes writeToFile:ns(file.string()) options:NSDataWritingAtomic error:&error])
        throw std::runtime_error(str(error.localizedDescription));
    return ns(file.string());
}
@end
