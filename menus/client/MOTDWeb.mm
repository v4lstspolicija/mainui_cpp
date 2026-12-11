/*
MOTDWeb -- shows HTML / web page MOTDs in a real web view on macOS, like the embedded
Internet Explorer panel of the Windows game. A borderless child panel of the game window
sits over the MOTD window's text area; it never takes keyboard focus, so Enter / Escape
still close the MOTD.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/
#import <AppKit/AppKit.h>
#import <ImageIO/ImageIO.h>
#import <WebKit/WebKit.h>

@interface MOTDPanel : NSPanel
@end
@implementation MOTDPanel
- (BOOL)canBecomeKeyWindow { return NO; }
- (BOOL)canBecomeMainWindow { return NO; }
@end

@interface MOTDDelegate : NSObject <WKUIDelegate, WKNavigationDelegate>
@end
@implementation MOTDDelegate
// the page's process was shut down (idle a long time, memory): load it again, not a blank page
static NSString *s_lastHtml; // what was shown, to load it again
static NSURL *s_lastURL;
- (void)webViewWebContentProcessDidTerminate:(WKWebView *)webView
{
	if( s_lastURL ) [webView loadRequest:[NSURLRequest requestWithURL:s_lastURL]];
	else if( s_lastHtml ) [webView loadHTMLString:s_lastHtml baseURL:[NSURL URLWithString:@"http://localhost/"]];
}
// target="_blank" links and window.open: the default browser
- (WKWebView *)webView:(WKWebView *)webView createWebViewWithConfiguration:(WKWebViewConfiguration *)configuration
	forNavigationAction:(WKNavigationAction *)navigationAction windowFeatures:(WKWindowFeatures *)windowFeatures
{
	// only web pages: a steam:// or other app link could open some other app (e.g. a CrossOver Windows Steam)
	NSString *scheme = navigationAction.request.URL.scheme.lowercaseString;
	if( [scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"] )
		[[NSWorkspace sharedWorkspace] openURL:navigationAction.request.URL];
	return nil;
}
@end

static MOTDPanel *s_panel;
static WKWebView *s_web;
static MOTDDelegate *s_delegate;
static NSTimer *s_watch;
static double s_lastDraw;
static bool s_active;

// the MOTD window draws every frame; when it stops (menu closed some other way) hide the panel
static void StartWatch( void )
{
	if( s_watch ) return;
	s_watch = [NSTimer scheduledTimerWithTimeInterval:0.25 repeats:YES block:^( NSTimer *t ) {
		if( s_panel && [s_panel isVisible] && [NSDate timeIntervalSinceReferenceDate] - s_lastDraw > 0.4 )
			[s_panel orderOut:nil];
	}];
}

static NSWindow *GameWindow( void )
{
	NSWindow *w = [NSApp mainWindow];
	if( !w ) w = [NSApp keyWindow];
	if( !w )
		for( NSWindow *c in [NSApp windows] )
			if( c != s_panel && [c isVisible] ) { w = c; break; }
	return w;
}

// x, y, w, h: menu pixels (the game's drawable), sw, sh: drawable size
static NSRect ScreenRect( NSWindow *win, int x, int y, int w, int h, int sw, int sh )
{
	NSView *view = [win contentView];
	NSRect b = [view bounds];
	double kx = b.size.width / (double)( sw > 0 ? sw : 1 );
	double ky = b.size.height / (double)( sh > 0 ? sh : 1 );
	NSRect r = NSMakeRect( x * kx, b.size.height - ( y + h ) * ky, w * kx, h * ky );
	if( [view isFlipped] ) r.origin.y = y * ky;
	r = [view convertRect:r toView:nil];
	return [win convertRectToScreen:r];
}

extern "C" void MOTDWeb_Show( const char *html, const char *url, int x, int y, int w, int h, int sw, int sh )
{
	@autoreleasepool
	{
		NSWindow *win = GameWindow();
		if( !win ) return;
		if( !s_panel )
		{
			s_panel = [[MOTDPanel alloc] initWithContentRect:NSMakeRect( 0, 0, 100, 100 )
				styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
				backing:NSBackingStoreBuffered defer:NO];
			[s_panel setReleasedWhenClosed:NO];
			[s_panel setHasShadow:NO];
			[s_panel setBecomesKeyOnlyIfNeeded:YES];
			[s_panel setHidesOnDeactivate:NO];
			[s_panel setCollectionBehavior:NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorMoveToActiveSpace];
			WKWebViewConfiguration *cfg = [[WKWebViewConfiguration alloc] init];
			s_web = [[WKWebView alloc] initWithFrame:NSMakeRect( 0, 0, 100, 100 ) configuration:cfg];
			s_delegate = [[MOTDDelegate alloc] init];
			s_web.UIDelegate = s_delegate;
			s_web.navigationDelegate = s_delegate;
			[s_web setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
			[s_panel setContentView:s_web];
		}
		[s_panel setFrame:ScreenRect( win, x, y, w, h, sw, sh ) display:NO];
		s_lastURL = nil; s_lastHtml = nil;
		if( url && *url )
		{
			s_lastURL = [NSURL URLWithString:[NSString stringWithUTF8String:url]];
			[s_web loadRequest:[NSURLRequest requestWithURL:s_lastURL]];
		}
		else
		{
			NSString *s = [NSString stringWithUTF8String:html ? html : ""];
			if( !s ) s = [[NSString alloc] initWithBytes:html length:strlen( html ) encoding:NSWindowsCP1252StringEncoding];
			s_lastHtml = s;
			[s_web loadHTMLString:s baseURL:[NSURL URLWithString:@"http://localhost/"]];
		}
		if( [s_panel parentWindow] != win )
		{
			[[s_panel parentWindow] removeChildWindow:s_panel];
			[win addChildWindow:s_panel ordered:NSWindowAbove];
		}
		[s_panel orderFront:nil];
		s_active = true;
		s_lastDraw = [NSDate timeIntervalSinceReferenceDate];
		StartWatch();
	}
}

extern "C" void MOTDWeb_Move( int x, int y, int w, int h, int sw, int sh )
{
	if( !s_panel || !s_active ) return;
	@autoreleasepool
	{
		s_lastDraw = [NSDate timeIntervalSinceReferenceDate];
		// hidden (a hitch, the menu, another app in front) also takes it off the game window: put it back
		// on (it stayed off: the page was gone for good and the plain text showed)
		NSWindow *win = [s_panel parentWindow];
		if( !win )
		{
			win = GameWindow();
			if( !win ) return;
			[win addChildWindow:s_panel ordered:NSWindowAbove];
		}
		if( ![s_panel isVisible] ) [s_panel orderFront:nil]; // drawn again
		NSRect r = ScreenRect( win, x, y, w, h, sw, sh );
		if( !NSEqualRects( r, [s_panel frame] ))
			[s_panel setFrame:r display:YES];
	}
}

// out of sight for now, page kept: MOTDWeb_Move brings it back
extern "C" void MOTDWeb_Park( void )
{
	if( s_panel && [s_panel isVisible] )
		[s_panel orderOut:nil];
}

extern "C" void MOTDWeb_Hide( void )
{
	if( !s_panel ) return;
	s_active = false;
	@autoreleasepool
	{
		[s_web loadHTMLString:@"" baseURL:nil];
		NSWindow *win = [s_panel parentWindow];
		[win removeChildWindow:s_panel];
		[s_panel orderOut:nil];
		[win makeKeyWindow];
	}
}

// the system clipboard (menus can only read it through the engine)
extern "C" void Mac_SetClipboard( const char *text )
{
	@autoreleasepool
	{
		NSString *s = [NSString stringWithUTF8String:text ? text : ""];
		if( !s ) s = [[NSString alloc] initWithBytes:text length:strlen( text ) encoding:NSWindowsCP1252StringEncoding];
		NSPasteboard *pb = [NSPasteboard generalPasteboard];
		[pb clearContents];
		[pb setString:s forType:NSPasteboardTypeString];
	}
}

// ---------------------------------------------------------------------
// Options > Multiplayer > "Import image...": a picture (PNG, JPEG, GIF, BMP, TIFF, HEIC, WebP...) or a
// tempdecal.wad made with the old spray tools becomes a spray. The menu saves the PNG this returns
// as logos/<name>.png; the engine turns it into the tempdecal.wad servers want when it is used.

// the spray of a WAD3 file (tempdecal.wad): first picture lump, palette index 255 transparent for "{" names
static CGImageRef SprayFromWAD( NSData *data )
{
	const uint8_t *p = (const uint8_t *)data.bytes;
	size_t n = data.length;
	if( n < 12 || memcmp( p, "WAD3", 4 )) return NULL;
	uint32_t numlumps, infotable;
	memcpy( &numlumps, p + 4, 4 );
	memcpy( &infotable, p + 8, 4 );
	if( numlumps < 1 || numlumps > 4096 || infotable > n || (uint64_t)infotable + numlumps * 32ull > n ) return NULL;
	for( uint32_t l = 0; l < numlumps; l++ )
	{
		const uint8_t *e = p + infotable + l * 32;
		uint32_t filepos, size;
		memcpy( &filepos, e, 4 );
		memcpy( &size, e + 8, 4 );
		uint8_t type = e[12];
		if( type != 0x43 && type != 0x40 ) continue; // miptex / spraydecal
		if( filepos > n || size > n - filepos || size < 40 ) continue;
		const uint8_t *mt = p + filepos;
		char name[17] = { 0 };
		memcpy( name, mt, 16 );
		uint32_t w, h, ofs0;
		memcpy( &w, mt + 16, 4 );
		memcpy( &h, mt + 20, 4 );
		memcpy( &ofs0, mt + 24, 4 );
		if( !w || !h || w > 1024 || h > 1024 ) continue;
		uint64_t pix = (uint64_t)w * h;
		// palette after the 4 mip levels: 2 bytes count + 256 * 3
		uint64_t palofs = 40 + pix + pix / 4 + pix / 16 + pix / 64;
		if( ofs0 + pix > size || palofs + 2 + 768 > size ) continue;
		const uint8_t *src = mt + ofs0, *pal = mt + palofs + 2;
		bool decal = name[0] == '{';
		NSMutableData *rgba = [NSMutableData dataWithLength:pix * 4];
		uint8_t *d = (uint8_t *)rgba.mutableBytes;
		for( uint64_t i = 0; i < pix; i++ )
		{
			uint8_t c = src[i];
			d[i * 4 + 0] = pal[c * 3 + 0];
			d[i * 4 + 1] = pal[c * 3 + 1];
			d[i * 4 + 2] = pal[c * 3 + 2];
			d[i * 4 + 3] = ( decal && c == 255 ) ? 0 : 255;
			if( !d[i * 4 + 3] ) d[i * 4 + 0] = d[i * 4 + 1] = d[i * 4 + 2] = 0;
		}
		CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
		CGDataProviderRef dp = CGDataProviderCreateWithCFData( (__bridge CFDataRef)rgba );
		CGImageRef img = CGImageCreate( w, h, 8, 32, w * 4, cs, kCGBitmapByteOrderDefault | kCGImageAlphaLast, dp, NULL, false, kCGRenderingIntentDefault );
		CGDataProviderRelease( dp );
		CGColorSpaceRelease( cs );
		return img;
	}
	return NULL;
}

extern "C" bool Mac_PickSprayImage( char *outName, size_t nameSize, void **outPng, int *outLen )
{
	*outPng = NULL;
	*outLen = 0;
	@autoreleasepool
	{
		NSOpenPanel *panel = [NSOpenPanel openPanel];
		panel.title = @"Choose a spray image";
		panel.message = @"A picture (PNG, JPEG, GIF...) or a tempdecal.wad from a spray tool";
		panel.canChooseDirectories = NO;
		panel.allowsMultipleSelection = NO;
		if( [panel runModal] != NSModalResponseOK || !panel.URL )
			return false;

		NSURL *url = panel.URL;
		NSData *data = [NSData dataWithContentsOfURL:url];
		if( !data ) return false;

		CGImageRef img = NULL;
		if( [[url.pathExtension lowercaseString] isEqualToString:@"wad"] )
			img = SprayFromWAD( data );
		else
		{
			CGImageSourceRef src = CGImageSourceCreateWithData( (__bridge CFDataRef)data, NULL );
			if( src )
			{
				img = CGImageSourceCreateImageAtIndex( src, 0, NULL );
				CFRelease( src );
			}
		}
		if( !img ) return false;

		// at most 256 pixels a side (the engine makes it spray-sized, about 110x110, itself)
		size_t w = CGImageGetWidth( img ), h = CGImageGetHeight( img );
		double k = MIN( 1.0, 256.0 / MAX( w, h ));
		size_t nw = MAX( (size_t)1, (size_t)( w * k + 0.5 )), nh = MAX( (size_t)1, (size_t)( h * k + 0.5 ));
		CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
		CGContextRef ctx = CGBitmapContextCreate( NULL, nw, nh, 8, nw * 4, cs, kCGImageAlphaPremultipliedLast );
		CGColorSpaceRelease( cs );
		if( !ctx ) { CGImageRelease( img ); return false; }
		CGContextSetInterpolationQuality( ctx, kCGInterpolationHigh );
		CGContextDrawImage( ctx, CGRectMake( 0, 0, nw, nh ), img );
		CGImageRelease( img );
		CGImageRef scaled = CGBitmapContextCreateImage( ctx );
		CGContextRelease( ctx );
		if( !scaled ) return false;

		NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:scaled];
		CGImageRelease( scaled );
		NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
		if( !png || !png.length ) return false;

		// file name: letters, digits, - and _ of the picture's name
		NSString *base = [[url lastPathComponent] stringByDeletingPathExtension];
		size_t o = 0;
		for( const char *c = base.UTF8String; c && *c && o + 1 < nameSize && o < 24; c++ )
			if( isalnum( (unsigned char)*c ) || *c == '-' || *c == '_' ) outName[o++] = *c;
		if( !o ) { strncpy( outName, "spray", nameSize - 1 ); o = strlen( outName ); }
		outName[o] = 0;

		void *buf = malloc( png.length );
		if( !buf ) return false;
		memcpy( buf, png.bytes, png.length );
		*outPng = buf;
		*outLen = (int)png.length;
		return true;
	}
}
