#import "MeetingPlayer.h"
#import "MeetingAudio.h"
#import "StudioIO.h"
#import <AVFoundation/AVFoundation.h>
#include <iostream>

using namespace studio;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

// No audio device is opened. These are the only messages the transport
// sends to the device, including when real voice synthesis is requested.
@interface Cursor : NSObject
@property(nonatomic,weak) id<AVAudioPlayerDelegate> delegate;
@property(nonatomic) double currentTime;
@property(nonatomic) BOOL playing;
@end
@implementation Cursor
- (BOOL)play { _playing=YES; return YES; }
- (void)pause { _playing=NO; }
- (void)stop { _playing=NO; _currentTime=0; }
@end

@interface MeetingPlayer (Testing)
- (void)position;
@end

@interface SilentPlayer : MeetingPlayer
@property(nonatomic) Cursor *cursor;
@property(nonatomic,copy) NSString *folder;
@property(nonatomic) BOOL synthesize;
@property(nonatomic) int devices;
@end
@implementation SilentPlayer
- (NSString *)voiceFolder { return _folder; }
- (AVAudioPlayer *)deviceForWave:(NSData *)data error:(NSError **)error {
    if (data.length<=44) return nil;
    ++_devices;
    _cursor=[Cursor new];
    return (AVAudioPlayer *)_cursor;
}
- (voice::Source)sourceOverride {
    if (_synthesize) return {};
    return [](int seat,NSString *,int n) {
        return voice::Speech{[@(seat) stringValue],.5,std::vector<double>(n,.2)};
    };
}
@end

int main(int argc,char **argv) {
    @autoreleasepool {
        try {
            CHECK(argc==2 || argc==3);
            auto trace=[InteractionTrace read:ns(argv[1]) error:nil];
            CHECK(trace);
            InteractionSettings s{142,0,true,true,{600,250,500,1000},ConversationMode::repair,{1200,3000,99500042}};
            auto run=[[InteractionComparison alloc] initWithTrace:trace settings:s];
            auto player=[SilentPlayer new];
            player.synthesize=argc==3;
            player.folder=argc==3?ns(argv[2]):[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
            auto file=[run saveLogIn:player.folder];
            __block NSArray *speakers=nil;
            __block NSString *last=nil;
            __block double seconds=-1;
            player.status=^(NSString *,NSString *msg,double time,NSArray *active){
                seconds=time;
                speakers=active;
                last=msg;
            };
            [player play:run log:file];
            CHECK([player.state isEqual:@"preparing"]);
            [player stop];
            CHECK([player.state isEqual:@"stopped"]);
            [player play:run log:file];
            auto ready=^{
                auto deadline=[NSDate dateWithTimeIntervalSinceNow:45];
                while ([player.state isEqual:@"preparing"] && deadline.timeIntervalSinceNow>0)
                    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.02]];
                if ([player.state isEqual:@"error"]) throw std::runtime_error(str(last));
            };
            ready();
            CHECK([player.state isEqual:@"playing"] && player.cursor.playing);
            CHECK([speakers isEqual:@[@"Mara"]]);
            auto turn=[run turnAt:7 branch:@"both"];
            CHECK(turn[@"pauseStart"]!=NSNull.null);
            auto position=[&](NSString *key){
                player.cursor.currentTime=SimulationClock::seconds([turn[key] longLongValue]);
                [player position];
            };
            player.cursor.currentTime=2.15;
            [player position];
            CHECK(!speakers.count);
            position(@"start");
            CHECK(speakers.count==2 && [speakers containsObject:@"Nico"] && [speakers containsObject:@"Bea"]);
            [player togglePause];
            CHECK(!player.cursor.playing && [player.state isEqual:@"paused"] && speakers.count==2);
            auto cursor=player.cursor;
            double at=seconds;
            [player togglePause];
            CHECK(cursor.playing && player.cursor==cursor && seconds==at);
            position(@"pauseStart");
            CHECK([speakers isEqual:@[@"Bea"]]);
            position(@"resume");
            CHECK([speakers isEqual:@[@"Nico"]]);
            [player stop];
            CHECK(!cursor.playing && [player.state isEqual:@"stopped"]);
            [player play:run log:file]; // replay the prepared mix immediately
            CHECK([player.state isEqual:@"playing"] && player.cursor!=cursor && seconds==0.);
            [player.cursor.delegate audioPlayerDidFinishPlaying:(AVAudioPlayer *)player.cursor successfully:YES];
            CHECK([player.state isEqual:@"finished"] && !speakers.count);
            CHECK(std::abs(seconds-SimulationClock::seconds([turn[@"end"] longLongValue]))<1e-12);
            CHECK([last hasPrefix:@"Saved "] && player.devices==2);
            auto audio=[last substringFromIndex:6];
            auto log=[audio.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"transport.jsonl"];
            auto lines=[[NSString stringWithContentsOfFile:log encoding:NSUTF8StringEncoding error:nil] componentsSeparatedByString:@"\n"];
            NSArray *events=@[@"preparing",@"ready",@"playing",@"paused",@"playing",@"stopped",@"playing",@"finished"];
            CHECK(lines.count==events.count+1);
            for (NSUInteger i=0;i<events.count;++i) {
                NSDictionary *row=[NSJSONSerialization JSONObjectWithData:[lines[i] dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
                CHECK([row[@"event"] isEqual:events[i]]);
                if (i==3 || i==4) CHECK([row[@"frame"] longLongValue]==std::llround(at*voice::sampleRate));
            }
            // Switch paths without changing the simulation, hearing seat
            // or start point. The caption must not leak the spoken words.
            const double cue=SimulationClock::seconds([[run turnAt:6 branch:@"both"][@"start"] longLongValue])-.15;
            for (BOOL bypass:{NO,YES}) {
                [player play:run log:file listener:0 bypassDivider:bypass fromTurn:6];
                ready();
                CHECK(std::abs(seconds-cue)<1e-9 && player.cursor.playing);
                position(@"start");
                CHECK([speakers isEqual:@[@"Bea"]]); // Nico's words still in flight
                CHECK([last containsString:@"Mara"] && ![last containsString:@"drilling"]);
                CHECK([last containsString:@"bypassed"]==bypass);
                player.cursor.currentTime+=.010;
                [player position];
                CHECK(speakers.count==2);
                [player stop];
            }
            [player play:run log:file listener:3 bypassDivider:NO fromTurn:0];
            ready();
            CHECK([last containsString:@"Nico"] && ![speakers count]);
            position(@"start");
            CHECK([speakers containsObject:@"Nico"]); // self voice has zero lag
            [player stop];
            std::cout<<"Playback, path switching, arrival timing, listener privacy and logs passed\n";
            if (player.synthesize) std::cout<<str(audio)<<'\n';
            else [NSFileManager.defaultManager removeItemAtPath:player.folder error:nil];
        } catch (const std::exception &e) {
            std::cerr<<e.what()<<'\n';
            return 1;
        }
    }
}
