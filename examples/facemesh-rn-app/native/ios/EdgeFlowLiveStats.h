// Snapshot of the M11 device-prototype live camera metrics.
// Shared between the camera view (writer, native process queue) and the
// React Native module (reader, JS polling) without putting frames on the JS bridge.
#ifdef __OBJC__
#import <Foundation/Foundation.h>

NSDictionary *EdgeFlowLiveStatsSnapshot(void);
void EdgeFlowLiveStatsReset(void);
#endif
