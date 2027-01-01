#pragma once
#import <Foundation/Foundation.h>

// Immutable replay of a completed version 1 belief meeting. No model or seat
// image is needed. turns[i] and requests[i] refer to the same speech.
@interface InteractionTrace : NSObject
@property(nonatomic, readonly) NSString *path, *title;
@property(nonatomic, readonly) NSArray<NSString *> *names;
@property(nonatomic, readonly) NSDictionary *start, *end;
@property(nonatomic, readonly) NSArray<NSDictionary *> *turns, *requests;
+ (instancetype)read:(NSString *)path error:(NSError **)error;
+ (NSArray<NSString *> *)recentIn:(NSString *)base;
@end
