#import "InteractionTrace.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr off_t maxBytes = 1024 * 1024;
struct Invalid { NSString *reason; };

void check(bool valid, NSString *reason = @"Invalid or inconsistent belief data") {
    if (!valid) throw Invalid{reason};
}

// Never read a FIFO or allocate according to an unchecked size. Ignore model
// sidecars and paths embedded in records.
NSString *contents(NSString *path) {
    check(path.length > 0, @"Choose a meeting log");
    struct File {
        int fd;
        ~File() { if (fd >= 0) close(fd); }
    } file{open(path.fileSystemRepresentation, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW)};
    struct stat st{};
    check(file.fd >= 0 && !fstat(file.fd, &st) && S_ISREG(st.st_mode) &&
          st.st_size > 0 && st.st_size <= maxBytes, @"Expected a regular meeting log up to 1 MiB");
    auto bytes = [NSMutableData dataWithLength:st.st_size];
    for (off_t pos = 0; pos < st.st_size;) {
        ssize_t n = read(file.fd, static_cast<char *>(bytes.mutableBytes) + pos, st.st_size - pos);
        if (n < 0 && errno == EINTR) continue;
        check(n > 0, @"Cannot read meeting log");
        pos += n;
    }
    const auto *begin = static_cast<const char *>(bytes.bytes);
    check(std::count(begin, begin + bytes.length, '\n') <= 128, @"Too many records");
    return [[NSString alloc] initWithData:bytes encoding:NSUTF8StringEncoding];
}

NSDictionary *object(id value, NSArray *keys = nil) {
    check([value isKindOfClass:NSDictionary.class]);
    NSDictionary *d = value;
    if (keys) {
        check(d.count == keys.count);
        for (NSString *key in keys) check(d[key] != nil);
    }
    return d;
}

NSArray *list(id value, NSUInteger limit) {
    check([value isKindOfClass:NSArray.class] && [value count] <= limit);
    return value;
}

NSArray *subset(id value, NSArray *allowed) {
    NSArray *items = list(value, allowed.count);
    for (id item in items) check([allowed containsObject:item]);
    check([NSSet setWithArray:items].count == items.count);
    return items;
}

NSString *text(id value, NSUInteger limit = 256) {
    check([value isKindOfClass:NSString.class] && [value length] > 0 && [value length] <= limit);
    return value;
}

bool boolean(id value) {
    return [value isKindOfClass:NSNumber.class] &&
           CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID();
}

double number(id value, double min = 0, double max = 1) {
    check([value isKindOfClass:NSNumber.class] && !boolean(value));
    double n = [value doubleValue];
    check(std::isfinite(n) && n >= min && n <= max);
    return n;
}

struct Reader {
    NSArray<NSString *> *lines;
    NSUInteger line = 0;
    NSArray *names = @[@"Mara", @"Ivo", @"Bea", @"Nico"];
    NSArray *facts = @[@"guests", @"garden_seats", @"atrium_seats", @"garden_quiet", @"atrium_quiet"];
    NSArray *sources = @[@"estimate", @"garden_plan", @"atrium_plan", @"walk",
                         @"tickets", @"chairs", @"soundcheck", @"notice"];
    NSArray *venues = @[@"Garden", @"Atrium"];
    NSArray *decisions = [venues arrayByAddingObject:@"Wait"];
    NSMutableArray<NSDictionary *> *turns = [NSMutableArray array], *requests = [NSMutableArray array];
    NSDictionary *start = nil, *end = nil;
    NSUInteger count = 0;
    bool excerpt = false;

    NSDictionary *next(NSString *event) {
        check(line < lines.count, @"Incomplete meeting");
        NSString *s = lines[line++];
        check(s.length && s.length <= 32768, @"Empty or oversized record");
        auto row = object([NSJSONSerialization JSONObjectWithData:[s dataUsingEncoding:NSUTF8StringEncoding]
                                                          options:0 error:nil]);
        check([row[@"event"] isEqual:event], @"Unexpected or incomplete meeting record");
        return row;
    }

    void states(id value) {
        auto all = object(value, names);
        for (NSString *name in names) {
            auto state = object(all[name]);
            check([decisions containsObject:state[@"recommendation"]]);
            subset(state[@"sources"], sources);
            auto p = object(state[@"probabilities"], facts);
            for (NSString *fact in facts) number(p[fact]);
        }
    }

