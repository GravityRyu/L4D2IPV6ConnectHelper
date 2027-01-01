#import <Cocoa/Cocoa.h>

@interface AppDelegate : NSObject <NSApplicationDelegate>
- (instancetype)initWithDefaults:(NSUserDefaults *)defaults;
@property (nonatomic, readonly) NSWindow *window;
@end
