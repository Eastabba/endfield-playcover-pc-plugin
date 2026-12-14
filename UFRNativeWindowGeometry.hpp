// Safe Catalyst window-to-backing geometry conversion helper.
#pragma once

#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <objc/message.h>

#include <cmath>

// Convert the visible content layout into a validated backing-pixel size.
static bool ufr_native_window_backing_size_for_window(id window,
                                                       int32_t& width,
                                                       int32_t& height,
                                                       CGFloat& backingScale)
{
    SEL visibleSelector = sel_registerName("isVisible");
    SEL contentViewSelector = sel_registerName("contentView");
    SEL boundsSelector = sel_registerName("bounds");
    SEL convertRectSelector = sel_registerName("convertRect:fromView:");
    SEL convertBackingSelector = sel_registerName("convertRectToBacking:");
    SEL contentLayoutSelector = sel_registerName("contentLayoutRect");
    SEL backingScaleSelector = sel_registerName("backingScaleFactor");
    if (!window || ([window respondsToSelector:visibleSelector] &&
                    !((BOOL(*)(id, SEL))objc_msgSend)(window, visibleSelector)) ||
        ![window respondsToSelector:contentViewSelector]) return false;

    id contentView = ((id(*)(id, SEL))objc_msgSend)(window, contentViewSelector);
    if (![contentView respondsToSelector:boundsSelector] ||
        ![contentView respondsToSelector:convertBackingSelector]) return false;

    CGRect bounds = ((CGRect(*)(id, SEL))objc_msgSend)(contentView, boundsSelector);
    CGRect viewport = bounds;
    if ([window respondsToSelector:contentLayoutSelector] &&
        [contentView respondsToSelector:convertRectSelector]) {
        CGRect layout = ((CGRect(*)(id, SEL))objc_msgSend)(window, contentLayoutSelector);
        CGRect layoutInContent = ((CGRect(*)(id, SEL, CGRect, id))objc_msgSend)(
            contentView, convertRectSelector, layout, nil);
        viewport = CGRectIntersection(bounds, layoutInContent);
    }
    if (CGRectIsNull(viewport) || CGRectIsEmpty(viewport)) return false;

    CGRect backing = ((CGRect(*)(id, SEL, CGRect))objc_msgSend)(
        contentView, convertBackingSelector, viewport);
    const double backingWidth = std::abs(backing.size.width);
    const double backingHeight = std::abs(backing.size.height);
    if (!std::isfinite(backingWidth) || !std::isfinite(backingHeight) ||
        backingWidth < 64 || backingHeight < 64 || backingWidth > 8192 || backingHeight > 8192)
        return false;

    width = (int32_t)std::lround(backingWidth) & ~1;
    height = (int32_t)std::lround(backingHeight) & ~1;
    backingScale = [window respondsToSelector:backingScaleSelector]
        ? ((CGFloat(*)(id, SEL))objc_msgSend)(window, backingScaleSelector) : 0.0;
    return width >= 64 && height >= 64 && width <= 8192 && height <= 8192;
}

