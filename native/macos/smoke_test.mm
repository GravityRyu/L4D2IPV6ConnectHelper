#import "AppDelegate.h"

// Render only the test window's own content, without activating it on the desktop.
static void snapshot(NSView *view, NSString *file) {
    [view layoutSubtreeIfNeeded];
    NSBitmapImageRep *image = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:image];
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:image];
    [NSColor.windowBackgroundColor setFill];
    NSRectFillUsingOperation(NSMakeRect(0, 0, image.pixelsWide, image.pixelsHigh),
                             NSCompositingOperationDestinationOver);
    [NSGraphicsContext restoreGraphicsState];
    NSData *png = [image representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    if (![png writeToFile:file atomically:YES])
        exit(1);
}

static void click(NSButton *button) {
    [button performClick:nil];
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:5];
    while (!button.enabled && deadline.timeIntervalSinceNow > 0)
        [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
}

int main(int argc, char **argv) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        AppDelegate *app = [AppDelegate new];
        NSTextField *server = [app valueForKey:@"server"];
        NSTextField *localPort = [app valueForKey:@"localPort"];
        NSTextField *remotePort = [app valueForKey:@"remotePort"];
        NSPopUpButton *local4 = [app valueForKey:@"local4"];
        NSPopUpButton *local6 = [app valueForKey:@"local6"];
        NSButton *toggle = [app valueForKey:@"toggle"];
        NSButton *copy = [app valueForKey:@"copy"];
        NSTextField *command = [app valueForKey:@"command"];
        NSTextField *status = [app valueForKey:@"status"];
        if (![local4.titleOfSelectedItem isEqual:@"127.0.0.1"] ||
            ![local6.titleOfSelectedItem isEqual:@"自动"] ||
            localPort.intValue != 33233 || remotePort.intValue != 50721 || copy.enabled)
            return 1;
        if (argc > 1) snapshot(app.window.contentView, @(argv[1]));

        server.stringValue = @"::1";
        localPort.stringValue = @"12abc";
        click(toggle);
        if (copy.enabled || !server.enabled || ![status.stringValue containsString:@"65535"])
            return 2;

        localPort.stringValue = @"33233";
        for (int attempt = 0; attempt < 2; ++attempt) {
            click(toggle);
            if (!copy.enabled || server.enabled ||
                ![command.stringValue isEqual:@"connect 127.0.0.1:33233"] ||
                ![status.stringValue containsString:@"::1"]) {
                NSLog(@"Relay failed: %@", status.stringValue);
                return 3;
            }
            if (attempt == 0 && argc > 2) snapshot(app.window.contentView, @(argv[2]));
            click(toggle);
            if (copy.enabled || !server.enabled || command.stringValue.length)
                return 4;
        }
    }
    return 0;
}
