#ifndef MIUIXSTYLE_H
#define MIUIXSTYLE_H

#include <QColor>
#include <QString>
#include <QVector>

class QApplication;

namespace MiuixStyle
{
// Material 3 Expressive style tonal scheme: coordinated seed hues are expanded
// into primary / secondary / tertiary / neutral roles for light and dark themes.
// Every QSS color is derived from this scheme.
struct ColorScheme
{
    bool dark = false;
    QColor primary, onPrimary, primaryContainer, onPrimaryContainer;
    QColor secondary, onSecondary, secondaryContainer, onSecondaryContainer;
    QColor tertiary, onTertiary, tertiaryContainer, onTertiaryContainer;
    QColor surface, onSurface, onSurfaceVariant, outline;
    QColor bg0, bg1, bg2;             // tinted surface gradient stops
    QColor accentHover, accentPress;  // state layers
    QColor accentDisabled, onAccentDisabled;
    QVector<QColor> seeds;            // extracted / chosen seed colors
    QVector<QColor> accentSeries;     // coordinated curve colors
};

// Default accent colors from the Miuix ColorScheme (the original blue primary).
QColor defaultAccent(bool dark);

// Build a scheme from 1..5 seed colors. Missing roles are generated with
// harmonious hue rotations (Material Expressive style).
ColorScheme schemeFromSeeds(bool dark, const QVector<QColor> &seeds);

// The scheme currently applied to the application.
ColorScheme currentScheme();
QVector<QColor> accentSeries();

// Single-color role helpers (kept for palette users).
QColor surfaceColor(bool dark, const QColor &seed);
QColor onSurfaceColor(bool dark, const QColor &seed);
QColor onPrimaryColor(const QColor &primary);
QColor primaryContainerColor(bool dark, const QColor &seed);

// Loads the theme QSS from the Qt resource system and replaces the
// color/icon tokens (@ACCENT@, @ACCENT_SOFT@, @CHEVRON@ ...).
QString buildStyleSheet(bool dark, const ColorScheme &scheme);
QString buildStyleSheet(bool dark, const QColor &accent);

// Extracts several vibrant, coordinated colors from the current Windows
// desktop wallpaper (Material 3 Expressive dynamic color).
QVector<QColor> wallpaperPalette(QString *errorOut = nullptr);
// First (primary) color of wallpaperPalette().
QColor wallpaperAccent(QString *errorOut = nullptr);

// Installs application-wide polish for Miuix-looking popups and item views.
void install(QApplication *app);
}

#endif // MIUIXSTYLE_H