static id ufr_native_select_host_window(int32_t& width, int32_t& height,
                                        CGFloat& backingScale)
{
    if (![NSThread isMainThread]) return nil;
    Class appClass = NSClassFromString(@"NSApplication");
    SEL sharedSelector = sel_registerName("sharedApplication");
    if (!appClass || ![appClass respondsToSelector:sharedSelector]) return nil;
    id app = ((id(*)(id, SEL))objc_msgSend)((id)appClass, sharedSelector);
    if (!app) return nil;

    SEL keyWindowSelector = sel_registerName("keyWindow");
    SEL mainWindowSelector = sel_registerName("mainWindow");
    SEL windowsSelector = sel_registerName("windows");
    SEL canBecomeMainSelector = sel_registerName("canBecomeMainWindow");
    SEL kindSelector = sel_registerName("isKindOfClass:");
    id keyWindow = [app respondsToSelector:keyWindowSelector]
        ? ((id(*)(id, SEL))objc_msgSend)(app, keyWindowSelector) : nil;
    id mainWindow = [app respondsToSelector:mainWindowSelector]
        ? ((id(*)(id, SEL))objc_msgSend)(app, mainWindowSelector) : nil;
    id windows = [app respondsToSelector:windowsSelector]
        ? ((id(*)(id, SEL))objc_msgSend)(app, windowsSelector) : nil;
    if (![windows isKindOfClass:[NSArray class]]) windows = @[];

    NSMutableArray* candidates = [NSMutableArray array];
    for (id candidate in @[keyWindow ?: [NSNull null], mainWindow ?: [NSNull null]]) {
        if (candidate != [NSNull null] && ![candidates containsObject:candidate])
            [candidates addObject:candidate];
    }
    for (id candidate in windows)
        if (candidate && ![candidates containsObject:candidate]) [candidates addObject:candidate];

    Class uinsWindowClass = NSClassFromString(@"UINSWindow");
    auto isVisible = ^BOOL(id candidate) {
        SEL visibleSelector = sel_registerName("isVisible");
        return candidate && (![candidate respondsToSelector:visibleSelector] ||
            ((BOOL(*)(id, SEL))objc_msgSend)(candidate, visibleSelector));
    };
    auto hasClass = ^BOOL(id candidate, Class wanted) {
        return candidate && wanted && [candidate respondsToSelector:kindSelector] &&
            ((BOOL(*)(id, SEL, Class))objc_msgSend)(candidate, kindSelector, wanted);
    };
    auto measure = ^BOOL(id candidate, int32_t& measuredWidth, int32_t& measuredHeight,
                         CGFloat& measuredScale) {
        return ufr_native_window_backing_size_for_window(candidate, measuredWidth,
                                                          measuredHeight, measuredScale);
    };

    for (id preferred in @[keyWindow ?: [NSNull null], mainWindow ?: [NSNull null]]) {
        if (preferred == [NSNull null] || !isVisible(preferred)) continue;
        if (uinsWindowClass && !hasClass(preferred, uinsWindowClass)) continue;
        if (measure(preferred, width, height, backingScale)) return preferred;
    }

    double largestArea = 0.0;
    id selected = nil;
    for (id candidate in candidates) {
        if (!isVisible(candidate)) continue;
        const bool eligible = uinsWindowClass ? hasClass(candidate, uinsWindowClass) :
            ([candidate respondsToSelector:canBecomeMainSelector] &&
             ((BOOL(*)(id, SEL))objc_msgSend)(candidate, canBecomeMainSelector));
        if (!eligible) continue;
        int32_t candidateWidth = 0, candidateHeight = 0;
        CGFloat candidateScale = 0.0;
        if (!measure(candidate, candidateWidth, candidateHeight, candidateScale)) continue;
        const double area = (double)candidateWidth * candidateHeight;
        if (area > largestArea) {
            selected = candidate;
            largestArea = area;
            width = candidateWidth;
            height = candidateHeight;
            backingScale = candidateScale;
        }
    }
    return selected;
}

static bool ufr_native_window_backing_size(int32_t& width, int32_t& height,
                                           CGFloat& backingScale)
{
    return ufr_native_select_host_window(width, height, backingScale) != nil;
}

[[maybe_unused]] static bool ufr_native_screen_backing_size(int32_t& width, int32_t& height,
                                                            CGFloat& backingScale)
{
    int32_t windowWidth = 0, windowHeight = 0;
    CGFloat windowScale = 0;
    id window = ufr_native_select_host_window(windowWidth, windowHeight, windowScale);
    SEL screenSelector = sel_registerName("screen");
    SEL frameSelector = sel_registerName("frame");
    SEL scaleSelector = sel_registerName("backingScaleFactor");
    if (![window respondsToSelector:screenSelector]) return false;
    id screen = ((id(*)(id, SEL))objc_msgSend)(window, screenSelector);
    if (![screen respondsToSelector:frameSelector]) return false;
    const CGRect frame = ((CGRect(*)(id, SEL))objc_msgSend)(screen, frameSelector);
    const CGFloat scale = [screen respondsToSelector:scaleSelector]
        ? ((CGFloat(*)(id, SEL))objc_msgSend)(screen, scaleSelector) : windowScale;
    const double pixelWidth = frame.size.width * scale;
    const double pixelHeight = frame.size.height * scale;
    if (!(scale > 0) || !std::isfinite(pixelWidth) || !std::isfinite(pixelHeight) ||
        pixelWidth < 64 || pixelHeight < 64 || pixelWidth > 8192 || pixelHeight > 8192)
        return false;
    width = (int32_t)std::lround(pixelWidth) & ~1;
    height = (int32_t)std::lround(pixelHeight) & ~1;
    backingScale = scale;
    return true;
}
