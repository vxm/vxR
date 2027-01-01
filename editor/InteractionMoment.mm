#import "InteractionMoment.h"
#import "StudioIO.h"
#include <algorithm>

using namespace studio;
namespace fs=std::filesystem;

@implementation InteractionMoment {
    InteractionStage _stage;
    InteractionSight _sight;
}
- (instancetype)initWithComparison:(InteractionComparison *)comparison
                             index:(NSUInteger)index listener:(NSUInteger)listener {
    if (!(self=[super init])) return nil;
    auto trace=comparison.trace;
    if (index>=trace.turns.count || listener>=trace.names.count || trace.names.count!=4)
        throw std::invalid_argument("Select a recorded turn and listener.");
    _comparison=comparison;
    _trace=trace;
    _index=index;
    _turn=trace.turns[index];
    _event=[comparison turnAt:index branch:@"both"];
    _stage=comparison.stage;
    _stage.speaker=(int)[trace.names indexOfObject:_turn[@"speaker"]];
    // The interrupter only resumes after the other voice has finished.
    // Use the actual overlap before that pause, not its silent middle.
    _stage.silent=![_event[@"spoken"] boolValue];
    auto firstEnd=[](NSDictionary *turn) {
        return [(turn[@"pauseStart"]==NSNull.null?turn[@"end"]:turn[@"pauseStart"]) longLongValue];
    };
    auto start=[_event[@"start"] longLongValue], end=firstEnd(_event);
    for (NSUInteger i=0;i<trace.turns.count;++i) if (i!=index) {
        auto other=[comparison turnAt:i branch:@"both"];
        auto a=std::max(start,[other[@"start"] longLongValue]);
        auto b=std::min(end,firstEnd(other));
        if (a<b || (_stage.silent && [other[@"start"] longLongValue]==start)) {
            start=a;
            end=b;
            break;
        }
    }
    _stageTick=SimulationClock::tick(start+(end-start)/2);
    for (NSString *name in [comparison sampleAtTick:_stageTick branch:@"both"][@"speakers"])
        if (![name isEqual:_turn[@"speaker"]]) _stage.concurrent=(int)[trace.names indexOfObject:name];
    // When scrubbing across the listener's own turn, show the next seat.
    _listener=int(listener)==_stage.speaker?(listener+1)%trace.names.count:listener;
    _name=trace.names[_listener];
    _sight=interactionSight(_stage,(int)_listener);
    _before=(index?[comparison turnAt:index-1 branch:@"both"]:trace.start)[@"states"][_name];
    _after=_event[@"states"][_name];
    _ballot=index+1==trace.turns.count?@"final":(index+1>=trace.names.count?@"round1":@"initial");
    _vote=trace.end[@"votes"][_ballot][_name];
    _unstable=[trace.end[@"unstable"][_ballot] containsObject:_name];
    return self;
}
- (const InteractionStage &)stage { return _stage; }
- (const InteractionSight &)sight { return _sight; }
- (NSDictionary *)recordFromEyes:(BOOL)eyes {
    const auto &ray=_sight.centre();
    NSString *hit=ray.hit==SightRay::divider?@"divider":_trace.names[ray.hit];
    // Private preferences belong in the operator's comparison log only.
    NSMutableDictionary *settings=[_comparison.report[@"settings"] mutableCopy];
    [settings removeObjectsForKeys:@[@"intentions",@"confirmationMs"]];
    return @{
        @"format":@"vxRStudio.Interaction.3", @"recording":_trace.path,
        @"clock":_comparison.report[@"clock"],@"stageTick":@(_stageTick),
        @"atStageTick":[_comparison sampleAtTick:_stageTick branch:@"both"],
        @"observerEstimates":[_comparison inferencesAtTick:_stageTick observer:_name branch:@"both"],
        @"concurrentSpeaker":_stage.concurrent<0?NSNull.null:_trace.names[_stage.concurrent],
        @"participants":_trace.start[@"agents"], @"sourceCards":_trace.start[@"sources"],
        @"goal":_trace.start[@"goal"], @"settings":[settings copy],
        @"hearingThresholdDb":_trace.start[@"hearing_threshold_db"], @"ruleThreshold":_trace.start[@"threshold"],
        @"turn":_event, @"listener":_name, @"before":_before, @"after":_after,
        @"archive":@{@"turn":_turn,@"speakerObservation":_trace.requests[_index][@"observation"],
                     @"ballot":_ballot,@"vote":_vote,@"orderSensitive":@(_unstable)},
        @"camera":eyes?_name:@"overview", @"dividerTopCm":@(_stage.dividerCm),
        @"directHeadVisibility":@{@"visible":@(_sight.visible), @"samples":@(_sight.samples),
            @"centralHit":hit, @"distance":@(ray.distance)},
        @"comparison":@"comparison.json"
    };
}
- (NSString *)saveIn:(NSString *)parent fromEyes:(BOOL)eyes {
    auto scene=_stage;
    if (eyes) scene.observer=(int)_listener;
    auto bytes=interactionScene(scene);
    validatePreview(Document::parse(bytes));
    NSError *error=nil;
    auto data=[NSJSONSerialization dataWithJSONObject:[self recordFromEyes:eyes]
        options:NSJSONWritingPrettyPrinted|NSJSONWritingSortedKeys error:&error];
    if (!data) throw std::runtime_error(str(error.localizedDescription));
    auto dir=fs::path(str(parent))/str(NSUUID.UUID.UUIDString);
    if (!fs::create_directories(dir)) throw std::runtime_error("Choose a new interaction folder.");
    auto file=dir/("Turn-"+std::to_string(_index+1)+"-"+(eyes?str(_name):"Overview")+
                   (scene.dividerCm?"-"+std::to_string(scene.dividerCm)+"cm.vx":"-open.vx"));
    writeFile(dir/"interaction.json",std::string((const char *)data.bytes,data.length));
    NSData *log=[NSJSONSerialization dataWithJSONObject:_comparison.report options:NSJSONWritingSortedKeys error:&error];
    if (!log || ![log writeToFile:ns((dir/"comparison.json").string()) options:NSDataWritingAtomic error:&error])
        throw std::runtime_error(str(error.localizedDescription));
    writeFile(file,bytes);
    return ns(file.string());
}
@end
