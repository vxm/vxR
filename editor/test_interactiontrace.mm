#import "InteractionTrace.h"
#include <cstdio>

namespace {
bool verify(NSString *path) {
    NSError *error = nil;
    auto trace = [InteractionTrace read:path error:&error];
    if (!trace) {
        std::fprintf(stderr, "%s: %s\n", path.UTF8String, error.localizedDescription.UTF8String);
        return false;
    }
    if (![trace.names isEqual:@[@"Mara", @"Ivo", @"Bea", @"Nico"]] || trace.turns.count != 8 ||
        trace.requests.count != 8 || ![trace.turns[3][@"missed"] isEqual:@[@"Mara"]] ||
        ![trace.turns[6][@"cards"] isEqual:@[@"notice"]] ||
        ![trace.turns[6][@"updates"][0][@"status"] isEqual:@"added"] ||
        ![trace.title containsString:([trace.start[@"likely_first"] boolValue] ? @"Likely first" : @"Default")])
        return false;
    for (NSUInteger i = 0; i < 8; ++i)
        if (![trace.turns[i][@"request_id"] isEqual:trace.requests[i][@"request_id"]] ||
            ![trace.requests[i][@"observation"] length]) return false;
    return true;
}

bool testRejection(NSString *fixture, NSString *root) {
    auto files = NSFileManager.defaultManager;
    NSString *sample = [NSString stringWithContentsOfFile:fixture encoding:NSUTF8StringEncoding error:nil];
    NSArray *lines = [sample componentsSeparatedByString:@"\n"];
    auto paths = [NSMutableArray array];
    for (NSString *folder in @[@"20270101-002915-511464-beliefs-likely", @"20270101-002552-502458-beliefs"]) {
        auto dir = [root stringByAppendingPathComponent:folder];
        auto file = [dir stringByAppendingPathComponent:@"beliefs.jsonl"];
        if (![files createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil] ||
            ![sample writeToFile:file atomically:YES encoding:NSUTF8StringEncoding error:nil]) return false;
        [paths addObject:file];
    }
    if (![[InteractionTrace recentIn:root] isEqual:paths]) return false;
    NSString *path = paths.firstObject;
    auto rejects = [&](NSString *data) {
        if (![data writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil]) return false;
        NSError *error = nil;
        return ![InteractionTrace read:path error:&error] && error.localizedDescription.length > 0;
    };
    if (!rejects(@"[]") || !rejects([sample stringByAppendingString:@"{}"]) ||
        !rejects([[lines subarrayWithRange:NSMakeRange(0, 17)] componentsJoinedByString:@"\n"]) ||
        !rejects([@"x" stringByPaddingToLength:1024 * 1024 + 1 withString:@"x" startingAtIndex:0])) return false;
    for (NSArray *fault in @[@[@0, @"agents.Mara.position", @[@0,@12]],
                             @[@0, @"agents.Ivo.role", @[]], @[@0, @"sources.notice.reliability", @YES],
                             @[@0, @"facts.guests", @1], @[@0, @"sources.notice.claim", NSNull.null],
                             @[@1, @"observation", @{}], @[@1, @"request_id", @"unrelated"],
                             @[@2, @"speaker", @"../Mara"], @[@2, @"states.Bea.sources", @[@"unknown"]],
                             @[@2, @"states.Mara.probabilities.guests", @(-1)], @[@2, @"levels.Bea", @{}],
                             @[@2, @"updates", @[@1, @2, @3]], @[@2, @"heard", @[@"Ivo", @"Ivo"]],
                             @[@8, @"missed", @[]], @[@14, @"cards", @[@"tickets"]],
                             @[@17, @"votes.initial.Mara", @0], @[@17, @"unstable.final", @[@"stranger"]]]) {
        NSUInteger index = [fault[0] unsignedIntegerValue];
        NSMutableArray *changed = [lines mutableCopy];
        id record = [NSJSONSerialization JSONObjectWithData:[lines[index] dataUsingEncoding:NSUTF8StringEncoding]
                                                    options:NSJSONReadingMutableContainers error:nil];
        [record setValue:fault[2] forKeyPath:fault[1]];
        NSData *data = [NSJSONSerialization dataWithJSONObject:record options:0 error:nil];
        changed[index] = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
        if (!rejects([changed componentsJoinedByString:@"\n"])) {
            std::fprintf(stderr, "Failed to reject malformed %s\n", [fault[1] UTF8String]);
            return false;
        }
    }
    return true;
}
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc < 2) return 2;
        for (int i = 1; i < argc; ++i)
            if (!verify([NSString stringWithUTF8String:argv[i]])) return 1;
        NSString *root = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        bool passed = testRejection([NSString stringWithUTF8String:argv[1]], root);
        [NSFileManager.defaultManager removeItemAtPath:root error:nil];
        return passed ? 0 : 1;
    }
}
