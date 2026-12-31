#pragma once
#import <Foundation/Foundation.h>
#import <CoreMedia/CoreMedia.h>
extern "C" {
extern NSString *const AVPlayerItemDidPlayToEndTimeNotification;
extern NSString *const AVPlayerItemFailedToPlayToEndTimeNotification;
}
enum : NSInteger {AVPlayerItemStatusUnknown=0,AVPlayerItemStatusReadyToPlay=1,AVPlayerItemStatusFailed=2};
enum : NSInteger {AVPlayerStatusFailed=2};
enum : NSInteger {AVPlayerTimeControlStatusPaused=0,AVPlayerTimeControlStatusWaitingToPlayAtSpecifiedRate=1,AVPlayerTimeControlStatusPlaying=2};
@interface AVPlayerItem : NSObject
+ (instancetype)playerItemWithURL:(NSURL*)url;
@property(readonly) NSInteger status;
@property(readonly) NSError *error;
@property(readonly) CMTime duration;
@end
@interface AVPlayer : NSObject
- (void)replaceCurrentItemWithPlayerItem:(AVPlayerItem*)item;
@property(readonly) AVPlayerItem* currentItem;
@property(readonly) NSInteger status;
@property(readonly) NSInteger timeControlStatus;
@property(readonly) NSError *error;
@property(readonly) CMTime currentTime;
@property float rate;
@property float volume;
- (void)pause;
- (void)seekToTime:(CMTime)time;
@end
