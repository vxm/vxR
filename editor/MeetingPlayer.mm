#import "MeetingPlayer.h"
#import "MeetingAudio.h"
#import "StudioIO.h"
#import <AVFoundation/AVFoundation.h>
#include <atomic>
#include <memory>

using namespace studio;

@interface MeetingPlayer () <AVAudioPlayerDelegate>
@end

@implementation MeetingPlayer {
    dispatch_queue_t _queue;
    std::shared_ptr<std::atomic_bool> _cancel;
    InteractionComparison *_cached;
    voice::Perspective _view;
    voice::Cache _cache;
    voice::Mix _mix;
    NSString *_folder;
    AVAudioPlayer *_device;
    NSTimer *_timer;
}

- (instancetype)init {
    if (!(self=[super init])) return nil;
    _state=@"idle";
    _queue=dispatch_queue_create("vxRStudio.meeting.speech",DISPATCH_QUEUE_SERIAL);
    return self;
}

- (void)dealloc {
    if (_cancel) *_cancel=true;
    [_timer invalidate];
    _device.delegate=nil;
    [_device stop];
}

// The device sample cursor is the clock. The timer only repaints the UI.
// No callbacks, timers or UI delays are used to start individual utterances.
- (void)position {
    if (!_status || !_device) return;
    const double t=_device.currentTime;
    NSArray *active=_mix.active(t);
    // The source monitor shows captions. In a listening trial keep the
    // experimental words out of the display, even while voices overlap.
    NSString *message=_view.listener<0?[[active valueForKey:@"text"] componentsJoinedByString:@"\n"]:
        [NSString stringWithFormat:@"%@’s seat    ·    %@",_mix.report[@"listener"],
            _view.bypassDivider?@"Divider bypassed":@"Simulated sound paths"];
    _status(_state,message,
            t,[active valueForKey:@"speaker"]);
}

- (void)transition:(NSString *)state seconds:(double)t message:(NSString *)message {
    [_timer invalidate];
    _timer=nil;
    if (_folder) {
        try { voice::logEvent(_folder,state,t,message); }
        catch (const std::exception &e) { state=@"error"; message=ns(e.what()); }
    }
    _state=state;
    if ([state isEqual:@"playing"]) {
        __weak MeetingPlayer *weak=self;
        _timer=[NSTimer timerWithTimeInterval:1./30 repeats:YES block:^(NSTimer *){ [weak position]; }];
        [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
        [self position];
    } else if ([state isEqual:@"paused"]) {
        [self position];
    } else {
        _device.delegate=nil;
        [_device stop];
        _device=nil;
        if (_status) _status(state,message,t,@[]);
    }
}

- (AVAudioPlayer *)deviceForWave:(NSData *)wave error:(NSError **)error {
    return [[AVAudioPlayer alloc] initWithData:wave error:error];
}

- (void)startMixFromTurn:(NSUInteger)index {
    NSError *error=nil;
    _device=[self deviceForWave:_mix.wave error:&error];
    _device.delegate=self;
    // A short preroll tied to emission time gives both paths the same
    // starting sample, even for a lost turn or a delayed arrival.
    auto turn=[_cached turnAt:index branch:@"both"];
    const double start=std::max(0.,SimulationClock::seconds([turn[@"start"] longLongValue])-.15);
    _device.currentTime=start;
    if (![_device play]) {
        [self transition:@"error" seconds:0 message:error.localizedDescription ?: @"Audio output unavailable."];
        return;
    }
    [self transition:@"playing" seconds:start message:@""];
}

- (NSString *)voiceFolder {
    return ns((root()/"images/editor/interactions/voices").string());
}

// An empty override selects installed voices on the preparation queue.
- (voice::Source)sourceOverride { return {}; }

- (void)play:(InteractionComparison *)comparison log:(NSString *)log {
    [self play:comparison log:log listener:-1 bypassDivider:NO fromTurn:0];
}

- (void)play:(InteractionComparison *)comparison log:(NSString *)log
    listener:(NSInteger)seat bypassDivider:(BOOL)bypass fromTurn:(NSUInteger)index {
    [self stop];
    if (!comparison || !log.length || index>=comparison.trace.turns.count) return;
    voice::Perspective view{int(seat),bool(bypass)};
    if (_cached==comparison && view==_view && _mix.wave) {
        [self startMixFromTurn:index];
        return;
    }
    if (_cached!=comparison) { _cache={}; _cached=nil; }
    auto existing=_cache;
    _mix={};
    _folder=nil;
    NSString *parent=[self voiceFolder];
    auto source=[self sourceOverride];
    auto cancel=std::make_shared<std::atomic_bool>(false);
    _cancel=cancel;
    [self transition:@"preparing" seconds:0 message:existing.take?@"Preparing the listening perspective.":
        @"Fitting four local voices to the simulation clock."];
    __weak MeetingPlayer *weak=self;
    dispatch_async(_queue,^{
        @autoreleasepool {
            voice::Mix mix{};
            auto cache=existing;
            NSString *folder=nil,*failure=nil;
            try {
                folder=voice::prepare(comparison,log,parent,[cancel]{return cancel->load();},mix,source,view,&cache);
            } catch (const std::exception &e) {
                failure=ns(e.what());
            }
            dispatch_async(dispatch_get_main_queue(),^{
                MeetingPlayer *owner=weak;
                if (!owner || *cancel) {
                    // Cancellation can arrive between saving and publication.
                    if (folder) try { voice::logEvent(folder,@"cancelled",0.,@"Before playback"); }
                    catch (const std::exception &e) { NSLog(@"%s",e.what()); }
                    return;
                }
                owner->_cancel.reset();
                if (failure) {
                    [owner transition:@"error" seconds:0 message:failure];
                    return;
                }
                owner->_cached=comparison;
                owner->_cache=cache;
                owner->_view=view;
                owner->_mix=mix;
                owner->_folder=folder;
                [owner startMixFromTurn:index];
            });
        }
    });
}

- (void)togglePause {
    if ([_state isEqual:@"playing"]) {
        [_device pause];
        [self transition:@"paused" seconds:_device.currentTime message:@""];
    } else if ([_state isEqual:@"paused"]) {
        const double position=_device.currentTime;
        if ([_device play]) [self transition:@"playing" seconds:position message:@"Resumed"];
        else [self transition:@"error" seconds:position message:@"Could not resume audio."];
    }
}

- (void)stop {
    if (_cancel) { *_cancel=true; _cancel.reset(); }
    else if (!_device) return;
    [self transition:@"stopped" seconds:_device.currentTime message:@""];
}

- (void)audioPlayerDidFinishPlaying:(AVAudioPlayer *)player successfully:(BOOL)success {
    if (player!=_device) return;
    if (success) [self transition:@"finished" seconds:[_mix.report[@"frames"] doubleValue]/voice::sampleRate
                        message:[@"Saved " stringByAppendingString:[_folder stringByAppendingPathComponent:@"meeting.wav"]]];
    else [self transition:@"error" seconds:player.currentTime message:@"Playback ended unexpectedly."];
}

- (void)audioPlayerDecodeErrorDidOccur:(AVAudioPlayer *)player error:(NSError *)error {
    if (player==_device)
        [self transition:@"error" seconds:player.currentTime message:error.localizedDescription ?: @"Cannot decode meeting."];
}
@end
