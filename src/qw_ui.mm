// QuadWarp -- AppKit interface plus the command-line entry point
#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "qw_core.h"
#include "qw_snap.h"
#include "qw_i18n.h"
#include "qw_theme.h"
#include "qw_enhance.h"
#include "qw_pdf.h"
#include "qw_tiff.h"
#include "qw_refine.h"
#include "qw_io.h"
#include "qw_cli.h"
#include "qw_progress.h"
#include <string>
#include <vector>
#include <cmath>
#include <ctime>

static double gT0 = 0;
// English text -> NSString in the active language
static inline NSString* TL(const char* zh) { return [NSString stringWithUTF8String:T(zh)]; }

static double nowSec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

// Palette entry (0xAARRGGBB, same encoding as the draw commands) -> NSColor.
// Readable text on an arbitrary background: the list sits on the window colour,
// which is light in the light theme and near-black in the dark one.
static NSColor* TEXT_ON(uint32_t bg) {
    const double lum = 0.2126 * ((bg >> 16) & 0xFF) + 0.7152 * ((bg >> 8) & 0xFF) +
                       0.0722 * (bg & 0xFF);
    return lum > 150 ? [NSColor colorWithSRGBRed:0.12 green:0.12 blue:0.13 alpha:1]
                     : [NSColor colorWithSRGBRed:0.88 green:0.88 blue:0.90 alpha:1];
}

static NSColor* COL(uint32_t c) {
    return [NSColor colorWithSRGBRed:((c >> 16) & 0xFF) / 255.0
                               green:((c >> 8) & 0xFF) / 255.0
                                blue:(c & 0xFF) / 255.0
                               alpha:((c >> 24) & 0xFF) / 255.0];
}

static BOOL systemPrefersDark(void);   // defined with the controller

static NSTextField* mkLabel(NSString* text, CGFloat size, NSColor* color) {
    NSTextField* l = [NSTextField labelWithString:text];
    l.font = [NSFont systemFontOfSize:size];
    l.textColor = color;
    l.editable = NO;
    l.bezeled = NO;
    l.drawsBackground = NO;
    l.selectable = NO;
    return l;
}

static NSButton* mkButton(NSString* title, id target, SEL action) {
    NSButton* b = [NSButton buttonWithTitle:title target:target action:action];
    b.bezelStyle = NSBezelStyleRounded;
    b.controlSize = NSControlSizeSmall;
    b.font = [NSFont systemFontOfSize:12];
    [b sizeToFit];
    NSRect f = b.frame;
    f.size.height = 24;
    f.size.width = MAX(f.size.width + 12, 46);
    b.frame = f;
    return b;
}

static NSButton* mkCheck(NSString* title, id target, SEL action, BOOL on) {
    NSButton* b = [NSButton checkboxWithTitle:title target:target action:action];
    b.controlSize = NSControlSizeSmall;
    b.font = [NSFont systemFontOfSize:12];
    b.state = on ? NSControlStateValueOn : NSControlStateValueOff;
    [b sizeToFit];
    return b;
}

static NSTextField* mkNumberField(id target) {
    NSTextField* f = [[NSTextField alloc] init];
    f.font = [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightRegular];
    f.alignment = NSTextAlignmentRight;
    f.bezelStyle = NSTextFieldSquareBezel;
    f.controlSize = NSControlSizeSmall;
    f.delegate = target;
    f.frame = NSMakeRect(0, 0, 74, 22);
    return f;
}

@interface QWPreviewView : NSView
- (void)takeImage:(CGImageRef)cg;      // takes ownership
- (void)clearImage;
@end

@implementation QWPreviewView {
    CGImageRef _cg;
}
- (BOOL)isFlipped { return YES; }
- (void)takeImage:(CGImageRef)cg {
    if (_cg) CGImageRelease(_cg);
    _cg = cg;
    self.needsDisplay = YES;
}
- (void)clearImage {
    if (_cg) CGImageRelease(_cg);
    _cg = NULL;
    self.needsDisplay = YES;
}
- (void)dealloc {
    if (_cg) CGImageRelease(_cg);
}
- (void)drawRect:(NSRect)dirty {
    CGContextRef ctx = [NSGraphicsContext currentContext].CGContext;
    CGContextSetFillColorWithColor(ctx, COL(qwColors().loupeBg).CGColor);
    CGContextFillRect(ctx, self.bounds);
    if (!_cg) return;
    size_t iw = CGImageGetWidth(_cg), ih = CGImageGetHeight(_cg);
    if (!iw || !ih) return;
    CGFloat aw = self.bounds.size.width, ah = self.bounds.size.height;
    CGFloat s = MIN(aw / iw, ah / ih);
    CGFloat w = iw * s, h = ih * s;
    CGRect r = CGRectMake((aw - w) / 2, (ah - h) / 2, w, h);
    CGContextSaveGState(ctx);
    CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
    CGContextTranslateCTM(ctx, 0, r.origin.y * 2 + h);
    CGContextScaleCTM(ctx, 1, -1);
    CGContextDrawImage(ctx, CGRectMake(r.origin.x, r.origin.y, w, h), _cg);
    CGContextRestoreGState(ctx);
}
@end

// ---------------------------------------------------------------- canvas

// A 1 px rule between toolbar groups. Its own class so the layout code can spot it.
@interface QWSeparatorView : NSView
@end

@implementation QWSeparatorView
@end

@interface QWCanvas : NSView
@property(nonatomic, copy) void (^onPtsChanged)(void);
@property(nonatomic, copy) void (^onHint)(NSString*);
@property(nonatomic, copy) void (^onToast)(NSString*);   // the short confirmation over the canvas
@property(nonatomic, copy) NSSize (^sizeProvider)(void);
@property(nonatomic, copy) void (^onOpenFiles)(NSArray<NSString*>*);
@property(nonatomic, copy) void (^onReturn)(void);
@property(nonatomic, copy) void (^onZoom)(void);       // the zoom changed; the status bar shows it
@property(nonatomic, copy) void (^onQuality)(void);    // "q" asks for the next saving preset
@property(nonatomic) BOOL suppressNextClick;
- (void)setImage:(const Img&)img;
- (void)clearImage;
- (void)fit;
- (CGFloat)zoom;             // screen points per image pixel, 1 at 100%
- (void)autoFitIfNeeded;
- (NSRect)imageRectInView;   // where the photo is drawn, in view points (self test)
- (void)setQuad:(const float[8])q;
- (void)clearPoints;
- (void)undoLast;
- (BOOL)hasImage;
- (NSInteger)pointCount;
- (const Img*)imagePtr;
- (void)getQuad:(float[8])out;
- (void)setSnapOn:(BOOL)on;
- (NSInteger)snapMark;   // the bracketed corner, -1 when none (self test)
// Eight handles: the four corners plus one bend point per edge (4..7: top, right, bottom,
// left). A bend point is an offset from its edge's midpoint, so it moves with the corners.
- (void)getMids:(float[8])out;
- (BOOL)anyMidMoved;
- (void)resetMids;
- (void)straightenEdges;   // one undoable step: all four edges back to straight
@end

@interface QWCanvas ()
- (CGRect)loupeBox;
- (CGPoint)defaultLoupeOrg;
- (void)resetLoupeSpot;
- (BOOL)magnifierVisible;
@end

@implementation QWCanvas {
    Img _img;
    CGImageRef _cg;
    QwCorners _cornerMap;   // magnetic snap targets, rebuilt per image
    BOOL _snapOn;
    QwSnapFight _fight;     // gives up on the magnet when the pointer keeps fighting it
    NSInteger _snapMark;    // the corner the magnet just landed on, for the brackets
    NSMutableArray<NSValue*>* _pts;
    NSInteger _sel;
    CGFloat _scale, _ox, _oy;
    NSPoint _hover;
    BOOL _hoverValid;
    int _drag;              // 0 none / 1 dragging a point / 2 panning
    NSInteger _dragIdx;
    NSPoint _pressPos;
    NSInteger _pressHit;
    BOOL _didFit;
    BOOL _autoFit;          // still showing the whole image, so a resize may re-fit
    NSPoint _loupeOrg;      // top-left of the magnifier, in view points
    BOOL _loupePlaced;      // NO until it is dragged for the first time
    NSPoint _loupeGrab;     // where inside the box the drag started
    NSMutableArray<NSArray<NSValue*>*>* _undo;   // corner sets, for Cmd+Z
    NSMutableArray<NSValue*>* _midOff;           // per edge: bend offset from the midpoint
    NSMutableArray<NSValue*>* _undoMid;          // the same, so undo moves the bends too
}

- (instancetype)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        _pts = [NSMutableArray array];
        _undo = [NSMutableArray array];
        _midOff = [NSMutableArray array];
        _undoMid = [NSMutableArray array];
        [self resetMids];
        _sel = -1;
        _scale = 1;
        _drag = 0;
        _pressHit = -1;
        _snapMark = -1;
        _cg = NULL;
        self.wantsLayer = YES;
        [self registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
    }
    return self;
}
- (void)dealloc {
    if (_cg) CGImageRelease(_cg);
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)hasImage { return _cg != NULL; }
- (NSInteger)pointCount { return (NSInteger)_pts.count; }
- (const Img*)imagePtr { return &_img; }

- (void)setSnapOn:(BOOL)on { _snapOn = on; }

- (NSInteger)snapMark {
    return (_snapMark >= 0 && _snapMark < (NSInteger)_pts.count) ? _snapMark : -1;
}

// Four corner brackets around the point the magnet just landed on: it answers "did that
// snap?" at a glance, no line of text, and takes itself down a second later.
- (void)markSnap:(NSInteger)idx {
    _snapMark = idx;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(expireSnap) object:nil];
    [self performSelector:@selector(expireSnap) withObject:nil afterDelay:1.0];
    self.needsDisplay = YES;
}

- (void)expireSnap {
    if (_snapMark < 0) return;
    _snapMark = -1;
    self.needsDisplay = YES;
}

// Corner magnet: 14 points on screen, whatever the zoom, so it feels the same everywhere.
// Cmd flips the toggle for this one point (Option is already taken by panning).
- (NSPoint)snap:(NSPoint)p invert:(BOOL)inv {
    if (_snapOn == inv || !_cornerMap.ok() || _scale <= 0) return p;
    float sx = (float)p.x, sy = (float)p.y;
    if (!snapToCorner(_cornerMap, sx, sy, (float)(14.0 / _scale), sx, sy)) return p;
    if (fabs(sx - p.x) > 24.0 / _scale || fabs(sy - p.y) > 24.0 / _scale) return p;
    return NSMakePoint(sx, sy);
}

- (void)setImage:(const Img&)img {
    _img = img;
    if (_cg) CGImageRelease(_cg);
    _cg = ImgToCGImage(_img);
    buildCorners(_img, _cornerMap, 1400);   // a few milliseconds, once per image
    _fight.reset();
    _snapMark = -1;
    [_pts removeAllObjects];
    [self resetMids];
    _sel = -1;
    [self fit];
    self.needsDisplay = YES;
}
- (void)clearImage {
    _img = Img();
    _cornerMap = QwCorners();
    if (_cg) CGImageRelease(_cg);
    _cg = NULL;
    [_pts removeAllObjects];
    [self resetMids];
    _sel = -1;
    _hoverValid = NO;
    _scale = 1;
    _ox = _oy = 0;
    self.needsDisplay = YES;
}
- (void)fit {
    _autoFit = YES;    if (!_cg || self.bounds.size.width < 10) return;
    CGFloat aw = self.bounds.size.width, ah = self.bounds.size.height;
    CGFloat iw = CGImageGetWidth(_cg), ih = CGImageGetHeight(_cg);
    if (iw <= 0 || ih <= 0) return;
    _scale = MIN(aw / iw, ah / ih) * 0.94;
    _ox = (aw - iw * _scale) / 2;
    _oy = (ah - ih * _scale) / 2;
    if (self.onZoom) self.onZoom();
    self.needsDisplay = YES;
}
// Called whenever the canvas changes size: the preview panel appearing, the batch list
// opening or the window being resized all shrink the canvas, and an image fitted to the
// old width would end up pushed off centre and half hidden behind the panel.
- (void)autoFitIfNeeded {
    if (!_autoFit || !_cg) return;
    if (self.bounds.size.width < 10 || self.bounds.size.height < 10) return;
    [self fit];
}
- (NSRect)imageRectInView {
    if (!_cg) return NSZeroRect;
    return NSMakeRect(_ox, _oy, CGImageGetWidth(_cg) * _scale, CGImageGetHeight(_cg) * _scale);
}
// Screen points per image pixel: 1 means 1:1, which is what the status bar reports.
- (CGFloat)zoom { return _scale; }
- (void)pushUndo {
    [_undo addObject:[_pts copy]];
    [_undoMid addObject:[_midOff copy]];
    if (_undo.count > 64) {
        [_undo removeObjectAtIndex:0];
        [_undoMid removeObjectAtIndex:0];
    }
}
- (void)undoLast {
    if (_undo.count == 0) { if (self.onHint) self.onHint(TL("Nothing to undo")); return; }
    NSArray<NSValue*>* back = _undo.lastObject;
    [_undo removeLastObject];
    _pts = [back mutableCopy];
    if (_undoMid.count) {
        _midOff = [_undoMid.lastObject mutableCopy];
        [_undoMid removeLastObject];
    }
    _sel = -1;
    if (self.onPtsChanged) self.onPtsChanged();
    self.needsDisplay = YES;
    if (self.onHint) self.onHint(TL("Undone"));
}
- (void)setQuad:(const float[8])q {
    [self pushUndo];
    [self resetMids];              // a fresh detection comes with straight edges
    [_pts removeAllObjects];
    for (int i = 0; i < 4; i++)
        [_pts addObject:[NSValue valueWithPoint:NSMakePoint(q[i * 2], q[i * 2 + 1])]];
    _sel = _pts.count ? (NSInteger)_pts.count - 1 : -1;
    if (self.onPtsChanged) self.onPtsChanged();
    self.needsDisplay = YES;
}
- (void)clearPoints {
    [self pushUndo];
    [self resetMids];
    [_pts removeAllObjects];
    _sel = -1;
    _snapMark = -1;
    if (self.onPtsChanged) self.onPtsChanged();
    self.needsDisplay = YES;
}
- (void)getQuad:(float[8])out {
    for (NSInteger i = 0; i < 4 && i < (NSInteger)_pts.count; i++) {
        NSPoint p = _pts[i].pointValue;
        out[i * 2] = p.x;
        out[i * 2 + 1] = p.y;
    }
}

- (NSPoint)midOfEdge:(NSInteger)e {
    if (_pts.count != 4 || e < 0 || e > 3) return NSZeroPoint;
    NSPoint a = _pts[(NSUInteger)e].pointValue;
    NSPoint b = _pts[(NSUInteger)((e + 1) % 4)].pointValue;
    NSPoint o = (e < (NSInteger)_midOff.count) ? _midOff[(NSUInteger)e].pointValue : NSZeroPoint;
    return NSMakePoint(0.5 * (a.x + b.x) + o.x, 0.5 * (a.y + b.y) + o.y);
}

- (BOOL)midMoved:(NSInteger)e {
    if (e < 0 || e > 3 || e >= (NSInteger)_midOff.count) return NO;
    NSPoint o = _midOff[(NSUInteger)e].pointValue;
    return o.x != 0 || o.y != 0;
}

- (BOOL)anyMidMoved {
    for (NSInteger e = 0; e < 4; e++)
        if ([self midMoved:e]) return YES;
    return NO;
}

- (void)straightenEdges {
    if (![self anyMidMoved]) return;
    [self pushUndo];
    [self resetMids];
    if (self.onPtsChanged) self.onPtsChanged();
    self.needsDisplay = YES;
}

- (void)resetMids {
    [_midOff removeAllObjects];
    for (int e = 0; e < 4; e++) [_midOff addObject:[NSValue valueWithPoint:NSZeroPoint]];
}

- (void)setMid:(NSInteger)e toImage:(NSPoint)p {
    if (_pts.count != 4 || e < 0 || e > 3) return;
    NSPoint a = _pts[(NSUInteger)e].pointValue;
    NSPoint b = _pts[(NSUInteger)((e + 1) % 4)].pointValue;
    NSPoint off = NSMakePoint(p.x - 0.5 * (a.x + b.x), p.y - 0.5 * (a.y + b.y));
    if (e < (NSInteger)_midOff.count) _midOff[(NSUInteger)e] = [NSValue valueWithPoint:off];
}

- (void)getMids:(float[8])out {
    for (int e = 0; e < 4; e++) {
        NSPoint p = [self midOfEdge:e];
        out[e * 2] = p.x;
        out[e * 2 + 1] = p.y;
    }
}

// image coordinates <-> view coordinates
- (NSPoint)toScreen:(NSPoint)p { return NSMakePoint(p.x * _scale + _ox, p.y * _scale + _oy); }
- (NSPoint)toImage:(NSPoint)p {
    if (_scale <= 0) return NSMakePoint(0, 0);
    return NSMakePoint((p.x - _ox) / _scale, (p.y - _oy) / _scale);
}
- (NSInteger)hitTestPoint:(NSPoint)sp {
    for (NSInteger i = 0; i < (NSInteger)_pts.count; i++) {
        NSPoint s = [self toScreen:_pts[i].pointValue];
        if (hypot(s.x - sp.x, s.y - sp.y) <= 11) return i;
    }
    if (_pts.count == 4) {                 // bend points: smaller grip, checked second
        for (NSInteger e = 0; e < 4; e++) {
            NSPoint s = [self toScreen:[self midOfEdge:e]];
            if (hypot(s.x - sp.x, s.y - sp.y) <= 8) return 4 + e;
        }
    }
    return -1;
}