    void header() {
        start = next(@"start");
        check(number(start[@"version"]) == 1 && [start[@"case"] isEqual:@"beliefs"],
              @"Unsupported meeting format");
        check(!start[@"likely_first"] || boolean(start[@"likely_first"]));
        text(start[@"goal"], 2048);
        number(start[@"threshold"]);
        number(start[@"hearing_threshold_db"], -200, 200);
        auto agents = object(start[@"agents"], names);
        NSArray *seats = @[@[@0, @1.3], @[@1.1, @0], @[@(-1.1), @0], @[@0, @(-1.3)]];
        for (NSUInteger i = 0; i < names.count; ++i) {
            auto agent = object(agents[names[i]]);
            text(agent[@"role"], 80);
            auto point = list(agent[@"position"], 2);
            check(point.count == 2);
            for (NSUInteger j = 0; j < 2; ++j)
                check(number(point[j], -2, 2) == [seats[i][j] doubleValue], @"Unsupported seating plan");
        }
        auto labels = object(start[@"facts"], facts);
        for (NSString *fact in facts) text(labels[fact]);
        auto cards = object(start[@"sources"], sources);
        for (NSString *key in sources) {
            auto source = object(cards[key]);
            text(source[@"claim"]);
            text(source[@"label"]);
            check([facts containsObject:source[@"fact"]] && boolean(source[@"supports"]));
            check(number(source[@"reliability"], 0.5) < 1);
        }
        check([start[@"masked"] isEqual:@{@"speaker":@"Nico", @"listener":@"Mara", @"turn":@4}]);
        check([start[@"relay"] isEqual:@{@"speaker":@"Bea", @"source":@"notice", @"turn":@7}]);
        states(start[@"states"]);
    }

    NSDictionary *ask(NSString *stage, NSString *name) {
        auto request = next(@"request");
        NSString *key = [NSString stringWithFormat:@"beliefs-%lu-%@", ++count, name];
        auto response = excerpt ? nil : next(@"response");
        for (NSDictionary *row in (excerpt ? @[request] : @[request, response]))
            check([row[@"request_id"] isEqual:key] && [row[@"speaker"] isEqual:name] &&
                  [row[@"stage"] isEqual:stage], @"Mismatched request and response");
        text(request[@"observation"], 8192);
        if ([stage isEqual:@"speak"]) [requests addObject:request];
        return response;
    }

    NSDictionary *ballot(NSString *stage) {
        auto votes = [NSMutableDictionary dictionary];
        for (NSString *name in names) {
            NSString *result = ask(stage, name)[@"result"];
            check([venues containsObject:result]);
            votes[name] = result;
        }
        auto row = next(@"ballot");
        check([row[@"stage"] isEqual:stage] && [row[@"votes"] isEqual:votes]);
        return @{@"votes":votes, @"unstable":subset(row[@"unstable"], names)};
    }

    void speech(NSUInteger i) {
        NSString *name = names[i % 4];
        NSDictionary *previous = (i ? turns.lastObject : start)[@"states"];
        auto response = ask(@"speak", name);
        auto request = requests.lastObject;
        if (!excerpt || request[@"state"]) check([request[@"state"] isEqual:previous[name]]);
        if (!excerpt || request[@"options"]) check(request[@"options"] == NSNull.null);
        double last = 0;
        for (id t in list(excerpt && !request[@"context_turns"] ? @[] : request[@"context_turns"], i)) {
            last = number(t, last + 1, i);
            check(std::floor(last) == last);
            auto past = turns[NSUInteger(last) - 1];
            check([past[@"speaker"] isEqual:name] || [past[@"heard"] containsObject:name]);
        }
        auto row = next(@"speech");
        check(number(row[@"turn"], 1, 8) == i + 1 && number(row[@"round"], 1, 2) == 1 + i / 4 &&
              [row[@"speaker"] isEqual:name] && [row[@"request_id"] isEqual:request[@"request_id"]] &&
              (excerpt || [row[@"say"] isEqual:response[@"result"]]));
        text(row[@"say"], 4096);
        NSDictionary *diagnostic = excerpt && !row[@"diagnostic"] ? @{} : object(row[@"diagnostic"]);
        check(excerpt || [diagnostic isEqual:response[@"diagnostic"]]);
        for (NSString *key in @[@"model", @"stop"]) if (diagnostic[key]) text(diagnostic[key]);
        for (NSString *key in @[@"input_tokens", @"generated_tokens"])
            if (diagnostic[key]) number(diagnostic[key], 0, 1000000);
        if (diagnostic[@"copy_guard_steps"])
            for (id step in list(diagnostic[@"copy_guard_steps"], 1024)) number(step, 0, 1000000);
        listenersFor(row, request, previous, i);
        [turns addObject:row];
    }

