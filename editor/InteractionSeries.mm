#import "InteractionSeries.h"
#import "StudioIO.h"
#include "IntentMemory.h"
#include <fcntl.h>
#include <unistd.h>
#include <set>

using namespace studio;
namespace fs=std::filesystem;
namespace {
using Histories=std::array<intent::Memory,6>;
constexpr NSUInteger maxMeetings=1024, maxBytes=8*1024*1024;
NSString *const format=@"vxRStudio.IntentSeries.1";

void require(bool ok,const char *message="Invalid meeting memory. Choose a saved series.") {
    if (!ok) throw std::runtime_error(message);
}

struct SeriesLock {
    int fd;
    explicit SeriesLock(const fs::path &file) {
        fs::create_directories(file.parent_path());
        fd=::open((file.string()+".lock").c_str(),O_WRONLY|O_CREAT|O_EXLOCK|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW,0600);
        require(fd>=0,"Cannot lock meeting memory. Check the folder or retry after another writer finishes.");
    }
    SeriesLock(const SeriesLock &)=delete;
    ~SeriesLock() { ::close(fd); }
};

NSData *existing(NSString *path) {
    fs::path file(str(path));
    if (!fs::exists(fs::symlink_status(file))) return nil;
    require(fs::is_regular_file(fs::symlink_status(file)) && fs::file_size(file)<=maxBytes,
            "Choose a regular memory file of at most 8 MiB.");
    auto bytes=[NSData dataWithContentsOfFile:path];
    require(bytes && bytes.length<=maxBytes,"Cannot read meeting memory.");
    return bytes;
}

long long integer(id n,long long limit) {
    require([n isKindOfClass:NSNumber.class] && CFGetTypeID((__bridge CFTypeRef)n)!=CFBooleanGetTypeID());
    auto x=[n longLongValue];
    require(x>=0 && x<=limit && [n doubleValue]==double(x));
    return x;
}

NSDictionary *distribution(const intent::Distribution &p) {
    return @{@"neutral":@(p[0]),@"protect":@(p[1]),@"press":@(p[2])};
}

NSString *choice(const intent::Estimate &e) {
    return e.choice<0?@"uncertain":intentName(static_cast<FloorIntent>(e.choice));
}

// Foundation can read a printed double back as an NSDecimalNumber.
// Verify stored diagnostics within roundoff, then use the rebuilt history.
bool matches(id expected,id saved) {
    if ([expected isKindOfClass:NSDictionary.class]) {
        if (![saved isKindOfClass:NSDictionary.class] || [saved count]!=[expected count]) return false;
        for (NSString *key in expected) if (!matches(expected[key],saved[key])) return false;
        return true;
    }
    if ([expected isKindOfClass:NSNumber.class] && [saved isKindOfClass:NSNumber.class] &&
        CFGetTypeID((__bridge CFTypeRef)expected)==CFNumberGetTypeID() &&
        CFNumberIsFloatType((__bridge CFNumberRef)expected))
        return std::abs([expected doubleValue]-[saved doubleValue])<1e-14;
    return [expected isEqual:saved];
}

// Rebuild each pair from their observations in order. Never restore the
// numerical state from a saved posterior or read an operator's goal label.
NSArray *advance(Histories &memory,NSArray *names,NSArray *observations) {
    require([observations isKindOfClass:NSArray.class] && observations.count==memory.size());
    auto rows=[NSMutableArray array];
    for (int speaker:{1,3}) for (int observer=0;observer<4;++observer) if (observer!=speaker) {
        NSDictionary *e=observations[rows.count];
        require([e isKindOfClass:NSDictionary.class] && [e[@"actor"] isEqual:names[speaker]] &&
                [e[@"seat"] isEqual:names[observer]]);
        int bin=int(integer(e[@"bin"],16));
        bool stopped=[e[@"behavior"] isEqual:@"stopped"];
        if (!bin) require([e[@"behavior"] isEqual:@"insufficient"] && e[@"timeUnits"]==NSNull.null);
        else {
            auto t=integer(e[@"timeUnits"],SimulationClock::ticks(maxSimulationTick));
            require(bin>=2 && t>0 && t%SimulationClock::perTick==0 &&
                    (stopped || [e[@"behavior"] isEqual:@"continued"]));
        }
        auto u=memory[rows.count].observe(bin,stopped);
        const auto &p=u.posterior.probabilities;
        [rows addObject:@{@"seat":names[observer],@"actor":names[speaker],@"bin":@(bin),
            @"behavior":e[@"behavior"],@"timeUnits":e[@"timeUnits"],@"updated":@(u.updated),
            @"prior":distribution(u.prior),@"single":distribution(u.single.probabilities),
            @"singleChoice":choice(u.single),@"posterior":distribution(p),
            @"choice":choice(u.posterior),@"confidence":@(*std::max_element(p.begin(),p.end()))}];
    }
    return [rows copy];
}
}

