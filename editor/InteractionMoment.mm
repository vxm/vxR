#import "InteractionMoment.h"
#import "StudioIO.h"

using namespace studio;
namespace fs=std::filesystem;

@implementation InteractionMoment {
    InteractionStage _stage;
    InteractionSight _sight;
}
- (instancetype)initWithTrace:(InteractionTrace *)trace index:(NSUInteger)index
                     listener:(NSUInteger)listener dividerCm:(int)height {
    if (!(self=[super init])) return nil;
    constexpr unsigned colors[]={0xd7794d,0x619fc9,0x5ac1a5,0xe8c474};
    if (index>=trace.turns.count || listener>=trace.names.count || trace.names.count!=4)
        throw std::invalid_argument("Select a recorded turn and listener.");
    _trace=trace;
    _index=index;
    _turn=trace.turns[index];
    _stage.speaker=(int)[trace.names indexOfObject:_turn[@"speaker"]];
    _stage.dividerCm=height;
    for (NSUInteger i=0;i<trace.names.count;++i) {
        auto name=trace.names[i];
        NSArray *position=trace.start[@"agents"][name][@"position"];
        _stage.seats.push_back({str(name),[position[0] doubleValue],[position[1] doubleValue],colors[i]});
    }
    // When scrubbing across the listener's own turn, show the next seat.
    _listener=int(listener)==_stage.speaker?(listener+1)%trace.names.count:listener;
    _name=trace.names[_listener];
    _sight=interactionSight(_stage,(int)_listener);
    _before=(index?trace.turns[index-1]:trace.start)[@"states"][_name];
    _after=_turn[@"states"][_name];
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
    return @{
        @"format":@"vxRStudio.Interaction.1", @"recording":_trace.path,
        @"participants":_trace.start[@"agents"], @"sourceCards":_trace.start[@"sources"],
        @"goal":_trace.start[@"goal"], @"speakerObservation":_trace.requests[_index][@"observation"],
        @"hearingThresholdDb":_trace.start[@"hearing_threshold_db"], @"ruleThreshold":_trace.start[@"threshold"],
        @"turn":_turn, @"listener":_name, @"before":_before, @"after":_after,
        @"ballot":_ballot, @"vote":_vote, @"orderSensitive":@(_unstable),
        @"camera":eyes?_name:@"overview", @"dividerTopCm":@(_stage.dividerCm),
        @"directHeadVisibility":@{@"visible":@(_sight.visible), @"samples":@(_sight.samples),
            @"centralHit":hit, @"distance":@(ray.distance)},
        @"recordedAudioAndVotesUnchanged":@YES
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
    writeFile(file,bytes);
    return ns(file.string());
}
@end