    void listenersFor(NSDictionary *row, NSDictionary *request, NSDictionary *previous, NSUInteger i) {
        states(row[@"states"]);
        NSString *name = row[@"speaker"];
        check([row[@"states"][name] isEqual:previous[name]]);
        NSMutableArray *listeners = [names mutableCopy];
        [listeners removeObject:name];
        auto levels = object(row[@"levels"], listeners);
        auto heard = subset(row[@"heard"], listeners), missed = subset(row[@"missed"], listeners);
        NSArray *cards = i < 4 ? @[sources[i + 4]] : i == 6 ? @[@"notice"] : @[];
        check([row[@"cards"] isEqual:cards]);
        if (!excerpt || request[@"cards"]) check([request[@"cards"] isEqual:cards]);
        if (!cards.count) check([previous isEqual:row[@"states"]]);
        auto changes = list(row[@"updates"], 3);
        check(changes.count == cards.count * listeners.count);
        NSUInteger index = 0;
        for (NSString *listener in listeners) {
            bool audible = number(levels[listener], -200, 200) >= [start[@"hearing_threshold_db"] doubleValue];
            check([heard containsObject:listener] == audible && [missed containsObject:listener] != audible);
            for (NSString *key in cards) {
                auto change = object(changes[index++]);
                NSString *fact = start[@"sources"][key][@"fact"];
                NSDictionary *before = previous[listener], *after = row[@"states"][listener];
                bool known = [before[@"sources"] containsObject:key];
                NSString *status = !audible ? @"missed" : known ? @"duplicate" : @"added";
                if (!audible || known) check([before isEqual:after]);
                else check([after[@"sources"] isEqual:[before[@"sources"] arrayByAddingObject:key]]);
                check([change[@"agent"] isEqual:listener] && [change[@"source"] isEqual:key] &&
                      [change[@"status"] isEqual:status] && [previous[name][@"sources"] containsObject:key] &&
                      number(change[@"before"]) == [before[@"probabilities"][fact] doubleValue] &&
                      number(change[@"after"]) == [after[@"probabilities"][fact] doubleValue]);
            }
        }
    }

    void parse(NSString *path) {
        NSString *body = contents(path);
        check(body != nil, @"Expected a UTF-8 meeting log");
        lines = [body componentsSeparatedByString:@"\n"];
        // The bundled excerpt preserves all speech and observations, but omits
        // response and ballot side records. Full logs must have all 116 events.
        excerpt = lines.count - (lines.lastObject.length == 0) == 18;
        header();
        if (excerpt) {
            for (NSUInteger i = 0; i < 8; ++i) {
                count = i + (i < 4 ? 4 : 8);
                speech(i);
            }
            end = next(@"end");
            NSArray *stages = @[@"initial", @"round1", @"final", @"evidence_only", @"initial_with_chat"];
            auto votes = object(end[@"votes"], stages), unstable = object(end[@"unstable"], stages);
            for (NSString *stage in stages) {
                auto decisions = object(votes[stage], names);
                for (NSString *name in names) check([venues containsObject:decisions[name]]);
                subset(unstable[stage], names);
            }
            return;
        }
        auto outcomes = [NSMutableDictionary dictionary];
        outcomes[@"initial"] = ballot(@"initial");
        for (NSUInteger i = 0; i < 8; ++i) {
            speech(i);
            if (i == 3) outcomes[@"round1"] = ballot(@"round1");
        }
        for (NSString *stage in @[@"final", @"evidence_only", @"initial_with_chat"])
            outcomes[stage] = ballot(stage);
        auto probes = [NSMutableDictionary dictionary], controls = [NSMutableDictionary dictionary];
        for (NSString *key in sources) {
            auto row = next(@"omit");
            check([row[@"source"] isEqual:key]);
            states(row[@"states"]);
            auto choices = [NSMutableDictionary dictionary];
            for (NSString *name in names) choices[name] = row[@"states"][name][@"recommendation"];
            controls[key] = choices;
            if ([@[@"chairs", @"soundcheck", @"notice"] containsObject:key])
                probes[key] = ballot([@"without_" stringByAppendingString:key]);
        }
        auto weaker = next(@"weaken");
        check([weaker[@"source"] isEqual:@"notice"]);
        states(weaker[@"states"]);
        probes[@"weaker_notice"] = ballot(@"weaker_notice");
        end = next(@"end");
        check(line == lines.count || (line + 1 == lines.count && !lines.lastObject.length),
              @"Unexpected records after completion");
        check(number(end[@"requests"], 0, 100) == count);
        number(end[@"peak_mib"], 0, 1e9);
        number(end[@"elapsed_ms"], 0, 1e12);
        auto votes = object(end[@"votes"], outcomes.allKeys), unstable = object(end[@"unstable"], outcomes.allKeys);
        for (NSString *stage in outcomes)
            check([votes[stage] isEqual:outcomes[stage][@"votes"]] &&
                  [unstable[stage] isEqual:outcomes[stage][@"unstable"]]);
        check([end[@"controls"] isEqual:controls] && [end[@"probes"] isEqual:probes]);
    }
};
} // namespace

