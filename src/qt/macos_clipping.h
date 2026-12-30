// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_MACOS_CLIPPING_H
#define BITCOIN_QT_MACOS_CLIPPING_H

#include <QObject>

/** Event filter for the application that clips the contents of all windows to their bounds.
 *
 * Views don't clip any more if the application is built with the SDK of macOS 14 or later. macOS then
 * asks them to draw a bigger area, which includes the title bar. Qt 5.9 expects an area inside of the
 * view, so it draws the contents at the wrong position after the size of a window has changed.
 */
class MacClippingFilter : public QObject
{
public:
    explicit MacClippingFilter(QObject* parent) : QObject(parent) {}

protected:
    bool eventFilter(QObject* object, QEvent* event) override;
};

#endif // BITCOIN_QT_MACOS_CLIPPING_H
