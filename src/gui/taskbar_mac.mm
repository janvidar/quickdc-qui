/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "taskbar.h"

#include <QString>

#import <AppKit/AppKit.h>

void Qdc::showTaskbarProgress(QWidget*, int downloads, double)
{
	NSString* label = downloads > 0 ? QString::number(downloads).toNSString() : nil;
	[[NSApp dockTile] setBadgeLabel:label];
}