@implementation InteractionTrace
+ (instancetype)read:(NSString *)path error:(NSError **)error {
    Reader reader;
    try {
        reader.parse(path);
        auto trace = [InteractionTrace new];
        trace->_path = [path copy];
        trace->_names = reader.names;
        trace->_start = reader.start;
        trace->_end = reader.end;
        trace->_turns = [reader.turns copy];
        trace->_requests = [reader.requests copy];
        NSString *condition = [reader.start[@"likely_first"] boolValue] ? @"Likely first" : @"Default";
        NSString *folder = path.stringByDeletingLastPathComponent.lastPathComponent;
        NSString *stamp = reader.excerpt ? @"Meeting excerpt" : folder;
        if ([folder rangeOfString:@"^[0-9]{8}-[0-9]{6}" options:NSRegularExpressionSearch].location == 0)
            stamp = [NSString stringWithFormat:@"%@-%@-%@  %@:%@:%@", [folder substringToIndex:4],
                     [folder substringWithRange:NSMakeRange(4,2)], [folder substringWithRange:NSMakeRange(6,2)],
                     [folder substringWithRange:NSMakeRange(9,2)], [folder substringWithRange:NSMakeRange(11,2)],
                     [folder substringWithRange:NSMakeRange(13,2)]];
        trace->_title = [NSString stringWithFormat:@"%@  ·  %@", condition, stamp];
        return trace;
    } catch (const Invalid &invalid) {
        NSString *message = reader.line ? [NSString stringWithFormat:@"%@ (record %lu)", invalid.reason, reader.line]
                                        : invalid.reason;
        if (error) *error = [NSError errorWithDomain:@"Studio.InteractionTrace" code:1
                                           userInfo:@{NSLocalizedDescriptionKey:message}];
        return nil;
    }
}

+ (NSArray<NSString *> *)recentIn:(NSString *)base {
    auto paths = [NSMutableArray array];
    auto manager = NSFileManager.defaultManager;
    auto folders = [manager contentsOfDirectoryAtPath:base error:nil];
    for (NSString *folder in [folders sortedArrayUsingSelector:@selector(compare:)].reverseObjectEnumerator) {
        if (![folder containsString:@"beliefs"] || [folder hasPrefix:@"."]) continue;
        auto dir = [base stringByAppendingPathComponent:folder];
        auto path = [dir stringByAppendingPathComponent:@"beliefs.jsonl"];
        struct stat st{};
        if (lstat(dir.fileSystemRepresentation, &st) || !S_ISDIR(st.st_mode) ||
            lstat(path.fileSystemRepresentation, &st) || !S_ISREG(st.st_mode) ||
            st.st_size <= 0 || st.st_size > maxBytes) continue;
        [paths addObject:path];
        if (paths.count == 64) break;
    }
    return [paths copy];
}
@end
