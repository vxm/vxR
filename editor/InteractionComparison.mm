#import "InteractionComparison.h"
#import "StudioIO.h"
#include "InteractionSight.h"
#include "InteractionSound.h"
#include "ConversationPolicy.h"
#include "IntentCounts.h"
#include "IntentObservation.h"
#include "IntentPolicy.h"
#include <array>
#include <cmath>

using namespace studio;
namespace fs=std::filesystem;
NSString *studio::conversationName(ConversationMode mode) {
    switch (mode) {
    case ConversationMode::rules: return @"rules";
    case ConversationMode::yieldOnly: return @"yield";
    case ConversationMode::repeatOnly: return @"repeat";
    case ConversationMode::learned: return @"learned";
    case ConversationMode::reactive: return @"reactive";
    case ConversationMode::alwaysYield: return @"always-yield";
    case ConversationMode::elapsed: return @"elapsed";
    case ConversationMode::anticipate: return @"anticipate";
    case ConversationMode::repair: return @"repair";
    }
    throw std::invalid_argument("Unknown conversation policy.");
}
NSString *studio::intentName(FloorIntent intent) {
    switch (intent) {
    case FloorIntent::neutral: return @"neutral";
    case FloorIntent::protect: return @"protect";
    case FloorIntent::press: return @"press";
    }
    throw std::invalid_argument("Unknown private floor intention.");
}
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

using Clock=SimulationClock;
constexpr double trolleyDb=59.-37.; // Noise floors in meeting.py, reception().

FloorChoice learnedFloor(const FloorObservation &x) {
    const auto d=conversation::yieldFloor(x.audible,x.visible,Clock::seconds(x.elapsed),Clock::seconds(x.expected));
    return {d.act,d.score};
}
FloorChoice reactiveFloor(const FloorObservation &x) { return {x.audible || x.visible,0}; }

bool lengthPolicy(ConversationMode mode) {
    return mode==ConversationMode::alwaysYield || mode==ConversationMode::elapsed ||
           mode==ConversationMode::anticipate || mode==ConversationMode::repair;
}

// Research log only. The agent sees its own local scores and preference,
// never the other seat's intention or the eventual delivery outcome.
NSDictionary *repairLog(NSString *speaker,int turn,const FloorDecision &d,const SpeechWindow &w) {
    auto checks=[NSMutableArray array];
    for (const auto &c:d.repairs) {
        [checks addObject:@{@"timeUnits":@(c.at),@"audible":@(c.audible),@"visible":@(c.visible),
            @"pitchDrop":@(c.pitchDrop),@"slowing":@(c.slowing),@"mouthClosing":@(c.mouthClosing),
            @"score":@(c.score),@"strong":@(c.score>=repairThreshold),@"return":@(c.returned)}];
    }
    NSString *why=!d.anticipated()?@"noEarlyStart":checks.count==0?@"noLocalCue":
        !d.detectedAt?@"unconfirmed":w.pause()?@"returned":@"continued";
    return @{@"seat":speaker,@"turn":@(turn),@"checks":[checks copy],@"reason":why,
             @"detected":@(d.detectedAt!=0),@"detectedAt":d.detectedAt?@(d.detectedAt):NSNull.null,
             @"returned":@(w.pause()!=0),@"stoppedAt":w.pause()?@(w.pauseStart):NSNull.null,
             @"resumedAt":w.pause()?@(w.resume):NSNull.null};
}

NSString *cueName(FloorCue cue) {
    switch (cue) {
    case FloorCue::self: return @"self";
    case FloorCue::sight: return @"sight";
    case FloorCue::voice: return @"voice";
    case FloorCue::none: return @"none";
    }
    throw std::invalid_argument("Unknown observation channel.");
}

