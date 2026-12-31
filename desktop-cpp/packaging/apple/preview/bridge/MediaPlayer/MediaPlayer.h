#pragma once
#import <Foundation/Foundation.h>
typedef NSInteger MPRemoteCommandHandlerStatus;
enum : NSInteger {MPRemoteCommandHandlerStatusSuccess=0,MPRemoteCommandHandlerStatusCommandFailed=200};
enum : NSInteger {MPNowPlayingPlaybackStatePlaying=1, MPNowPlayingPlaybackStatePaused=2, MPNowPlayingPlaybackStateStopped=3};
extern "C" {
extern NSString *const MPMediaItemPropertyTitle;
extern NSString *const MPMediaItemPropertyArtist;
extern NSString *const MPMediaItemPropertyAlbumTitle;
extern NSString *const MPMediaItemPropertyPlaybackDuration;
extern NSString *const MPNowPlayingInfoPropertyElapsedPlaybackTime;
extern NSString *const MPNowPlayingInfoPropertyPlaybackRate;
}
@interface MPRemoteCommandEvent : NSObject
@end
@interface MPChangePlaybackPositionCommandEvent : MPRemoteCommandEvent
@property(readonly) NSTimeInterval positionTime;
@end
@interface MPRemoteCommand : NSObject
- (id)addTargetWithHandler:(MPRemoteCommandHandlerStatus (^)(MPRemoteCommandEvent*))handler;
- (void)removeTarget:(id)token;
@property BOOL enabled;
@end
@interface MPRemoteCommandCenter : NSObject
+ (instancetype)sharedCommandCenter;
@property(readonly) MPRemoteCommand *playCommand;
@property(readonly) MPRemoteCommand *pauseCommand;
@property(readonly) MPRemoteCommand *togglePlayPauseCommand;
@property(readonly) MPRemoteCommand *nextTrackCommand;
@property(readonly) MPRemoteCommand *previousTrackCommand;
@property(readonly) MPRemoteCommand *stopCommand;
@property(readonly) MPRemoteCommand *changePlaybackPositionCommand;
@end
@interface MPNowPlayingInfoCenter : NSObject
+ (instancetype)defaultCenter;
@property(copy) NSDictionary *nowPlayingInfo;
@property NSInteger playbackState;
@end