// -- events
- (void)mouseDown:(NSEvent*)e {
    NSPoint pos = [self convertPoint:e.locationInWindow fromView:nil];
    if (self.suppressNextClick) {          // the click that activates the window only activates it
        self.suppressNextClick = NO;
        _drag = 0;
        [self.window makeFirstResponder:self];
        return;
    }
    if (!_cg) return;
    // The magnifier itself is a handle: grab it and drag it out of the way
    if ([self magnifierVisible] && CGRectContainsPoint([self loupeBox], pos)) {
        if (e.clickCount >= 2) {            // double-click puts it back in the corner
            [self resetLoupeSpot];
            if (self.onHint) self.onHint(TL("Loupe back in the corner"));
            self.needsDisplay = YES;
            return;
        }
        CGRect b = [self loupeBox];
        _loupeGrab = NSMakePoint(pos.x - b.origin.x, pos.y - b.origin.y);
        _drag = 3;
        [[NSCursor closedHandCursor] set];
        return;
    }
    if (e.modifierFlags & NSEventModifierFlagOption) {
        _autoFit = NO;
        _drag = 2;
        _pressPos = pos;
        [[NSCursor closedHandCursor] set];
        return;
    }
    NSInteger idx = [self hitTestPoint:pos];
    if (idx >= 0) {
        _sel = idx;
        _drag = 1;
        _dragIdx = idx;
        _fight.reset();                // every grab starts with the magnet armed
    } else if (_pts.count < 4) {
        const BOOL cmd = (e.modifierFlags & NSEventModifierFlagCommand) != 0;
        NSPoint raw = [self toImage:pos];
        NSPoint p = [self snap:raw invert:cmd];
        const BOOL snapped = (p.x != raw.x || p.y != raw.y);
        p.x = MIN(MAX(p.x, 0), _img.w - 1);
        p.y = MIN(MAX(p.y, 0), _img.h - 1);
        [_pts addObject:[NSValue valueWithPoint:p]];
        _sel = (NSInteger)_pts.count - 1;
        _drag = 1;
        _dragIdx = _sel;
        _fight.reset();
        if (snapped) [self markSnap:_sel];
        else _snapMark = -1;               // placed by hand: nothing to bracket
        if (self.onPtsChanged) self.onPtsChanged();
    } else {
        if (self.onHint) self.onHint(TL("Four corners placed: drag to fine-tune, Delete removes the selected point, R starts over"));
    }
    self.needsDisplay = YES;
}
- (void)mouseDragged:(NSEvent*)e {
    if (!_cg) return;
    NSPoint pos = [self convertPoint:e.locationInWindow fromView:nil];
    if (_drag == 2) {
        _ox += pos.x - _pressPos.x;
        _oy += pos.y - _pressPos.y;
        _pressPos = pos;
    } else if (_drag == 3) {
        _loupePlaced = YES;
        _loupeOrg = NSMakePoint(pos.x - _loupeGrab.x, pos.y - _loupeGrab.y);
        [self loupeBox];                    // clamps it inside the canvas
    } else if (_drag == 1 && _dragIdx >= 4) {
        NSPoint p = [self toImage:pos];
        p.x = MIN(MAX(p.x, 0), _img.w - 1);
        p.y = MIN(MAX(p.y, 0), _img.h - 1);
        [self setMid:_dragIdx - 4 toImage:p];
        if (self.onPtsChanged) self.onPtsChanged();
    } else if (_drag == 1) {
        NSPoint raw = [self toImage:pos];
        NSPoint p = raw;
        BOOL heldNow = NO;
        const BOOL cmd = (e.modifierFlags & NSEventModifierFlagCommand) != 0;
        if (!_fight.released) {                  // Cmd flips the magnet, and it may have given up
            NSPoint s = [self snap:raw invert:cmd];
            const BOOL held = (s.x != raw.x || s.y != raw.y);
            float off = 0;
            if (held) {
                NSPoint sp = [self toScreen:s];
                off = (float)hypot(sp.x - pos.x, sp.y - pos.y);   // how far the magnet pulled it
                p = s;
                heldNow = YES;
            }
            if (_fight.update(held, off, (float)pos.x, (float)pos.y, nowSec())) {
                p = raw;                         // it let go: back under the pointer
                heldNow = NO;
                if (self.onToast) self.onToast(TL("Magnet let go: this point follows the pointer"));
            }
        }
        if (heldNow) [self markSnap:_dragIdx];
        else if (_snapMark == _dragIdx) _snapMark = -1;
        p.x = MIN(MAX(p.x, 0), _img.w - 1);
        p.y = MIN(MAX(p.y, 0), _img.h - 1);
        _pts[_dragIdx] = [NSValue valueWithPoint:p];
        if (self.onPtsChanged) self.onPtsChanged();
    }
    self.needsDisplay = YES;
}
- (void)mouseUp:(NSEvent*)e {
    _fight.reset();                 // the next drag starts with the magnet armed again
    if (_drag == 3 && _loupePlaced) {
        CGPoint def = [self defaultLoupeOrg];
        NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
        [d setDouble:(_loupeOrg.x - def.x) forKey:kLoupeDx];
        [d setDouble:(_loupeOrg.y - def.y) forKey:kLoupeDy];
        if (self.onHint) self.onHint(TL("Loupe moved; double-click it to put it back"));
    }
    _drag = 0;
    [[NSCursor crosshairCursor] set];
    self.needsDisplay = YES;
}
- (void)rightMouseDown:(NSEvent*)e {
    if (!_cg) return;
    NSPoint pos = [self convertPoint:e.locationInWindow fromView:nil];
    _pressPos = pos;
    _pressHit = [self hitTestPoint:pos];
    _autoFit = NO;
    _drag = 2;
    [[NSCursor closedHandCursor] set];
}
- (void)rightMouseDragged:(NSEvent*)e {
    if (_drag != 2) return;
    NSPoint pos = [self convertPoint:e.locationInWindow fromView:nil];
    _ox += pos.x - _pressPos.x;
    _oy += pos.y - _pressPos.y;
    _pressPos = pos;
    self.needsDisplay = YES;
}
- (void)rightMouseUp:(NSEvent*)e {
    NSPoint pos = [self convertPoint:e.locationInWindow fromView:nil];
    BOOL moved = hypot(pos.x - _pressPos.x, pos.y - _pressPos.y) >= 4;
    if (!moved && _pressHit >= 4 && _pressHit < 8) {
        [self pushUndo];
        NSPoint a = _pts[(NSUInteger)(_pressHit - 4)].pointValue;
        NSPoint b = _pts[(NSUInteger)((_pressHit - 3) % 4)].pointValue;
        [self setMid:_pressHit - 4 toImage:NSMakePoint(0.5 * (a.x + b.x), 0.5 * (a.y + b.y))];
        if (self.onPtsChanged) self.onPtsChanged();
    } else if (!moved && _pressHit >= 0 && _pressHit < (NSInteger)_pts.count) {
        [_pts removeObjectAtIndex:_pressHit];
        _sel = -1;
        if (self.onPtsChanged) self.onPtsChanged();
    }
    _drag = 0;
    _pressHit = -1;
    [[NSCursor crosshairCursor] set];
    self.needsDisplay = YES;
}
- (void)mouseMoved:(NSEvent*)e {
    NSPoint pos = [self convertPoint:e.locationInWindow fromView:nil];
    _hover = [self toImage:pos];
    _hoverValid = YES;
    if (_cg) {
        BOOL onLoupe = [self magnifierVisible] && CGRectContainsPoint([self loupeBox], pos);
        if (onLoupe) [[NSCursor openHandCursor] set];
        else [[self hitTestPoint:pos] >= 0 ? [NSCursor openHandCursor] : [NSCursor crosshairCursor] set];
        self.needsDisplay = YES;
    }
}
- (void)mouseEntered:(NSEvent*)e { [[NSCursor crosshairCursor] set]; }
- (void)scrollWheel:(NSEvent*)e {
    if (!_cg) return;
    CGFloat dy = e.scrollingDeltaY;
    if (dy == 0) return;
    NSPoint pos = [self convertPoint:e.locationInWindow fromView:nil];
    NSPoint before = [self toImage:pos];
    _autoFit = NO;
    CGFloat factor = e.hasPreciseScrollingDeltas ? exp(dy * 0.010) : exp(dy * 0.10);
    CGFloat ns = MIN(MAX(_scale * factor, 0.02), 60.0);
    _scale = ns;
    _ox = pos.x - before.x * _scale;
    _oy = pos.y - before.y * _scale;
    _hover = [self toImage:pos];
    if (self.onZoom) self.onZoom();
    self.needsDisplay = YES;
}
- (void)keyDown:(NSEvent*)e {
    unsigned short code = e.keyCode;
    if (code == 36 || code == 76) {           // Return / keypad Enter
        if (self.onReturn) self.onReturn();
        return;
    }
    NSString* chars = e.charactersIgnoringModifiers.lowercaseString;
    CGFloat step = (e.modifierFlags & NSEventModifierFlagShift) ? 10 : 1;
    if (code == 123 || code == 124 || code == 125 || code == 126) {
        if (_sel >= 4 && _sel < 8 && _pts.count == 4) {      // a bend point
            [self pushUndo];
            NSPoint p = [self midOfEdge:_sel - 4];
            if (code == 123) p.x -= step;
            else if (code == 124) p.x += step;
            else if (code == 126) p.y -= step;
            else p.y += step;
            p.x = MIN(MAX(p.x, 0), _img.w - 1);
            p.y = MIN(MAX(p.y, 0), _img.h - 1);
            [self setMid:_sel - 4 toImage:p];
            if (self.onPtsChanged) self.onPtsChanged();
            self.needsDisplay = YES;
            return;
        }
        if (_sel >= 0 && _sel < (NSInteger)_pts.count) {
            [self pushUndo];
            NSPoint p = _pts[_sel].pointValue;
            if (code == 123) p.x -= step;
            else if (code == 124) p.x += step;
            else if (code == 126) p.y -= step;
            else p.y += step;
            p.x = MIN(MAX(p.x, 0), _img.w - 1);
            p.y = MIN(MAX(p.y, 0), _img.h - 1);
            _pts[_sel] = [NSValue valueWithPoint:p];
            if (self.onPtsChanged) self.onPtsChanged();
            self.needsDisplay = YES;
        }
        return;
    }
    if ([chars isEqualToString:@"m"] && !(e.modifierFlags & (NSEventModifierFlagCommand |
                                                            NSEventModifierFlagControl))) {
        [self straightenEdges];
        return;
    }
    if ([chars isEqualToString:@"q"] && !(e.modifierFlags & (NSEventModifierFlagCommand |
                                                            NSEventModifierFlagControl))) {
        if (self.onQuality) self.onQuality();
        return;
    }
    if (code == 51 || code == 117) {          // Delete / forward delete
        if (_sel >= 4 && _sel < 8 && _pts.count == 4) {
            if ([self midMoved:_sel - 4]) {
                [self pushUndo];
                NSPoint a = _pts[(NSUInteger)(_sel - 4)].pointValue;
                NSPoint b = _pts[(NSUInteger)((_sel - 3) % 4)].pointValue;
                [self setMid:_sel - 4 toImage:NSMakePoint(0.5 * (a.x + b.x), 0.5 * (a.y + b.y))];
                if (self.onPtsChanged) self.onPtsChanged();
                self.needsDisplay = YES;
            }
            return;
        }
        if (_sel >= 0 && _sel < (NSInteger)_pts.count) {
            [self pushUndo];
            [_pts removeObjectAtIndex:_sel];
            _sel = -1;
            if (self.onPtsChanged) self.onPtsChanged();
            self.needsDisplay = YES;
        }
        return;
    }
    if ([chars isEqualToString:@"r"]) { [self clearPoints]; return; }
    if ([chars isEqualToString:@"f"]) { [self fit]; return; }
    if ([chars isEqualToString:@" "]) return;
    [super keyDown:e];
}

// -- drawing
- (void)drawRect:(NSRect)dirty {
    CGContextRef ctx = [NSGraphicsContext currentContext].CGContext;
    CGContextSetFillColorWithColor(ctx, COL(qwColors().panelBg).CGColor);
    CGContextFillRect(ctx, self.bounds);

    if (!_cg) {
        NSDictionary* attrs = @{
            NSFontAttributeName : [NSFont systemFontOfSize:15],
            NSForegroundColorAttributeName : COL(qwColors().panelSub)
        };
        NSString* text = TL("Drop an image here, or press ⌘O\n\nThen click the four corners you want squared up");
        NSSize sz = [text sizeWithAttributes:attrs];
        [text drawAtPoint:NSMakePoint((self.bounds.size.width - sz.width) / 2,
                                      (self.bounds.size.height - sz.height) / 2)
           withAttributes:attrs];
        return;
    }

    CGContextSaveGState(ctx);
    CGContextTranslateCTM(ctx, _ox, _oy);
    CGContextScaleCTM(ctx, _scale, _scale);
    CGContextSetInterpolationQuality(ctx, _scale < 1.0 ? kCGInterpolationHigh : kCGInterpolationNone);
    CGContextTranslateCTM(ctx, 0, _img.h);
    CGContextScaleCTM(ctx, 1, -1);
    CGContextDrawImage(ctx, CGRectMake(0, 0, _img.w, _img.h), _cg);
    CGContextRestoreGState(ctx);

    // quad
    if (_pts.count > 0) {
        NSMutableArray<NSValue*>* ordered = [NSMutableArray array];
        float mids[8] = {0, 0, 0, 0, 0, 0, 0, 0}, midsOrdered[8];
        const BOOL bent = ([self anyMidMoved] && _pts.count == 4);
        if (_pts.count == 4) {
            float in[8], out[8];
            [self getQuad:in];
            [self getMids:mids];
            orderHandles(in, mids, out, midsOrdered);
            for (int i = 0; i < 4; i++)
                [ordered addObject:[NSValue valueWithPoint:NSMakePoint(out[i * 2], out[i * 2 + 1])]];
        } else {
            [ordered addObjectsFromArray:_pts];
        }
        CGContextSetStrokeColorWithColor(ctx, COL(qwColors().crosshair).CGColor);
        CGContextSetLineWidth(ctx, 1.6);
        if (_pts.count == 4) {
            CGContextSetLineDash(ctx, 0, NULL, 0);
            for (int i = 0; i < 4; i++) {
                NSPoint a = [self toScreen:ordered[i].pointValue];
                NSPoint b = [self toScreen:ordered[(i + 1) % 4].pointValue];
                if (bent) {
                    // two segments through the bend point of this edge
                    NSPoint m = NSMakePoint(midsOrdered[i * 2], midsOrdered[i * 2 + 1]);
                    NSPoint ms = [self toScreen:m];
                    CGContextMoveToPoint(ctx, a.x, a.y);
                    CGContextAddLineToPoint(ctx, ms.x, ms.y);
                    CGContextAddLineToPoint(ctx, b.x, b.y);
                } else {
                    CGContextMoveToPoint(ctx, a.x, a.y);
                    CGContextAddLineToPoint(ctx, b.x, b.y);
                }
            }
        } else {
            CGFloat dash[2] = {5, 4};
            CGContextSetLineDash(ctx, 0, dash, 2);
            for (NSInteger i = 0; i < (NSInteger)ordered.count - 1; i++) {
                NSPoint a = [self toScreen:ordered[i].pointValue];
                NSPoint b = [self toScreen:ordered[i + 1].pointValue];
                CGContextMoveToPoint(ctx, a.x, a.y);
                CGContextAddLineToPoint(ctx, b.x, b.y);
            }
        }
        CGContextStrokePath(ctx);
        CGContextSetLineDash(ctx, 0, NULL, 0);
    }

    // points; the selected one wears an accent halo, which is the only reliable way to tell
    // which handle a drag or an arrow key is about to move
    for (NSInteger i = 0; i < (NSInteger)_pts.count; i++) {
        NSPoint s = [self toScreen:_pts[i].pointValue];
        const BOOL sel = (i == _sel);
        if (sel) {
            CGContextSetStrokeColorWithColor(ctx, COL(qwColors().accent).CGColor);
            CGContextSetLineWidth(ctx, 1.4);
            CGContextStrokeEllipseInRect(ctx, CGRectMake(s.x - 11, s.y - 11, 22, 22));
        }
        CGFloat r = sel ? 7 : 5.5;
        CGContextSetFillColorWithColor(ctx, COL(qwColors().accent).CGColor);
        CGContextFillEllipseInRect(ctx, CGRectMake(s.x - r, s.y - r, r * 2, r * 2));
        CGContextSetStrokeColorWithColor(ctx, COL(qwColors().ring).CGColor);
        CGContextSetLineWidth(ctx, 1.6);
        CGContextStrokeEllipseInRect(ctx, CGRectMake(s.x - r, s.y - r, r * 2, r * 2));
        NSString* n = [NSString stringWithFormat:@"%ld", (long)i + 1];
        NSDictionary* attrs = @{
            NSFontAttributeName : [NSFont boldSystemFontOfSize:10],
            NSForegroundColorAttributeName : COL(qwColors().pointLabel)
        };
        [n drawAtPoint:NSMakePoint(s.x + r + 3, s.y - r - 12) withAttributes:attrs];
    }

    // Bend points: small hollow rings so they read as secondary; filled once an edge is bent.
    if (_pts.count == 4) {
        float mo[8];
        {
            float q4[8], mids[8], qo[8];
            [self getQuad:q4];
            [self getMids:mids];
            orderHandles(q4, mids, qo, mo);
        }
        for (int e = 0; e < 4; e++) {
            NSPoint s = [self toScreen:NSMakePoint(mo[e * 2], mo[e * 2 + 1])];
            const BOOL sel = (_sel == 4 + e);
            const BOOL bentE = ([self midMoved:e]);
            if (sel) {
                CGContextSetStrokeColorWithColor(ctx, COL(qwColors().accent).CGColor);
                CGContextSetLineWidth(ctx, 1.2);
                CGContextStrokeEllipseInRect(ctx, CGRectMake(s.x - 9, s.y - 9, 18, 18));
            }
            CGContextSetStrokeColorWithColor(ctx, COL(bentE ? qwColors().accent : qwColors().ring).CGColor);
            CGContextSetLineWidth(ctx, 1.6);
            CGFloat r = sel ? 6.5 : 6;
            CGContextStrokeEllipseInRect(ctx, CGRectMake(s.x - r, s.y - r, r * 2, r * 2));
            if (bentE) {
                CGContextSetFillColorWithColor(ctx, COL(qwColors().accent).CGColor);
                CGContextFillEllipseInRect(ctx, CGRectMake(s.x - 2.4, s.y - 2.4, 4.8, 4.8));
            }
        }
    }

    // Four corner brackets around the point the magnet just landed on: the answer to
    // "did that snap?" without a line of text. markSnap: takes them down again.
    if (_snapMark >= 0 && _snapMark < (NSInteger)_pts.count) {
        NSPoint s = [self toScreen:_pts[_snapMark].pointValue];
        const CGFloat R = 13, arm = 5;
        const CGFloat dir[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        CGContextSetStrokeColorWithColor(ctx, COL(qwColors().accent).CGColor);
        CGContextSetLineWidth(ctx, 2);
        CGContextSetLineCap(ctx, kCGLineCapRound);
        for (int i = 0; i < 4; i++) {
            const CGFloat cx = s.x + dir[i][0] * R, cy = s.y + dir[i][1] * R;
            CGContextMoveToPoint(ctx, cx, cy);
            CGContextAddLineToPoint(ctx, cx - dir[i][0] * arm, cy);
            CGContextMoveToPoint(ctx, cx, cy);
            CGContextAddLineToPoint(ctx, cx, cy - dir[i][1] * arm);
        }
        CGContextStrokePath(ctx);
    }

    [self drawMagnifier:ctx];
}

- (void)showLoupeAt:(NSPoint)imagePoint {   // for screenshots: keep the magnifier on screen
    _hover = imagePoint;
    _hoverValid = YES;
    self.needsDisplay = YES;
}

- (void)clearHoverMarker {          // drop the loupe and the selection highlight before a screenshot
    _hoverValid = NO;
    _sel = -1;
    self.needsDisplay = YES;
}

// The magnifier can be dragged anywhere on the canvas; its spot is remembered between runs
// as an offset from the default bottom-right corner, so a resized window keeps it close.
static NSString* const kLoupeDx = @"LoupeDX";
static NSString* const kLoupeDy = @"LoupeDY";
static const CGFloat kLoupeSize = 150;
static const CGFloat kLoupeMargin = 14;

// Back to the default corner and forget the saved offset (double-click, and the self-test
// needs it so a second run does not start from a moved handle).
- (void)resetLoupeSpot {
    _loupePlaced = NO;
    _loupeOrg = [self defaultLoupeOrg];
    [NSUserDefaults.standardUserDefaults removeObjectForKey:kLoupeDx];
    [NSUserDefaults.standardUserDefaults removeObjectForKey:kLoupeDy];
}

// Default spot: the canvas corner furthest from whatever the loupe is looking at, so it
// does not cover the corner or the handle the user is working on. Bottom-right when idle.
- (CGPoint)defaultLoupeOrg {    CGFloat w = self.bounds.size.width, h = self.bounds.size.height;
    CGFloat x0 = kLoupeMargin, x1 = w - kLoupeSize - kLoupeMargin;
    CGFloat y0 = kLoupeMargin, y1 = h - kLoupeSize - kLoupeMargin;
    NSPoint t;
    BOOL have = NO;
    if (_sel >= 0 && _sel < (NSInteger)_pts.count) { t = _pts[_sel].pointValue; have = YES; }
    else if (_hoverValid) { t = _hover; have = YES; }
    if (!have || _scale <= 0) return CGPointMake(x1, y1);
    NSPoint tv = NSMakePoint(_ox + t.x * _scale, _oy + t.y * _scale);
    const CGFloat xs[2] = { x0, x1 }, ys[2] = { y0, y1 };
    CGFloat best = -1;
    CGPoint bc = CGPointMake(x1, y1);
    for (int i = 0; i < 2; i++) {
        for (int j = 0; j < 2; j++) {
            CGFloat dx = (xs[i] + kLoupeSize * 0.5) - tv.x;
            CGFloat dy = (ys[j] + kLoupeSize * 0.5) - tv.y;
            CGFloat d = dx * dx + dy * dy;
            if (d > best) { best = d; bc = CGPointMake(xs[i], ys[j]); }
        }
    }
    return bc;
}

- (CGRect)loupeBox {
    CGPoint org = [self defaultLoupeOrg];
    if (!_loupePlaced) {
        NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
        if ([d objectForKey:kLoupeDx]) {
            org.x += [d doubleForKey:kLoupeDx];
            org.y += [d doubleForKey:kLoupeDy];
            _loupePlaced = YES;
        }
    } else {
        org = _loupeOrg;
    }
    // never let it leave the canvas
    CGFloat maxX = MAX(0, self.bounds.size.width - kLoupeSize);
    CGFloat maxY = MAX(0, self.bounds.size.height - kLoupeSize);
    org.x = MIN(MAX(org.x, 0), maxX);
    org.y = MIN(MAX(org.y, 0), maxY);
    _loupeOrg = org;
    return CGRectMake(org.x, org.y, kLoupeSize, kLoupeSize);
}

- (BOOL)magnifierVisible {
    if (!_cg) return NO;
    if (_sel >= 0 && _sel < (NSInteger)_pts.count) return YES;
    return _hoverValid;
}

- (void)drawMagnifier:(CGContextRef)ctx {
    NSPoint target;
    if (_sel >= 0 && _sel < (NSInteger)_pts.count) target = _pts[_sel].pointValue;
    else if (_hoverValid) target = _hover;
    else return;
    if (!_cg) return;

    const CGFloat half = 9;
    CGRect box = [self loupeBox];
    CGRect src = CGRectMake(target.x - half, target.y - half, half * 2, half * 2);

    CGContextSaveGState(ctx);
    CGContextSetFillColorWithColor(ctx, COL(qwColors().loupeBg).CGColor);
    CGContextFillRect(ctx, box);
    CGImageRef sub = CGImageCreateWithImageInRect(_cg, src);
    if (sub) {
        CGContextSetInterpolationQuality(ctx, kCGInterpolationNone);
        CGContextTranslateCTM(ctx, box.origin.x, box.origin.y + box.size.height);
        CGContextScaleCTM(ctx, 1, -1);
        CGContextDrawImage(ctx, CGRectMake(0, 0, box.size.width, box.size.height), sub);
        CGImageRelease(sub);
    }
    CGContextRestoreGState(ctx);

    CGContextSetStrokeColorWithColor(ctx, [NSColor colorWithSRGBRed:0 green:0.745 blue:1 alpha:0.6].CGColor);
    CGContextSetLineWidth(ctx, 1);
    CGContextMoveToPoint(ctx, CGRectGetMidX(box), box.origin.y);
    CGContextAddLineToPoint(ctx, CGRectGetMidX(box), CGRectGetMaxY(box));
    CGContextMoveToPoint(ctx, box.origin.x, CGRectGetMidY(box));
    CGContextAddLineToPoint(ctx, CGRectGetMaxX(box), CGRectGetMidY(box));
    CGContextStrokePath(ctx);

    CGContextSetStrokeColorWithColor(ctx, COL(qwColors().crosshair).CGColor);
    CGContextSetLineWidth(ctx, 1.2);
    CGContextStrokeRect(ctx, box);

    // a hint that the box is a handle: border plus three grip dots in the top-left corner
    CGContextSetStrokeColorWithColor(ctx, COL(qwColors().panelEdge).CGColor);
    CGContextSetLineWidth(ctx, 1);
    CGContextStrokeRect(ctx, CGRectInset(box, -0.5, -0.5));
    CGContextSetFillColorWithColor(ctx, COL(qwColors().ring).CGColor);
    for (int i = 0; i < 3; i++)
        CGContextFillEllipseInRect(ctx, CGRectMake(box.origin.x + 6 + i * 5,
                                                   box.origin.y + 6, 2.4, 2.4));
}

// -- dropped files
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    return [sender.draggingPasteboard readObjectsForClasses:@[ NSURL.class ] options:nil].count
               ? NSDragOperationCopy
               : NSDragOperationNone;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    NSArray* urls = [sender.draggingPasteboard readObjectsForClasses:@[ NSURL.class ] options:nil];
    NSMutableArray<NSString*>* paths = [NSMutableArray array];
    for (NSURL* u in urls)
        if (u.isFileURL && u.path) [paths addObject:u.path];
    if (!paths.count) return NO;
    if (self.onOpenFiles) self.onOpenFiles(paths);
    return YES;
}
- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    if (!_didFit && _cg && self.bounds.size.width > 10) {
        _didFit = YES;
        [self fit];
    }
}
@end

