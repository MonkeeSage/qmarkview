#pragma once

#include <QFont>
#include <QObject>
#include <QString>

#include <optional>

// Application settings, persisted with QSettings.
//
// All values live in one Values struct with their defaults, so the settings
// dialog can edit a copy and apply it in one go, and "Restore Defaults" is just
// a default-constructed Values.
class Settings : public QObject
{
    Q_OBJECT

public:
    struct Values
    {
        // Minimum space around the document, in pixels.
        int marginVertical = 20;
        int marginHorizontal = 40;

        // Limit the text to a centered column of at most columnWidth
        // characters (measured with the body font's "0", like CSS "ch").
        bool narrowColumn = false;
        int columnWidth = 100;

        // Space above and below code blocks and block quotes, in lines.
        double blockSpacing = 1.0;

        // Fonts, as QFont::toString(); empty means follow the system font.
        QString bodyFont;
        QString monoFont;

        bool operator==(const Values &) const = default;
    };

    explicit Settings(QObject *parent = nullptr);

    // The font a QFont::toString() description stands for, or nullopt for an
    // empty (system font) or invalid description.
    static std::optional<QFont> parseFont(const QString &description);

    const Values &values() const { return m_values; }
    void setValues(const Values &values);

    void setNarrowColumn(bool narrow);

signals:
    void changed();

private:
    void load();
    void save() const;

    Values m_values;
};
