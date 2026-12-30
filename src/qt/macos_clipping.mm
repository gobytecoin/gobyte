// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/macos_clipping.h>

#include <QEvent>
#include <QPlatformSurfaceEvent>
#include <QWindow>

#include <AppKit/AppKit.h>

bool MacClippingFilter::eventFilter(QObject* object, QEvent* event)
{
// Older SDKs don't have this property, and their views always clip
#if defined(MAC_OS_VERSION_14_0) && MAC_OS_X_VERSION_MAX_ALLOWED >= MAC_OS_VERSION_14_0
    if (event->type() == QEvent::PlatformSurface &&
        static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
        if (QWindow* window = qobject_cast<QWindow*>(object)) {
            NSView* view = reinterpret_cast<NSView*>(window->winId());
            view.clipsToBounds = YES;
        }
    }
#endif
    return QObject::eventFilter(object, event);
}
