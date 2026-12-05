#pragma once

#include "settings.h"

#include <QColor>
#include <QDialog>
#include <QFont>
#include <QPalette>

class MarkdownView;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;

class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(Settings *settings, QWidget *parent = nullptr);

private:
    // A font setting: "Use system font", or a font picked with QFontDialog.
    struct FontChooser
    {
        bool monospace = false;
        QFont font; // the custom choice, kept while "Use system font" is on
        QLabel *preview = nullptr;
        QPushButton *choose = nullptr;
        QCheckBox *system = nullptr;
    };

    // A color setting: "Use system color", or a color picked with
    // QColorDialog.
    struct ColorChooser
    {
        QPalette::ColorRole role = QPalette::Text;
        QColor color; // the custom choice, kept while "Use system color" is on
        QPushButton *choose = nullptr;
        QCheckBox *system = nullptr;
    };

    QWidget *createLayoutPage();
    QWidget *createFontsPage();
    QWidget *createColorsPage();
    static QFont systemFont(const FontChooser &chooser);
    static QString fontValue(const FontChooser &chooser);
    void showFont(FontChooser &chooser, const QString &description);
    void updateFontPreview(FontChooser &chooser);
    static QColor systemColor(const ColorChooser &chooser);
    static QString colorValue(const ColorChooser &chooser);
    void showColor(ColorChooser &chooser, const QString &name);
    void updateColorButton(ColorChooser &chooser);
    void showCodeTheme(const QString &name);
    void updatePreview();

    void showValues(const Settings::Values &values);
    Settings::Values editedValues() const;
    void apply();

    Settings *m_settings;

    QSpinBox *m_marginVertical = nullptr;
    QSpinBox *m_marginHorizontal = nullptr;
    QCheckBox *m_narrowColumn = nullptr;
    QSpinBox *m_columnWidth = nullptr;
    QDoubleSpinBox *m_blockSpacing = nullptr;

    FontChooser m_bodyFont;
    FontChooser m_monoFont;

    ColorChooser m_textColor;
    ColorChooser m_backgroundColor;
    QComboBox *m_codeTheme = nullptr; // null without syntax highlighting
    MarkdownView *m_preview = nullptr;
    bool m_showingValues = false; // update the preview once, at the end
};
