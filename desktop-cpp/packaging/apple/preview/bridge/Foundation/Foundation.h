#pragma once
#import <objc/objc.h>
#include <stdint.h>
typedef long NSInteger;
typedef unsigned long NSUInteger;
typedef double NSTimeInterval;
@class NSString, NSNumber, NSError, NSNotificationCenter, NSNotification, NSOperationQueue, NSDictionary, NSMutableDictionary, NSURL;
__attribute__((objc_root_class))
@interface NSObject
+ (instancetype)alloc;
+ (instancetype)new;
- (instancetype)init;
- (id)copy;
+ (Class)class;
- (BOOL)isKindOfClass:(Class)cls;
@end
@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char*)p;
@property(readonly) const char *UTF8String;
@end
@interface NSNumber : NSObject
+ (instancetype)numberWithDouble:(double)d;
+ (instancetype)numberWithLong:(long)l;
+ (instancetype)numberWithLongLong:(long long)l;
+ (instancetype)numberWithInt:(int)i;
- (NSUInteger)unsignedIntegerValue;
@end
@interface NSURL : NSObject
+ (instancetype)URLWithString:(NSString*)s;
@end
@interface NSDictionary : NSObject
- (id)objectForKeyedSubscript:(id)key;
@end
@interface NSMutableDictionary : NSDictionary
+ (instancetype)dictionary;
- (void)setObject:(id)obj forKeyedSubscript:(id)key;
- (void)removeObjectForKey:(id)key;
@end
@interface NSOperationQueue : NSObject
+ (instancetype)mainQueue;
@end
@interface NSNotification : NSObject
@property(readonly) NSDictionary* userInfo;
@property(readonly) id object;
@end
@interface NSNotificationCenter : NSObject
+ (instancetype)defaultCenter;
- (id)addObserverForName:(NSString*)name object:(id)source queue:(NSOperationQueue*)queue usingBlock:(void (^)(NSNotification*))block;
- (void)removeObserver:(id)tok;
@end
@interface NSError : NSObject
@property(readonly) NSString* localizedDescription;
@end
