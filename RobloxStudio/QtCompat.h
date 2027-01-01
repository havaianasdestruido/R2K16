/**
 * QtCompat.h
 * Copyright (c) 2013 ROBLOX Corp. All Rights Reserved.
 *
 * Dual-version shims for the Phase 70 Qt 6 port
 * (docs/linux-qt6-plan.md). Shared Studio sources must keep
 * compiling against the vendored Qt 4.8.5 in the Windows/macOS
 * IDE projects while the Linux target moves to system Qt 6, so
 * every API that exists in only one of the two is fenced here,
 * once, instead of at each call site. Nothing in this header
 * changes behaviour on either version: each shim is the old call
 * on Qt 4 and its documented Qt 6 replacement on Qt 6.
 *
 * This header has no Q_OBJECT and is not in the moc lists; it is
 * included by the .cpp/.h files that use a shim. When step 8 of
 * the plan deletes the Qt 4 path, the Qt 4 branches here go with
 * it and call sites can inline the Qt 6 form.
 */

#pragma once

#include <QtGlobal>

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QStyleOptionViewItem>
#else
#include <QStyleOptionViewItemV4>
#endif
#include <QHeaderView>
#include <QWheelEvent>

// QStyleOptionViewItemV4 was removed in Qt 6; its fields (text,
// features/Alternate, textElideMode, ...) live on
// QStyleOptionViewItem there. On Qt 4 the plain
// QStyleOptionViewItem lacks those fields, so the alias is the
// V4 class there and the merged class on Qt 6. Assignments from
// the delegate's option parameter and initStyleOption() calls
// type-check against both.
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
typedef QStyleOptionViewItem RBXStyleOptionViewItem;
#else
typedef QStyleOptionViewItemV4 RBXStyleOptionViewItem;
#endif

// QHeaderView::setResizeMode was renamed setSectionResizeMode in
// Qt 5; the new name does not exist in Qt 4.8. (QListView::
// setResizeMode is a different function and still exists in
// Qt 6, so those call sites are untouched.)
inline void rbxSetHeaderResizeMode(QHeaderView* header,
                                   QHeaderView::ResizeMode mode)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    header->setSectionResizeMode(mode);
#else
    header->setResizeMode(mode);
#endif
}

inline void rbxSetHeaderResizeMode(QHeaderView* header, int section,
                                   QHeaderView::ResizeMode mode)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    header->setSectionResizeMode(section, mode);
#else
    header->setResizeMode(section, mode);
#endif
}

// QWheelEvent::delta() was removed in Qt 6. angleDelta().y() is
// the same quantity in the same units (120 per wheel notch), so
// scroll/zoom call sites keep their thresholds.
inline int rbxWheelEventDelta(QWheelEvent* event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return event->angleDelta().y();
#else
    return event->delta();
#endif
}

// QDesktopWidget and QApplication::desktop() were removed in
// Qt 6; QScreen is the replacement. The helpers below keep the
// old call shapes (widget, point, or primary screen) and the old
// semantics: geometry of the screen the widget/point is on,
// available geometry excluding window-manager struts, and the
// primary screen's physical DPI. On Qt 4 they are the desktop()
// calls verbatim. A null screen (no display yet) yields an empty
// rect / 0 DPI instead of dereferencing null, which the old code
// could not express because desktop() never returned null.
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QGuiApplication>
#include <QScreen>
#include <QWidget>

inline QScreen* rbxScreenForWidget(QWidget* widget)
{
    if (widget && widget->screen())
        return widget->screen();
    return QGuiApplication::primaryScreen();
}

inline QScreen* rbxScreenForPoint(const QPoint& point)
{
    if (QScreen* screen = QGuiApplication::screenAt(point))
        return screen;
    return QGuiApplication::primaryScreen();
}
#else
#include <QApplication>
#include <QDesktopWidget>
#include <QWidget>
#endif

inline QRect rbxScreenGeometry(QWidget* widget)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QScreen* screen = rbxScreenForWidget(widget);
    return screen ? screen->geometry() : QRect();
#else
    return QApplication::desktop()->screenGeometry(widget);
#endif
}

inline QRect rbxScreenGeometry(const QPoint& point)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QScreen* screen = rbxScreenForPoint(point);
    return screen ? screen->geometry() : QRect();
#else
    return QApplication::desktop()->screenGeometry(point);
#endif
}

inline QRect rbxScreenGeometry()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QScreen* screen = QGuiApplication::primaryScreen();
    return screen ? screen->geometry() : QRect();
#else
    return QApplication::desktop()->screenGeometry();
#endif
}

inline QRect rbxAvailableGeometry(QWidget* widget)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QScreen* screen = rbxScreenForWidget(widget);
    return screen ? screen->availableGeometry() : QRect();
#else
    return QApplication::desktop()->availableGeometry(widget);
#endif
}

inline QRect rbxAvailableGeometry(const QPoint& point)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QScreen* screen = rbxScreenForPoint(point);
    return screen ? screen->availableGeometry() : QRect();
#else
    return QApplication::desktop()->availableGeometry(point);
#endif
}

inline int rbxPhysicalDpiX()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QScreen* screen = QGuiApplication::primaryScreen();
    return screen ? static_cast<int>(screen->physicalDotsPerInchX()) : 0;
#else
    return QApplication::desktop()->physicalDpiX();
#endif
}
