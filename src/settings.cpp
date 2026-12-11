#include "settings.h"

#include <QFontDatabase>
#include <QSettings>

#include <algorithm>

namespace {

const QString MarginVerticalKey = QStringLiteral("layout/marginVertical");
const QString MarginHorizontalKey = QStringLiteral("layout/marginHorizontal");
const QString NarrowColumnKey = QStringLiteral("layout/narrowColumn");
const QString ColumnWidthKey = QStringLiteral("layout/columnWidth");
const QString BlockSpacingKey = QStringLiteral("layout/blockSpacing");
const QString BodyFontKey = QStringLiteral("fonts/body");
const QString MonoFontKey = QStringLiteral("fonts/monospace");
const QString TextColorKey = QStringLiteral("colors/text");
const QString BackgroundColorKey = QStringLiteral("colors/background");
const QString CodeThemeKey = QStringLiteral("colors/codeTheme");

QString validFont(const QString &description)
{
    // Reject descriptions whose family is not installed, so a font that was
    // removed since it was saved falls back to the system font.
    const std::optional<QFont> font = Settings::parseFont(description);
    if (!font || !QFontDatabase::families().contains(font->family()))
        return QString();
    return description;
}

QString validColor(const QString &name)
{
    const std::optional<QColor> color = Settings::parseColor(name);
    return color ? color->name() : QString();
}

} // namespace

std::optional<QFont> Settings::parseFont(const QString &description)
{
    if (description.isEmpty())
        return std::nullopt;
    QFont font;
    if (!font.fromString(description))
        return std::nullopt;
    return font;
}

std::optional<QColor> Settings::parseColor(const QString &name)
{
    if (name.isEmpty())
        return std::nullopt;
    const QColor color = QColor::fromString(name);
    if (!color.isValid())
        return std::nullopt;
    return color;
}

Settings::Settings(QObject *parent)
    : QObject(parent)
{
    load();
}

void Settings::setValues(const Values &values)
{
    if (values == m_values)
        return;
    m_values = values;
    save();
    emit changed();
}

void Settings::setNarrowColumn(bool narrow)
{
    Values values = m_values;
    values.narrowColumn = narrow;
    setValues(values);
}

void Settings::load()
{
    const QSettings s;
    const Values defaults;
    m_values.marginVertical =
            std::clamp(s.value(MarginVerticalKey, defaults.marginVertical).toInt(), 0, 1000);
    m_values.marginHorizontal =
            std::clamp(s.value(MarginHorizontalKey, defaults.marginHorizontal).toInt(), 0, 1000);
    m_values.narrowColumn = s.value(NarrowColumnKey, defaults.narrowColumn).toBool();
    m_values.columnWidth =
            std::clamp(s.value(ColumnWidthKey, defaults.columnWidth).toInt(), 20, 1000);
    m_values.blockSpacing =
            std::clamp(s.value(BlockSpacingKey, defaults.blockSpacing).toDouble(), 0.0, 10.0);
    m_values.bodyFont = validFont(s.value(BodyFontKey).toString());
    m_values.monoFont = validFont(s.value(MonoFontKey).toString());
    m_values.textColor = validColor(s.value(TextColorKey).toString());
    m_values.backgroundColor = validColor(s.value(BackgroundColorKey).toString());
    m_values.codeTheme = s.value(CodeThemeKey).toString();
}

void Settings::save() const
{
    QSettings s;
    s.setValue(MarginVerticalKey, m_values.marginVertical);
    s.setValue(MarginHorizontalKey, m_values.marginHorizontal);
    s.setValue(NarrowColumnKey, m_values.narrowColumn);
    s.setValue(ColumnWidthKey, m_values.columnWidth);
    s.setValue(BlockSpacingKey, m_values.blockSpacing);
    s.setValue(BodyFontKey, m_values.bodyFont);
    s.setValue(MonoFontKey, m_values.monoFont);
    s.setValue(TextColorKey, m_values.textColor);
    s.setValue(BackgroundColorKey, m_values.backgroundColor);
    s.setValue(CodeThemeKey, m_values.codeTheme);
}