NSDictionary *observerLog(const IntentObservation &x,NSString *seat,NSString *actor,int turn) {
    const auto result=intent::infer(intent::counts,x.bin,x.stopped);
    const auto &p=result.probabilities;
    const auto &row=intent::counts[(x.stopped?17:0)+x.bin];
    return @{@"seat":seat,@"actor":actor,@"turn":@(turn),@"timeUnits":x.at?@(x.at):NSNull.null,
             @"actorCue":cueName(x.actorCue),@"incumbentCue":cueName(x.incumbentCue),
             @"behavior":!x.bin?@"insufficient":x.stopped?@"stopped":@"continued",
             @"overlap":@(x.overlap),@"bin":@(x.bin),@"support":@(row[0]+row[1]+row[2]),
             @"probabilities":@{@"neutral":@(p[0]),@"protect":@(p[1]),@"press":@(p[2])},
             @"confidence":@(*std::max_element(p.begin(),p.end())),
             @"choice":result.choice<0?@"uncertain":intentName(static_cast<FloorIntent>(result.choice))};
}

NSDictionary *simulate(InteractionTrace *trace,InteractionSettings settings,const Paths &paths,
                       bool applySound,bool applySight) {
    auto turns=[NSMutableArray array], history=[NSMutableArray array], choices=[NSMutableArray array];
    const bool learnYield=settings.policy==ConversationMode::learned || settings.policy==ConversationMode::yieldOnly;
    // All timing interventions retain the same trained request policy.
    const bool matched=lengthPolicy(settings.policy);
    const bool learnRepeat=matched || settings.policy==ConversationMode::learned || settings.policy==ConversationMode::repeatOnly;
    const bool reactive=settings.policy==ConversationMode::reactive;
    auto states=[NSMutableDictionary dictionary];
    for (NSString *name in trace.names)
        states[name]=beliefs(trace.start,trace.start[@"states"][name][@"sources"]);
    const double threshold=[trace.start[@"hearing_threshold_db"] doubleValue];
    NSDictionary *mask=trace.start[@"masked"], *relay=trace.start[@"relay"];
    NSString *chair=mask[@"listener"], *helper=relay[@"speaker"];
    const int report=[mask[@"turn"] intValue]-1, request=report+1, response=[relay[@"turn"] intValue]-1;
    MeetingSignals signals{};
    for (int i=0;i<8;++i) {
        NSDictionary *row=trace.turns[i];
        for (int j=0;j<4;++j) if (j!=i%4) {
            NSString *name=trace.names[j];
            const auto &sound=paths[i%4][j].sound;
            const bool unmask=i==report && [name isEqual:chair] && !settings.trolley;
            double open=[row[@"levels"][name] doubleValue]-settings.noiseDb+(unmask?trolleyDb:0.);
            const auto &path=paths[i%4][j];
            signals[i][j]={open-(applySound?sound.lossDb:0.),
                           (sound.distance+(applySound?sound.detour:0.))/soundSpeed,
                           !applySight || path.visible*2>=path.samples};
        }
    }
    const auto prediction=settings.policy==ConversationMode::repair?EndPrediction::repair:
                          settings.policy==ConversationMode::anticipate?EndPrediction::cues:
                          settings.policy==ConversationMode::elapsed?EndPrediction::elapsed:EndPrediction::none;
    const auto timeline=scheduleMeeting(settings.timing,signals,threshold,
        learnYield?learnedFloor:(reactive || matched)?reactiveFloor:nullptr,settings.speech,prediction,settings.intentions);
    auto repairs=[NSMutableArray array];
    if (prediction==EndPrediction::repair) for (int i:{5,7})
        [repairs addObject:repairLog(trace.names[i%4],i+1,timeline.floor[i==5?0:1],timeline.windows[i])];
    // These buffers hold speech in flight. A participant only changes
    // state on their own perception event, never at the time of emission.
    struct Pending {
        NSString *action=@"speech";
        NSArray *cards=@[];
        NSMutableDictionary *listeners=[NSMutableDictionary dictionary];
    };
    Pending pending[8];
    bool noticedMiss=false, requested=false, received=false, relayed=false;
    bool detected=false, visibleCue=false, understood=false;
    int priorHits=0,priorCues=0;
    for (const auto &e:timeline.events) {
        const int i=e.turn;
        auto &turn=pending[i];
        const auto &w=timeline.windows[i];
        NSDictionary *row=trace.turns[i];
        NSString *speaker=row[@"speaker"], *name=trace.names[e.seat];
        NSString *kind=nil;
        switch (e.kind) {
        case MeetingEvent::floor: {
            kind=@"floorChoice";
            const auto &d=timeline.floor[i==5?0:1];
            const auto &x=d.observation;
            auto checks=[NSMutableArray array];
            for (const auto &c:d.checks) {
                [checks addObject:@{@"timeUnits":@(c.at),@"elapsed":@(c.elapsed),
                    @"audible":@(c.audible),@"visible":@(c.visible),
                    @"pitchDrop":@(c.pitchDrop),@"slowing":@(c.slowing),@"mouthClosing":@(c.mouthClosing),
                    @"score":@(c.score),@"confirmed":@(c.confirmed),
                    @"endedWithinHorizon":@(c.endedWithinHorizon)}];
            }
            [choices addObject:@{@"kind":@"floor",@"seat":speaker,@"turn":@(i+1),@"timeUnits":@(e.time),
                @"controller":matched?conversationName(settings.policy):learnYield?@"network":reactive?@"reactive":@"rules",
                @"audible":@(x.audible),@"visible":@(x.visible),@"elapsed":@(x.elapsed),
                @"expected":@(x.expected),@"waited":@(d.waited),
                @"score":learnYield && (x.audible || x.visible)?@(d.choice.score):NSNull.null,
                @"endingChecks":[checks copy],@"startedAt":@(w.start),
                @"choice":d.anticipated()?@"anticipate":d.choice.wait?@"yield":@"start"}];
            break;
        }
        case MeetingEvent::endingCheck: kind=@"endingCheck"; break;
        case MeetingEvent::repairCheck: kind=@"repairCheck"; break;
        case MeetingEvent::pause: kind=@"floorReturned"; break;
        case MeetingEvent::resume: kind=@"speechResumed"; break;
        case MeetingEvent::gapArrive: kind=@"gapArrival"; break;
        case MeetingEvent::resumeArrive: kind=@"resumeArrival"; break;
        case MeetingEvent::begin: {
            kind=w.spoken()?@"speechStart":@"floorLost";
            if (i==request) {
                // The chair knows only the cues observed on the previous
                // turn and how often earlier lines were understood.
                const double recent=double(priorHits+1)/(priorCues+2);
                const bool canAsk=w.spoken() && settings.onRequest && !understood && (visibleCue || detected);
                conversation::Decision d;
                if (canAsk && learnRepeat) d=conversation::askRepeat(detected,visibleCue,understood,recent);
                requested=canAsk && (learnRepeat?d.act:reactive || noticedMiss);
                [choices addObject:@{@"kind":@"repeat",@"seat":speaker,@"turn":@(i+1),@"timeUnits":@(e.time),
                    @"controller":learnRepeat?@"network":reactive?@"reactive":@"rules",
                    @"audible":@(detected),@"visible":@(visibleCue),@"understood":@(understood),
                    @"recentSuccess":@(recent),@"priorHits":@(priorHits),@"priorCues":@(priorCues),
                    @"score":canAsk && learnRepeat?@(d.score):NSNull.null,
                    @"choice":requested?@"ask":!w.spoken()?@"floorLost":!settings.onRequest?@"scheduled":
                        understood?@"understood":!canAsk?@"noCue":@"skip"}];
            }
            if (!w.spoken()) {
                turn.action=@"floorLost";
                break;
            }
            turn.cards=row[@"cards"];
            if (i==request) turn.action=requested?@"askToRepeat":@"noRequest";
            if (i==response) {
                bool hasSource=[states[helper][@"sources"] containsObject:relay[@"source"]];
                relayed=hasSource && (!settings.onRequest || received);
                turn.cards=relayed?@[relay[@"source"]]:@[];
                turn.action=relayed?@"relay":!hasSource?@"noSource":requested?@"requestMissed":@"notRequested";
            }
            for (NSString *key in turn.cards) if (![states[speaker][@"sources"] containsObject:key])
                throw std::invalid_argument("Speaker lacks the proposed evidence.");
            break;
        }
        case MeetingEvent::stop: kind=@"speechEnd"; break;
        case MeetingEvent::arrive: kind=@"arrival"; break;
        case MeetingEvent::perceive: {
            kind=@"perception";
            const auto &r=w.listeners[e.seat];
            const auto &path=paths[i%4][e.seat];
            const int visible=applySight?path.visible:path.samples;
            const bool seen=visible*2>=path.samples;
            const bool audible=signals[i][e.seat].snrDb>=voiceDetectionDb;
            if (i<report && [name isEqual:chair] && (seen || audible)) {
                ++priorCues;
                if (r.heard) ++priorHits;
            }
            if (i==report && [name isEqual:chair]) {
                visibleCue=seen;
                detected=audible;
                understood=r.heard;
                noticedMiss=!r.heard && (seen || ((learnRepeat || reactive) && detected));
                turn.action=r.heard?@"heardReport":!noticedMiss?@"unnoticed":seen?@"noticedMiss":@"heardVoice";
            }
            if (i==request && [name isEqual:helper]) received=requested && r.heard;
            NSString *status=@"none";
            for (NSString *key in turn.cards) {
                NSArray *known=states[name][@"sources"];
                if (!r.heard) status=@"missed";
                else if ([known containsObject:key]) status=@"duplicate";
                else {
                    states[name]=beliefs(trace.start,[known arrayByAddingObject:key]);
                    status=@"added";
                }
            }
            turn.listeners[name]=status;
            break;
        }
        case MeetingEvent::finish: {
            kind=@"snapshot";
            auto listeners=[NSMutableDictionary dictionary];
            for (int j=0;j<4;++j) if (j!=i%4) {
                const auto &r=w.listeners[j];
                const auto &path=paths[i%4][j];
                const auto &sound=path.sound;
                const auto &signal=signals[i][j];
                const bool blocked=applySound && sound.blocked;
                const double loss=applySound?sound.lossDb:0.;
                const int visible=applySight?path.visible:path.samples;
                NSString *listener=trace.names[j];
                listeners[listener]=@{@"openSnrDb":@(signal.snrDb+loss),@"snrDb":@(signal.snrDb),
                    @"lossDb":@(loss),@"heard":@(r.heard),@"distanceM":@(sound.distance),
                    @"detourM":@(blocked?sound.detour:0.),@"pathTimeMs":@(1000*signal.travelSeconds),
                    @"path":blocked?(sound.overTop?@"top":@"side"):@"direct",
                    @"visible":@(visible),@"samples":@(path.samples),@"seen":@(w.spoken() && visible*2>=path.samples),
                    @"evidence":turn.listeners[listener] ?: @"none",
                    @"arrival":w.spoken()?@(r.first):NSNull.null,@"lastSound":w.spoken()?@(r.last):NSNull.null,
                    @"perception":w.spoken()?@(Clock::ceilTick(r.last)):NSNull.null,
                    @"overlapTurn":r.other<0?NSNull.null:@(r.other+1),
                    @"overlap":@(r.overlap),@"clear":@(r.clear),
                    @"reception":!w.spoken()?@"silent":r.heard?@"heard":
                         signal.snrDb<threshold?@"lowSignal":@"interrupted"};
            }
            if (i!=int(turns.count)) throw std::logic_error("Out-of-order speech snapshot.");
            [turns addObject:@{@"turn":row[@"turn"],@"speaker":speaker,@"listeners":[listeners copy],
                @"action":turn.action,@"cards":turn.cards,@"states":[states copy],
                @"spoken":@(w.spoken()),@"start":@(w.start),@"end":@(w.end),@"ready":@(w.ready),
                @"spokenUnits":@(w.duration()),@"pauseStart":w.pause()?@(w.pauseStart):NSNull.null,
                @"resume":w.pause()?@(w.resume):NSNull.null,
                @"deadline":w.deadline?@(w.deadline):NSNull.null,@"snapshot":@(e.time)}];
            break;
        }
        }
        NSMutableDictionary *entry=[@{@"timeUnits":@(e.time),@"tick":@(Clock::tick(e.time)),@"event":kind,
                      @"turn":@(i+1),@"seat":name} mutableCopy];
        if (e.kind==MeetingEvent::perceive) {
            entry[@"evidence"]=turn.listeners[name];
            entry[@"choice"]=states[name][@"recommendation"];
        }
        if (e.kind==MeetingEvent::floor || (e.kind==MeetingEvent::begin && i==request))
            entry[@"decisionIndex"]=@(choices.count-1);
        if (e.kind==MeetingEvent::endingCheck) {
            entry[@"floorIndex"]=@(choices.count-1);
            entry[@"checkIndex"]=@(e.checkIndex);
        }
        if (e.kind==MeetingEvent::repairCheck) {
            entry[@"repairIndex"]=@(i==5?0:1);
            entry[@"checkIndex"]=@(e.checkIndex);
        }
        [history addObject:[entry copy]];
    }
    // Seal the physical replay before interpreting it. Only the observer's
    // local activity intervals feed inference. Its opinions cannot change
    // the dialogue, delivery, source beliefs or the matched controls.
    auto estimates=[NSMutableArray array];
    if (prediction==EndPrediction::repair) for (int i:{5,7}) for (int j=0;j<4;++j) if (j!=i%4) {
        const auto x=observeFloor(timeline,signals,i,j);
        [estimates addObject:observerLog(x,trace.names[j],trace.names[i%4],i+1)];
        if (!x.at) continue;
        NSUInteger pos=history.count;
        while (pos && [history[pos-1][@"timeUnits"] longLongValue]>x.at) --pos;
        [history insertObject:@{@"event":@"intentEstimate",@"timeUnits":@(x.at),@"tick":@(Clock::tick(x.at)),
            @"turn":@(i+1),@"seat":trace.names[j],@"inferenceIndex":@(estimates.count-1)} atIndex:pos];
    }
    return @{@"applySound":@(applySound),@"applySight":@(applySight),@"turns":[turns copy],
             @"inferences":[estimates copy],
             @"policy":conversationName(settings.policy),@"decisions":[choices copy],
             @"waited":@(timeline.floor[0].waited+timeline.floor[1].waited),
             @"repairs":[repairs copy],@"paused":@(timeline.windows[5].pause()+timeline.windows[7].pause()),
             @"events":[history copy],@"noticedMiss":@(noticedMiss),@"requested":@(requested),
             @"requestReceived":@(received),@"relayed":@(relayed)};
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
    // Hold room, masking and relay policy fixed for a separate timing control.
    InteractionSettings control=s;
    control.timing={};
    NSDictionary *baseline=control==s?branches[@"both"]:simulate(trace,control,paths,true,true);
    InteractionSettings rules=s;
    rules.policy=ConversationMode::rules;
    NSDictionary *policyBaseline=rules==s?branches[@"both"]:simulate(trace,rules,paths,true,true);
    InteractionSettings patient=s;
    patient.policy=ConversationMode::alwaysYield;
    NSDictionary *yieldBaseline=patient==s?branches[@"both"]:lengthPolicy(s.policy)?
        simulate(trace,patient,paths,true,true):nil;
    InteractionSettings before=s;
    before.policy=ConversationMode::anticipate;
    NSDictionary *anticipation=s.policy==ConversationMode::repair?simulate(trace,before,paths,true,true):nil;
    auto schedule=[NSMutableArray array];
    for (NSDictionary *row in trace.turns)
        [schedule addObject:@{@"turn":row[@"turn"],@"speaker":row[@"speaker"],@"levels":row[@"levels"],
                              @"scheduledCards":row[@"cards"]}];
    _report=@{@"format":@"vxRStudio.InteractionComparison.6",@"recording":trace.path,
              @"intentModel":@{@"prior":@"uniform",@"confidenceThreshold":@(intent::confidenceThreshold),
                  @"minimumSupport":@(intent::minimumSupport),@"binMs":@50,@"maxBin":@16},
              @"clock":@{@"hz":@(simulationHz),@"unitsPerSecond":@(Clock::perSecond),
                  @"syntheticTiming":@YES,@"minimumClearFraction":@0.8},
              @"initial":trace.start,@"schedule":[schedule copy],@"branches":branches,
              @"policyControl":policyBaseline,
              @"yieldControl":yieldBaseline ?: NSNull.null,
              @"anticipationControl":anticipation ?: NSNull.null,
              @"timingControl":@{@"maraMs":@(control.timing.maraMs),@"beaMs":@(control.timing.beaMs),
                  @"ivoEarlyMs":@(control.timing.ivoEarlyMs),@"nicoEarlyMs":@(control.timing.nicoEarlyMs),
                  @"both":baseline},
              @"settings":@{@"dividerCm":@(s.dividerCm),@"noiseDb":@(s.noiseDb),
                  @"policy":conversationName(s.policy),@"voiceDetectionDb":@(voiceDetectionDb),
                  @"intentions":@{@"Ivo":intentName(s.intentions.ivo),@"Nico":intentName(s.intentions.nico)},
                  @"confirmationMs":@{@"Ivo":@(confirmationMs(s.intentions.ivo)),@"Nico":@(confirmationMs(s.intentions.nico))},
                  @"ownVoiceDetectionDb":@(ownVoiceDetectionDb),@"repairThreshold":@(repairThreshold),
                  @"firstRepairMs":@(firstRepairMs),@"continuationHorizonMs":@150,
                  @"requestMs":@(s.speech.requestMs),@"relayMs":@(s.speech.relayMs),@"speechSeed":@(s.speech.seed),
                  @"syntheticCues":@YES,@"endingHorizonMs":@(horizonMs),@"endingThreshold":@(endingThreshold),
                  @"checkIntervalMs":@(checkIntervalMs),@"minimumSpeechMs":@(minimumSpeechMs),@"requiredHighChecks":@2,
                  @"requireNondecreasingScore":@YES,@"confirmationThreshold":@(confirmationThreshold),
                  @"maraMs":@(s.timing.maraMs),@"beaMs":@(s.timing.beaMs),
                  @"ivoEarlyMs":@(s.timing.ivoEarlyMs),@"nicoEarlyMs":@(s.timing.nicoEarlyMs),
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
- (NSDictionary *)sampleAtTick:(int)tick branch:(NSString *)branch {
    NSDictionary *leg=_report[@"branches"][branch];
    if (!leg || tick<0 || tick>maxSimulationTick)
        throw std::invalid_argument("Choose a valid meeting branch and simulation tick.");
    const auto time=Clock::ticks(tick);
    auto states=[NSMutableDictionary dictionary];
    for (NSString *name in _trace.names)
        states[name]=beliefs(_trace.start,_trace.start[@"states"][name][@"sources"]);
    auto speakers=[NSMutableArray array];
    for (NSDictionary *turn in leg[@"turns"]) {
        if ([turn[@"start"] longLongValue]>time) break;
        const bool paused=turn[@"pauseStart"]!=NSNull.null && time>=[turn[@"pauseStart"] longLongValue] &&
                          time<[turn[@"resume"] longLongValue];
        if (time<[turn[@"end"] longLongValue] && !paused) [speakers addObject:turn[@"speaker"]];
        // A given seat can receive at most one card per turn. Replay only
        // that listener's accepted origins, never a future turn snapshot.
        for (NSString *seat in turn[@"listeners"]) {
            NSDictionary *input=turn[@"listeners"][seat];
            if ([input[@"evidence"] isEqual:@"added"] && [input[@"perception"] longLongValue]<=time) {
                NSArray *known=states[seat][@"sources"];
                states[seat]=beliefs(_trace.start,[known arrayByAddingObjectsFromArray:turn[@"cards"]]);
            }
        }
    }
    return @{@"tick":@(tick),@"timeUnits":@(time),@"speakers":[speakers copy],@"states":[states copy]};
}
- (NSArray *)inferencesAtTick:(int)tick observer:(NSString *)seat branch:(NSString *)branch {
    NSArray *all=_report[@"branches"][branch][@"inferences"];
    if (!all || tick<0 || tick>maxSimulationTick || ![_trace.names containsObject:seat])
        throw std::invalid_argument("Expected a known observer, branch and valid simulation tick.");
    auto observed=[NSMutableArray array];
    for (NSDictionary *e in all)
        if ([e[@"seat"] isEqual:seat] && e[@"timeUnits"]!=NSNull.null &&
            [e[@"timeUnits"] longLongValue]<=Clock::ticks(tick)) [observed addObject:e];
    return [observed copy];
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
