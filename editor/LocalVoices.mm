#import "MeetingAudio.h"
#import <AVFoundation/AVFoundation.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <memory>
#include <stdexcept>

namespace studio::voice {
namespace {
using Voice=AVSpeechSynthesisVoice;

// Select installed system voices by name. Never choose the same voice
// twice, even if both compact and premium variants are installed.
NSArray<Voice *> *cast() {
    auto installed=AVSpeechSynthesisVoice.speechVoices;
    auto picked=[NSMutableArray<Voice *> array];
    auto names=[NSMutableSet set];
    for (NSArray *preferences in @[@[@"Samantha",@"Karen",@"Moira",@"Ava",@"Flo"],
                                  @[@"Daniel",@"Alex",@"Oliver",@"Reed"],
                                  @[@"Tessa",@"Moira",@"Karen",@"Serena",@"Shelley"],
                                  @[@"Rishi",@"Tom",@"Fred",@"Eddy"]]) {
        Voice *best=nil;
        for (NSString *name in preferences) {
            if ([names containsObject:name]) continue;
            for (Voice *v in installed)
                if ([v.name isEqual:name] && [v.language hasPrefix:@"en-"] && (!best || v.quality>best.quality))
                    best=v;
            if (best) break;
        }
        if (!best) throw std::runtime_error("Four local English voices are required. Check macOS Spoken Content voices.");
        [picked addObject:best];
        [names addObject:best.name];
    }
    return [picked copy];
}

struct Capture {
    std::atomic_bool done{false};
    std::vector<float> samples;
    double hz=0;
    bool failed=false;
};

// AVSpeechSynthesizer delivers a serial stream of buffers terminated by
// an empty buffer. The callback retains its storage even after cancellation.
std::vector<double> speak(Voice *voice,NSString *line,float rate,const Cancel &cancel) {
    auto speech=[AVSpeechSynthesizer new];
    auto utterance=[AVSpeechUtterance speechUtteranceWithString:line];
    utterance.voice=voice;
    utterance.rate=rate;
    auto capture=std::make_shared<Capture>();
    [speech writeUtterance:utterance toBufferCallback:^(AVAudioBuffer *buffer) {
        if (capture->done) return;
        auto pcm=[buffer isKindOfClass:AVAudioPCMBuffer.class]?(AVAudioPCMBuffer *)buffer:nil;
        if (!pcm || !pcm.frameLength) { capture->done=true; return; }
        double hz=pcm.format.sampleRate;
        if (pcm.format.channelCount!=1 || !pcm.floatChannelData || hz<8000 || hz>96000 ||
            (capture->hz && capture->hz!=hz) || capture->samples.size()+pcm.frameLength>hz*12) {
            capture->failed=true;
            capture->done=true;
            return;
        }
        capture->hz=hz;
        const float *data=pcm.floatChannelData[0];
        capture->samples.insert(capture->samples.end(),data,data+pcm.frameLength);
    }];
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(12);
    while (!capture->done) {
        if (cancel() || std::chrono::steady_clock::now()>=deadline) {
            [speech stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
            throw std::runtime_error(cancel()?"Voice preparation cancelled.":"Local speech timed out. Check installed macOS voices.");
        }
        // A dispatch worker need not have any run-loop sources. In that
        // case runMode returns immediately, so sleep between polls.
        if (![NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode
                                    beforeDate:[NSDate dateWithTimeIntervalSinceNow:.01]])
            [NSThread sleepForTimeInterval:.01];
    }
    if (capture->failed || capture->samples.empty())
        throw std::runtime_error("Local speech produced no usable mono audio.");
    auto input=[[AVAudioFormat alloc] initStandardFormatWithSampleRate:capture->hz channels:1];
    auto output=[[AVAudioFormat alloc] initStandardFormatWithSampleRate:sampleRate channels:1];
    auto src=[[AVAudioPCMBuffer alloc] initWithPCMFormat:input frameCapacity:AVAudioFrameCount(capture->samples.size())];
    auto dst=[[AVAudioPCMBuffer alloc] initWithPCMFormat:output frameCapacity:12*sampleRate+4096];
    auto converter=[[AVAudioConverter alloc] initFromFormat:input toFormat:output];
    if (!src || !dst || !converter) throw std::runtime_error("Cannot create a speech sample converter.");
    converter.sampleRateConverterQuality=AVAudioQualityMax;
    src.frameLength=src.frameCapacity;
    std::copy(capture->samples.begin(),capture->samples.end(),src.floatChannelData[0]);
    __block bool delivered=false;
    NSError *error=nil;
    auto status=[converter convertToBuffer:dst error:&error withInputFromBlock:
        ^AVAudioBuffer *(AVAudioPacketCount,AVAudioConverterInputStatus *state) {
            if (delivered) { *state=AVAudioConverterInputStatus_EndOfStream; return nil; }
            delivered=true;
            *state=AVAudioConverterInputStatus_HaveData;
            return src;
        }];
    if (status==AVAudioConverterOutputStatus_Error || !dst.frameLength)
        throw std::runtime_error("Could not convert the local speech to 24 kHz.");
    const float *x=dst.floatChannelData[0];
    int start=0, end=int(dst.frameLength);
    // Leave 4 ms of quiet on either side, inside the click-suppression fade.
    while (start<end && std::abs(x[start])<.001f) ++start;
    while (end>start && std::abs(x[end-1])<.001f) --end;
    if (start==end) throw std::runtime_error("The selected voice returned silence.");
    return {x+std::max(0,start-96),x+std::min(int(dst.frameLength),end+96)};
}
}

Source localVoices(const Cancel &cancel) {
    NSArray *voices=cast();
    return [voices,cancel](int seat,NSString *line,int frames) -> Speech {
        if (cancel()) throw std::runtime_error("Voice preparation cancelled.");
        Voice *voice=voices[seat];
        float rate=AVSpeechUtteranceDefaultSpeechRate;
        auto x=speak(voice,line,rate,cancel);
        // First ask the synthesizer to adjust its natural delivery. Use
        // waveform fitting only for the remaining difference in duration.
        const double ratio=double(x.size())/frames;
        if ((ratio<.86 || ratio>1.16) && !cancel()) {
            float adjusted=float(std::clamp(rate+.20*std::log(ratio),.37,.65));
            auto alternative=speak(voice,line,adjusted,cancel);
            if (std::abs(std::log(double(alternative.size())/frames))<std::abs(std::log(ratio))) {
                x=std::move(alternative);
                rate=adjusted;
            }
        }
        if (cancel()) throw std::runtime_error("Voice preparation cancelled.");
        return {voice.identifier,rate,std::move(x)};
    };
}
} // namespace studio::voice
