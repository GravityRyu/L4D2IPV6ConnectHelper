#import "AppDelegate.h"
#include <initializer_list>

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

static void mouseClick(NSWindow *window, NSPoint point, int count) {
    for (int i = 1; i <= count; ++i) {
        for (NSEventType type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp}) {
            NSEvent *event = [NSEvent mouseEventWithType:type location:point modifierFlags:0
                timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber
                context:nil eventNumber:i clickCount:i pressure:1];
            // The test window stays offscreen, so route events to the hit-tested view.
            NSView *hit = [window.contentView hitTest:point];
            if (type == NSEventTypeLeftMouseDown) [hit mouseDown:event];
            else [hit mouseUp:event];
        }
    }
    [window.contentView layoutSubtreeIfNeeded];
}

static NSPoint center(NSView *view) {
    [view.window.contentView layoutSubtreeIfNeeded];
    return [view convertPoint:NSMakePoint(NSMidX(view.bounds), NSMidY(view.bounds)) toView:nil];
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
        NSTextField *endpoint = [app valueForKey:@"endpoint"];
        NSImageView *indicator = [app valueForKey:@"indicator"];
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
        for (NSString *host in @[@" localhost ", @"localhost", @"::1", @"[::1]"]) {
            server.stringValue = host;
            click(toggle);
            NSString *hidden = [host containsString:@":"] ? @"已隐藏:50721" : @"localhost:50721";
            if (!copy.enabled || server.enabled ||
                ![command.stringValue isEqual:@"connect 127.0.0.1:33233"] ||
                ![status.stringValue isEqual:@"转发中"] || endpoint.hidden || endpoint.selectable ||
                ![endpoint.stringValue isEqual:hidden] || [endpoint.toolTip containsString:@"::1"] ||
                ![endpoint.accessibilityValue isEqual:hidden]) {
                NSLog(@"Relay failed: %@", status.stringValue);
                return 3;
            }
            if ([host isEqual:@"localhost"] && argc > 2) snapshot(app.window.contentView, @(argv[2]));

            NSPoint target = center(endpoint);
            mouseClick(app.window, target, 1);
            if (![endpoint.stringValue isEqual:hidden]) return 5;
            for (NSPoint other : {center(status), center(indicator), NSMakePoint(target.x + 120, target.y)}) {
                mouseClick(app.window, other, 2);
                if (![endpoint.stringValue isEqual:hidden]) return 5;
            }
            mouseClick(app.window, target, 2);
            if (![endpoint.stringValue isEqual:@"[::1]:50721"]) return 6;
            if ([host isEqual:@"localhost"] && argc > 3) snapshot(app.window.contentView, @(argv[3]));
            mouseClick(app.window, center(endpoint), 2);
            if (![endpoint.stringValue isEqual:hidden] || ![endpoint.accessibilityValue isEqual:hidden])
                return 7;

            // Stop while revealed. Neither a stray click nor a restart may restore it.
            mouseClick(app.window, center(endpoint), 2);
            click(toggle);
            mouseClick(app.window, target, 2);
            if (copy.enabled || !server.enabled || command.stringValue.length ||
                !endpoint.hidden || endpoint.stringValue.length || endpoint.toolTip)
                return 4;
        }
    }
    return 0;
}
