#pragma once
#import "StudioIO.h"
#include "ABMaterial.h"
#include <memory>

namespace studio {
struct ABPixels;
struct SweepRange {
    double from=0, to=0;
    NSUInteger count=0; // Zero keeps the single comparison workflow.
};

struct ABProgress {
    int leg=0, count=0;
    double percent=0;
    bool active=false, exporting=false;
    NSString *label=nil,*name=nil;
};

// The pin has no connection to the editor's live undo stack.
struct ABTrial {
    Document scene;
    std::filesystem::path source, directory;
    ABMaterial material{};
    double roughness=0;
    bool local=true;
    bool liveView=true;
    bool checkpointing=true;
    NSString *prediction=@"";
    NSArray *marks=@[];
    NSDictionary *inputs=nil;

    static ABTrial pin(const Document &,const std::filesystem::path &,const std::vector<size_t> &);
    static ABTrial open(const std::filesystem::path &recipe);
    // The queue stores this recipe fingerprint before the first leg starts.
    std::string prepareQueued();
    static ABTrial openQueued(const std::filesystem::path &recipe,const std::string &expectedDigest);
    // Keep the pin, asset fingerprints and marks, never the output directory
    // or authorization to resume its original queued recipe.
    void detachOutputs() { directory.clear(); queuedDigest_.clear(); }
    const std::string &queuedDigest() const { return queuedDigest_; }
    void setUHD(bool enabled);
    bool uhd() const { return uhd_; }
    int width() const { return uhd_ ? 3840 : 640; }
    int height() const { return uhd_ ? 2160 : 360; }
    void saveMarks(NSArray *points,const ABPixels *displayed=nullptr);
    ABProgress progress() const;
    bool stopRequested() const;
    void requestStop() const;
    bool paused() const;
    bool interrupted() const;
    void requestPause() const;
    void verifyPause() const;
    void verifyInputs() const;
    void verifySnapshots() const;
    void prepare();
    double verifyResults(NSString **baselineHash=nullptr) const; // Full-frame linear RGB64 RMSE against A.
    NSDictionary *times() const;
    NSString *png(const char *leg) const;
    Document variant(double value) const;
private:
    void prepare(bool queued);
    std::string queuedDigest_;
    bool uhd_=false;
};
}

// run:progress: blocks its calling thread. Both the UI worker and headless replay
// use the same ordered legs, controls and validation.
@interface ABRunner : NSObject
@property(nonatomic) BOOL automaticRecovery;
// An opt-in optimization for sweeps. Only identical pinned controls qualify.
- (BOOL)useControlsFrom:(const studio::ABTrial &)source forTrial:(const studio::ABTrial &)trial;
- (void)run:(studio::ABTrial &)trial progress:(void (^)(NSString *status,BOOL baselineReady))progress;
- (void)startPrepared:(studio::ABTrial &)trial progress:(void (^)(NSString *status,BOOL baselineReady))progress;
- (void)resume:(studio::ABTrial &)trial progress:(void (^)(NSString *status,BOOL baselineReady))progress;
- (void)pause;
- (void)cancel;
@end
