/**
 * @file WindowStyle.h
 * @brief Declares native window frame styling.
 */

#pragma once

#include <QColor>
#include <QWindow>

namespace equipment {

/**
 * @brief Applies the dashboard palette to the native Windows title bar when supported.
 * @param window Application window, owned by the QML engine.
 * @param caption Background color from the dashboard theme.
 * @param text Foreground color from the dashboard theme.
 */
void applyWindowStyle(QWindow *window, const QColor &caption, const QColor &text);

} // namespace equipment
