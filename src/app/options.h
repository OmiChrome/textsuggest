#pragma once

#include <QStringList>

namespace ts {

struct Options {
    QString word;                    // explicit query; overrides the selection
    bool useSelection = true;
    bool selectPreviousWord = false; // Ctrl+Shift+Left before reading the selection
    QStringList languages;
    bool autoDetectLanguage = false;
    bool history = true;
    bool customOnly = false;
    bool processing = true;
    bool printOnly = false;          // print the result instead of typing it
    bool systemTheme = false;        // use the desktop palette instead of the built-in dark theme
    QString typer;                   // "", auto, wtype, ydotool or xdotool
};

} // namespace ts
