#import "InteractionComparison.h"
#import "StudioIO.h"
#include <cmath>
#include <iostream>

using namespace studio;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

static void checkRecording(NSString *path) {
    NSError *error=nil;
    auto trace=[InteractionTrace read:path error:&error];
    if (!trace) throw std::runtime_error(str(error.localizedDescription));
    auto saved=readFile(str(path));
    auto run=[&](int cm,int noise=0,bool onRequest=true,bool trolley=true) {
        InteractionSettings settings{cm,noise,onRequest,trolley};
        return [[InteractionComparison alloc] initWithTrace:trace settings:settings];
    };
    auto tall=run(178);
    // Open-table reproduction is checked against every listener and every
    // private probability, not just the final consensus.
    for (NSUInteger i=0;i<trace.turns.count;++i) {
        auto event=[tall turnAt:i branch:@"open"];
        NSDictionary *record=trace.turns[i];
        CHECK([event[@"cards"] isEqual:record[@"cards"]]);
        for (NSString *name in trace.names) {
            NSDictionary *a=event[@"states"][name], *b=record[@"states"][name];
            CHECK([a[@"recommendation"] isEqual:b[@"recommendation"]]);
            CHECK([a[@"sources"] isEqual:b[@"sources"]]);
            for (NSString *fact in trace.start[@"facts"]) {
                double x=[a[@"probabilities"][fact] doubleValue],y=[b[@"probabilities"][fact] doubleValue];
                CHECK(std::abs(x-y)<1e-14);
            }
            if ([name isEqual:event[@"speaker"]]) continue;
            NSDictionary *listener=event[@"listeners"][name];
            CHECK([listener[@"heard"] boolValue]==[record[@"heard"] containsObject:name]);
            CHECK([listener[@"snrDb"] doubleValue]==[record[@"levels"][name] doubleValue]);
            CHECK([listener[@"seen"] boolValue]);
        }
    }
    auto final=[](InteractionComparison *c,NSString *leg,NSString *name) -> NSString * {
        return [c turnAt:7 branch:leg][@"states"][name][@"recommendation"];
    };
    CHECK([final(tall,@"open",@"Mara") isEqual:@"Atrium"]);
    CHECK([final(tall,@"soundOnly",@"Mara") isEqual:@"Atrium"]);
    CHECK([final(tall,@"sightOnly",@"Mara") isEqual:@"Garden"]);
    CHECK([final(tall,@"both",@"Mara") isEqual:@"Garden"]);
    CHECK([[tall turnAt:3 branch:@"open"][@"action"] isEqual:@"noticedMiss"]);
    CHECK([[tall turnAt:4 branch:@"open"][@"action"] isEqual:@"askToRepeat"]);
    CHECK([[tall turnAt:6 branch:@"open"][@"listeners"][@"Mara"][@"evidence"] isEqual:@"added"]);
    CHECK([[tall turnAt:6 branch:@"open"][@"listeners"][@"Ivo"][@"evidence"] isEqual:@"duplicate"]);
    CHECK([[tall turnAt:6 branch:@"both"][@"action"] isEqual:@"notRequested"]);
    CHECK([[tall turnAt:6 branch:@"both"][@"listeners"][@"Mara"][@"heard"] boolValue]);
    CHECK(![[tall turnAt:7 branch:@"both"][@"states"][@"Mara"][@"sources"] containsObject:@"notice"]);
    CHECK([final(run(178,0,false),@"both",@"Mara") isEqual:@"Atrium"]);
    // No trolley. Either channel alone allows the report to get through:
    // direct hearing, or a request after noticing the missed intervention.
    auto quiet=run(178,0,true,false);
    CHECK([final(quiet,@"open",@"Mara") isEqual:@"Atrium"]);
    CHECK([final(quiet,@"soundOnly",@"Mara") isEqual:@"Atrium"]);
    CHECK([final(quiet,@"sightOnly",@"Mara") isEqual:@"Atrium"]);
    CHECK([final(quiet,@"both",@"Mara") isEqual:@"Garden"]);
    CHECK([[quiet turnAt:3 branch:@"open"][@"listeners"][@"Mara"][@"heard"] boolValue]);
    CHECK(![[quiet turnAt:3 branch:@"both"][@"listeners"][@"Mara"][@"heard"] boolValue]);
    NSDictionary *sound=[quiet turnAt:3 branch:@"both"][@"listeners"][@"Mara"];
    CHECK(std::abs([sound[@"pathTimeMs"] doubleValue]-7.9433)<.0001);
    CHECK([quiet.report[@"clock"][@"hz"] intValue]==simulationHz);
    auto timed=[&](MeetingTiming timing,bool ask=true) {
        return [[InteractionComparison alloc] initWithTrace:trace settings:InteractionSettings{142,0,ask,true,timing}];
    };
    auto normal=timed({}), slower=timed({600}), early=timed({250,250,500}), together=timed({600,250,500});
    for (InteractionComparison *run in @[normal,slower,early])
        CHECK([final(run,@"both",@"Mara") isEqual:@"Atrium"]);
    CHECK([final(together,@"both",@"Mara") isEqual:@"Garden"]);
    CHECK([together.report[@"timingControl"][@"both"] isEqual:normal.report[@"branches"][@"both"]]);
    NSDictionary *missed=[together turnAt:4 branch:@"both"][@"listeners"][@"Bea"];
    CHECK([missed[@"reception"] isEqual:@"interrupted"] && [missed[@"overlapTurn"] intValue]==6);
    CHECK(std::abs([missed[@"overlap"] doubleValue]/SimulationClock::perMs-306.8797)<.001);
    CHECK([[together turnAt:6 branch:@"both"][@"action"] isEqual:@"requestMissed"]);
    CHECK([final(timed({600,250,500},false),@"both",@"Mara") isEqual:@"Atrium"]);
    auto late=timed({2250});
    CHECK([[late turnAt:4 branch:@"both"][@"action"] isEqual:@"floorLost"]);
    CHECK(![late.report[@"branches"][@"both"][@"requested"] boolValue]);
    auto interrupt=timed({250,250,0,1000});
    CHECK([interrupt.report[@"branches"][@"both"][@"relayed"] boolValue]);
    CHECK([[interrupt turnAt:6 branch:@"both"][@"listeners"][@"Mara"][@"reception"] isEqual:@"interrupted"]);
    CHECK([final(interrupt,@"both",@"Mara") isEqual:@"Garden"]);
    CHECK([final(timed({250,250,0,1000},false),@"both",@"Mara") isEqual:@"Garden"]);
    CHECK([final(timed({0,0}),@"both",@"Mara") isEqual:@"Atrium"]);
    CHECK([timed({600,250,500}).report isEqual:together.report]);
    // Replay out of order at exact world ticks. Hearing the first part
    // of a line cannot leak the notice before the last sound is processed.
    int commit=SimulationClock::tick([[normal turnAt:6 branch:@"both"][@"listeners"][@"Mara"][@"perception"] longLongValue]);
    auto choice=[&](int tick) -> NSString * {
        return [normal sampleAtTick:tick branch:@"both"][@"states"][@"Mara"][@"recommendation"];
    };
    CHECK([choice(commit) isEqual:@"Atrium"] && [choice(commit-1) isEqual:@"Garden"]);
    CHECK([choice(commit+1) isEqual:@"Atrium"] && [choice(0) isEqual:@"Garden"]);
    CHECK([[together sampleAtTick:11*simulationHz branch:@"both"][@"speakers"] count]==2);
    CHECK([[late sampleAtTick:11*simulationHz branch:@"both"][@"speakers"] count]==0);
    // Four matched interventions and a simple always-respond benchmark.
    // The high divider hides Nico. Without the trolley his voice is
    // detectable, but Mara cannot learn the notice without a relay.
    using Mode=ConversationMode;
    auto trial=[&](Mode policy,MeetingTiming t={},int cm=178,bool trolley=false,int noise=0,bool ask=true) {
        InteractionSettings s{cm,noise,ask,trolley,t,policy};
        return [[InteractionComparison alloc] initWithTrace:trace settings:s];
    };
    auto leg=[](InteractionComparison *c) -> NSDictionary * { return c.report[@"branches"][@"both"]; };
    MeetingTiming collision{600,250,500,1000};
    auto learned=trial(Mode::learned,collision);
    auto repeat=trial(Mode::repeatOnly,collision);
    auto yield=trial(Mode::yieldOnly,collision);
    CHECK([learned.report[@"policyControl"] isEqual:leg(trial(Mode::rules,collision))]);
    CHECK([learned.report[@"timingControl"][@"both"] isEqual:leg(trial(Mode::learned))]);
    CHECK(![leg(yield)[@"requested"] boolValue]);
    CHECK([leg(repeat)[@"requested"] boolValue] && ![leg(repeat)[@"requestReceived"] boolValue]);
    CHECK([leg(repeat)[@"waited"] longLongValue]==0);
    CHECK([final(yield,@"both",@"Mara") isEqual:@"Garden"]);
    CHECK([final(repeat,@"both",@"Mara") isEqual:@"Garden"]);
    CHECK([final(learned,@"both",@"Mara") isEqual:@"Atrium"]);
    CHECK([leg(learned)[@"turns"][3][@"action"] isEqual:@"heardVoice"]);
    NSArray *decisions=leg(learned)[@"decisions"];
    CHECK([decisions count]==3 && [decisions[0][@"choice"] isEqual:@"ask"]);
    CHECK([decisions[0][@"audible"] boolValue] && ![decisions[0][@"visible"] boolValue]);
    CHECK([decisions[0][@"recentSuccess"] doubleValue]==.75);
    CHECK([decisions[1][@"waited"] longLongValue]==SimulationClock::milliseconds(325));
    CHECK([decisions[2][@"waited"] longLongValue]==SimulationClock::milliseconds(475));
    CHECK([leg(learned)[@"waited"] longLongValue]==SimulationClock::milliseconds(800));
    CHECK([[learned sampleAtTick:11*simulationHz branch:@"both"][@"speakers"] count]==1);
    int delivered=SimulationClock::tick([leg(learned)[@"turns"][6][@"listeners"][@"Mara"][@"perception"] longLongValue]);
    for (int dt:{0,-1,1})
        CHECK((bool)[[learned sampleAtTick:delivered+dt branch:@"both"][@"states"][@"Mara"][@"sources"]
                      containsObject:@"notice"]==(dt>=0));
    CHECK([learned.report isEqual:trial(Mode::learned,collision).report]);
    CHECK([final(trial(Mode::repeatOnly),@"both",@"Mara") isEqual:@"Atrium"]);
    CHECK([final(trial(Mode::yieldOnly,{250,250,0,1000},142,true),@"both",@"Mara") isEqual:@"Atrium"]);
    CHECK([leg(trial(Mode::learned,{},178,true))[@"decisions"][0][@"choice"] isEqual:@"noCue"]);
    CHECK([leg(trial(Mode::learned,{},142))[@"decisions"][0][@"choice"] isEqual:@"understood"]);
    CHECK([leg(trial(Mode::learned,{},178,false,0,false))[@"decisions"][0][@"choice"] isEqual:@"scheduled"]);
    CHECK(![leg(trial(Mode::learned,{2250}))[@"requested"] boolValue]);
    // Distinguish learning from unconditional deference and requests.
    auto brief=trial(Mode::learned,{850},142,true);
    CHECK([leg(brief)[@"waited"] longLongValue]==0);
    CHECK([leg(trial(Mode::reactive,{850},142,true))[@"waited"] longLongValue]>0);
    CHECK([final(brief,@"both",@"Mara") isEqual:@"Atrium"]);
    auto noisy=trial(Mode::learned,{},142,true,13);
    CHECK([leg(noisy)[@"decisions"][0][@"choice"] isEqual:@"skip"]);
    CHECK([leg(trial(Mode::reactive,{},142,true,13))[@"requested"] boolValue]);
    CHECK(![leg(noisy)[@"relayed"] boolValue]);
    auto varying=[&](Mode mode,SpeechLengths speech,MeetingTiming timing) {
        InteractionSettings s{142,0,true,true,timing,mode,speech};
        return [[InteractionComparison alloc] initWithTrace:trace settings:s];
    };
    const SpeechLengths longLines{2100,3000,123};
    auto patient=varying(Mode::alwaysYield,longLines,collision);
    auto predicted=varying(Mode::anticipate,longLines,collision);
    auto elapsed=varying(Mode::elapsed,longLines,collision);
    CHECK([predicted.report isEqual:varying(Mode::anticipate,longLines,collision).report]);
    CHECK([predicted.report[@"yieldControl"] isEqual:leg(patient)]);
    CHECK([elapsed.report[@"yieldControl"] isEqual:leg(patient)]);
    CHECK([leg(patient)[@"requested"] boolValue] && [leg(patient)[@"requestReceived"] boolValue]);
    for (InteractionComparison *run in @[elapsed,predicted]) {
        NSDictionary *b=leg(run);
        CHECK([b[@"decisions"][0] isEqual:leg(patient)[@"decisions"][0]]);
        CHECK([b[@"waited"] longLongValue]<=[leg(patient)[@"waited"] longLongValue]);
        int count=0;
        for (NSDictionary *e in b[@"events"]) if ([e[@"event"] isEqual:@"endingCheck"]) {
            NSDictionary *d=b[@"decisions"][[e[@"floorIndex"] intValue]];
            NSDictionary *c=d[@"endingChecks"][[e[@"checkIndex"] intValue]];
            CHECK([c[@"timeUnits"] isEqual:e[@"timeUnits"]] && [d[@"turn"] isEqual:e[@"turn"]]);
            CHECK([e[@"timeUnits"] longLongValue]<=[d[@"startedAt"] longLongValue]);
            ++count;
        }
        CHECK(count>0);
        CHECK([[run sampleAtTick:25*simulationHz branch:@"both"][@"states"] isEqual:b[@"turns"][7][@"states"]]);
    }
    auto reverse=varying(Mode::rules,longLines,{1900,0});
    CHECK([leg(reverse)[@"turns"][4][@"end"] longLongValue]>[leg(reverse)[@"turns"][5][@"end"] longLongValue]);
    CHECK([leg(reverse)[@"turns"][4][@"snapshot"] isEqual:leg(reverse)[@"turns"][5][@"snapshot"]]);
    // A temporary dip used to elicit a start 100 ms into the wait,
    // masking over half a second of Mara's question at Bea's seat.
    auto dip=varying(Mode::anticipate,{1550,1600,47000050},collision);
    NSDictionary *ivo=leg(dip)[@"decisions"][1];
    CHECK([ivo[@"waited"] longLongValue]==SimulationClock::milliseconds(550));
    CHECK(![ivo[@"endingChecks"][2][@"confirmed"] boolValue]);
    CHECK([leg(dip)[@"requestReceived"] boolValue] && [final(dip,@"both",@"Mara") isEqual:@"Atrium"]);
    // The stricter policy can still interrupt a genuine mid-phrase pause.
    // A bad forecast must not silently restore the lost source.
    auto mistaken=varying(Mode::anticipate,{2100,3000,99500073},collision);
    CHECK([mistaken.report[@"yieldControl"][@"requestReceived"] boolValue]);
    CHECK(![leg(mistaken)[@"requestReceived"] boolValue]);
    CHECK([final(mistaken,@"both",@"Mara") isEqual:@"Garden"]);
    // Only the interrupter sees the private intention. Keep all inputs at
    // entry and recognition identical, and check actual pause boundaries.
    auto returning=[&](FloorIntent ivo,FloorIntent nico) {
        InteractionSettings s{142,0,true,true,collision,Mode::repair,{2100,3000,99500073},{ivo,nico}};
        return [[InteractionComparison alloc] initWithTrace:trace settings:s];
    };
    using Goal=FloorIntent;
    auto back=returning(Goal::neutral,Goal::neutral);
    auto quick=returning(Goal::protect,Goal::neutral);
    auto press=returning(Goal::press,Goal::neutral);
    CHECK([back.report[@"anticipationControl"] isEqual:leg(mistaken)]);
    CHECK([leg(back)[@"repairs"][0][@"detectedAt"] isEqual:leg(press)[@"repairs"][0][@"detectedAt"]]);
    CHECK([leg(quick)[@"repairs"][0][@"detectedAt"] isEqual:leg(back)[@"repairs"][0][@"detectedAt"]]);
    CHECK([leg(back)[@"repairs"][0][@"checks"][0][@"score"] isEqual:leg(press)[@"repairs"][0][@"checks"][0][@"score"]]);
    CHECK([leg(back)[@"repairs"][0][@"returned"] boolValue] && ![leg(press)[@"repairs"][0][@"returned"] boolValue]);
    CHECK([final(back,@"both",@"Mara") isEqual:@"Atrium"] && [final(press,@"both",@"Mara") isEqual:@"Garden"]);
    NSDictionary *handoff=leg(back)[@"turns"][5];
    int stopped=SimulationClock::tick([handoff[@"pauseStart"] longLongValue]);
    int resumed=SimulationClock::tick([handoff[@"resume"] longLongValue]);
    auto speaking=[&](int tick) -> NSArray * { return [back sampleAtTick:tick branch:@"both"][@"speakers"]; };
    CHECK([speaking(stopped-1) count]==2 && [speaking(stopped) isEqual:@[@"Mara"]]);
    CHECK([speaking(resumed) isEqual:@[@"Ivo"]] && ![speaking(resumed-1) containsObject:@"Ivo"]);
    // The estimate about Ivo belongs to Bea, never to Ivo. A rewind
    // must remove it before the cue arrived at Bea's seat.
    auto opinions=[&](int tick,NSString *seat) {
        return [back inferencesAtTick:tick observer:seat branch:@"both"];
    };
    CHECK([opinions(stopped-1,@"Bea") count]==0);
    CHECK([opinions(stopped,@"Bea") count]==1 && [opinions(stopped,@"Ivo") count]==0);
    NSDictionary *observed=opinions(stopped,@"Bea")[0];
    CHECK([observed[@"seat"] isEqual:@"Bea"] && [observed[@"actor"] isEqual:@"Ivo"]);
    CHECK([observed[@"behavior"] isEqual:@"stopped"] && [observed[@"overlap"] longLongValue]==SimulationClock::milliseconds(150));
    CHECK(!observed[@"assigned"] && !observed[@"intentions"] && !observed[@"detectedAt"]);
    CHECK([opinions(resumed,@"Bea") isEqual:opinions(stopped,@"Bea")]);
    CHECK([opinions(stopped-1,@"Bea") count]==0);
    CHECK([[mistaken inferencesAtTick:resumed observer:@"Bea" branch:@"both"] count]==0);
    CHECK(![back sampleAtTick:stopped branch:@"both"][@"intentions"]);
    CHECK([leg(back)[@"turns"][4][@"listeners"][@"Bea"][@"overlap"] longLongValue]==SimulationClock::milliseconds(150));
    CHECK([leg(back)[@"turns"][4][@"listeners"][@"Bea"][@"heard"] boolValue]);
    CHECK([leg(back)[@"turns"][7][@"states"] isEqual:[back sampleAtTick:25*simulationHz branch:@"both"][@"states"]]);
    // Changing only Nico's future priority cannot affect Ivo or earlier turns.
    auto other=returning(Goal::neutral,Goal::press);
    for (int i=0;i<6;++i) CHECK([leg(back)[@"turns"][i] isEqual:leg(other)[@"turns"][i]]);
    CHECK([leg(back)[@"repairs"][0] isEqual:leg(other)[@"repairs"][0]]);
    CHECK([opinions(stopped,@"Bea") isEqual:[other inferencesAtTick:stopped observer:@"Bea" branch:@"both"]]);
    auto after=varying(Mode::anticipate,longLines,{2250,3000});
    CHECK(![leg(after)[@"requested"] boolValue] && ![leg(after)[@"waited"] longLongValue]);
    for (InteractionComparison *run in @[normal,together,late,interrupt,learned,brief,
                                         trial(Mode::learned,{3000,3000,1000,1000}),timed({3000,3000,1000,1000})]) {
        long long last=-1;
        NSDictionary *leg=run.report[@"branches"][@"both"];
        for (NSDictionary *e in leg[@"events"]) {
            long long at=[e[@"timeUnits"] longLongValue];
            CHECK(at>=last && SimulationClock::tick(at)==[e[@"tick"] intValue]);
            last=at;
            if (e[@"decisionIndex"]) {
                NSDictionary *d=leg[@"decisions"][[e[@"decisionIndex"] intValue]];
                CHECK([d[@"timeUnits"] longLongValue]==at && [d[@"seat"] isEqual:e[@"seat"]]);
            }
            if ([e[@"event"] isEqual:@"perception"]) {
                NSDictionary *t=leg[@"turns"][[e[@"turn"] intValue]-1];
                NSDictionary *p=t[@"listeners"][e[@"seat"]];
                CHECK(at==SimulationClock::ceilTick([p[@"lastSound"] longLongValue]));
                CHECK(at<=[t[@"snapshot"] longLongValue]);
            }
        }
        CHECK([[run sampleAtTick:19*simulationHz branch:@"both"][@"states"] isEqual:leg[@"turns"][7][@"states"]]);
    }
    CHECK(![quiet.report[@"branches"][@"open"][@"requested"] boolValue]);
    CHECK([quiet.report[@"branches"][@"soundOnly"][@"requested"] boolValue]);

    // Noise sensitivity and source custody. At +9 dB Ivo misses Bea's
    // sound check on turn 3. Later he learns the Garden is noisy too.
    for (int noise=0;noise<=13;++noise) @autoreleasepool {
        auto trial=run(178,noise);
        const bool differs=![final(trial,@"open",@"Ivo") isEqual:final(trial,@"soundOnly",@"Ivo")];
        CHECK(differs==(noise==9 || noise==10));
        if (noise==9) {
            CHECK([final(trial,@"both",@"Ivo") isEqual:@"Wait"]);
            CHECK([final(trial,@"sightOnly",@"Ivo") isEqual:@"Atrium"]);
            CHECK([[trial turnAt:2 branch:@"both"][@"listeners"][@"Ivo"][@"evidence"] isEqual:@"missed"]);
            CHECK([[trial turnAt:7 branch:@"both"][@"states"][@"Ivo"][@"belowThreshold"][@"Atrium"]
                containsObject:@"atrium_quiet"]);
        }
    }
    auto deaf=run(178,13,false);
    CHECK([[deaf turnAt:6 branch:@"both"][@"action"] isEqual:@"noSource"]);
    CHECK([[deaf turnAt:6 branch:@"both"][@"cards"] count]==0);
    CHECK(![run(178,13).report[@"branches"][@"open"][@"requestReceived"] boolValue]);
    // Reordering and revisiting settings cannot carry evidence across runs.
    CHECK([run(178).report isEqual:tall.report]);
    auto open=run(0);
    for (NSString *leg in @[@"soundOnly",@"sightOnly",@"both"])
        CHECK([open.report[@"branches"][leg][@"turns"] isEqual:open.report[@"branches"][@"open"][@"turns"]]);
    for (int cm=90;cm<=178;++cm) @autoreleasepool {
        auto trial=run(cm);
        CHECK([trial.report[@"branches"][@"both"][@"requested"] boolValue]==(cm<=142));
        CHECK([final(trial,@"both",@"Mara") isEqual:(cm<=142?@"Atrium":@"Garden")]);
    }
    bool invalid=false;
    try { run(179); } catch (const std::invalid_argument &) { invalid=true; }
    CHECK(invalid);
    CHECK(readFile(str(path))==saved);
    auto parent=[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    auto log=[tall saveLogIn:parent];
    auto data=[NSData dataWithContentsOfFile:log];
    NSDictionary *doc=[NSJSONSerialization JSONObjectWithData:data options:0 error:&error];
    CHECK([doc[@"branches"][@"open"][@"turns"] count]==8);
    CHECK([doc[@"branches"][@"both"][@"turns"][7][@"states"][@"Mara"][@"recommendation"] isEqual:@"Garden"]);
    CHECK([NSFileManager.defaultManager removeItemAtPath:parent error:&error]);
    std::cout<<"Verified "<<str(trace.title)<<" against the open table, four branches and 89 heights\n";
}
int main(int argc,const char **argv) {
    try {
        if (argc<2) return 2;
        for (int i=1;i<argc;++i) @autoreleasepool { checkRecording(ns(argv[i])); }
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