// ---------------------------------------------------------------- toast

// A confirmation over the result: rounded translucent panel, green tick, white label.
// Fades in fast, waits, fades out, then removes itself.
@interface QWToastView : NSView
- (instancetype)initWithText:(NSString*)text;
@end

@implementation QWToastView {
    NSString* _text;
}

- (instancetype)initWithText:(NSString*)text {
    NSDictionary* attrs = @{
        NSFontAttributeName : [NSFont systemFontOfSize:15 weight:NSFontWeightMedium],
        NSForegroundColorAttributeName : [NSColor whiteColor]
    };
    NSSize tsz = [text sizeWithAttributes:attrs];
    const CGFloat icon = 20, gap = 9, padX = 22, padY = 15;
    CGFloat w = tsz.width + icon + gap + padX * 2;
    CGFloat h = MAX(tsz.height, icon) + padY * 2;
    self = [super initWithFrame:NSMakeRect(0, 0, w, h)];
    if (!self) return nil;
    _text = [text copy];
    return self;
}

- (BOOL)isFlipped { return NO; }

- (void)drawRect:(NSRect)dirty {
    NSRect b = self.bounds;
    NSBezierPath* path = [NSBezierPath bezierPathWithRoundedRect:b xRadius:14 yRadius:14];

    NSShadow* sh = [NSShadow new];
    sh.shadowColor = [NSColor colorWithWhite:0 alpha:0.35];
    sh.shadowBlurRadius = 16;
    sh.shadowOffset = NSMakeSize(0, -2);
    [NSGraphicsContext saveGraphicsState];
    [sh set];
    [[NSColor colorWithWhite:0.09 alpha:0.93] setFill];
    [path fill];
    [NSGraphicsContext restoreGraphicsState];

    const CGFloat icon = 20, gap = 9;
    NSDictionary* attrs = @{
        NSFontAttributeName : [NSFont systemFontOfSize:15 weight:NSFontWeightMedium],
        NSForegroundColorAttributeName : [NSColor whiteColor]
    };
    NSSize tsz = [_text sizeWithAttributes:attrs];
    CGFloat x = (b.size.width - (tsz.width + icon + gap)) / 2;
    // Green disc with a white tick, drawn rather than borrowed from SF Symbols so the
    // weight matches the label at any scale.
    const CGFloat cy = b.size.height / 2;
    NSRect disc = NSMakeRect(x, cy - icon / 2, icon, icon);
    [[NSColor colorWithRed:0.19 green:0.82 blue:0.35 alpha:1.0] setFill];
    [[NSBezierPath bezierPathWithOvalInRect:disc] fill];
    NSBezierPath* tick = [NSBezierPath bezierPath];
    [tick moveToPoint:NSMakePoint(x + icon * 0.30, cy)];
    [tick lineToPoint:NSMakePoint(x + icon * 0.45, cy - icon * 0.16)];
    [tick lineToPoint:NSMakePoint(x + icon * 0.71, cy + icon * 0.18)];
    tick.lineWidth = 2.0;
    tick.lineCapStyle = NSLineCapStyleRound;
    tick.lineJoinStyle = NSLineJoinStyleRound;
    [[NSColor whiteColor] setStroke];
    [tick stroke];
    [_text drawAtPoint:NSMakePoint(x + icon + gap, (b.size.height - tsz.height) / 2)
        withAttributes:attrs];
}
@end

// ---------------------------------------------------------------- result window

// How hard JPEG is squeezed. PNG ignores it, so the status line only says which preset is on.
static int qwQualityPref(void) {
    const int v = (int)[NSUserDefaults.standardUserDefaults integerForKey:@"Quality"];
    return (v >= 0 && v < QW_QUAL_COUNT) ? v : QW_QUAL_HIGH;
}

@interface QWResultSheet : NSObject <NSWindowDelegate>
- (instancetype)initWithImg:(const Img&)rgb
                       base:(NSString*)base
                        dir:(NSString*)dir
                     format:(int)format
                     parent:(NSWindow*)parent
                    onSaved:(void (^)(NSString* dir, NSString* path))onSaved;
// Batch work: the sheet offers "Save & next" (Return) and "Copy & next" (Cmd+C), so one
// keystroke finishes an image and lands on the next one.
@property(nonatomic) BOOL batch;
@property(nonatomic, copy) NSString* srcPath;
@property(nonatomic, copy) void (^onCopied)(void);
- (void)present;
- (void)saveNext:(id)sender;      // batch: write to the default name, then move on
@end

@implementation QWResultSheet {
    NSWindow* _win;
    QWPreviewView* _view;
    NSTextField* _info;
    NSSavePanel* _panel;
    NSView* _bar;
    NSWindow* _parent;
    Img _rgb;
    NSString* _base;
    NSString* _dir;
    int _format;
    void (^_onSaved)(NSString*, NSString*);
    NSButton *_btnCopy, *_btnSave, *_btnSaveNext, *_btnClose;
    QWToastView* _toast;
}
- (instancetype)initWithImg:(const Img&)rgb
                       base:(NSString*)base
                        dir:(NSString*)dir
                     format:(int)format
                     parent:(NSWindow*)parent
                    onSaved:(void (^)(NSString*, NSString*))onSaved {
    self = [super init];
    if (!self) return nil;
    _rgb = rgb;
    _base = base.length ? base : TL("Result");
    _dir = dir;
    _format = format;
    _onSaved = [onSaved copy];

    _parent = parent;
    _win = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 760, 620)
                                       styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                         backing:NSBackingStoreBuffered
                                           defer:NO];
    // The window paints its own light background, so keep AppKit controls in light mode
    // as well -- otherwise dark mode turns every button into invisible grey text.
    _win.title = [NSString stringWithFormat:@"%@ — %@%@", TL("Result"), _base, TL("_rectified")];
    _win.delegate = self;
    _win.releasedWhenClosed = NO;

    NSView* root = [[NSView alloc] initWithFrame:_win.contentView.bounds];
    root.wantsLayer = YES;
    _win.contentView = root;

    _view = [[QWPreviewView alloc] initWithFrame:NSMakeRect(0, 46, 760, 574)];
    [root addSubview:_view];

    _bar = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 760, 46)];
    [root addSubview:_bar];
    _info = mkLabel([NSString stringWithFormat:TL("%d × %d px"), rgb.w, rgb.h], 12,
                    [NSColor secondaryLabelColor]);
    _info.frame = NSMakeRect(16, 14, 220, 20);
    [_bar addSubview:_info];

    _btnCopy = mkButton(TL("Copy image"), self, @selector(copyImage:));
    _btnCopy.keyEquivalent = @"c";            // Cmd+C anywhere in the result window
    _btnCopy.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    [_bar addSubview:_btnCopy];
    _btnSaveNext = mkButton(TL("Save & next"), self, @selector(saveNext:));
    [_bar addSubview:_btnSaveNext];
    _btnSave = mkButton(TL("Save…"), self, @selector(save:));
    _btnSave.keyEquivalent = @"\r";
    [_bar addSubview:_btnSave];
    _btnClose = mkButton(TL("Close"), self, @selector(close:));
    _btnClose.keyEquivalent = @"\e";          // Esc leaves without saving
    _btnCopy.toolTip = @"⌘C";
    _btnClose.toolTip = @"Esc";
    [_bar addSubview:_btnClose];

    CGImageRef cg = ImgToCGImage(_rgb);
    if (cg) [_view takeImage:cg];

    CGFloat w = MIN(MAX(rgb.w * 1.0, 520), 1100);
    CGFloat h = MIN(MAX(rgb.h * 1.0, 420), 820);
    [_win setContentSize:NSMakeSize(MAX(w, 620), MAX(h, 480))];
    [self layoutSubviews];
    return self;
}
- (void)layoutSubviews {
    NSSize sz = _win.contentView.bounds.size;
    _view.frame = NSMakeRect(0, 46, sz.width, sz.height - 46);
    _bar.frame = NSMakeRect(0, 0, sz.width, 46);
    _bar.autoresizingMask = NSViewWidthSizable | NSViewMaxYMargin;
    _view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    CGFloat x = sz.width - 16;
    _btnClose.frame = NSMakeRect(x - 80, 10, 80, 26);
    x -= 80 + 8;
    const CGFloat saveW = _batch ? 90 : 90;
    _btnSave.frame = NSMakeRect(x - saveW, 10, saveW, 26);
    x -= saveW + 8;
    if (_batch) {
        _btnSaveNext.frame = NSMakeRect(x - 110, 10, 110, 26);
        x -= 110 + 8;
    }
    _btnCopy.frame = NSMakeRect(x - 110, 10, 110, 26);
}
- (void)windowDidResize:(NSNotification*)n { [self layoutSubviews]; }
- (void)present {
    _btnSaveNext.hidden = !_batch;
    if (_batch) {
        _btnSave.title = TL("Save as…");
        _btnSave.keyEquivalent = @"s";            // Cmd+S still picks a spot
        _btnSave.keyEquivalentModifierMask = NSEventModifierFlagCommand;
        _btnSaveNext.keyEquivalent = @"\r";       // one Return finishes this image
        _btnCopy.title = TL("Copy & next");
        _btnCopy.toolTip = @"⌘C";
        _btnClose.title = TL("Skip");
        _btnClose.toolTip = TL("Leave this image for later");
    }
    [self layoutSubviews];
    [_parent beginSheet:_win completionHandler:nil];
}

// Batch: write the default name next to the source, then move straight on
- (void)saveNext:(id)sender {
    NSString* folder = _dir.length ? _dir : NSHomeDirectory();
    NSString* name = [NSString stringWithFormat:@"%@%@.%s", _base, TL("_rectified"),
                                               qwFormatExt(_format)];
    [[NSFileManager defaultManager] createDirectoryAtPath:folder
                                                 withIntermediateDirectories:YES
                                                                  attributes:nil
                                                                       error:NULL];
    [self writeTo:[NSURL fileURLWithPath:[folder stringByAppendingPathComponent:name]]
            quiet:YES];
}
- (void)close:(id)sender {
    [_parent endSheet:_win];
    [_win orderOut:nil];
}
// Straight into the clipboard, so the result can be dropped into a chat or a document
- (void)copyImage:(id)sender {
    CGImageRef cg = ImgToCGImage(_rgb);
    if (!cg) return;
    NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithCGImage:cg];
    NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    CGImageRelease(cg);
    NSPasteboard* pb = [NSPasteboard generalPasteboard];
    [pb clearContents];
    if (png) [pb setData:png forType:NSPasteboardTypePNG];
    [pb setData:[rep TIFFRepresentation] forType:NSPasteboardTypeTIFF];
    if (_batch && _onCopied) {        // taken away, so this image counts as done
        void (^next)(void) = _onCopied;
        [self close:nil];
        next();
        return;
    }
    [self showToast:TL("Copied the result to the clipboard")];
}

// Centre of the result window, above the picture
- (void)showToast:(NSString*)msg {
    if (_toast) [_toast removeFromSuperview];
    QWToastView* t = [[QWToastView alloc] initWithText:msg];
    NSRect b = _win.contentView.bounds;
    t.frame = NSMakeRect((b.size.width - t.frame.size.width) / 2,
                         b.origin.y + b.size.height * 0.55, t.frame.size.width,
                         t.frame.size.height);
    t.alphaValue = 0;
    [_win.contentView addSubview:t];
    _toast = t;

    __weak QWToastView* weakToast = t;
    __weak QWResultSheet* weakSelf = self;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext* ctx) {
        ctx.duration = 0.14;
        weakToast.animator.alphaValue = 1;
    } completionHandler:^{
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.1 * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{
            QWToastView* v = weakToast;
            if (!v) return;
            [NSAnimationContext runAnimationGroup:^(NSAnimationContext* ctx) {
                ctx.duration = 0.32;
                v.animator.alphaValue = 0;
            } completionHandler:^{
                [v removeFromSuperview];
                QWResultSheet* sheet = weakSelf;
                if (sheet && sheet->_toast == v) sheet->_toast = nil;
            }];
        });
    }];
}

- (void)flash:(NSString*)msg {
    _info.stringValue = msg;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.6 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
                       self->_info.stringValue =
                           [NSString stringWithFormat:TL("%d × %d px"), self->_rgb.w, self->_rgb.h];
                   });
}

- (void)save:(id)sender {
    _panel = [NSSavePanel new];
    NSMutableArray<UTType*>* types = [NSMutableArray array];
    for (int f = 1; f < QW_FMT_COUNT; f++) {
        if (!qwFormatCanWrite(f)) continue;
        UTType* t = [UTType typeWithFilenameExtension:[NSString stringWithUTF8String:qwFormatExt(f)]];
        if (t) [types addObject:t];
    }
    if (types.count) _panel.allowedContentTypes = types;
    _panel.nameFieldStringValue = [NSString stringWithFormat:@"%@%@.%s", _base, TL("_rectified"),
                                   qwFormatExt(_format)];
    if (_dir.length) _panel.directoryURL = [NSURL fileURLWithPath:_dir];
    __weak QWResultSheet* weakSelf = self;
    [_panel beginSheetModalForWindow:_win completionHandler:^(NSModalResponse resp) {
        QWResultSheet* self2 = weakSelf;
        if (!self2 || resp != NSModalResponseOK) return;
        [self2 writeTo:self2->_panel.URL quiet:NO];
    }];
}
- (void)writeTo:(NSURL*)url quiet:(BOOL)quiet {
    if (url.pathExtension.length == 0) {
        url = [url URLByAppendingPathExtension:
                         [NSString stringWithUTF8String:qwFormatExt(_format)]];
    }
    // 300 dpi: a squared-up page is meant to be printed, and without it the viewer guesses.
    BOOL ok = saveImageFile(_rgb, url.fileSystemRepresentation, qwQualityJpeg(qwQualityPref()), 300);
    if (!ok) {
        NSAlert* a = [NSAlert new];
        a.messageText = TL("Save failed");
        a.informativeText = [NSString stringWithFormat:TL("Cannot write to this location:\n%@"), url.path];
        [a beginSheetModalForWindow:_win completionHandler:nil];
        return;
    }
    _dir = url.URLByDeletingLastPathComponent.path;
    if (_onSaved) _onSaved(_dir, url.path);
    if (quiet) { [self close:nil]; return; }
    NSAlert* a = [NSAlert new];
    a.messageText = TL("Saved");
    a.informativeText = [NSString stringWithFormat:TL("Saved to:\n%@"), url.path];
    [a beginSheetModalForWindow:_win completionHandler:nil];
}
@end

// ---------------------------------------------------------------- main window

// ---------------------------------------------------------------- batch list cells

// Selected row: a soft rounded block with an accent bar, instead of the system blue.
@interface QWFileRow : NSTableRowView
@end

@implementation QWFileRow
- (void)drawSelectionInRect:(NSRect)dirty {
    NSRect r = NSInsetRect(self.bounds, 4, 2);
    NSBezierPath* p = [NSBezierPath bezierPathWithRoundedRect:r xRadius:5 yRadius:5];
    // a light wash on dark windows, a darker wash on light ones: one rule, both themes
    const uint32_t bg = qwColors().appBg;
    const BOOL darkBg = ((bg >> 16 & 0xFF) + (bg >> 8 & 0xFF) + (bg & 0xFF)) < 3 * 128;
    [(darkBg ? [NSColor colorWithWhite:1 alpha:0.10]
             : [NSColor colorWithWhite:0 alpha:0.06]) setFill];
    [p fill];
    [COL(qwColors().accent) setFill];
    NSRect bar = NSMakeRect(r.origin.x, r.origin.y + 4, 3, r.size.height - 8);
    [[NSBezierPath bezierPathWithRoundedRect:bar xRadius:1.5 yRadius:1.5] fill];
}
@end

// "3 of 5 done" as a bar: a thin track with the finished part filled in green.
@interface QWListBar : NSView
@property (nonatomic) CGFloat frac;
@end

@implementation QWListBar
- (BOOL)isFlipped { return NO; }
- (void)drawRect:(NSRect)dirty {
    const NSRect b = self.bounds;
    const CGFloat r = b.size.height / 2;
    NSBezierPath* track = [NSBezierPath bezierPathWithRoundedRect:b xRadius:r yRadius:r];
    [COL(qwColors().hair) setFill];
    [track fill];
    if (_frac <= 0) return;
    NSRect f = b;
    f.size.width = MAX(b.size.height, b.size.width * MIN(1.0, _frac));
    NSBezierPath* fill = [NSBezierPath bezierPathWithRoundedRect:f xRadius:r yRadius:r];
    [COL(qwColors().sideOk) setFill];
    [fill fill];
}
@end

// One row: 36 px thumbnail, file name, then either its place in the queue or a green tick.
@interface QWFileCell : NSTableCellView
@property (nonatomic, strong) NSImageView* thumb;
@property (nonatomic, strong) NSTextField* name;
@property (nonatomic, strong) NSTextField* sub;
@property (nonatomic, strong) NSImageView* tick;
@end

@implementation QWFileCell
@end

@interface QWController : NSObject <NSApplicationDelegate, NSWindowDelegate, NSTextFieldDelegate,
                                   NSTableViewDataSource, NSTableViewDelegate>
- (void)showToast:(NSString*)msg;
- (int)enhMode;
- (int)refineMode;
- (void)applyRefine;
- (int)pdfSize;
- (int)quality;
- (void)cycleQuality:(id)sender;
- (NSString*)resultPathForRow:(NSInteger)row;
- (NSString*)selectedResultPath;
- (NSInteger)selectedPageIndex;
- (void)moveSelectedPageBy:(NSInteger)delta;
- (void)pageMoveUp:(id)sender;
- (void)pageMoveDown:(id)sender;
- (void)pageRemove:(id)sender;
- (void)pagesRestore:(id)sender;
- (void)undoSave:(id)sender;
- (void)doTiff:(id)sender;
- (void)batchSkipDone:(id)sender;
- (void)batchRedoAll:(id)sender;
- (void)edgesStraight:(id)sender;
- (void)menuQuality:(NSMenuItem*)item;
- (void)menuPdfSize:(NSMenuItem*)item;
- (void)menuRefine:(NSMenuItem*)item;
- (void)rememberPage:(NSString*)path;
- (void)applyEnhance;
@end

@implementation QWController {
    NSWindow* _win;
    QWCanvas* _canvas;
    NSView* _toolbar;
    NSView* _panel;
    QWPreviewView* _preview;
    NSTextField* _prevInfo;
    NSTextField* _prevCap;
    NSButton *_btnOpen, *_btnPaste, *_btnNew, *_btnWarp, *_btnDetect, *_btnClear, *_btnFit, *_btnSnap;
    NSButton *_btnEnh, *_btnPdf, *_btnRefine;
    NSPopUpButton* _popup;
    NSTextField *_fldW, *_fldH, *_status, *_chip, *_ratioLabel, *_wLabel, *_hLabel;
    NSButton *_chkAuto, *_chkPrev;
    NSButton* _btnTheme;
    NSString* _outBase;
    NSString* _srcPath;     // where the image came from; sets the save format
    NSString* _lastDir;
    int _mode;              // 0 auto / 1 free / 2 ratio
    CGFloat _ratio;
    Img _prevImg;
    CGFloat _prevScale;
    NSTimer* _debounce;
    BOOL _updating;
    QWResultSheet* _result;
    NSMutableArray* _toolbarItems;
    NSMutableArray* _seps;      // the hairline rules between toolbar groups
    NSString* _pendingPath;
    QWToastView* _toast;    // the short confirmation over the canvas

    // batch: the list on the left, one row per image
    NSView* _rootView;
    NSScrollView* _listPane;
    NSTableView* _table;
    NSMutableArray<NSString*>* _files;
    NSMutableArray<NSString*>* _pdfPages;   // this session's saved results, for one PDF
    NSMutableArray<NSDictionary*>* _pdfRemoved;   // pages taken out of it, with their old place
    NSMutableIndexSet* _doneIdx;
    NSTextField* _listHead;      // "3 of 5 done" above the batch list
    QWListBar* _listBar;         // the same figure as a progress bar
    NSMutableDictionary<NSString*, id>* _thumbs;   // path -> NSImage, NSNull while loading
    NSInteger _selIdx;
    BOOL _loadingRow;
    NSMutableArray<NSString*>* _openQueue;   // Finder hands several files over, one call each
    NSString* _lastSavedPath;   // the result the last save wrote, so it can be taken back
    NSString* _lastSavedSrc;
}

