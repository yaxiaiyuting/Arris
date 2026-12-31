#pragma once
#import <Foundation/Foundation.h>
extern "C" {
extern NSString *const AVAudioSessionCategoryPlayback;
extern NSString *const AVAudioSessionInterruptionNotification;
extern NSString *const AVAudioSessionInterruptionTypeKey;
extern NSString *const AVAudioSessionInterruptionOptionKey;
extern NSString *const AVAudioSessionRouteChangeNotification;
extern NSString *const AVAudioSessionRouteChangeReasonKey;
}
enum : NSUInteger {
  AVAudioSessionInterruptionTypeBegan=1,
  AVAudioSessionInterruptionOptionShouldResume=1,
  AVAudioSessionRouteChangeReasonOldDeviceUnavailable=2,
  AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation=1
};
@interface AVAudioSession : NSObject
+ (instancetype)sharedInstance;
- (BOOL)setCategory:(NSString*)category error:(NSError**)err;
- (BOOL)setActive:(BOOL)flag error:(NSError**)err;
- (BOOL)setActive:(BOOL)flag withOptions:(NSUInteger)opts error:(NSError**)err;
@end
