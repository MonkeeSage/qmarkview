#pragma once

#include "settings.h"

#include <QDialog>
#include <QFont>

class QCheckBox;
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

    QWidget *createLayoutPage();
    QWidget *createFontsPage();
    static QFont systemFont(const FontChooser &chooser);
    static QString fontValue(const FontChooser &chooser);
    void showFont(FontChooser &chooser, const QString &description);
    void updateFontPreview(FontChooser &chooser);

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
};