static NSString* ratioName(int i) {
    switch (i) {
        case 0: return TL("Auto");
        case 1: return TL("Custom");
        case 2: return @"1 : 1";
        case 3: return @"4 : 3";
        case 4: return @"3 : 4";
        case 5: return @"16 : 9";
        case 6: return @"9 : 16";
        case 7: return TL("A4 portrait");
        case 8: return TL("A4 landscape");
        case 9: return TL("A3 portrait");
        case 10: return TL("Business card");
        default: return @"";
    }
}
static const CGFloat kRatioValues[] = {-1, -2, 1.0, 4.0 / 3, 3.0 / 4, 16.0 / 9, 9.0 / 16,
                                       210.0 / 297, 297.0 / 210, 297.0 / 420, 90.0 / 54};
static const int kRatioCount = 11;

- (void)applicationDidFinishLaunching:(NSNotification*)note {
    [self buildMenu];
    [self buildWindow];
    // Follow the system live: the palette is ours, so a flip needs a repaint.
    [NSApp addObserver:self
            forKeyPath:@"effectiveAppearance"
               options:NSKeyValueObservingOptionNew
               context:NULL];
    if (getenv("QW_TIMING")) fprintf(stderr, "launch to window %.0f ms\n", (nowSec() - gT0) * 1000);
    if (getenv("QW_SHOT")) [self grabForTesting];
    [NSApp activateIgnoringOtherApps:YES];
    // opened from the command line or by dropping a file on the icon
    NSArray<NSString*>* args = NSProcessInfo.processInfo.arguments;
    NSMutableArray<NSString*>* inputs = [NSMutableArray array];
    for (NSUInteger i = 1; i < args.count; i++) {
        NSString* a = args[i];
        if ([a hasPrefix:@"-"]) continue;
        if ([NSFileManager.defaultManager fileExistsAtPath:a]) [inputs addObject:a];
    }
    if (inputs.count) [self openInputs:inputs];
    if (NSProcessInfo.processInfo.environment[@"QW_SELFTEST"]) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.0 * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{ [self runSelfTest]; });
        return;
    }
    [self maybeTakeShot];
    if (!_canvas && _pendingPath.length) {
        NSString* p = _pendingPath;
        _pendingPath = nil;
        [self loadPath:p];
    } else if (_pendingPath.length) {
        NSString* p = _pendingPath;
        _pendingPath = nil;
        [self loadPath:p];
    }
}

// Self-test: simulate real clicks and Return, checking activation suppression, preview,
// warping and New task
- (void)runSelfTest {
    __block int fails = 0;
    NSString* shotPath = NSProcessInfo.processInfo.environment[@"QW_SELFTEST_SHOT"];
    void (^report)(BOOL, NSString*) = ^(BOOL ok, NSString* what) {
        fprintf(stderr, "%s  %s\n", ok ? "PASS" : "FAIL", what.UTF8String);
        if (!ok) fails++;
    };

    NSArray<NSString*>* args0 = NSProcessInfo.processInfo.arguments;
    report(_canvas.pointCount == 4, @"four points detected on load");

    // Image coordinates -> window coordinates. Ask the canvas where the photo is drawn, so
    // this still holds after the preview panel appears and the photo is re-fitted.
    void (^clickAtMod)(CGFloat, CGFloat, NSEventModifierFlags) = ^(CGFloat ix, CGFloat iy,
                                                                 NSEventModifierFlags flags) {
        const Img* im = [_canvas imagePtr];
        NSRect ir = [_canvas imageRectInView];
        if (!im || im->w <= 0 || NSWidth(ir) < 1) return;
        CGFloat s = NSWidth(ir) / (CGFloat)im->w;
        NSPoint inView = NSMakePoint(NSMinX(ir) + ix * s, NSMinY(ir) + iy * s);
        NSPoint inWin = [_canvas convertPoint:inView toView:nil];
        NSEvent* down = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:inWin
                                      modifierFlags:flags timestamp:0 windowNumber:_win.windowNumber
                                            context:nil eventNumber:0 clickCount:1 pressure:1];
        [_canvas mouseDown:down];
        NSEvent* up = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:inWin
                                    modifierFlags:flags timestamp:0 windowNumber:_win.windowNumber
                                          context:nil eventNumber:0 clickCount:1 pressure:0];
        [_canvas mouseUp:up];
    };
    void (^clickAt)(CGFloat, CGFloat) = ^(CGFloat ix, CGFloat iy) {
        clickAtMod(ix, iy, 0);
    };

    // the first click after activation must not place a point
    [_canvas clearPoints];
    _canvas.suppressNextClick = YES;
    clickAt(519, 299);
    report(_canvas.pointCount == 0, @"First click after activation is swallowed");

    clickAt(519, 299);
    clickAt(2051, 179);
    clickAt(2181, 1651);
    clickAt(398, 1781);
    report(_canvas.pointCount == 4, @"Four simulated clicks give exactly four points");
    report(!_panel.hidden, @"Preview panel appears once the four points are set");

    // The panel takes width away from the canvas, so the photo has to be re-fitted around it
    NSRect ir = [_canvas imageRectInView];
    NSRect cvr = _canvas.bounds;
    report(NSMinX(ir) >= -0.5 && NSMaxX(ir) <= NSWidth(cvr) + 0.5 &&
           NSMinY(ir) >= -0.5 && NSMaxY(ir) <= NSHeight(cvr) + 0.5,
           @"The photo stays inside the canvas, clear of the preview panel");
    report(fabs((NSMinX(ir) + NSMaxX(ir)) * 0.5 - NSMidX(cvr)) < 2.0 &&
           fabs((NSMinY(ir) + NSMaxY(ir)) * 0.5 - NSMidY(cvr)) < 2.0,
           @"The fitted photo is centred in the canvas");
    report(_panel.frame.origin.x + 0.5 >= NSMaxX(ir), @"Preview panel starts where the photo ends");
    NSSize os = [self outSize];
    report(os.width > 1000 && os.height > 1000, @"Automatic size estimate is sane");

    // Return warps, through the keyboard path
    NSEvent* ret = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
                               modifierFlags:0 timestamp:0 windowNumber:_win.windowNumber
                                     context:nil characters:@"\r"
                    charactersIgnoringModifiers:@"\r" isARepeat:NO keyCode:36];
    [_canvas keyDown:ret];
    report(_win.attachedSheet != nil, @"Enter opens the result window");
    NSWindow* sheet = _win.attachedSheet;
    if (sheet && shotPath.length) {
        NSView* sv = sheet.contentView;
        NSBitmapImageRep* rep = [sv bitmapImageRepForCachingDisplayInRect:sv.bounds];
        [sv cacheDisplayInRect:sv.bounds toBitmapImageRep:rep];
        [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
            writeToFile:shotPath atomically:YES];
    }
    if (sheet) [_win endSheet:sheet];

    // the Smart detect button
    [_canvas clearPoints];
    [self doDetect:nil];
    report(_canvas.pointCount == 4, @"Smart detect produced four points again");

    // language lives in the menu bar now, and switching there still retitles everything
    NSMenuItem* langItem = nil;
    for (NSMenuItem* top in NSApp.mainMenu.itemArray) {
        for (NSMenuItem* sub in top.submenu.itemArray) {
            if (sub.submenu && sub.submenu.numberOfItems == 3) {
                for (NSMenuItem* li in sub.submenu.itemArray)
                    if (li.action == @selector(menuLanguage:)) { langItem = li; break; }
            }
            if (langItem) break;
        }
        if (langItem) break;
    }
    report(langItem != nil, @"Language submenu is in the menu bar");
    if (langItem) {
        const int was = qwLanguage();
        NSMenuItem* target = langItem;
        for (NSMenuItem* li in langItem.menu.itemArray)
            if (li.tag == (was == QW_LANG_ZH ? QW_LANG_EN : QW_LANG_ZH)) target = li;
        [self menuLanguage:target];
        report(qwLanguage() != was, @"menu switch changes the language");
        report(_btnOpen.title.length > 0, @"toolbar is retitled after the switch");
        for (NSMenuItem* li in NSApp.mainMenu.itemArray) {
            for (NSMenuItem* sub in li.submenu.itemArray)
                if (sub.submenu && sub.submenu.numberOfItems == 3)
                    for (NSMenuItem* x in sub.submenu.itemArray)
                        if (x.tag == (was == QW_LANG_ZH ? QW_LANG_ZH : QW_LANG_EN)) [self menuLanguage:x];
        }
        report(qwLanguage() == was, @"menu puts the language back");
    }

    // The magnet, and the Cmd override, on this front end too. Detection knows where the
    // page corners are, so click a few pixels off one instead of guessing.
    {
        float q[8];
        [_canvas getQuad:q];
        const CGFloat cx = q[0], cy = q[1];
        [_canvas clearPoints];
        // the result window just closed, which arms the click swallower; we are not testing it
        _canvas.suppressNextClick = NO;
        clickAt(cx + 12, cy + 12);        // 12 image px: well inside 14 screen px here
        report(_canvas.pointCount == 1, @"One click gives one point");
        float got[8] = {0};
        [_canvas getQuad:got];
        report(fabs(got[0] - cx) < 8 && fabs(got[1] - cy) < 8,
               @"A click near a corner is pulled onto it");
        report([_canvas snapMark] == 0, @"And that corner is bracketed");

        [_canvas clearPoints];
        clickAtMod(cx + 12, cy + 12, NSEventModifierFlagCommand);
        float free[8] = {0};
        [_canvas getQuad:free];
        report(fabs(free[0] - (cx + 12)) < 6 && fabs(free[1] - (cy + 12)) < 6,
               @"Cmd keeps that one point where it was put");
        report([_canvas snapMark] == -1, @"A point placed by hand gets no brackets");
    }

    // the magnifier is a draggable handle
    [_canvas clearPoints];
    // The self-test drags the magnifier and saves where it put it; drop that saved spot
    // first, or a second run starts from a moved handle and "back in the corner" fails.
    [NSUserDefaults.standardUserDefaults removeObjectForKey:kLoupeDx];
    [NSUserDefaults.standardUserDefaults removeObjectForKey:kLoupeDy];
    [_canvas resetLoupeSpot];
    clickAt(519, 299);              // one point, so the magnifier is on screen
    [self doDetect:nil];
    NSSize cb = _canvas.bounds.size;
    NSRect loupeStart = [_canvas loupeBox];
    report(loupeStart.size.width > 100 && NSMaxX(loupeStart) <= cb.width + 0.5 &&
           NSMaxY(loupeStart) <= cb.height + 0.5,
           @"Magnifier starts inside the canvas");
    // it parks itself in the corner furthest from the point it is enlarging, never on top of it
    clickAt(1300, 1000);
    NSRect box2 = [_canvas loupeBox];
    NSRect ir2 = [_canvas imageRectInView];
    const Img* im2 = [_canvas imagePtr];
    NSPoint mid = NSMakePoint(NSMinX(ir2), NSMinY(ir2));
    if (im2 && im2->w > 0 && im2->h > 0)
        mid = NSMakePoint(NSMinX(ir2) + 1300 * NSWidth(ir2) / im2->w,
                          NSMinY(ir2) + 1000 * NSHeight(ir2) / im2->h);
    report(!NSPointInRect(mid, box2), @"The magnifier keeps clear of the point being looked at");
    NSPoint from = NSMakePoint(loupeStart.origin.x + 40, loupeStart.origin.y + 40);
    NSPoint to = NSMakePoint(120, 120);
    NSInteger before = _canvas.pointCount;
    void (^drag)(NSPoint, NSPoint) = ^(NSPoint a, NSPoint b) {
        NSEvent* d = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:[_canvas convertPoint:a toView:nil]
                                  modifierFlags:0 timestamp:0 windowNumber:_win.windowNumber
                                        context:nil eventNumber:0 clickCount:1 pressure:1];
        [_canvas mouseDown:d];
        NSEvent* m = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDragged location:[_canvas convertPoint:b toView:nil]
                                   modifierFlags:0 timestamp:0 windowNumber:_win.windowNumber
                                         context:nil eventNumber:0 clickCount:1 pressure:1];
        [_canvas mouseDragged:m];
        NSEvent* u = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:[_canvas convertPoint:b toView:nil]
                                   modifierFlags:0 timestamp:0 windowNumber:_win.windowNumber
                                         context:nil eventNumber:0 clickCount:1 pressure:0];
        [_canvas mouseUp:u];
    };
    drag(from, to);
    NSRect loupeMoved = [_canvas loupeBox];
    report(loupeMoved.origin.x < cb.width - 300, @"Dragging the magnifier moves it");
    report(_canvas.pointCount == before, @"Dragging the magnifier places no corner");
    report([NSUserDefaults.standardUserDefaults objectForKey:@"LoupeDX"] != nil,
           @"Magnifier position is remembered");

    // double-click puts it back
    NSPoint inside = NSMakePoint(loupeMoved.origin.x + 30, loupeMoved.origin.y + 30);
    NSEvent* dc = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                                     location:[_canvas convertPoint:inside toView:nil]
                                modifierFlags:0 timestamp:0 windowNumber:_win.windowNumber
                                      context:nil eventNumber:0 clickCount:2 pressure:1];
    [_canvas mouseDown:dc];
    NSRect loupeBack = [_canvas loupeBox];
    report(fabs(loupeBack.origin.x - loupeStart.origin.x) < 1 && fabs(loupeBack.origin.y - loupeStart.origin.y) < 1,
           @"Double-click puts the magnifier back");
    [NSUserDefaults.standardUserDefaults removeObjectForKey:@"LoupeDX"];
    [NSUserDefaults.standardUserDefaults removeObjectForKey:@"LoupeDY"];

    // batch: a folder becomes a list, saving one moves straight on to the next
    NSString* dir = [NSTemporaryDirectory() stringByAppendingPathComponent:@"qw_self_batch"];
    NSFileManager* fm = NSFileManager.defaultManager;
    [fm removeItemAtPath:dir error:NULL];
    [fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL];
    NSString* src = _srcPath;
    for (int i = 1; i <= 3; i++) {
        [fm copyItemAtPath:src
                    toPath:[dir stringByAppendingPathComponent:
                                             [NSString stringWithFormat:@"page%d.jpg", i]]
                     error:NULL];
    }
    [self openInputs:@[ dir ]];
    report(_files.count == 3, @"Folder import lists three images");
    report(!_listPane.hidden, @"Batch list appears");
    report(_selIdx == 0, @"Batch starts on the first image");

    // the canvas is narrower now, so map the corners again
    NSSize b2 = _canvas.bounds.size;
    CGFloat sc2 = MIN(b2.width / 2600.0, b2.height / 2000.0) * 0.94;
    CGFloat ox2 = (b2.width - 2600 * sc2) / 2, oy2 = (b2.height - 2000 * sc2) / 2;
    void (^click2)(CGFloat, CGFloat) = ^(CGFloat ix, CGFloat iy) {
        NSPoint inView = NSMakePoint(ix * sc2 + ox2, iy * sc2 + oy2);
        NSPoint inWin = [_canvas convertPoint:inView toView:nil];
        NSEvent* d = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:inWin
                                  modifierFlags:0 timestamp:0 windowNumber:_win.windowNumber
                                        context:nil eventNumber:0 clickCount:1 pressure:1];
        [_canvas mouseDown:d];
        NSEvent* u = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:inWin
                                  modifierFlags:0 timestamp:0 windowNumber:_win.windowNumber
                                        context:nil eventNumber:0 clickCount:1 pressure:0];
        [_canvas mouseUp:u];
    };
    [_canvas clearPoints];
    click2(519, 299);
    click2(2051, 179);
    click2(2181, 1651);
    click2(398, 1781);
    NSEvent* ret2 = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
                               modifierFlags:0 timestamp:0 windowNumber:_win.windowNumber
                                     context:nil characters:@"\r"
                    charactersIgnoringModifiers:@"\r" isARepeat:NO keyCode:36];
    [_canvas keyDown:ret2];
    report(_result != nil && _result.batch, @"Batch warp offers the result sheet");
    NSString* shot2 = NSProcessInfo.processInfo.environment[@"QW_SELFTEST_SHOT2"];
    if (shot2.length && _win.attachedSheet) {
        NSView* sv = _win.attachedSheet.contentView;
        NSBitmapImageRep* rp = [sv bitmapImageRepForCachingDisplayInRect:sv.bounds];
        [sv cacheDisplayInRect:sv.bounds toBitmapImageRep:rp];
        [[rp representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
            writeToFile:shot2 atomically:YES];
    }
    [_result saveNext:nil];                       // what Return does inside that sheet
    report([_doneIdx containsIndex:0], @"Save & next ticks off the first image");
    report(_selIdx == 1, @"Batch moves on to the second image");
    NSString* out1 = [dir stringByAppendingPathComponent:
                              [NSString stringWithFormat:@"page1%@.jpg", TL("_rectified")]];
    report([fm fileExistsAtPath:out1], @"The result lands next to the source, no dialog");

    // The page list in front of the PDF: take the page out, put it back, and read the status the
    // export leaves behind — a UTF-8 path in a %s slot used to come out as mojibake there.
    [self loadIndex:0];
    report([self selectedPageIndex] == 0, @"The done row maps to its page");
    [self pageRemove:nil];
    report(_pdfPages.count == 0 && _pdfRemoved.count == 1, @"Removing a page takes it out of the PDF");
    report([_status.stringValue containsString:
                            [NSString stringWithFormat:TL("Removed from the PDF (%d pages left)"), 0]],
           @"and says how many are left");
    [self pagesRestore:nil];
    report(_pdfPages.count == 1 && _pdfRemoved.count == 0, @"Putting them back restores the page");
    [self doPdf:nil];
    report([_status.stringValue containsString:TL("_scanned")],
           @"The PDF status names the file it wrote");

    // the finished image must still be ticked when the same folder is opened again
    [self openInputs:@[ dir ]];
    report([_doneIdx containsIndex:0], @"A finished image stays ticked after reopening");
    report(_selIdx == 1, @"Reopening starts on the first unfinished image");
    [fm removeItemAtPath:dir error:NULL];

    // Eight handles: the canvas keeps a bend point on its own edge, moves only that edge, and
    // straightens everything again from the menu action.
    {
        [self loadIndex:0];
        report(![_canvas anyMidMoved], @"A detected quad starts with straight edges");
        float q4[8], mids[8];
        [_canvas getQuad:q4];
        [_canvas getMids:mids];
        BOOL onEdge = YES;
        for (int e = 0; e < 4; e++) {
            const int n = (e + 1) % 4;
            onEdge = onEdge &&
                     fabsf(mids[e * 2] - 0.5f * (q4[e * 2] + q4[n * 2])) < 0.01f &&
                     fabsf(mids[e * 2 + 1] - 0.5f * (q4[e * 2 + 1] + q4[n * 2 + 1])) < 0.01f;
        }
        report(onEdge, @"Every bend point sits on the middle of its edge");
        float bent[8];
        for (int i = 0; i < 8; i++) bent[i] = mids[i];
        bent[1] -= 40.f;
        Img viaMesh = warpByMesh(*[_canvas imagePtr], q4, bent, 200, 150);
        Img viaQuad = warpByQuad(*[_canvas imagePtr], q4, 200, 150);
        report(viaMesh.ok() && viaQuad.ok(), @"Both warps run on the same points");
        [self edgesStraight:nil];   // nothing bent yet: it refuses, and that is the point
        report([_status.stringValue containsString:TL("No bent edges to straighten")],
               @"The straighten action says when there is nothing to do");
    }

    // Two images handed over in one go (Finder's "Open" on a multi-selection, or a drop of
    // several files) must arrive as one batch instead of one after another.
    if (args0.count > 1) {
        NSFileManager* fm3 = NSFileManager.defaultManager;
        NSString* d3 = [NSTemporaryDirectory() stringByAppendingPathComponent:@"qw_selftest_multi"];
        [fm3 removeItemAtPath:d3 error:NULL];
        [fm3 createDirectoryAtPath:d3 withIntermediateDirectories:YES attributes:nil error:NULL];
        NSString* a3 = [d3 stringByAppendingPathComponent:@"one.jpg"];
        NSString* b3 = [d3 stringByAppendingPathComponent:@"two.jpg"];
        [fm3 copyItemAtPath:args0[1] toPath:a3 error:NULL];
        [fm3 copyItemAtPath:args0[1] toPath:b3 error:NULL];
        [self application:NSApp openFile:a3];
        [self application:NSApp openFile:b3];
        [self flushOpenedFiles];
        report(_files.count == 2, @"Two files opened at once become one batch");
        report(!_listPane.hidden, @"and the batch list comes with them");
        report(_canvas.pointCount == 4, @"the first image is loaded and detected");
        [fm3 removeItemAtPath:d3 error:NULL];
    }

    // new task
    [self doNew:nil];
    report(![_canvas hasImage] && _canvas.pointCount == 0, @"New task clears the image and all points");

    fprintf(stderr, "%s\n", fails ? "Self-test failed" : "Self-test passed");
    [NSApp terminate:nil];
}

