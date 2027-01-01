#import "AppDelegate.h"
#include "Relay.hpp"

static NSString *const appName = @"L4D2 IPv6 联机助手";

static NSMenu *makeMenu() {
    NSMenu *bar = [NSMenu new];
    NSMenu *app = [[NSMenu alloc] initWithTitle:appName];
    [bar addItemWithTitle:app.title action:nil keyEquivalent:@""].submenu = app;
    [app addItemWithTitle:@"关于 L4D2 IPv6 联机助手"
                   action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
    [app addItem:NSMenuItem.separatorItem];
    [app addItemWithTitle:@"隐藏 L4D2 IPv6 联机助手" action:@selector(hide:) keyEquivalent:@"h"];
    [app addItemWithTitle:@"退出 L4D2 IPv6 联机助手" action:@selector(terminate:) keyEquivalent:@"q"];

    NSMenu *edit = [[NSMenu alloc] initWithTitle:@"编辑"];
    [bar addItemWithTitle:edit.title action:nil keyEquivalent:@""].submenu = edit;
    [edit addItemWithTitle:@"撤销" action:@selector(undo:) keyEquivalent:@"z"];
    [edit addItemWithTitle:@"重做" action:@selector(redo:) keyEquivalent:@"Z"];
    [edit addItem:NSMenuItem.separatorItem];
    [edit addItemWithTitle:@"剪切" action:@selector(cut:) keyEquivalent:@"x"];
    [edit addItemWithTitle:@"复制" action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:@"粘贴" action:@selector(paste:) keyEquivalent:@"v"];
    [edit addItemWithTitle:@"全选" action:@selector(selectAll:) keyEquivalent:@"a"];

    NSMenu *window = [[NSMenu alloc] initWithTitle:@"窗口"];
    [bar addItemWithTitle:window.title action:nil keyEquivalent:@""].submenu = window;
    [window addItemWithTitle:@"最小化" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [window addItemWithTitle:@"关闭" action:@selector(performClose:) keyEquivalent:@"w"];
    return bar;
}

static NSPopUpButton *addressPicker(int family, NSString *initialAddress) {
    NSPopUpButton *picker = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [picker addItemWithTitle:initialAddress];
    if (family == AF_INET && ![initialAddress isEqual:@"127.0.0.1"])
        [picker addItemWithTitle:@"127.0.0.1"];
    for (const auto &addr : l4d::localAddresses(family)) {
        if (![picker itemWithTitle:@(addr.c_str())])
            [picker addItemWithTitle:@(addr.c_str())];
    }
    [picker selectItemAtIndex:0];
    return picker;
}

static NSTextField *label(NSString *title, NSControl *control) {
    control.accessibilityLabel = title;
    return [NSTextField labelWithString:title];
}

static NSString *trimmed(NSTextField *field) {
    return [field.stringValue stringByTrimmingCharactersInSet:
            NSCharacterSet.whitespaceAndNewlineCharacterSet];
}

static int parsePort(NSString *value) {
    NSCharacterSet *invalid = [NSCharacterSet characterSetWithCharactersInString:@"0123456789"].invertedSet;
    if ([value rangeOfCharacterFromSet:invalid].location != NSNotFound || value.integerValue > 65535)
        return 0;
    return (int)value.integerValue;
}

static int port(NSTextField *field) {
    return parsePort(trimmed(field));
}

static NSString *savedPort(id value, int fallback) {
    int n = [value isKindOfClass:NSNumber.class] ? parsePort([value stringValue]) : 0;
    return @(n ? n : fallback).stringValue;
}

// Only a hostname may persist, never a literal or the result of a DNS lookup.
static NSString *domain(id value) {
    if (![value isKindOfClass:NSString.class] || [value length] > 254) return @"";
    NSString *pattern = @"\\A(?![0-9.]+\\z)[\\p{L}\\p{N}_-]{1,63}(?:\\.[\\p{L}\\p{N}_-]{1,63})*\\.?\\z";
    return [value rangeOfString:pattern options:NSRegularExpressionSearch].location == NSNotFound ? @"" : value;
}

@interface EndpointField : NSTextField
@end

@implementation EndpointField
- (void)mouseDown:(NSEvent *)event {
    if (event.clickCount == 2 && self.enabled && !self.hidden)
        [self sendAction:self.action to:self.target];
}

- (void)resetCursorRects {
    [self addCursorRect:self.bounds cursor:NSCursor.pointingHandCursor];
}
@end

@implementation AppDelegate {
    NSUserDefaults *_defaults;
    NSTextField *_server, *_remotePort, *_localPort, *_command, *_status;
    EndpointField *_endpoint;
    BOOL _revealed;
    NSPopUpButton *_local4, *_local6;
    NSButton *_toggle, *_copy;
    NSImageView *_indicator;
    std::shared_ptr<l4d::Relay> _relay;
}

- (instancetype)init {
    return [self initWithDefaults:NSUserDefaults.standardUserDefaults];
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults {
    self = [super init];
    if (!self) return nil;

    _defaults = defaults;
    _server = [NSTextField textFieldWithString:domain([defaults objectForKey:@"serverDomain"])];
    _server.placeholderString = @"域名或 IPv6 地址";
    _remotePort = [NSTextField textFieldWithString:savedPort([defaults objectForKey:@"remotePort"], l4d::defaultRemotePort)];
    _localPort = [NSTextField textFieldWithString:savedPort([defaults objectForKey:@"localPort"], l4d::defaultLocalPort)];
    _local4 = addressPicker(AF_INET, @(l4d::preferredIPv4().c_str()));
    _local6 = addressPicker(AF_INET6, @"自动");
    _command = [NSTextField textFieldWithString:@""];
    _command.editable = NO;
    _command.selectable = YES;
    _command.font = [NSFont monospacedSystemFontOfSize:13 weight:NSFontWeightRegular];
    _command.placeholderString = @"启动转发后生成";
    _copy = [NSButton buttonWithTitle:@"复制" target:self action:@selector(copyCommand:)];
    _copy.enabled = NO;

    _indicator = [NSImageView imageViewWithImage:[NSImage imageNamed:NSImageNameStatusNone]];
    _status = [NSTextField wrappingLabelWithString:@"未启动"];
    _status.accessibilityLabel = @"转发状态";
    _status.textColor = NSColor.secondaryLabelColor;
    _status.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    _status.maximumNumberOfLines = 2;
    _endpoint = [EndpointField labelWithString:@""];
    _endpoint.hidden = YES;
    _endpoint.font = _status.font;
    _endpoint.textColor = _status.textColor;
    _endpoint.accessibilityLabel = @"转发目标";
    _endpoint.lineBreakMode = NSLineBreakByTruncatingMiddle;
    _endpoint.target = self;
    _endpoint.action = @selector(toggleAddress:);
    _toggle = [NSButton buttonWithTitle:@"启动转发" target:self action:@selector(toggle:)];
    _toggle.keyEquivalent = @"\r";
    // The spacer keeps the clickable view as narrow as its text.
    NSStackView *statusRow = [NSStackView stackViewWithViews:@[_indicator, _status, _endpoint, [NSView new]]];
    statusRow.spacing = 4;
    [_endpoint setContentCompressionResistancePriority:500 forOrientation:NSLayoutConstraintOrientationHorizontal];

    NSBox *line = [NSBox new];
    line.boxType = NSBoxSeparator;
    NSView *empty = NSGridCell.emptyContentView;
    NSGridView *grid = [NSGridView gridViewWithViews:@[
        @[label(@"服务器", _server), _server, label(@"远程端口", _remotePort), _remotePort],
        @[label(@"本地 IPv4", _local4), _local4, label(@"本地端口", _localPort), _localPort],
        @[label(@"本地 IPv6", _local6), _local6, empty, empty],
        @[line, empty, empty, empty],
        @[label(@"游戏指令", _command), _command, empty, _copy],
        @[statusRow, empty, empty, _toggle]
    ]];
    grid.columnSpacing = 10;
    grid.rowSpacing = 12;
    grid.yPlacement = NSGridCellPlacementCenter;
    grid.xPlacement = NSGridCellPlacementFill;
    [grid columnAtIndex:0].xPlacement = NSGridCellPlacementTrailing;
    [grid columnAtIndex:1].width = 248;
    [grid columnAtIndex:2].leadingPadding = 6;
    [grid columnAtIndex:3].width = 88;
    [[grid rowAtIndex:2] mergeCellsInRange:NSMakeRange(1, 3)];
    [[grid rowAtIndex:3] mergeCellsInRange:NSMakeRange(0, 4)];
    [[grid rowAtIndex:4] mergeCellsInRange:NSMakeRange(1, 2)];
    [[grid rowAtIndex:5] mergeCellsInRange:NSMakeRange(0, 3)];
    [grid rowAtIndex:3].topPadding = 4;
    [grid rowAtIndex:3].bottomPadding = 4;
    [grid rowAtIndex:5].height = 34;
    [grid cellForView:line].xPlacement = NSGridCellPlacementFill;
    [grid cellForView:statusRow].xPlacement = NSGridCellPlacementFill;

    NSSize size = grid.fittingSize;
    _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, size.width + 44, size.height + 36)
                                          styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                    NSWindowStyleMaskMiniaturizable
                                            backing:NSBackingStoreBuffered defer:NO];
    _window.releasedWhenClosed = NO;
    _window.title = appName;
    _window.initialFirstResponder = _server;
    grid.frame = NSMakeRect(22, 18, size.width, size.height);
    [_window.contentView addSubview:grid];
    [_window center];
    return self;
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    NSApp.mainMenu = makeMenu();
    [_window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    return YES;
}

- (void)showStatus:(NSString *)message image:(NSImageName)image {
    _status.stringValue = message;
    _status.toolTip = message;
    _indicator.image = [NSImage imageNamed:image];
}

- (void)setInputsEnabled:(BOOL)enabled {
    for (NSControl *field in @[_server, _local4, _local6, _remotePort, _localPort])
        field.enabled = enabled;
}

- (void)showAddress:(BOOL)reveal {
    _revealed = reveal;
    NSString *host = trimmed(_server);
    if (reveal)
        host = [NSString stringWithFormat:@"[%s]", _relay->remoteAddress().c_str()];
    else if ([host containsString:@":"])
        host = @"已隐藏";
    _endpoint.stringValue = [NSString stringWithFormat:@"%@:%d", host, port(_remotePort)];
    _endpoint.toolTip = reveal ? @"双击隐藏 IPv6 地址" : @"双击显示 IPv6 地址";
    _endpoint.hidden = NO;
}

- (void)toggleAddress:(id)sender {
    if (_relay) [self showAddress:!_revealed];
}

- (void)saveConnection {
    NSString *host = domain(trimmed(_server));
    if (host.length)
        [_defaults setObject:host forKey:@"serverDomain"];
    else
        [_defaults removeObjectForKey:@"serverDomain"];
    [_defaults setInteger:port(_remotePort) forKey:@"remotePort"];
    [_defaults setInteger:port(_localPort) forKey:@"localPort"];
}

- (void)toggle:(id)sender {
    if (_relay) {
        _relay.reset();
        _endpoint.hidden = YES;
        _endpoint.stringValue = @"";
        _endpoint.toolTip = nil;
        _command.stringValue = @"";
        _copy.title = @"复制";
        _copy.enabled = NO;
        _toggle.title = @"启动转发";
        [self setInputsEnabled:YES];
        [self showStatus:@"已停止" image:NSImageNameStatusNone];
        return;
    }

    l4d::Config config;
    config.server = trimmed(_server).UTF8String;
    config.local4 = _local4.titleOfSelectedItem.UTF8String;
    if (_local6.indexOfSelectedItem > 0)
        config.local6 = _local6.titleOfSelectedItem.UTF8String;
    config.remotePort = port(_remotePort);
    config.localPort = port(_localPort);
    if (config.server.empty()) {
        [self showStatus:@"请输入服务器域名或 IPv6 地址" image:NSImageNameStatusUnavailable];
        [_window makeFirstResponder:_server];
        return;
    }
    if (!config.remotePort || !config.localPort) {
        [self showStatus:@"端口必须是 1 到 65535 的整数" image:NSImageNameStatusUnavailable];
        [_window makeFirstResponder:config.remotePort ? _localPort : _remotePort];
        return;
    }

    [self setInputsEnabled:NO];
    _toggle.enabled = NO;
    [self showStatus:@"正在启动…" image:NSImageNameStatusPartiallyAvailable];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        try {
            auto relay = std::make_shared<l4d::Relay>(config);
            NSString *command = @(relay->command().c_str());
            dispatch_async(dispatch_get_main_queue(), ^{
                self->_relay = relay;
                self->_command.stringValue = command;
                self->_copy.enabled = YES;
                self->_toggle.title = @"停止转发";
                self->_toggle.enabled = YES;
                [self showStatus:@"转发中" image:NSImageNameStatusAvailable];
                [self showAddress:NO];
                [self saveConnection];
            });
        } catch (const std::exception &e) {
            NSString *message = @(e.what());
            dispatch_async(dispatch_get_main_queue(), ^{
                [self setInputsEnabled:YES];
                self->_toggle.enabled = YES;
                [self showStatus:message image:NSImageNameStatusUnavailable];
            });
        }
    });
}

- (void)copyCommand:(id)sender {
    NSPasteboard *board = NSPasteboard.generalPasteboard;
    [board clearContents];
    _copy.title = [board setString:_command.stringValue forType:NSPasteboardTypeString] ?
                  @"已复制" : @"复制失败";
}

@end
