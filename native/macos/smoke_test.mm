#import "AppDelegate.h"
#include "Relay.hpp"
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

static int test(int argc, char **argv, NSString *suite, NSUserDefaults *defaults) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        AppDelegate *app = [[AppDelegate alloc] initWithDefaults:defaults];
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
        auto failure = [&](int code, NSString *step) {
            NSLog(@"Smoke test %d (%@): status=%@, local=%@, remote=%@, toggle=%d, copy=%d",
                  code, step, status.stringValue, localPort.stringValue, remotePort.stringValue,
                  toggle.enabled, copy.enabled);
            return code;
        };
        NSString *preferred = @(l4d::preferredIPv4().c_str());
        if (![local4.titleOfSelectedItem isEqual:preferred] || server.stringValue.length ||
            ![local6.titleOfSelectedItem isEqual:@"自动"] ||
            localPort.intValue != 33233 || remotePort.intValue != 50721 || copy.enabled)
            return failure(1, @"initial values");
        [local4 selectItemWithTitle:@"127.0.0.1"];
        if (![local4.titleOfSelectedItem isEqual:@"127.0.0.1"]) return failure(8, @"loopback selection");
        if (argc > 1) snapshot(app.window.contentView, @(argv[1]));

        auto restored = [&](NSString *host, int remote, int local) {
            NSUserDefaults *fresh = [[NSUserDefaults alloc] initWithSuiteName:suite];
            AppDelegate *next = [[AppDelegate alloc] initWithDefaults:fresh];
            return [[[next valueForKey:@"server"] stringValue] isEqual:host] &&
                   [[next valueForKey:@"remotePort"] intValue] == remote &&
                   [[next valueForKey:@"localPort"] intValue] == local &&
                   [[[next valueForKey:@"local4"] titleOfSelectedItem] isEqual:preferred];
        };
        server.stringValue = @" localhost ";
        // Match typed digits. AppKit's intValue setter may insert locale-specific grouping.
        localPort.stringValue = @"43234";
        remotePort.stringValue = @"50723";
        click(toggle);
        if (!copy.enabled) return failure(9, @"first start");
        click(toggle);
        if (!restored(@"localhost", 50723, 43234)) return failure(10, @"restore successful connection");
        server.stringValue = @"::";
        localPort.stringValue = @"43235";
        remotePort.stringValue = @"50724";
        click(toggle);
        if (copy.enabled || !server.enabled || !restored(@"localhost", 50723, 43234))
            return failure(11, @"retain preferences after failed start");

        server.stringValue = @"::1";
        localPort.stringValue = @"12abc";
        click(toggle);
        if (copy.enabled || !server.enabled || ![status.stringValue containsString:@"65535"])
            return failure(2, @"port validation");

        localPort.stringValue = @"43233";
        remotePort.stringValue = @"50721";
        for (NSString *host in @[@" localhost ", @"localhost", @"::1", @"[::1]"]) {
            server.stringValue = host;
            click(toggle);
            NSString *hidden = [host containsString:@":"] ? @"已隐藏:50721" : @"localhost:50721";
            if (!copy.enabled || server.enabled ||
                ![command.stringValue isEqual:@"connect 127.0.0.1:43233"] ||
                ![status.stringValue isEqual:@"转发中"] || endpoint.hidden || endpoint.selectable ||
                ![endpoint.stringValue isEqual:hidden] || [endpoint.toolTip containsString:@"::1"] ||
                ![endpoint.accessibilityValue isEqual:hidden])
                return failure(3, @"active command and hidden endpoint");
            if ([host isEqual:@"localhost"] && argc > 2) snapshot(app.window.contentView, @(argv[2]));

            NSPoint target = center(endpoint);
            mouseClick(app.window, target, 1);
            if (![endpoint.stringValue isEqual:hidden]) return failure(5, @"single click");
            for (NSPoint other : {center(status), center(indicator), NSMakePoint(target.x + 120, target.y)}) {
                mouseClick(app.window, other, 2);
                if (![endpoint.stringValue isEqual:hidden]) return failure(5, @"outside click");
            }
            mouseClick(app.window, target, 2);
            if (![endpoint.stringValue isEqual:@"[::1]:50721"]) return failure(6, @"reveal address");
            if ([host isEqual:@"localhost"] && argc > 3) snapshot(app.window.contentView, @(argv[3]));
            mouseClick(app.window, center(endpoint), 2);
            if (![endpoint.stringValue isEqual:hidden] || ![endpoint.accessibilityValue isEqual:hidden])
                return failure(7, @"hide address");

            // Stop while revealed. Neither a stray click nor a restart may restore it.
            mouseClick(app.window, center(endpoint), 2);
            click(toggle);
            mouseClick(app.window, target, 2);
            if (copy.enabled || !server.enabled || command.stringValue.length ||
                !endpoint.hidden || endpoint.stringValue.length || endpoint.toolTip)
                return failure(4, @"clear endpoint on stop");
            NSMutableDictionary *expected = [@{@"remotePort": @50721, @"localPort": @43233} mutableCopy];
            if (![host containsString:@":"]) expected[@"serverDomain"] = @"localhost";
            if (![[defaults persistentDomainForName:suite] isEqual:expected])
                return failure(12, @"saved preferences privacy");
        }
        if (!restored(@"", 50721, 43233)) return failure(13, @"restore after literal");
        [defaults setObject:@"[::1]" forKey:@"serverDomain"];
        [defaults setInteger:65536 forKey:@"remotePort"];
        [defaults setObject:@"12abc" forKey:@"localPort"];
        if (!restored(@"", 50721, 33233)) return failure(14, @"invalid preferences fallback");
    }
    return 0;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        NSString *suite = [@"moe.cyanreco.L4D2Helper.tests." stringByAppendingString:NSUUID.UUID.UUIDString];
        NSUserDefaults *defaults = [[NSUserDefaults alloc] initWithSuiteName:suite];
        @try {
            return test(argc, argv, suite, defaults);
        } @finally {
            [defaults removePersistentDomainForName:suite];
        }
    }
}