// Debug hook: QW_SHOT=<path> renders the window to a PNG and exits (no screen-recording permission needed)
- (void)maybeTakeShot {
    NSString* shot = NSProcessInfo.processInfo.environment[@"QW_SHOT"];
    if (!shot.length) return;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.5 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        NSString* hover = NSProcessInfo.processInfo.environment[@"QW_SHOT_HOVER"];
        if (hover.length) {                      // "x,y" in image pixels: show the magnifier there
            NSArray* xy = [hover componentsSeparatedByString:@","];
            if (xy.count == 2)
                [self->_canvas showLoupeAt:NSMakePoint([(NSString*)xy[0] doubleValue], [(NSString*)xy[1] doubleValue])];
        } else if ([self->_canvas respondsToSelector:@selector(clearHoverMarker)]) {
            [self->_canvas clearHoverMarker];
        }
        NSString* bend = NSProcessInfo.processInfo.environment[@"QW_SHOT_BEND"];
        if (bend.length) {   // "edge,dx,dy" in image pixels: bend one edge, refresh, then capture
            NSArray* f = [bend componentsSeparatedByString:@","];
            if (f.count == 3) {
                const NSInteger e = [(NSString*)f[0] integerValue];
                NSPoint m = [self->_canvas midOfEdge:e];
                m.x += [(NSString*)f[1] doubleValue];
                m.y += [(NSString*)f[2] doubleValue];
                [self->_canvas setMid:e toImage:m];
                [self pointsChanged];
                [self refreshPreview];   // the debounce would miss the capture
            }
        }
        NSView* v = self->_win.contentView;
        NSBitmapImageRep* rep = [v bitmapImageRepForCachingDisplayInRect:v.bounds];
        [v cacheDisplayInRect:v.bounds toBitmapImageRep:rep];
        NSData* d = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        [d writeToFile:shot atomically:YES];
        NSString* result = NSProcessInfo.processInfo.environment[@"QW_SHOT_RESULT"];
        if (result.length) {
            [self doWarp:nil];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.2 * NSEC_PER_SEC)),
                           dispatch_get_main_queue(), ^{
                NSWindow* sheet = self->_win.attachedSheet;
                NSView* sv = sheet ? sheet.contentView : self->_win.contentView;
                NSBitmapImageRep* r2 = [sv bitmapImageRepForCachingDisplayInRect:sv.bounds];
                [sv cacheDisplayInRect:sv.bounds toBitmapImageRep:r2];
                NSData* d2 = [r2 representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
                [d2 writeToFile:result atomically:YES];
                [NSApp terminate:nil];
            });
        } else {
            [NSApp terminate:nil];
        }
    });
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender { return YES; }

// Finder sends one of these per file, so selecting five images and choosing "Open" used to load
// them one after another — the last one won and the other four were never a batch. Collect for a
// moment, then open everything that arrived as one selection.
- (void)queueOpenedFile:(NSString*)filename {
    if (!_openQueue) _openQueue = [NSMutableArray new];
    [_openQueue addObject:filename];
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(flushOpenedFiles)
                                               object:nil];
    [self performSelector:@selector(flushOpenedFiles) withObject:nil afterDelay:0.12];
}

- (void)flushOpenedFiles {
    if (_openQueue.count == 0) return;
    NSArray* batch = _openQueue;
    _openQueue = [NSMutableArray new];
    // One plain image keeps the old feel: straight into the canvas, no list of one.
    BOOL isDir = NO;
    if (batch.count == 1 &&
        !([NSFileManager.defaultManager fileExistsAtPath:batch[0] isDirectory:&isDir] && isDir)) {
        [self loadPath:batch[0]];
        return;
    }
    [self openInputs:batch];
}

- (BOOL)application:(NSApplication*)sender openFile:(NSString*)filename {
    // A folder is a batch, not an image: opening it as one used to end in "cannot read this file"
    // and an alert, even though the batch behind it loaded fine.
    [self queueOpenedFile:filename];
    return YES;
}

- (void)application:(NSApplication*)sender openFiles:(NSArray*)filenames {
    for (NSString* path in filenames) [self queueOpenedFile:path];
    [sender replyToOpenOrPrint:NSApplicationDelegateReplySuccess];
}

- (void)buildMenu {
    NSMenu* mainMenu = [NSMenu new];
    NSMenuItem* appItem = [NSMenuItem new];
    [mainMenu addItem:appItem];
    NSMenu* appMenu = [NSMenu new];
    [appMenu addItemWithTitle:TL("About QuadWarp") action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
    [appMenu addItem:[NSMenuItem separatorItem]];
    NSMenuItem* quit = [appMenu addItemWithTitle:TL("Quit QuadWarp") action:@selector(terminate:) keyEquivalent:@"q"];
    quit.target = NSApp;
    appItem.submenu = appMenu;

    NSMenuItem* fileItem = [NSMenuItem new];
    [mainMenu addItem:fileItem];
    NSMenu* fileMenu = [[NSMenu alloc] initWithTitle:TL("File")];
    NSMenuItem* mi = [fileMenu addItemWithTitle:TL("Open Image…") action:@selector(doOpen:) keyEquivalent:@"o"];
    mi.target = self;
    mi = [fileMenu addItemWithTitle:TL("Open Folder…") action:@selector(doOpenFolder:) keyEquivalent:@"O"];
    mi.target = self;
    mi = [fileMenu addItemWithTitle:TL("New Task") action:@selector(doNew:) keyEquivalent:@"n"];
    mi.target = self;
    [fileMenu addItem:[NSMenuItem separatorItem]];
    mi = [fileMenu addItemWithTitle:TL("Close Window") action:@selector(performClose:) keyEquivalent:@"w"];
    mi.target = nil;
    fileItem.submenu = fileMenu;

    NSMenuItem* editItem = [NSMenuItem new];
    [mainMenu addItem:editItem];
    NSMenu* editMenu = [[NSMenu alloc] initWithTitle:TL("Edit")];
    mi = [editMenu addItemWithTitle:TL("Undo") action:@selector(doUndo:) keyEquivalent:@"z"];
    mi.target = self;
    [editMenu addItem:[NSMenuItem separatorItem]];
    mi = [editMenu addItemWithTitle:TL("Paste from Clipboard") action:@selector(doPaste:) keyEquivalent:@"v"];
    mi.target = self;
    editItem.submenu = editMenu;

    NSMenuItem* viewItem = [NSMenuItem new];
    [mainMenu addItem:viewItem];
    NSMenu* viewMenu = [[NSMenu alloc] initWithTitle:TL("View")];
    mi = [viewMenu addItemWithTitle:TL("Fit to window") action:@selector(doFit:) keyEquivalent:@"f"];
    mi.target = self;
    mi = [viewMenu addItemWithTitle:TL("Next image") action:@selector(doNextImage:) keyEquivalent:@"]"];
    mi.target = self;
    mi = [viewMenu addItemWithTitle:TL("Previous image") action:@selector(doPrevImage:) keyEquivalent:@"["];
    mi.target = self;
    [viewMenu addItem:[NSMenuItem separatorItem]];
    NSMenu* langMenu = [[NSMenu alloc] initWithTitle:TL("Language")];
    struct { int tag; const char* en; const char* zh; } langs[] = {
        {QW_LANG_AUTO, "Follow system", "跟随系统"},
        {QW_LANG_EN, "English", "English"},
        {QW_LANG_ZH, "中文", "中文"},
    };
    const int active = qwLanguageIsAuto() ? QW_LANG_AUTO : qwLanguage();
    for (auto& l : langs) {
        NSMenuItem* li = [langMenu addItemWithTitle:
                                  (qwLanguage() == QW_LANG_ZH ? [NSString stringWithUTF8String:l.zh]
                                                              : [NSString stringWithUTF8String:l.en])
                                             action:@selector(menuLanguage:)
                                      keyEquivalent:@""];
        li.target = self;
        li.tag = l.tag;
        li.state = (li.tag == active) ? NSControlStateValueOn : NSControlStateValueOff;
    }
    mi = [viewMenu addItemWithTitle:TL("Language") action:nil keyEquivalent:@""];
    mi.submenu = langMenu;
    mi = [viewMenu addItemWithTitle:TL("Theme: Auto") action:@selector(menuTheme:) keyEquivalent:@""];
    mi.target = self;
    mi.tag = QW_THEME_AUTO;
    mi.state = (qwThemeMode() == QW_THEME_AUTO) ? NSControlStateValueOn : NSControlStateValueOff;
    mi = [viewMenu addItemWithTitle:TL("Theme: Light") action:@selector(menuTheme:) keyEquivalent:@""];
    mi.target = self;
    mi.tag = QW_THEME_LIGHT;
    mi.state = (qwThemeMode() == QW_THEME_LIGHT) ? NSControlStateValueOn : NSControlStateValueOff;
    mi = [viewMenu addItemWithTitle:TL("Theme: Dark") action:@selector(menuTheme:) keyEquivalent:@""];
    mi.target = self;
    mi.tag = QW_THEME_DARK;
    mi.state = (qwThemeMode() == QW_THEME_DARK) ? NSControlStateValueOn : NSControlStateValueOff;
    [viewMenu addItem:[NSMenuItem separatorItem]];
    mi = [viewMenu addItemWithTitle:TL("Auto-detect on load") action:@selector(menuToggle:) keyEquivalent:@""];
    mi.target = self;
    mi.tag = 1;
    mi.state = _chkAuto.state ? NSControlStateValueOn : NSControlStateValueOff;
    mi = [viewMenu addItemWithTitle:TL("Live preview") action:@selector(menuToggle:) keyEquivalent:@""];
    mi.target = self;
    mi.tag = 2;
    mi.state = _chkPrev.state ? NSControlStateValueOn : NSControlStateValueOff;
    viewItem.submenu = viewMenu;

    NSMenuItem* procItem = [NSMenuItem new];
    [mainMenu addItem:procItem];
    NSMenu* procMenu = [[NSMenu alloc] initWithTitle:TL("Process")];
    mi = [procMenu addItemWithTitle:TL("Warp") action:@selector(doWarp:) keyEquivalent:@"\r"];
    mi.target = self;
    mi = [procMenu addItemWithTitle:TL("Smart detect") action:@selector(doDetect:) keyEquivalent:@"i"];
    mi.target = self;
    mi = [procMenu addItemWithTitle:TL("Magnetic corners") action:@selector(menuSnap:) keyEquivalent:@"S"];
    mi.target = self;
    mi.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    mi.state = [self snapOn] ? NSControlStateValueOn : NSControlStateValueOff;
    mi = [procMenu addItemWithTitle:TL("Clear points") action:@selector(doClearPoints:) keyEquivalent:@""];
    mi.target = self;

    NSMenuItem* refineItem = [NSMenuItem new];
    [procMenu addItem:refineItem];
    NSMenu* refineMenu = [[NSMenu alloc] initWithTitle:TL("Refine")];
    for (int i = 0; i < QW_REFINE_COUNT; ++i) {
        NSMenuItem* ri = [refineMenu addItemWithTitle:TL(qwRefineLabel(i))
                                               action:@selector(menuRefine:)
                                        keyEquivalent:@""];
        ri.target = self;
        ri.tag = i;
        ri.state = ([self refineMode] == i) ? NSControlStateValueOn : NSControlStateValueOff;
    }
    refineItem.submenu = refineMenu;

    NSMenuItem* pdfItem = [NSMenuItem new];
    [procMenu addItem:pdfItem];
    NSMenu* pdfMenu = [[NSMenu alloc] initWithTitle:TL("PDF page")];
    for (int i = 0; i < QW_PDF_SIZE_COUNT; ++i) {
        NSMenuItem* pi = [pdfMenu addItemWithTitle:TL(qwPdfSizeLabel(i))
                                            action:@selector(menuPdfSize:)
                                     keyEquivalent:@""];
        pi.target = self;
        pi.tag = i;
        pi.state = ([self pdfSize] == i) ? NSControlStateValueOn : NSControlStateValueOff;
    }
    pdfItem.submenu = pdfMenu;

    NSMenuItem* pagesItem = [NSMenuItem new];
    [procMenu addItem:pagesItem];
    NSMenu* pagesMenu = [[NSMenu alloc] initWithTitle:TL("Pages")];
    NSMenuItem* pu = [pagesMenu addItemWithTitle:TL("Move page up")
                                          action:@selector(pageMoveUp:)
                                   keyEquivalent:[NSString stringWithFormat:@"%C", (unichar)NSUpArrowFunctionKey]];
    pu.target = self;
    pu.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    NSMenuItem* pd = [pagesMenu addItemWithTitle:TL("Move page down")
                                          action:@selector(pageMoveDown:)
                                   keyEquivalent:[NSString stringWithFormat:@"%C", (unichar)NSDownArrowFunctionKey]];
    pd.target = self;
    pd.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [pagesMenu addItem:[NSMenuItem separatorItem]];
    NSMenuItem* pr = [pagesMenu addItemWithTitle:TL("Remove page from the PDF")
                                          action:@selector(pageRemove:)
                                   keyEquivalent:[NSString stringWithFormat:@"%C", (unichar)NSBackspaceCharacter]];
    pr.target = self;
    pr.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    NSMenuItem* pb = [pagesMenu addItemWithTitle:TL("Put removed pages back")
                                          action:@selector(pagesRestore:)
                                   keyEquivalent:@"z"];
    pb.target = self;
    pb.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    pagesItem.submenu = pagesMenu;

    NSMenuItem* undoItem = [procMenu addItemWithTitle:TL("Take the last save back")
                                               action:@selector(undoSave:)
                                        keyEquivalent:@"r"];
    undoItem.target = self;
    undoItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;

    NSMenuItem* tiffItem = [procMenu addItemWithTitle:TL("Save the pages as TIFF…")
                                               action:@selector(doTiff:)
                                        keyEquivalent:@"t"];
    tiffItem.target = self;
    tiffItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;

    NSMenuItem* edgesItem = [procMenu addItemWithTitle:TL("Put the edges back straight")
                                                action:@selector(edgesStraight:)
                                         keyEquivalent:@"m"];
    edgesItem.target = self;

    NSMenuItem* qualItem = [NSMenuItem new];
    [procMenu addItem:qualItem];
    NSMenu* qualMenu = [[NSMenu alloc] initWithTitle:TL("Quality")];
    for (int i = 0; i < QW_QUAL_COUNT; ++i) {
        NSMenuItem* qi = [qualMenu addItemWithTitle:TL(qwQualityLabel(i))
                                             action:@selector(menuQuality:)
                                      keyEquivalent:@""];
        qi.target = self;
        qi.tag = i;
        qi.state = ([self quality] == i) ? NSControlStateValueOn : NSControlStateValueOff;
    }
    qualItem.submenu = qualMenu;
    procItem.submenu = procMenu;

    // Batch: the two deliberate moves through a list, so the keyboard is not the only way in.
    NSMenuItem* batchItem = [NSMenuItem new];
    [mainMenu addItem:batchItem];
    NSMenu* batchMenu = [[NSMenu alloc] initWithTitle:TL("Batch")];
    NSMenuItem* skipItem = [batchMenu addItemWithTitle:TL("Skip the finished images")
                                               action:@selector(batchSkipDone:)
                                        keyEquivalent:@"d"];
    skipItem.target = self;
    skipItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    NSMenuItem* redoItem = [batchMenu addItemWithTitle:TL("Redo every image…")
                                               action:@selector(batchRedoAll:)
                                        keyEquivalent:@"a"];
    redoItem.target = self;
    redoItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    batchItem.submenu = batchMenu;

    NSApp.mainMenu = mainMenu;
}

- (void)buildWindow {
    _win = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1360, 840)
                                       styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                 NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                         backing:NSBackingStoreBuffered
                                           defer:NO];
    qwSetSystemDark(systemPrefersDark() ? true : false);
    _win.appearance = [NSAppearance appearanceNamed:(qwTheme() == QW_THEME_DARK
                                                        ? NSAppearanceNameDarkAqua
                                                        : NSAppearanceNameAqua)];
    _win.title = TL("QuadWarp");
    _win.delegate = self;
    _win.minSize = NSMakeSize(1080, 620);
    _win.acceptsMouseMovedEvents = YES;
    [_win setFrameAutosaveName:@"QuadWarpNative"];

    NSView* root = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 1360, 840)];
    root.wantsLayer = YES;
    root.layer.backgroundColor = COL(qwColors().appBg).CGColor;
    _win.contentView = root;
    _rootView = root;

    // top toolbar
    _toolbar = [[NSView alloc] initWithFrame:NSMakeRect(0, 796, 1360, 44)];
    _toolbar.wantsLayer = YES;
    _toolbar.layer.backgroundColor = COL(qwColors().appBg).CGColor;
    _rootView.layer.backgroundColor = COL(qwColors().appBg).CGColor;
    _listPane.layer.backgroundColor = COL(qwColors().appBg).CGColor;
    [self reloadList];     // row colours come from the palette
    [root addSubview:_toolbar];

    _btnOpen = mkButton(TL("Open"), self, @selector(doOpen:));
    _btnPaste = mkButton(TL("Paste"), self, @selector(doPaste:));
    _btnPaste.toolTip = TL("⌘V: paste an image from the clipboard (screenshots work)");
    _btnNew = mkButton(TL("New"), self, @selector(doNew:));
    _btnNew.toolTip = TL("⌘N: clear the image and the four points, start the next one");
    _ratioLabel = mkLabel(TL("Output size"), 12, [NSColor labelColor]);
    _popup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 168, 24) pullsDown:NO];
    _popup.controlSize = NSControlSizeSmall;
    _popup.font = [NSFont systemFontOfSize:12];
    for (int i = 0; i < kRatioCount; i++)
        [_popup addItemWithTitle:ratioName(i)];
    _popup.target = self;
    _popup.action = @selector(modeChanged:);
    _wLabel = mkLabel(TL("Width"), 12, [NSColor labelColor]);
    _hLabel = mkLabel(TL("Height"), 12, [NSColor labelColor]);
    _fldW = mkNumberField(self);
    _fldH = mkNumberField(self);
    _fldW.stringValue = @"1000";
    _fldH.stringValue = @"1000";
    _btnWarp = mkButton(TL("Warp ▶"), self, @selector(doWarp:));
    _btnDetect = mkButton(TL("Smart detect"), self, @selector(doDetect:));
    _btnDetect.toolTip = TL("⌘I: find the quadrilateral that looks most like a sheet or screen");
    _btnSnap = mkButton(TL("Snap: On"), self, @selector(doSnap:));
    _btnSnap.toolTip = TL("Magnetic corners: a dragged point jumps onto the nearest strong corner (⇧⌘S)");
    _btnRefine = mkButton(TL("Refine: Off"), self, @selector(doRefine:));
    _btnRefine.toolTip = TL("Straighten the last degree of skew, then trim the border");
    _btnEnh = mkButton(TL("Cleanup: Original"), self, @selector(doEnhance:));
    _btnEnh.toolTip = TL("Document cleanup: Original, Grayscale, Black & white, Shadow off");
    _btnPdf = mkButton(TL("PDF"), self, @selector(doPdf:));
    _btnPdf.toolTip = TL("One PDF of every page this session produced");
    _btnClear = mkButton(TL("Clear points"), self, @selector(doClearPoints:));
    _btnFit = mkButton(TL("Fit"), self, @selector(doFit:));
    _chkAuto = mkCheck(TL("Auto-detect on load"), self, @selector(chkChanged:), YES);
    _chkPrev = mkCheck(TL("Live preview"), self, @selector(chkChanged:), YES);

    _btnTheme = mkButton(TL(qwThemeModeName()), self, @selector(doTheme:));
    _btnTheme.toolTip = TL("Theme: Auto, Light, Dark");

    // Hairline rules split the bar into groups -- file, output size, tools, appearance -- so
    // it reads as four clusters instead of one long ribbon.
    NSMutableArray* seps = [NSMutableArray array];
    NSView* (^mkSep)(void) = ^NSView* {
        NSView* s = [[QWSeparatorView alloc] initWithFrame:NSMakeRect(0, 0, 1, 44)];
        s.wantsLayer = YES;
        s.layer.backgroundColor = COL(qwColors().btnBorder).CGColor;
        [seps addObject:s];
        return s;
    };
    _seps = seps;

    _toolbarItems = [NSMutableArray arrayWithObjects:_btnOpen, _btnPaste, _btnNew, mkSep(),
                                              _ratioLabel, _popup, _wLabel, _fldW, _hLabel, _fldH,
                                              mkSep(), _btnWarp, _btnDetect, _btnSnap, _btnRefine,
                                              _btnEnh,
                                              _btnPdf, _btnClear, _btnFit, mkSep(), _btnTheme, nil];
    for (NSView* v in _toolbarItems) [_toolbar addSubview:v];

    // canvas
    _canvas = [[QWCanvas alloc] initWithFrame:NSMakeRect(0, 26, 1360, 770)];
    [root addSubview:_canvas];

    __weak QWController* weakSelf = self;
    _canvas.onPtsChanged = ^{ [weakSelf pointsChanged]; };
    _canvas.onHint = ^(NSString* m) { [weakSelf setStatus:m]; };
    _canvas.onToast = ^(NSString* m) { [weakSelf showToast:m]; };
    _canvas.sizeProvider = ^{ return [weakSelf outSize]; };
    _canvas.onOpenFiles = ^(NSArray<NSString*>* p) { [weakSelf openInputs:p]; };
    _canvas.onReturn = ^{ [weakSelf doWarp:nil]; };
    _canvas.onZoom = ^{ [weakSelf refreshChip]; };
    _canvas.onQuality = ^{ [weakSelf cycleQuality:nil]; };

    // batch list on the left (hidden while there is only one image)
    _files = [NSMutableArray array];
    _pdfPages = [NSMutableArray array];
    _pdfRemoved = [NSMutableArray array];
    _doneIdx = [NSMutableIndexSet indexSet];
    _selIdx = -1;
    _listPane = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 26, 236, 770)];
    _listPane.hasVerticalScroller = YES;
    _listPane.drawsBackground = NO;
    _listPane.borderType = NSNoBorder;
    _listPane.hidden = YES;

    _listHead = [NSTextField labelWithString:@""];
    _listHead.font = [NSFont systemFontOfSize:12 weight:NSFontWeightSemibold];
    _listHead.textColor = TEXT_ON(qwColors().appBg);
    _listHead.hidden = YES;
    [_rootView addSubview:_listHead];
    _listBar = [[QWListBar alloc] initWithFrame:NSMakeRect(8, 0, 200, 3)];
    _listBar.hidden = YES;
    [_rootView addSubview:_listBar];
    _thumbs = [NSMutableDictionary dictionary];
    _listPane.wantsLayer = YES;
    _listPane.drawsBackground = NO;
    _listPane.backgroundColor = [NSColor clearColor];
    _listPane.contentView.drawsBackground = NO;   // let the layer colour show through
    _listPane.layer.backgroundColor = COL(qwColors().appBg).CGColor;
    [root addSubview:_listPane];
    _table = [[NSTableView alloc] initWithFrame:_listPane.bounds];
    NSTableColumn* tc = [[NSTableColumn alloc] initWithIdentifier:@"file"];
    tc.width = 218;
    [_table addTableColumn:tc];
    _table.headerView = nil;
    _table.rowHeight = 48;
    _table.intercellSpacing = NSMakeSize(0, 0);
    _table.backgroundColor = [NSColor clearColor];
    _table.gridStyleMask = 0;
    // Regular tells AppKit to draw a selection, which QWFileRow then replaces with ours
    _table.selectionHighlightStyle = NSTableViewSelectionHighlightStyleRegular;
    _table.style = NSTableViewStylePlain;
    _table.allowsMultipleSelection = NO;
    _table.dataSource = self;
    _table.delegate = self;
    _listPane.documentView = _table;

    // preview panel
    _panel = [[NSView alloc] initWithFrame:NSMakeRect(904, 26, 336, 770)];
    _panel.wantsLayer = YES;
    _panel.layer.backgroundColor = COL(qwColors().panelBg).CGColor;
    _panel.hidden = YES;
    [root addSubview:_panel];
    _prevCap = mkLabel(TL("Preview"), 12, COL(qwColors().panelText));
    _prevCap.font = [NSFont boldSystemFontOfSize:12];
    _prevCap.frame = NSMakeRect(12, 748, 200, 18);
    [_panel addSubview:_prevCap];
    _preview = [[QWPreviewView alloc] initWithFrame:NSMakeRect(12, 42, 312, 694)];
    [_panel addSubview:_preview];
    _prevInfo = mkLabel(@"", 11, COL(qwColors().panelSub));
    _prevInfo.alignment = NSTextAlignmentCenter;
    _prevInfo.frame = NSMakeRect(12, 14, 312, 18);
    [_panel addSubview:_prevInfo];

    // status bar
    _status = mkLabel(TL("⌘O to open an image, then click the four corners in any order"), 11,
                      COL(qwColors().muted));
    _status.frame = NSMakeRect(12, 6, 1200, 16);
    [root addSubview:_status];
    // the right end is a standing readout: output size and zoom, so neither depends on a
    // message that has already been replaced
    _chip = mkLabel(@"", 11, COL(qwColors().muted));
    _chip.alignment = NSTextAlignmentRight;
    _chip.frame = NSMakeRect(940, 6, 300, 16);
    [root addSubview:_chip];

    [self followSystemTheme];
    [self applySnap];              // restore the magnet before the first click
    [self applyRefine];            // the geometry mode
    [self applyEnhance];           // and the cleanup mode, which the button carries
    [self layoutAll];
    [_win makeKeyAndOrderFront:nil];
    [_win makeFirstResponder:_canvas];
    [self modeChanged:nil];
    [[NSNotificationCenter defaultCenter] addObserver:self
                                             selector:@selector(windowResized:)
                                                 name:NSWindowDidResizeNotification
                                               object:_win];
}
- (NSWindow*)window_ { return _win; }

