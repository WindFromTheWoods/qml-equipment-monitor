/**
 * @file WindowStyle.cpp
 * @brief Applies native title bar colors without replacing the system frame.
 */

#include "presentation/platform/WindowStyle.h"

#ifdef Q_OS_WIN
#include <QGuiApplication>
#include <QtCore/qt_windows.h>
#include <dwmapi.h>
#endif

namespace equipment {

void applyWindowStyle(QWindow *window, const QColor &caption, const QColor &text)
{
#ifdef Q_OS_WIN
    if (!window || QGuiApplication::platformName() != QStringLiteral("windows")) {
        return;
    }

    HIGHCONTRASTW contrast{};
    contrast.cbSize = sizeof(contrast);
    if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, contrast.cbSize, &contrast, 0)
        || (contrast.dwFlags & HCF_HIGHCONTRASTON)) {
        return;
    }

    // Older MinGW headers omit these DWMWINDOWATTRIBUTE identifiers.
    constexpr DWORD immersiveDarkMode = 20;
    constexpr DWORD captionColor = 35;
    constexpr DWORD textColor = 36;
    const auto hwnd = reinterpret_cast<HWND>(window->winId());
    const BOOL dark = caption.lightness() < 128 ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, immersiveDarkMode, &dark, sizeof(dark));

    // Older Windows releases reject custom colors and keep their native palette.
    if (caption.isValid() && text.isValid()) {
        const COLORREF background = RGB(caption.red(), caption.green(), caption.blue());
        const COLORREF foreground = RGB(text.red(), text.green(), text.blue());
        if (SUCCEEDED(DwmSetWindowAttribute(hwnd, captionColor, &background, sizeof(background)))) {
            DwmSetWindowAttribute(hwnd, textColor, &foreground, sizeof(foreground));
        }
    }
#else
    Q_UNUSED(window)
    Q_UNUSED(caption)
    Q_UNUSED(text)
#endif
}

} // namespace equipment