@implementation InteractionSeries {
    InteractionTrace *_trace;
    Histories _histories;
    NSData *_saved;
    std::set<int> _seeds;
}
- (instancetype)initWithTrace:(InteractionTrace *)trace path:(NSString *)path {
    if (!(self=[super init])) return nil;
    require(trace && path.length && [path.pathExtension.lowercaseString isEqual:@"json"],
            "Choose a meeting memory path ending in .json.");
    _path=ns(fs::absolute(str(path)).lexically_normal().string());
    _trace=trace;
    _meetings=@[];
    _saved=existing(_path);
    if (!_saved) return self;
    NSDictionary *doc=[NSJSONSerialization JSONObjectWithData:_saved options:0 error:nil];
    require([doc isKindOfClass:NSDictionary.class] && [doc[@"format"] isEqual:format] &&
            [doc[@"refreshProbability"] isEqual:@(intent::refreshProbability)]);
    require([doc[@"recording"] isEqual:trace.path.stringByStandardizingPath] && [doc[@"seats"] isEqual:trace.names],
            "Open the recording that belongs to this memory first.");
    NSArray *history=doc[@"meetings"];
    require([history isKindOfClass:NSArray.class] && history.count<=maxMeetings);
    auto rebuilt=[NSMutableArray array];
    for (NSDictionary *meeting in history) @autoreleasepool {
        require([meeting isKindOfClass:NSDictionary.class] && [meeting[@"log"] isKindOfClass:NSString.class]);
        int seed=int(integer(meeting[@"seed"],1000000000));
        require(_seeds.insert(seed).second);
        auto estimates=advance(_histories,trace.names,meeting[@"estimates"]);
        for (NSUInteger i=0;i<estimates.count;++i)
            require(matches(estimates[i],meeting[@"estimates"][i]),"Stored beliefs disagree with the replayed observations.");
        [rebuilt addObject:@{@"seed":@(seed),@"log":meeting[@"log"],@"estimates":estimates}];
    }
    _meetings=[rebuilt copy];
    return self;
}
- (NSArray *)remember:(InteractionComparison *)run log:(NSString *)savedLog {
    require(run && run.trace==_trace && run.settings.policy==ConversationMode::repair,
            "Choose Give floor back for this recording before adding a meeting.");
    require(_meetings.count<maxMeetings,"Memory holds 1024 meetings. Start a fresh series.");
    int seed=run.settings.speech.seed;
    require(!_seeds.count(seed),"That speech seed is already in memory. Try another seed or a separate series.");
    require(savedLog.length && fs::is_regular_file(str(savedLog)),"Save the comparison log before remembering a meeting.");
    auto next=_histories;
    auto estimates=advance(next,_trace.names,run.report[@"branches"][@"both"][@"inferences"]);
    NSArray *history=[_meetings arrayByAddingObject:@{@"seed":@(seed),@"log":savedLog,@"estimates":estimates}];
    NSDictionary *doc=@{@"format":format,@"recording":_trace.path.stringByStandardizingPath,
        @"seats":_trace.names,@"refreshProbability":@(intent::refreshProbability),@"meetings":history};
    NSError *error=nil;
    NSData *data=[NSJSONSerialization dataWithJSONObject:doc options:NSJSONWritingSortedKeys error:&error];
    if (!data) throw std::runtime_error(str(error.localizedDescription));
    require(data.length<=maxBytes,"Memory reached 8 MiB. Start a fresh series.");
    SeriesLock lock(str(_path));
    NSData *old=existing(_path);
    require(old==_saved || [old isEqualToData:_saved],"Memory changed on disk. Reopen the series before appending.");
    if (![data writeToFile:_path options:NSDataWritingAtomic error:&error])
        throw std::runtime_error(str(error.localizedDescription));
    _histories=next;
    _saved=data;
    _meetings=history;
    _seeds.insert(seed);
    return estimates;
}
- (NSDictionary *)beliefsForObserver:(NSString *)seat afterMeetings:(NSUInteger)count {
    require([_trace.names containsObject:seat] && count<=_meetings.count,"Unknown observer or meeting index.");
    auto beliefs=[NSMutableDictionary dictionary];
    if (count) for (NSDictionary *row in _meetings[count-1][@"estimates"])
        if ([row[@"seat"] isEqual:seat]) beliefs[row[@"actor"]]=row[@"posterior"];
    return [beliefs copy];
}
@end