// -- theme
// System preference, as reported by the app (not by our own window, which may be forced).
static BOOL systemPrefersDark(void) {
    NSAppearanceName best = [NSApp.effectiveAppearance
        bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]];
    return [best isEqualToString:NSAppearanceNameDarkAqua];
}

// Tell the shared palette about the system, then repaint everything we colour ourselves.
- (void)followSystemTheme {
    qwSetSystemDark(systemPrefersDark() ? true : false);
    [self applyTheme];
}

- (void)applyTheme {
    const BOOL dark = qwTheme() == QW_THEME_DARK;
    _win.appearance = [NSAppearance appearanceNamed:(dark ? NSAppearanceNameDarkAqua
                                                          : NSAppearanceNameAqua)];
    _toolbar.layer.backgroundColor = COL(qwColors().appBg).CGColor;
    _rootView.layer.backgroundColor = COL(qwColors().appBg).CGColor;
    _listPane.layer.backgroundColor = COL(qwColors().appBg).CGColor;
    [self reloadList];     // row colours come from the palette
    _panel.layer.backgroundColor = COL(qwColors().panelBg).CGColor;
    _status.textColor = COL(qwColors().muted);
    _chip.textColor = COL(qwColors().muted);
    for (NSView* s in _seps) s.layer.backgroundColor = COL(qwColors().btnBorder).CGColor;
    _prevCap.textColor = COL(qwColors().panelText);
    _prevInfo.textColor = COL(qwColors().panelSub);
    _btnTheme.title = TL(qwThemeModeName());
    [_canvas setNeedsDisplay:YES];
    [_preview setNeedsDisplay:YES];
    [self layoutAll];
}

- (void)observeValueForKeyPath:(NSString*)key ofObject:(id)obj change:(NSDictionary*)ch
                       context:(void*)ctx {
    if ([key isEqualToString:@"effectiveAppearance"]) {
        // Seconds after the system flips, keep Auto in sync and let forced modes stay put.
        qwSetSystemDark(systemPrefersDark() ? true : false);
        if (qwThemeMode() == QW_THEME_AUTO) [self applyTheme];
        return;
    }
    [super observeValueForKeyPath:key ofObject:obj change:ch context:ctx];
}

- (void)menuTheme:(NSMenuItem*)item {
    qwSetTheme((int)item.tag);
    [self applyTheme];
    [self buildMenu];   // refresh the tick marks
}

// Magnetic corners: remembered between launches; the button and the menu mirror each other.
- (BOOL)snapOn {
    NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
    return [d objectForKey:@"SnapOn"] ? [d boolForKey:@"SnapOn"] : YES;
}
- (void)applySnap {
    const BOOL on = [self snapOn];
    [_canvas setSnapOn:on];
    NSString* title = on ? TL("Snap: On") : TL("Snap: Off");
    _btnSnap.title = title;
    // A plain push button shows no state of its own, so the magnet paints its own bezel: accent
    // fill with white text while on, stock appearance while off.
    if (@available(macOS 10.14, *)) {
        _btnSnap.bezelColor = on ? NSColor.controlAccentColor : nil;
        if (on) {
            _btnSnap.attributedTitle = [[NSAttributedString alloc]
                initWithString:title
                    attributes:@{NSForegroundColorAttributeName : NSColor.whiteColor,
                                 NSFontAttributeName : [NSFont systemFontOfSize:12]}];
        } else {
            // attributedTitle is nonnull, so going back to the stock look means saying so with a
            // string in the normal label colour, not by handing the button a nil.
            _btnSnap.attributedTitle = [[NSAttributedString alloc]
                initWithString:title
                    attributes:@{NSForegroundColorAttributeName : NSColor.controlTextColor,
                                 NSFontAttributeName : [NSFont systemFontOfSize:12]}];
        }
    }
    if (_status) [self layoutAll];   // the title is wider or narrower now
}
- (void)doSnap:(id)sender {
    NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
    [d setBool:![self snapOn] forKey:@"SnapOn"];
    [self applySnap];
    for (NSMenuItem* mi in NSApp.mainMenu.itemArray)
        for (NSMenuItem* sub in mi.submenu.itemArray)
            if ([sub.title isEqualToString:TL("Magnetic corners")])
                sub.state = [self snapOn] ? NSControlStateValueOn : NSControlStateValueOff;
    [self setStatus:[self snapOn] ? TL("Snap on: corners grab the point (hold Cmd/Ctrl to place one freely)")
                                 : TL("Snap off: points follow the pointer (hold Cmd/Ctrl to snap one)")];
}
- (void)menuSnap:(NSMenuItem*)item {
    [self doSnap:item];
}

- (void)menuToggle:(NSMenuItem*)item {
    NSButton* box = (item.tag == 1) ? _chkAuto : _chkPrev;
    box.state = box.state ? NSControlStateValueOff : NSControlStateValueOn;
    item.state = box.state;
    [self chkChanged:box];
}

// Document cleanup: remembered between launches, and it changes what the panel shows at
// once, because the preview runs through the same filter as the file does.
// Geometry after the warp: Off, Straighten, Straighten + trim. Kept in the same defaults
// domain as everything else, and applied before the cleanup so the filters see the final page.
- (int)refineMode {
    NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
    const int v = (int)[d integerForKey:@"Refine"];
    return (v >= 0 && v < QW_REFINE_COUNT) ? v : QW_REFINE_OFF;
}

- (void)applyRefine {
    _btnRefine.title = [NSString stringWithFormat:@"%@%@", TL("Refine: "), TL(qwRefineLabel([self refineMode]))];
    [_debounce invalidate];
    _debounce = [NSTimer scheduledTimerWithTimeInterval:0.05 target:self
                                               selector:@selector(refreshPreview)
                                               userInfo:nil repeats:NO];
    [self layoutAll];
}

- (void)doRefine:(id)sender {
    const int next = ([self refineMode] + 1) % QW_REFINE_COUNT;
    [NSUserDefaults.standardUserDefaults setInteger:next forKey:@"Refine"];
    [self applyRefine];
    [self setStatus:(next == QW_REFINE_OFF
                         ? TL("Refine off: the page is left exactly where the four corners put it")
                         : [NSString stringWithFormat:@"%@%@", TL("Refine: "),
                                                      TL(qwRefineLabel(next))])];
}

// Which paper the PDF lands on. Fit keeps the scan's own size; A4 and Letter put it on a real
// sheet with a margin, which is what a printer expects.
- (int)pdfSize {
    NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
    if (![d objectForKey:@"PdfSize"]) return QW_PDF_A4;   // the same default as the shared model
    const int v = (int)[d integerForKey:@"PdfSize"];
    return (v >= 0 && v < QW_PDF_SIZE_COUNT) ? v : QW_PDF_A4;
}

- (int)quality { return qwQualityPref(); }

- (void)cycleQuality:(id)sender {
    const int next = ([self quality] + 1) % QW_QUAL_COUNT;
    [NSUserDefaults.standardUserDefaults setInteger:next forKey:@"Quality"];
    [self retitle];
    [self setStatus:[NSString stringWithFormat:@"%@%@", TL("Quality: "), TL(qwQualityLabel(next))]];
}

- (void)menuQuality:(NSMenuItem*)item {
    [NSUserDefaults.standardUserDefaults setInteger:item.tag forKey:@"Quality"];
    [self retitle];
    [self setStatus:[NSString stringWithFormat:@"%@%@", TL("Quality: "), TL(qwQualityLabel(item.tag))]];
}

- (void)menuPdfSize:(NSMenuItem*)item {
    [NSUserDefaults.standardUserDefaults setInteger:item.tag forKey:@"PdfSize"];
    [self retitle];
    [self setStatus:[NSString stringWithFormat:@"%@%@", TL("PDF page: "), TL(qwPdfSizeLabel(item.tag))]];
}

- (void)menuRefine:(NSMenuItem*)item {
    [NSUserDefaults.standardUserDefaults setInteger:item.tag forKey:@"Refine"];
    [self applyRefine];
    [self retitle];
}

- (int)enhMode {
    NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
    if (![d objectForKey:@"Cleanup"]) return QW_ENH_OFF;
    const int v = (int)[d integerForKey:@"Cleanup"];
    return (v >= 0 && v < QW_ENH_COUNT) ? v : QW_ENH_OFF;
}

- (void)applyEnhance {
    _btnEnh.title = [NSString stringWithFormat:@"%@%@", TL("Cleanup: "), TL(qwEnhanceLabel([self enhMode]))];
    [_debounce invalidate];
    _debounce = [NSTimer scheduledTimerWithTimeInterval:0.05 target:self
                                               selector:@selector(refreshPreview)
                                               userInfo:nil repeats:NO];
    [self layoutAll];   // the label got wider or narrower
}

- (void)doEnhance:(id)sender {
    const int next = ([self enhMode] + 1) % QW_ENH_COUNT;
    [NSUserDefaults.standardUserDefaults setInteger:next forKey:@"Cleanup"];
    [self applyEnhance];
    [self setStatus:(next == QW_ENH_OFF ? TL("Cleanup off: the scan is left as it comes out of the warp")
                                        : [NSString stringWithFormat:@"%@%@", TL("Cleanup: "),
                                                                     TL(qwEnhanceLabel(next))])];
}

- (void)rememberPage:(NSString*)path {
    if (!path.length) return;
    // A page is a page: the PDF follows the order the session wrote them in.
    for (NSString* old in _pdfPages)
        if ([old isEqualToString:path]) return;
    if (_pdfPages.count < 400) [_pdfPages addObject:path];
}

// The result file behind the selected row, if this session made one. A row finished in an
// earlier run has a result on disk but no page here, because this PDF is this session's work.
- (NSString*)resultPathForRow:(NSInteger)row {
    if (row < 0 || row >= (NSInteger)_files.count) return nil;
    std::string out;
    if (!qwProgressDone(_files[(NSUInteger)row].fileSystemRepresentation, &out)) return nil;
    if (out.empty()) return nil;
    return [NSString stringWithUTF8String:out.c_str()];
}

- (NSString*)selectedResultPath {
    return [self resultPathForRow:_selIdx];
}

- (NSInteger)selectedPageIndex {
    NSString* path = [self selectedResultPath];
    if (!path) return -1;
    return (NSInteger)[_pdfPages indexOfObject:path];
}

- (void)pageMoveUp:(id)sender { [self moveSelectedPageBy:-1]; }
- (void)pageMoveDown:(id)sender { [self moveSelectedPageBy:+1]; }

- (void)moveSelectedPageBy:(NSInteger)delta {
    const NSInteger i = [self selectedPageIndex];
    if (i < 0) {
        [self setStatus:TL("That row is not in this PDF")];
        return;
    }
    const NSInteger to = i + delta;
    if (to < 0 || to >= (NSInteger)_pdfPages.count) return;
    NSString* page = _pdfPages[(NSUInteger)i];
    [_pdfPages removeObjectAtIndex:(NSUInteger)i];
    [_pdfPages insertObject:page atIndex:(NSUInteger)to];
    [self setStatus:[NSString stringWithFormat:TL("Moved to page %d of %d"),
                                               (int)to + 1, (int)_pdfPages.count]];
}

// Two deliberate batch moves. Skip steps over the rows already done without touching them; Redo
// puts every row back in the queue -- the result files stay on disk, they are simply written over
// on the way past, but their ticks, their pages and the ledger lines saying they are done all go.
- (void)batchSkipDone:(id)sender {
    if (_files.count == 0) {
        [self setStatus:TL("No images loaded")];
        return;
    }
    NSInteger over = 0;
    for (NSInteger i = _selIdx + 1; i < (NSInteger)_files.count; i++) {
        if ([_doneIdx containsIndex:(NSUInteger)i]) {
            over++;
            continue;
        }
        [self loadIndex:i];
        [self setStatus:over > 0
                           ? [NSString stringWithFormat:TL("Skipped %d finished ones"), (int)over]
                           : TL("Nothing to skip")];
        return;
    }
    [self setStatus:TL("No finished rows left below this one")];
}

- (void)batchRedoAll:(id)sender {
    if (_files.count == 0) {
        [self setStatus:TL("No images loaded")];
        return;
    }
    // a redo cannot be undone, and the file names it overwrites are the user's scans: ask first
    if (_doneIdx.count > 0 && !NSProcessInfo.processInfo.environment[@"QW_SELFTEST"]) {
        NSAlert* a = [[NSAlert alloc] init];
        a.messageText = TL("Redo every image?");
        a.informativeText = TL("The ticks and the page list go away. The saved files stay on disk and "
                               "are overwritten when you save again.");
        [a addButtonWithTitle:TL("Redo every image…")];
        [a addButtonWithTitle:TL("Cancel")];
        if ([a runModal] != NSAlertFirstButtonReturn) {
            [self setStatus:TL("Left alone")];
            return;
        }
    }
    for (NSString* f in _files) qwProgressForget(f.fileSystemRepresentation);
    [_doneIdx removeAllIndexes];
    [_pdfPages removeAllObjects];
    [_pdfRemoved removeAllObjects];
    [self reloadList];
    [self refreshListHead];
    [self loadIndex:0];
    [self setStatus:[NSString stringWithFormat:TL("Every image is to do again (%d)"),
                                               (int)_files.count]];
}

- (void)pageRemove:(id)sender {
    const NSInteger i = [self selectedPageIndex];
    if (i < 0) {
        [self setStatus:TL("That row is not in this PDF")];
        return;
    }
    NSString* page = _pdfPages[(NSUInteger)i];
    [_pdfRemoved addObject:@{@"at" : @(i), @"path" : page}];
    [_pdfPages removeObjectAtIndex:(NSUInteger)i];
    for (NSMutableDictionary* r in _pdfRemoved) {
        const NSInteger at = [r[@"at"] integerValue];
        if (at > i) r[@"at"] = @(at - 1);
    }
    [self setStatus:[NSString stringWithFormat:TL("Removed from the PDF (%d pages left)"),
                                               (int)_pdfPages.count]];
}

- (void)pagesRestore:(id)sender {
    if (_pdfRemoved.count == 0) return;
    NSArray* order = [_pdfRemoved sortedArrayUsingComparator:^NSComparisonResult(NSDictionary* a,
                                                                               NSDictionary* b) {
        return [a[@"at"] compare:b[@"at"]];
    }];
    for (NSDictionary* r in order) {
        NSInteger at = [r[@"at"] integerValue];
        at = MAX(0, MIN(at, (NSInteger)_pdfPages.count));
        [_pdfPages insertObject:r[@"path"] atIndex:(NSUInteger)at];
    }
    const NSUInteger back = _pdfRemoved.count;
    [_pdfRemoved removeAllObjects];
    [self setStatus:[NSString stringWithFormat:TL("All %d pages are back"), (int)back]];
}

- (void)undoSave:(id)sender {
    NSFileManager* fm = [NSFileManager defaultManager];
    NSString* aside = _lastSavedPath.length ? [_lastSavedPath stringByAppendingString:@".undone"] : nil;
    if (_lastSavedPath.length && [fm fileExistsAtPath:_lastSavedPath]) {
        // move the result aside rather than delete it, and take it out of this PDF and the list
        if (![fm moveItemAtPath:_lastSavedPath toPath:aside error:nil]) {
            [self setStatus:TL("Save failed")];
            return;
        }
        [_pdfPages removeObject:_lastSavedPath];
        NSInteger row = _lastSavedSrc.length ? (NSInteger)[_files indexOfObject:_lastSavedSrc]
                                             : NSNotFound;
        if (row != NSNotFound) {
            [_doneIdx removeIndex:(NSUInteger)row];
            [self reloadList];
            [self refreshListHead];
        }
        if (_lastSavedSrc.length)
            qwProgressForget(_lastSavedSrc.fileSystemRepresentation);
        [self setStatus:TL("Took the last save back (same key puts it back)")];
        return;
    }
    if (aside.length && [fm fileExistsAtPath:aside]) {
        if (![fm moveItemAtPath:aside toPath:_lastSavedPath error:nil]) {
            [self setStatus:TL("Save failed")];
            return;
        }
        if (_lastSavedPath.length && ![_pdfPages containsObject:_lastSavedPath])
            [_pdfPages addObject:_lastSavedPath];
        NSInteger row = _lastSavedSrc.length ? (NSInteger)[_files indexOfObject:_lastSavedSrc]
                                             : NSNotFound;
        if (row != NSNotFound) {
            [_doneIdx addIndex:(NSUInteger)row];
            [self reloadList];
            [self refreshListHead];
        }
        if (_lastSavedSrc.length && _lastSavedPath.length)
            qwProgressMark(_lastSavedSrc.fileSystemRepresentation,
                           _lastSavedPath.fileSystemRepresentation);
        [self setStatus:TL("The last save is back")];
        return;
    }
    [self setStatus:TL("There is no save to take back")];
}

