#import "InteractionMoment.h"
#import "StudioIO.h"
#include <cmath>
#include <iostream>

using namespace studio;
namespace fs=std::filesystem;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

int main(int argc, const char **argv) {
    @autoreleasepool {
        try {
            CHECK(argc==2 || argc==3);
            NSError *err=nil;
            auto trace=[InteractionTrace read:ns(argv[1]) error:&err];
            if (!trace) throw std::runtime_error(str(err.localizedDescription));
            auto select=[&](int turn,int listener,int height=0) {
                InteractionSettings settings{height};
                auto run=[[InteractionComparison alloc] initWithTrace:trace settings:settings];
                return [[InteractionMoment alloc] initWithComparison:run index:turn-1 listener:listener];
            };
            auto report=select(4,0), blocked=select(4,0,178), relay=select(7,0), half=select(4,0,142);
            auto request=[&](int ms,ConversationMode policy=ConversationMode::rules) {
                auto run=[[InteractionComparison alloc] initWithTrace:trace
                    settings:InteractionSettings{142,0,true,true,{ms,250,500,0},policy}];
                return [[InteractionMoment alloc] initWithComparison:run index:4 listener:2];
            };
            auto overlap=request(600), lost=request(2200);
            auto deferred=request(600,ConversationMode::learned);
            CHECK([deferred.event[@"listeners"][@"Bea"][@"reception"] isEqual:@"heard"]);
            CHECK(!deferred.stage.silent && deferred.stage.concurrent==-1);
            CHECK(interactionScene(deferred.stage).find("Ivo_speaker")==std::string::npos);
            auto repair=[[InteractionComparison alloc] initWithTrace:trace
                settings:InteractionSettings{142,0,true,true,{600,250,500,1000},ConversationMode::repair,{2100,3000,99500073}}];
            auto givingBack=[[InteractionMoment alloc] initWithComparison:repair index:5 listener:2];
            CHECK(givingBack.stage.concurrent==0 && !givingBack.stage.silent);
            CHECK(SimulationClock::ticks(givingBack.stageTick)<[givingBack.event[@"pauseStart"] longLongValue]);
            NSDictionary *snapshot=[givingBack recordFromEyes:YES];
            CHECK(!snapshot[@"settings"][@"intentions"] && !snapshot[@"settings"][@"confirmationMs"]);
            CHECK([snapshot[@"atStageTick"][@"speakers"] count]==2);
            CHECK([overlap.event[@"listeners"][@"Bea"][@"reception"] isEqual:@"interrupted"]);
            CHECK(!overlap.stage.silent && overlap.stage.concurrent==1 && overlap.stageTick>=11*simulationHz);
            CHECK(lost.stage.silent && lost.stage.concurrent==1 && lost.stageTick==11*simulationHz);
            CHECK(interactionScene(overlap.stage).find("Mara_speaker")!=std::string::npos);
            CHECK(interactionScene(overlap.stage).find("Ivo_speaker")!=std::string::npos);
            CHECK(interactionScene(lost.stage).find("Mara_speaker")==std::string::npos);
            CHECK(interactionScene(lost.stage).find("Ivo_speaker")!=std::string::npos);
            auto withheld=select(7,0,178);
            CHECK([report.name isEqual:@"Mara"] && [report.turn[@"speaker"] isEqual:@"Nico"]);
            CHECK([report.turn[@"missed"] containsObject:report.name]);
            CHECK([report.before isEqual:report.after]);
            CHECK([blocked.after isEqual:report.after] && [blocked.vote isEqual:report.vote]);
            CHECK([report.ballot isEqual:@"round1"] && [select(3,0).ballot isEqual:@"initial"]);
            CHECK([select(8,0).ballot isEqual:@"final"]);
            CHECK(report.sight.visible==report.sight.samples && report.sight.samples>300);
            CHECK(std::abs(report.sight.centre().distance-2.44)<1e-12);
            CHECK(blocked.sight.visible==0 && blocked.sight.centre().hit==SightRay::divider);
            CHECK(half.sight.visible*2==half.sight.samples);
            int previous=report.sight.samples;
            for (int h=90;h<=178;++h) @autoreleasepool {
                auto choice=select(4,0,h);
                CHECK(choice.sight.visible<=previous);
                CHECK([choice.turn isEqual:report.turn]);
                previous=choice.sight.visible;
            }
            CHECK(std::abs(blocked.sight.centre().distance-1.265)<1e-12);
            CHECK(relay.sight.visible==relay.sight.samples && [relay.turn[@"heard"] containsObject:relay.name]);
            CHECK(withheld.sight.visible==withheld.sight.samples);
            CHECK([withheld.turn isEqual:relay.turn]);
            CHECK([withheld.event[@"action"] isEqual:@"notRequested"]);
            CHECK([withheld.after[@"recommendation"] isEqual:@"Garden"]);
            CHECK([relay.before[@"recommendation"] isEqual:@"Garden"]);
            CHECK([relay.after[@"recommendation"] isEqual:@"Atrium"]);
            CHECK([relay.before[@"probabilities"][@"garden_quiet"] doubleValue]>.79);
            CHECK([relay.after[@"probabilities"][@"garden_quiet"] doubleValue]<.08);
            CHECK([select(7,1).after isEqual:select(7,1).before]);
            // A third seat can partially obscure the speaker, and must be
            // clipped against the finite segment to the head.
            auto stage=report.stage;
            stage.seats[1].x=.15;
            const auto partial=interactionSight(stage,0);
            CHECK(partial.centre().hit==1 && partial.visible>0 && partial.visible<partial.samples);
            stage.seats[1].z=-2;
            CHECK(interactionSight(stage,0).visible==partial.samples);
            for (int t=1;t<=8;++t) for (int l=0;l<4;++l) for (int h:{0,142,178}) @autoreleasepool {
                auto m=select(t,l,h);
                CHECK(m.listener!=NSUInteger(m.stage.speaker));
                CHECK([m.turn[@"levels"][m.name] isKindOfClass:NSNumber.class]);
                NSDictionary *input=m.event[@"listeners"][m.name];
                CHECK(m.sight.visible==[input[@"visible"] intValue]);
                CHECK(m.sight.samples==[input[@"samples"] intValue]);
                CHECK([input[@"pathTimeMs"] doubleValue]>0);
                CHECK([NSJSONSerialization isValidJSONObject:[m recordFromEyes:YES]]);
                auto view=m.stage;
                view.observer=(int)m.listener;
                const auto bytes=interactionScene(view);
                CHECK(bytes==interactionScene(view));
                auto doc=Document::parse(bytes);
                validatePreview(doc);
                CHECK(doc.groups().size()==4 && sceneAssets(doc,{}).empty());
                CHECK((bytes.find("vxGridCut")!=std::string::npos)==(h>0));
                CHECK((bytes.find("trim_height")!=std::string::npos)==(h==142));
                CHECK(bytes.find(str(m.name)+"_head")==std::string::npos);
                CHECK(bytes.find(str(m.turn[@"speaker"])+"_head")!=std::string::npos);
            }
            auto parent=argc==3?ns(argv[2]):[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
            for (InteractionMoment *m in @[report,half,blocked,relay,withheld]) {
                for (bool eyes:{false,true}) {
                    auto file=[m saveIn:parent fromEyes:eyes];
                    auto dir=fs::path(str(file)).parent_path();
                    auto doc=Document::parse(readFile(str(file)));
                    CHECK(doc.groups().size()==(eyes?4:5));
                    CHECK(copyInDirectory(doc,dir,dir/"preview")==doc.serialize());
                    auto data=[NSData dataWithContentsOfFile:ns((dir/"interaction.json").string())];
                    NSDictionary *record=[NSJSONSerialization JSONObjectWithData:data options:0 error:&err];
                    CHECK([record[@"camera"] isEqual:eyes?m.name:@"overview"]);
                    CHECK([record[@"archive"][@"turn"][@"say"] isEqual:m.turn[@"say"]]);
                    CHECK([record[@"archive"][@"vote"] isEqual:m.vote]);
                    CHECK([record[@"turn"][@"action"] isEqual:m.event[@"action"]]);
                    NSData *log=[NSData dataWithContentsOfFile:ns((dir/"comparison.json").string())];
                    NSDictionary *run=[NSJSONSerialization JSONObjectWithData:log options:0 error:&err];
                    CHECK([run[@"branches"][@"both"][@"turns"][m.index][@"action"] isEqual:m.event[@"action"]]);
                    CHECK([run[@"settings"][@"dividerCm"] intValue]==m.stage.dividerCm);
                    CHECK([record[@"dividerTopCm"] intValue]==m.stage.dividerCm);
                    CHECK([record[@"directHeadVisibility"][@"visible"] intValue]==m.sight.visible);
                    CHECK(std::abs([record[@"directHeadVisibility"][@"distance"] doubleValue]-
                                   m.sight.centre().distance)<1e-12);
                    for (NSString *fact in m.after[@"probabilities"])
                        CHECK(std::abs([record[@"after"][@"probabilities"][fact] doubleValue]-
                                       [m.after[@"probabilities"][fact] doubleValue])<1e-15);
                    if (argc==3) std::cout<<str(file)<<'\n';
                }
            }
            if (argc==2) CHECK([NSFileManager.defaultManager removeItemAtPath:parent error:&err]);
            std::cout<<"Interaction replay passed, "<<report.sight.samples<<" rays per head\n";
        } catch (const std::exception &e) {
            std::cerr<<e.what()<<"\n";
            return 1;
        }
    }
}