- (void)edgesStraight:(id)sender {
    if (![_canvas anyMidMoved]) {
        [self setStatus:TL("No bent edges to straighten")];
        return;
    }
    [_canvas straightenEdges];
    [self setStatus:TL("Edges straight again")];
    [self pointsChanged];
}

// One PDF of the whole session. Pages come from the files already written, so the PDF holds
// exactly what the user has, in order; with nothing written yet, the current warp is the page.
- (void)doPdf:(id)sender {
    std::vector<QwPdfPage> pages;
    for (NSString* path in _pdfPages) {
        Img img = loadImageFile(path.fileSystemRepresentation);
        if (!img.ok()) continue;
        QwPdfPage page;
        page.w = img.w;
        page.h = img.h;
        page.c = img.c;
        page.dpi = 300;
        if (!encodeImageToMemory(img, "jpg", 92, page.jpeg)) continue;
        pages.push_back(std::move(page));
    }
    NSString* folder = _srcPath.length ? _srcPath.stringByDeletingLastPathComponent
                                      : (_lastDir ?: NSHomeDirectory());
    if (!pages.empty() && ![_canvas hasImage]) {
        // no current image but pages exist: still fine, the folder comes from the last save
        folder = _lastDir.length ? _lastDir : folder;
    }
    if (pages.empty()) {
        if (![_canvas hasImage] || _canvas.pointCount != 4) {
            [self setStatus:TL("Nothing to put in a PDF yet")];
            return;
        }
        NSSize os = [self outSize];
        float q[8], mids[8];
        [_canvas getQuad:q];
        [_canvas getMids:mids];
        Img out = [_canvas anyMidMoved]
                      ? warpByMesh(*[_canvas imagePtr], q, mids, (int)os.width, (int)os.height)
                      : warpByQuad(*[_canvas imagePtr], q, (int)os.width, (int)os.height);
        if (!out.ok()) { [self setStatus:TL("PDF export failed")]; return; }
        qwRefine(out, [self refineMode]);
        qwEnhance(out, [self enhMode]);
        QwPdfPage page;
        page.w = out.w;
        page.h = out.h;
        page.c = out.c;
        page.dpi = 300;
        if (!encodeImageToMemory(out, "jpg", 92, page.jpeg)) {
            [self setStatus:TL("PDF export failed")];
            return;
        }
        pages.push_back(std::move(page));
    }

    NSString* base = _outBase.length ? _outBase : TL("Result");
    NSString* name = [base stringByAppendingString:TL("_scanned")];
    NSString* path = [folder stringByAppendingPathComponent:[name stringByAppendingString:@".pdf"]];
    for (int i = 2; i < 1000; ++i) {
        if (![[NSFileManager defaultManager] fileExistsAtPath:path]) break;
        path = [folder stringByAppendingPathComponent:
                           [NSString stringWithFormat:@"%@%d.pdf", name, i]];
    }
    QwPdfLayout layout;
    layout.size = [self pdfSize];
    layout.marginPt = 18;
    std::string err;
    if (!qwWritePdfWith(path.fileSystemRepresentation, pages, layout, base.UTF8String, err)) {
        [self setStatus:TL("PDF export failed")];
        return;
    }
    _lastDir = folder;
    // %@ rather than %s: NSString's %s decodes its argument with the legacy C-string encoding,
    // so a UTF-8 path with a Chinese suffix would come out as mojibake even though the file
    // itself is named correctly.
    NSString* msg = [NSString stringWithFormat:TL("Saved %@ (%d pages, %d dpi, %@)"),
                                               path, (int)pages.size(), 300,
                                               TL(qwPdfSizeLabel([self pdfSize]))];
    [self setStatus:msg];
    [self showToast:msg];
}

// The same pages as one TIFF. Our own writer, so the bytes are the same on all three platforms and
// nothing is re-encoded: a TIFF keeps the pixels as they are.
- (void)doTiff:(id)sender {
    std::vector<Img> pages;
    for (NSString* path in _pdfPages) {
        Img img = loadImageFile(path.fileSystemRepresentation);
        if (img.ok()) pages.push_back(std::move(img));
    }
    if (pages.empty()) {
        if (![_canvas hasImage] || _canvas.pointCount != 4) {
            [self setStatus:TL("Nothing to put in a TIFF yet")];
            return;
        }
        NSSize os = [self outSize];
        float q[8], mids[8];
        [_canvas getQuad:q];
        [_canvas getMids:mids];
        Img out = [_canvas anyMidMoved]
                      ? warpByMesh(*[_canvas imagePtr], q, mids, (int)os.width, (int)os.height)
                      : warpByQuad(*[_canvas imagePtr], q, (int)os.width, (int)os.height);
        if (!out.ok()) { [self setStatus:TL("TIFF export failed")]; return; }
        qwRefine(out, [self refineMode]);
        qwEnhance(out, [self enhMode]);
        pages.push_back(std::move(out));
    }
    NSString* folder = _srcPath.length ? _srcPath.stringByDeletingLastPathComponent
                                      : (_lastDir.length ? _lastDir : NSHomeDirectory());
    NSString* base = _outBase.length ? _outBase : TL("Result");
    NSString* name = [base stringByAppendingString:TL("_scanned")];
    NSString* path = [folder stringByAppendingPathComponent:[name stringByAppendingString:@".tif"]];
    for (int i = 2; i < 1000; ++i) {
        if (![[NSFileManager defaultManager] fileExistsAtPath:path]) break;
        path = [folder stringByAppendingPathComponent:
                           [NSString stringWithFormat:@"%@%d.tif", name, i]];
    }
    std::string err;
    if (!qwWriteTiffMulti(path.fileSystemRepresentation, pages, 300, err)) {
        [self setStatus:TL("TIFF export failed")];
        return;
    }
    _lastDir = folder;
    NSString* msg = [NSString stringWithFormat:TL("Saved %@ (%d pages, %d dpi, TIFF)"),
                                               path, (int)pages.size(), 300];
    [self setStatus:msg];
    [self showToast:msg];
}

- (void)doTheme:(id)sender {
    qwCycleTheme();
    [self applyTheme];
    [self setStatus:(qwThemeMode() == QW_THEME_AUTO ? TL("Auto") : TL(qwThemeModeName()))];
}

- (void)menuLanguage:(NSMenuItem*)item {
    qwSetLanguage((int)item.tag);
    [self retitle];          // retitle rebuilds the menu, so the ticks follow
    [self layoutAll];
}

// Every visible string again, after a language switch.
- (void)retitle {
    _btnOpen.title = TL("Open");
    _btnPaste.title = TL("Paste");
    _btnNew.title = TL("New");
    _btnWarp.title = TL("Warp ▶");
    _btnDetect.title = TL("Smart detect");
    _btnClear.title = TL("Clear points");
    _btnFit.title = TL("Fit");
    _btnPdf.title = TL("PDF");
    _btnRefine.title = [NSString stringWithFormat:@"%@%@", TL("Refine: "), TL(qwRefineLabel([self refineMode]))];
    _chkAuto.title = TL("Auto-detect on load");
    _chkPrev.title = TL("Live preview");
    _ratioLabel.stringValue = TL("Output size");
    _wLabel.stringValue = TL("Width");
    _hLabel.stringValue = TL("Height");
    _prevCap.stringValue = TL("Preview");
    _btnTheme.title = TL(qwThemeModeName());
    const NSInteger keep = _popup.indexOfSelectedItem;
    [_popup removeAllItems];
    for (int i = 0; i < kRatioCount; i++) [_popup addItemWithTitle:ratioName(i)];
    if (keep >= 0) [_popup selectItemAtIndex:keep];
    [self buildMenu];
}

- (void)windowResized:(NSNotification*)n { [self layoutAll]; }

- (void)layoutAll {
    NSSize sz = _win.contentView.bounds.size;
    _toolbar.frame = NSMakeRect(0, sz.height - 44, sz.width, 44);
    CGFloat listW = _listPane.hidden ? 0 : 236;
    // The preview takes 30% of the window but never less than 288: a fixed 336 squeezed the
    // photo on smaller screens. Below that the panel steps aside instead of covering the image.
    CGFloat wantW = MIN(336, MAX(288, sz.width * 0.30));
    BOOL squeeze = (sz.width - listW - wantW) < 560;
    CGFloat panelW = (_panel.hidden || squeeze) ? 0 : wantW;
    CGFloat listH = sz.height - 44 - 26;
    const CGFloat headH = 34;      // strip above the list: title and progress bar
    _listPane.frame = NSMakeRect(0, 26, listW, listH - headH);
    _listHead.frame = NSMakeRect(12, 26 + listH - headH + 12, listW - 24, 17);
    _listBar.frame = NSMakeRect(12, 26 + listH - headH + 4, listW - 24, 3);
    NSSize oldCanvas = _canvas.frame.size;
    _canvas.frame = NSMakeRect(listW, 26, sz.width - panelW - listW, sz.height - 44 - 26);
    _panel.frame = NSMakeRect(sz.width - panelW, 26, panelW, sz.height - 44 - 26);
    CGFloat panelH = sz.height - 44 - 26;
    if (panelW > 0) {
        _preview.frame = NSMakeRect(12, 40, panelW - 24, panelH - 40 - 40);
        _prevInfo.frame = NSMakeRect(12, 12, panelW - 24, 18);
        _prevCap.frame = NSMakeRect(12, panelH - 28, panelW - 24, 18);
    }
    _preview.hidden = _prevInfo.hidden = _prevCap.hidden = squeeze;
    _status.frame = NSMakeRect(12, 6, sz.width - 400, 16);
    _chip.frame = NSMakeRect(sz.width - 312, 6, 300, 16);

    if (oldCanvas.width != _canvas.frame.size.width || oldCanvas.height != _canvas.frame.size.height)
        [_canvas autoFitIfNeeded];

    // The two on/off options live in the View menu, so the bar is all buttons.

    // Every control takes its natural text width, so neither language gets crowded
    const CGFloat spacing = 6;
    NSUInteger n = _toolbarItems.count;
    CGFloat widths[32];
    CGFloat need = 0;
    for (NSUInteger i = 0; i < n; i++) {
        NSView* v = _toolbarItems[i];
        CGFloat w = v.fittingSize.width;
        if ([v isKindOfClass:[NSPopUpButton class]]) w = 168;
        if (v == _fldW || v == _fldH) w = 72;
        if ([v isKindOfClass:[QWSeparatorView class]]) w = 1;   // a rule, not a control        if ([v isKindOfClass:[NSButton class]]) w = MAX(54, w + 10);
        widths[i] = w;
        need += w + spacing;
    }
    // If it really does not fit, squeeze only the ratio popup and keep the rest readable
    CGFloat avail = sz.width - 20;
    if (need > avail) {
        CGFloat cut = need - avail;
        for (NSUInteger i = 0; i < n && cut > 0; i++) {
            if ([_toolbarItems[i] isKindOfClass:[NSPopUpButton class]]) {
                CGFloat room = widths[i] - 96;
                CGFloat take = MIN(room, cut);
                widths[i] -= take;
                cut -= take;
            }
        }
    }
    CGFloat x = 10, y = 10;
    for (NSUInteger i = 0; i < n; i++) {
        NSView* v = _toolbarItems[i];
        NSRect f = v.frame;
        f.size.width = widths[i];
        if ([v isKindOfClass:[NSButton class]]) f.size.height = 24;
        f.origin = NSMakePoint(x, y);
        v.frame = f;
        x += f.size.width + spacing;
    }
    // The theme button belongs at the far right, away from the working tools; its rule goes
    // with it. On a narrow window there is no room, and then it simply stays in the flow.
    if (n >= 2 && x - spacing < sz.width - 40) {
        const CGFloat tw = widths[n - 1];
        const CGFloat tx = sz.width - 10 - tw;
        NSRect tf = _btnTheme.frame;
        tf.origin.x = tx;
        _btnTheme.frame = tf;
        NSView* themeSep = _toolbarItems[n - 2];
        NSRect sf = themeSep.frame;
        sf.origin.x = tx - 8;
        themeSep.frame = sf;
    }
    [self refreshChip];
}

// -- no point on the activating click
- (void)windowDidBecomeKey:(NSNotification*)n {
    _canvas.suppressNextClick = YES;
    __weak QWCanvas* weakCanvas = _canvas;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.4 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{ weakCanvas.suppressNextClick = NO; });
}

// -- status
- (void)setStatus:(NSString*)msg { if (msg.length) _status.stringValue = msg; }

// Standing readout at the right end of the status bar: the output size once there are four
// corners, and the zoom always (100% = one image pixel per screen point).
- (void)refreshChip {
    if (!_chip) return;
    if (![_canvas hasImage]) {          // nothing loaded: no numbers worth reporting
        _chip.stringValue = @"";
        return;
    }
    NSString* zoom = [NSString stringWithFormat:TL("Zoom %.0f%%"), (double)[_canvas zoom] * 100.0];
    if (_canvas.pointCount == 4) {
        NSSize os = [self outSize];
        _chip.stringValue = [NSString stringWithFormat:@"%@  ·  %@",
                             [NSString stringWithFormat:TL("Output %d × %d"),
                              (int)os.width, (int)os.height], zoom];
    } else {
        _chip.stringValue = zoom;
    }
}

// A short confirmation over the canvas: rounded, translucent, fades out on its own. The
// result window draws the same look for "copied"; this is the main window's copy.
- (void)showToast:(NSString*)msg {
    if (!msg.length) return;
    if (_toast) [_toast removeFromSuperview];
    QWToastView* t = [[QWToastView alloc] initWithText:msg];
    NSView* host = _canvas ? (NSView*)_canvas : _win.contentView;
    NSRect b = host.bounds;
    t.frame = NSMakeRect((b.size.width - t.frame.size.width) / 2,
                         b.origin.y + b.size.height * 0.52, t.frame.size.width,
                         t.frame.size.height);
    t.alphaValue = 0;
    [host addSubview:t];
    _toast = t;

    __weak QWToastView* weakToast = t;
    __weak QWController* weakSelf = self;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext* ctx) {
        ctx.duration = 0.14;
        weakToast.animator.alphaValue = 1;
    } completionHandler:^{
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.3 * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{
            QWToastView* v = weakToast;
            if (!v) return;
            [NSAnimationContext runAnimationGroup:^(NSAnimationContext* ctx) {
                ctx.duration = 0.32;
                v.animator.alphaValue = 0;
            } completionHandler:^{
                [v removeFromSuperview];
                QWController* c = weakSelf;
                if (c && c->_toast == v) c->_toast = nil;
            }];
        });
    }];
}

// -- batch list
- (NSInteger)numberOfRowsInTableView:(NSTableView*)t {
    return (NSInteger)_files.count;
}

- (NSTableRowView*)tableView:(NSTableView*)t rowViewForRow:(NSInteger)row {
    return [[QWFileRow alloc] initWithFrame:NSMakeRect(0, 0, t.bounds.size.width, t.rowHeight)];
}

// Thumbnails are decoded off the main thread, at list size, and kept for the session:
// a folder of fifty photos costs one small image each, not fifty full decodes.
- (NSImage*)thumbnailFor:(NSString*)path {
    id hit = _thumbs[path];
    if (hit) return (hit == [NSNull null]) ? nil : (NSImage*)hit;
    _thumbs[path] = [NSNull null];          // claimed: no second request for this file
    NSString* key = [path copy];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        Img small = loadImageThumb(key.UTF8String, 96);
        NSImage* out = nil;
        if (small.ok()) {
            // square, centre-cropped so the row never has to think about aspect ratios
            const int side = std::min(small.w, small.h);
            const int ox = (small.w - side) / 2, oy = (small.h - side) / 2;
            Img sq(side, side, small.c);
            for (int y = 0; y < side; y++)
                memcpy(sq.row(y), small.row(y + oy) + (size_t)ox * small.c, (size_t)side * small.c);
            Img show = resizeArea(sq, 88, 88);
            CGImageRef cg = ImgToCGImage(show);
            if (cg) {
                out = [[NSImage alloc] initWithCGImage:cg size:NSMakeSize(36, 36)];
                CGImageRelease(cg);
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_thumbs[key] = out ?: (id)[NSNull null];
            const NSUInteger row = [self->_files indexOfObject:key];
            if (row != NSNotFound && row < (NSUInteger)self->_table.numberOfRows) {
                [self->_table reloadDataForRowIndexes:[NSIndexSet indexSetWithIndex:row]
                                        columnIndexes:[NSIndexSet indexSetWithIndex:0]];
            }
        });
    });
    return nil;
}

- (NSView*)tableView:(NSTableView*)t viewForTableColumn:(NSTableColumn*)c row:(NSInteger)row {
    QWFileCell* cell = [t makeViewWithIdentifier:@"file" owner:self];
    if (!cell) {
        cell = [[QWFileCell alloc] initWithFrame:NSMakeRect(0, 0, 218, 48)];
        cell.identifier = @"file";
        cell.wantsLayer = YES;

        NSImageView* thumb = [[NSImageView alloc] initWithFrame:NSMakeRect(8, 6, 36, 36)];
        thumb.imageScaling = NSImageScaleProportionallyUpOrDown;
        thumb.wantsLayer = YES;
        thumb.layer.cornerRadius = 4;
        thumb.layer.masksToBounds = YES;
        thumb.layer.backgroundColor = COL(qwColors().hair).CGColor;
        [cell addSubview:thumb];
        cell.thumb = thumb;

        NSTextField* name = [NSTextField labelWithString:@""];
        name.tag = 1;
        name.font = [NSFont systemFontOfSize:12.5];
        name.lineBreakMode = NSLineBreakByTruncatingMiddle;
        name.frame = NSMakeRect(52, 24, 150, 16);
        name.autoresizingMask = NSViewWidthSizable;
        [cell addSubview:name];
        cell.name = name;

        NSTextField* sub = [NSTextField labelWithString:@""];
        sub.tag = 2;
        sub.font = [NSFont systemFontOfSize:10.5];
        sub.lineBreakMode = NSLineBreakByTruncatingTail;
        sub.frame = NSMakeRect(52, 8, 150, 14);
        sub.autoresizingMask = NSViewWidthSizable;
        [cell addSubview:sub];
        cell.sub = sub;

        NSImageView* tick = [[NSImageView alloc] initWithFrame:NSMakeRect(200, 16, 15, 15)];
        tick.imageScaling = NSImageScaleProportionallyUpOrDown;
        tick.image = [NSImage imageWithSystemSymbolName:@"checkmark.circle.fill"
                              accessibilityDescription:nil];
        tick.contentTintColor = COL(qwColors().sideOk);
        [cell addSubview:tick];
        cell.tick = tick;
    }
    const BOOL done = [_doneIdx containsIndex:(NSUInteger)row];
    NSString* path = _files[(NSUInteger)row];
    NSString* fname = path.lastPathComponent;
    cell.name.stringValue = fname;
    cell.name.textColor = done ? COL(qwColors().muted) : TEXT_ON(qwColors().appBg);
    // "done" plus the place this row's page takes in the PDF: the list order and the PDF order
    // can differ once pages are moved, so the number is the answer to "where did this one go".
    NSString* sub = nil;
    if (done) {
        NSString* res = [self resultPathForRow:row];
        const NSInteger page = res ? (NSInteger)[_pdfPages indexOfObject:res] : (NSInteger)NSNotFound;
        sub = (page != (NSInteger)NSNotFound)
                  ? [NSString stringWithFormat:TL("done · p.%d"), (int)(page + 1)]
                  : TL("done");
    } else {
        sub = [NSString stringWithFormat:TL("%ld / %lu"), (long)(row + 1),
                                         (unsigned long)_files.count];
    }
    cell.sub.stringValue = sub;
    cell.sub.textColor = done ? COL(qwColors().sideOk) : COL(qwColors().muted);
    cell.thumb.image = [self thumbnailFor:path];
    cell.toolTip = path;
    cell.tick.hidden = !done;
    const CGFloat w0 = cell.bounds.size.width;
    cell.tick.frame = NSMakeRect(MAX(20.0, w0 - 26), 17, 15, 15);
    cell.tick.contentTintColor = COL(qwColors().sideOk);
    // the name column keeps its width when the pane is resized
    const CGFloat w = cell.bounds.size.width;
    cell.name.frame = NSMakeRect(52, 24, MAX(20.0, w - 64), 16);
    cell.sub.frame = NSMakeRect(52, 8, MAX(20.0, w - 64), 14);
    return cell;
}

- (void)tableViewSelectionDidChange:(NSNotification*)n {
    if (_loadingRow) return;
    const NSInteger row = _table.selectedRow;
    if (row >= 0 && row < (NSInteger)_files.count) [self loadIndex:row];
}

// Paths may be images or folders: expand, then either load one image or start a batch
- (void)openInputs:(NSArray*)items {
    std::vector<std::string> in, out;
    for (id it in items) {
        NSString* path = [it isKindOfClass:[NSURL class]] ? [(NSURL*)it path] : (NSString*)it;
        if (path.length) in.push_back(path.fileSystemRepresentation);
    }
    if (!qwCollectImages(in, out)) {
        [self setStatus:TL("That selection has no images")];
        return;
    }
    [_files removeAllObjects];
    [_doneIdx removeAllIndexes];
    [_thumbs removeAllObjects];       // a new batch, new thumbnails
    for (const std::string& f : out)
        [_files addObject:[NSString stringWithUTF8String:f.c_str()]];
    // Images finished earlier come back ticked, and the list starts on the first one
    // still to do -- that is what makes a folder resumable between sessions.
    NSInteger firstOpen = 0;
    for (NSUInteger i = 0; i < _files.count; i++) {
        if (!qwProgressDone(_files[i].fileSystemRepresentation)) continue;
        [_doneIdx addIndex:i];
        if (firstOpen == (NSInteger)i) firstOpen = (NSInteger)i + 1;
    }
    if (firstOpen >= (NSInteger)_files.count) firstOpen = 0;
    _listPane.hidden = (_files.count < 2);
    [_table reloadData];
    [self refreshListHead];
    [self layoutAll];
    [self loadIndex:firstOpen];
}

- (void)loadIndex:(NSInteger)i {
    if (i < 0 || i >= (NSInteger)_files.count) return;
    _selIdx = i;
    _loadingRow = YES;
    [_table selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)i] byExtendingSelection:NO];
    [_table scrollRowToVisible:i];
    _loadingRow = NO;
    [self loadPath:_files[(NSUInteger)i]];
    [_win makeFirstResponder:_canvas];
    if (_files.count > 1) {
        [self setStatus:[NSString stringWithFormat:TL("Image %ld of %lu: %@"), (long)(i + 1),
                                                  (unsigned long)_files.count,
                                                  _files[(NSUInteger)i].lastPathComponent]];
    }
}

- (void)stepImage:(BOOL)forward {
    const NSInteger n = (NSInteger)_files.count;
    if (n < 2) return;
    for (NSInteger k = 1; k < n; k++) {
        NSInteger i = forward ? (_selIdx + k) % n : (_selIdx - k + n * 2) % n;
        if (![_doneIdx containsIndex:(NSUInteger)i]) { [self loadIndex:i]; return; }
    }
    [self setStatus:forward ? TL("This is the last image") : TL("This is the first image")];
}

// Testing hook: write the window content to the PNG named by QW_SHOT after a moment,
// so the drawing can be checked without a human at the keyboard. QW_SHOT_QUIT=1 exits.
- (void)grabForTesting {
    NSString* path = [NSString stringWithUTF8String:getenv("QW_SHOT")];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.4 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        NSView* v = self->_win.contentView;
        NSBitmapImageRep* rep = [v bitmapImageRepForCachingDisplayInRect:v.bounds];
        [v cacheDisplayInRect:v.bounds toBitmapImageRep:rep];
        NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        [png writeToFile:path atomically:YES];
        if (getenv("QW_SHOT_QUIT")) [NSApp terminate:nil];
    });
}

- (void)doUndo:(id)sender { [_canvas undoLast]; }
- (void)doNextImage:(id)sender { [self stepImage:YES]; }
- (void)doPrevImage:(id)sender { [self stepImage:NO]; }

// "2 of 5 done" over the list, so the batch has a visible progress figure
// A plain reloadData rebuilds every row view; the selected row must be re-applied or
// the list silently loses its highlight (it is drawn by the row view, not by the table).
- (void)reloadList {
    [_table reloadData];
    if (_selIdx >= 0 && _selIdx < (NSInteger)_files.count) {
        [_table selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)_selIdx]
             byExtendingSelection:NO];
    }
}

- (void)refreshListHead {
    if (_files.count < 2) { _listHead.hidden = YES; _listBar.hidden = YES; return; }
    _listHead.hidden = NO;
    _listBar.hidden = NO;
    _listHead.stringValue = [NSString stringWithFormat:TL("%lu of %lu done"),
                             (unsigned long)_doneIdx.count, (unsigned long)_files.count];
    _listHead.textColor = TEXT_ON(qwColors().appBg);
    _listBar.frac = (CGFloat)_doneIdx.count / (CGFloat)MAX(1.0, (double)_files.count);
    [_listBar setNeedsDisplay:YES];
}

// One image finished (saved or copied): say so, then move on
- (void)finishOneImage {
    if (_files.count <= 1) return;
    [self batchAdvance];
}

// After a successful save: tick the row, then move on to the next one still to do
- (void)batchAdvance {
    if (_files.count == 0 || _selIdx < 0) return;
    [_doneIdx addIndex:(NSUInteger)_selIdx];
    [self reloadList];
    [self refreshListHead];
    for (NSInteger i = _selIdx + 1; i < (NSInteger)_files.count; i++) {
        if (![_doneIdx containsIndex:(NSUInteger)i]) { [self loadIndex:i]; return; }
    }
    [self setStatus:[NSString stringWithFormat:TL("Done with the last image (%ld of %lu)"),
                                              (long)(_selIdx + 1), (unsigned long)_files.count]];
}

// -- open / paste / new
- (void)doOpen:(id)sender {
    NSOpenPanel* p = [NSOpenPanel openPanel];
    p.allowedContentTypes = @[ UTTypeImage ];
    p.allowsMultipleSelection = YES;
    p.canChooseDirectories = YES;
    p.message = TL("Choose one or more images, or a folder");
    [p beginSheetModalForWindow:_win completionHandler:^(NSModalResponse r) {
        if (r == NSModalResponseOK && p.URLs.count) [self openInputs:p.URLs];
    }];
}

- (void)doOpenFolder:(id)sender {
    NSOpenPanel* p = [NSOpenPanel openPanel];
    p.canChooseFiles = NO;
    p.canChooseDirectories = YES;
    p.allowsMultipleSelection = YES;
    p.message = TL("Choose a folder of images");
    [p beginSheetModalForWindow:_win completionHandler:^(NSModalResponse r) {
        if (r == NSModalResponseOK && p.URLs.count) [self openInputs:p.URLs];
    }];
}

- (void)loadPath:(NSString*)path {
    if (!path.length) return;
    // The system may deliver the file before the window exists; remember it
    if (!_canvas) { _pendingPath = path; return; }
    Img img = loadImageFile(path.fileSystemRepresentation);
    if (!img.ok()) {
        NSAlert* a = [NSAlert new];
        a.messageText = TL("Cannot open");
        a.informativeText = [NSString stringWithFormat:TL("Cannot read this file:\n%@"), path];
        [a beginSheetModalForWindow:_win completionHandler:nil];
        return;
    }
    NSString* base = path.lastPathComponent.stringByDeletingPathExtension;
    _outBase = base.length ? base : TL("image");
    _srcPath = path;
    NSURL* u = [NSURL fileURLWithPath:path];
    _lastDir = u.URLByDeletingLastPathComponent.path;
    [self useImage:img label:path.lastPathComponent];
}

- (void)doPaste:(id)sender {
    NSPasteboard* pb = [NSPasteboard generalPasteboard];
    NSArray* urls = [pb readObjectsForClasses:@[ NSURL.class ] options:nil];
    for (NSURL* u in urls) {
        if (u.isFileURL && u.path) { [self loadPath:u.path]; return; }
    }
    NSArray* imgs = [pb readObjectsForClasses:@[ NSImage.class ] options:nil];
    if (imgs.count) {
        NSImage* ns = imgs.firstObject;
        CGImageRef cg = [ns CGImageForProposedRect:NULL context:nil hints:nil];
        if (cg) {
            Img img = ImgFromCGImage(cg);
            if (img.ok()) {
                NSDateFormatter* df = [NSDateFormatter new];
                df.dateFormat = @"MMdd_HHmm";
                _outBase = [NSString stringWithFormat:TL("clipboard_%@"), [df stringFromDate:[NSDate date]]];
                _srcPath = nil;     // no file, so the result is written as PNG
                [self useImage:img label:@"Clipboard"];
                return;
            }
        }
    }
    NSAlert* a = [NSAlert new];
    a.messageText = TL("No image in the clipboard");
    a.informativeText = TL("Copy an image first (a screenshot or any picture works), then press ⌘V.");
    [a beginSheetModalForWindow:_win completionHandler:nil];
}

- (void)doNew:(id)sender {
    _outBase = TL("Result");
    _srcPath = nil;
    [_canvas clearImage];
    _prevImg = Img();
    _prevScale = 1;
    _panel.hidden = YES;
    [_preview clearImage];
    _prevInfo.stringValue = @"";
    _updating = YES;
    _fldW.stringValue = @"1000";
    _fldH.stringValue = @"1000";
    _updating = NO;
    _win.title = TL("QuadWarp");
    [self setStatus:TL("New task: ⌘V pastes from the clipboard, ⌘O opens a file, or just drop an image in")];
    [self layoutAll];
    [_win makeFirstResponder:_canvas];
}

- (void)useImage:(const Img&)img label:(NSString*)label {
    _canvas.suppressNextClick = NO;
    [_canvas setImage:img];
    _win.title = [NSString stringWithFormat:@"%@ — %@", TL("QuadWarp"), label];
    [_win makeFirstResponder:_canvas];

    const Img& arr = *[_canvas imagePtr];
    CGFloat maxSide = MAX(arr.w, arr.h);
    _prevScale = MIN(1.0, 1100.0 / MAX(maxSide, 1));
    if (_prevScale < 1.0) {
        _prevImg = resizeArea(arr, MAX(1, (int)lround(arr.w * _prevScale)),
                              MAX(1, (int)lround(arr.h * _prevScale)));
    } else {
        _prevImg = arr;
    }
    [self refreshPreview];
    [self setStatus:[NSString stringWithFormat:TL("Loaded %d×%d"), arr.w, arr.h]];
    if (_chkAuto.state == NSControlStateValueOn) [self doDetect:nil];
}

// -- output size mode
- (void)modeChanged:(id)sender {
    NSInteger idx = _popup.indexOfSelectedItem;
    if (idx < 0) idx = 0;
    CGFloat v = kRatioValues[idx];
    if (v == -1) { _mode = 0; _ratio = 0; }
    else if (v == -2) { _mode = 1; _ratio = 0; }
    else { _mode = 2; _ratio = v; }

    _fldW.enabled = (_mode != 0);
    _fldH.enabled = (_mode == 1);
    if (_mode == 0) {
        [self applyAutoSize];
    } else if (_mode == 1) {
        if (_canvas.pointCount == 4) [self applyAutoSize];
    } else {
        if (_canvas.pointCount == 4) {
            float q[8], o[8];
            [_canvas getQuad:q];
            orderPoints(q, o);
            int w, h;
            autoSize(o, w, h);
            _updating = YES;
            _fldW.stringValue = [NSString stringWithFormat:@"%d", w];
            _updating = NO;
        }
        [self syncHeight];
    }
    _canvas.needsDisplay = YES;
    if (_canvas.pointCount == 4) {
        NSSize s = [self outSize];
        [self setStatus:[NSString stringWithFormat:TL("Four corners ready, output %d × %d. Press Enter or click Warp."),
                                                   (int)s.width, (int)s.height]];
    }
    [self refreshPreview];
}
- (void)applyAutoSize {
    if (_canvas.pointCount != 4) return;
    float q[8], o[8];
    [_canvas getQuad:q];
    orderPoints(q, o);
    int w, h;
    autoSize(o, w, h);
    _updating = YES;
    _fldW.stringValue = [NSString stringWithFormat:@"%d", w];
    _fldH.stringValue = [NSString stringWithFormat:@"%d", h];
    _updating = NO;
}
- (void)syncHeight {
    if (_mode == 2 && _ratio > 0) {
        int w = _fldW.intValue;
        _updating = YES;
        _fldH.stringValue = [NSString stringWithFormat:@"%d", MAX(2, (int)lround(w / _ratio))];
        _updating = NO;
    }
}
- (int)fieldValue:(NSTextField*)f {
    int v = f.intValue;
    if (v < 2) v = 2;
    if (v > 30000) v = 30000;
    return v;
}
- (NSSize)outSize {
    if (_mode == 0 && _canvas.pointCount == 4) {
        float q[8], o[8];
        [_canvas getQuad:q];
        orderPoints(q, o);
        int w, h;
        autoSize(o, w, h);
        return NSMakeSize(w, h);
    }
    if (_mode == 2 && _ratio > 0) {
        int w = [self fieldValue:_fldW];
        return NSMakeSize(w, MAX(2, (int)lround(w / _ratio)));
    }
    return NSMakeSize([self fieldValue:_fldW], [self fieldValue:_fldH]);
}

// a size field changed
- (void)controlTextDidChange:(NSNotification*)note {
    if (_updating) return;
    if (_mode == 2) [self syncHeight];
    [self schedulePreview];
}
- (void)controlTextDidEndEditing:(NSNotification*)note {
    [self modeChanged:nil];
}

- (void)chkChanged:(id)sender { [self refreshPreview]; }

// -- points changed
- (void)pointsChanged {
    NSInteger n = _canvas.pointCount;
    if (_mode == 0) [self applyAutoSize];
    if (n == 4) {
        NSSize s = [self outSize];
        [self setStatus:[NSString stringWithFormat:TL("Four corners ready, output %d × %d. Press Enter or click Warp."),
                                                   (int)s.width, (int)s.height]];
        _panel.hidden = NO;
    } else {
        [self setStatus:[NSString stringWithFormat:TL("%ld/4 corners set, any order; right-click to remove a point"),
                                                   (long)n]];
        _panel.hidden = YES;
    }
    [self layoutAll];
    [self schedulePreview];
}

// -- preview
- (void)schedulePreview {
    [_debounce invalidate];
    _debounce = [NSTimer scheduledTimerWithTimeInterval:0.09
                                                 target:self
                                               selector:@selector(refreshPreview)
                                               userInfo:nil
                                                repeats:NO];
}

- (void)refreshPreview {
    NSInteger n = _canvas.pointCount;
    if (![_canvas hasImage] || n != 4 || _chkPrev.state != NSControlStateValueOn) {
        if (n != 4) {
            _panel.hidden = YES;
            [self layoutAll];
        } else {
            _panel.hidden = NO;
            [self layoutAll];
            [_preview clearImage];
            _prevInfo.stringValue = TL("Live preview off");
        }
        return;
    }
    if (!_prevImg.ok()) return;
    NSSize os = [self outSize];
    CGFloat s = _prevScale;
    float quad[8], mids[8], ms[8];
    [_canvas getQuad:quad];
    [_canvas getMids:mids];
    float qs[8];
    for (int i = 0; i < 8; i++) {
        qs[i] = quad[i] * s;
        ms[i] = mids[i] * s;
    }
    Img out = [_canvas anyMidMoved]
                  ? warpByMesh(_prevImg, qs, ms, MAX(2, (int)lround(os.width * s)),
                               MAX(2, (int)lround(os.height * s)))
                  : warpByQuad(_prevImg, qs, MAX(2, (int)lround(os.width * s)),
                               MAX(2, (int)lround(os.height * s)));
    if (!out.ok()) return;
    qwRefine(out, [self refineMode]);   // straighten and trim first
    qwEnhance(out, [self enhMode]);     // the panel shows the page as it will be written
    CGImageRef cg = ImgToCGImage(out);
    if (cg) [_preview takeImage:cg];
    _panel.hidden = NO;
    [self layoutAll];
    _prevInfo.stringValue = @"";   // the size lives in the status bar now, once is enough
}

// -- smart detect
- (void)doDetect:(id)sender {
    if (![_canvas hasImage]) {
        [self setStatus:TL("Load an image first, then detect")];
        return;
    }
    [self setStatus:TL("Detecting…")];
    _status.needsDisplay = YES;
    [_status displayIfNeeded];

    const Img& arr = *[_canvas imagePtr];
    float q[8];
    float score = 0;
    bool ok = detectQuad(arr, q, score);

    if (!ok || score < 0.40f) {
        [_canvas clearPoints];
        [self setStatus:TL("No confident quadrilateral found (the image may be a jumble of objects). Click the four corners manually.")];
        return;
    }
    [_canvas setQuad:q];
    if (score >= 0.55f)
        [self setStatus:[NSString stringWithFormat:TL("Detected automatically (%.0f%% confidence). Drag a corner if something is off."),
                                                   score * 100]];
    else
        [self setStatus:[NSString stringWithFormat:TL("Auto-detect is unsure (%.0f%%). Please check and nudge these four points."),
                                                   score * 100]];
}

- (void)doClearPoints:(id)sender {
    [_canvas clearPoints];
    [self layoutAll];
}
- (void)doFit:(id)sender { [_canvas fit]; }

// -- warp
- (void)doWarp:(id)sender {
    if (![_canvas hasImage]) {
        NSAlert* a = [NSAlert new];
        a.messageText = TL("Open an image first");
        a.informativeText = TL("Open an image first.");
        [a beginSheetModalForWindow:_win completionHandler:nil];
        return;
    }
    if (_canvas.pointCount != 4) {
        NSAlert* a = [NSAlert new];
        a.messageText = TL("Not enough corners");
        a.informativeText = [NSString stringWithFormat:TL("Four corners needed, got %ld."),
                                                       (long)_canvas.pointCount];
        [a beginSheetModalForWindow:_win completionHandler:nil];
        return;
    }
    NSSize os = [self outSize];
    if (os.width < 2 || os.height < 2) {
        NSAlert* a = [NSAlert new];
        a.messageText = TL("Size too small");
        a.informativeText = TL("Output width and height must be at least 2 pixels.");
        [a beginSheetModalForWindow:_win completionHandler:nil];
        return;
    }
    float q[8], mids[8];
    [_canvas getQuad:q];
    [_canvas getMids:mids];
    Img out = [_canvas anyMidMoved]
                  ? warpByMesh(*[_canvas imagePtr], q, mids, (int)os.width, (int)os.height)
                  : warpByQuad(*[_canvas imagePtr], q, (int)os.width, (int)os.height);
    if (out.ok()) {
        qwRefine(out, [self refineMode]);
        qwEnhance(out, [self enhMode]);
    }
    if (!out.ok()) {
        NSAlert* a = [NSAlert new];
        a.messageText = TL("Processing failed");
        a.informativeText = TL("The perspective transform did not finish. Try another image or adjust the four points.");
        [a beginSheetModalForWindow:_win completionHandler:nil];
        return;
    }
    // Batch results land next to their source, so "Save & next" needs no dialog
    NSString* srcFile = _srcPath;
    const BOOL inBatch = _files.count > 1;
    NSString* folder = srcFile.length ? srcFile.stringByDeletingLastPathComponent
                                      : (_lastDir ?: NSHomeDirectory());
    if (!folder.length) folder = NSHomeDirectory();

    __weak QWController* weakSelf = self;
    _result = [[QWResultSheet alloc] initWithImg:out
                                           base:_outBase
                                            dir:folder
                                         format:qwSaveFormatFor(_srcPath.fileSystemRepresentation)
                                         parent:_win
                                        onSaved:^(NSString* dir, NSString* path) {
                                            QWController* s2 = weakSelf;
                                            if (!s2) return;
                                            s2->_lastDir = dir;
                                            if (srcFile.length)
                                                qwProgressMark(srcFile.fileSystemRepresentation,
                                                               path.fileSystemRepresentation);
                                            if (path.length) [s2 rememberPage:path];
                                            s2->_lastSavedPath = path.length ? [path copy] : nil;
                                            s2->_lastSavedSrc = srcFile;
                                            [s2 finishOneImage];
                                        }];
    _result.batch = inBatch;
    _result.srcPath = srcFile;
    _result.onCopied = ^{
        QWController* s2 = weakSelf;
        if (!s2) return;
        if (srcFile.length) qwProgressMark(srcFile.fileSystemRepresentation, "");
        [s2 finishOneImage];
    };
    [_result present];
}
@end

// ---------------------------------------------------------------- entry point

static QWController* gController = nil;

int main(int argc, char** argv) {
    @autoreleasepool {
        gT0 = nowSec();
        {
            int code = 0;
            if (qwCliInfo(argc, argv, &code)) return code;
        }
        // Command line: --detect <image> prints the detection result for troubleshooting
        if (argc >= 3 && strcmp(argv[1], "--detect") == 0) {
            Img im = loadImageFile(argv[2]);
            if (!im.ok()) {
                fprintf(stderr, "Cannot read image\n");
                return 2;
            }
            float q[8], sc = 0;
            bool ok = detectQuad(im, q, sc);
            if (ok) {
                printf("%.3f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f\n", sc, q[0], q[1], q[2],
                       q[3], q[4], q[5], q[6], q[7]);
            } else {
                printf("0\n");
            }
            return ok ? 0 : 1;
        }

        // Remembered settings first, --lang / --theme override them, and the system
        // language fills in only when the user never picked one
        qwThemeLoadSaved();
        qwLanguageLoadSaved();
        for (int i = 1; i + 1 < argc; ++i) {
            if (strcmp(argv[i], "--lang") == 0)
                qwSetLanguage(strncmp(argv[i + 1], "en", 2) == 0 ? QW_LANG_EN : QW_LANG_ZH);
            if (strcmp(argv[i], "--theme") == 0)
                qwSetTheme(strncmp(argv[i + 1], "dark", 4) == 0 ? QW_THEME_DARK
                           : strncmp(argv[i + 1], "light", 5) == 0 ? QW_THEME_LIGHT
                                                                  : QW_THEME_AUTO);
        }

        if (qwLanguageIsAuto()) {
            NSString* pref = NSLocale.preferredLanguages.firstObject;
            if (pref.length)
                qwSetDetectedLanguage([pref hasPrefix:@"zh"] ? QW_LANG_ZH : QW_LANG_EN);
        }

        NSApplication* app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        gController = [QWController new];
        app.delegate = gController;
        [app run];
    }
    return 0;
}
