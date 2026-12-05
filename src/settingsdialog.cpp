#include "settingsdialog.h"

#include "markdownview.h"

#ifdef QMARKVIEW_HAVE_KSYNTAXHIGHLIGHTING
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/Theme>
#endif

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFontDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

// Shown in the Colors page preview.
const char *const PreviewMarkdown = R"(Body text with `inline code` and a [link](#preview).

```cpp
// Greet the world
int main()
{
    const char *name = "world";
    printf("Hello, %s!\n", name);
    return 0;
}
```
)";

} // namespace

SettingsDialog::SettingsDialog(Settings *settings, QWidget *parent)
    : QDialog(parent),
      m_settings(settings)
{
    setWindowTitle(tr("Settings"));

    auto *tabs = new QTabWidget(this);
    tabs->addTab(createLayoutPage(), tr("Layout"));
    tabs->addTab(createFontsPage(), tr("Fonts"));
    tabs->addTab(createColorsPage(), tr("Colors"));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply
                                                 | QDialogButtonBox::Cancel
                                                 | QDialogButtonBox::RestoreDefaults,
                                         this);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        apply();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this,
            &SettingsDialog::apply);
    // Restoring defaults only fills in the form; Apply or OK saves them.
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this,
            [this] { showValues(Settings::Values()); });

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(tabs);
    layout->addWidget(buttons);

    showValues(m_settings->values());
}

QWidget *SettingsDialog::createLayoutPage()
{
    auto *page = new QWidget;

    m_marginVertical = new QSpinBox(page);
    m_marginVertical->setObjectName(QStringLiteral("marginVertical"));
    m_marginVertical->setRange(0, 1000);
    m_marginVertical->setSuffix(tr(" px"));
    m_marginVertical->setToolTip(tr("Space above and below the document."));

    m_marginHorizontal = new QSpinBox(page);
    m_marginHorizontal->setObjectName(QStringLiteral("marginHorizontal"));
    m_marginHorizontal->setRange(0, 1000);
    m_marginHorizontal->setSuffix(tr(" px"));
    m_marginHorizontal->setToolTip(
            tr("Space left and right of the document. With a narrow column this is the "
               "minimum, used when the window is narrower than the column."));

    m_narrowColumn = new QCheckBox(tr("Narrow column"), page);
    m_narrowColumn->setObjectName(QStringLiteral("narrowColumn"));
    m_narrowColumn->setToolTip(tr("Limit the text to a centered column of a maximum width."));

    m_columnWidth = new QSpinBox(page);
    m_columnWidth->setObjectName(QStringLiteral("columnWidth"));
    m_columnWidth->setRange(20, 1000);
    m_columnWidth->setSuffix(tr(" characters"));
    m_columnWidth->setToolTip(tr("Maximum width of the narrow column, in characters of the "
                                 "body font."));
    connect(m_narrowColumn, &QCheckBox::toggled, m_columnWidth, &QWidget::setEnabled);

    m_blockSpacing = new QDoubleSpinBox(page);
    m_blockSpacing->setObjectName(QStringLiteral("blockSpacing"));
    m_blockSpacing->setRange(0, 10);
    m_blockSpacing->setSingleStep(0.25);
    m_blockSpacing->setDecimals(2);
    m_blockSpacing->setSuffix(tr(" lines"));
    m_blockSpacing->setToolTip(tr("Space above and below code blocks and block quotes."));

    auto *form = new QFormLayout(page);
    form->addRow(tr("Vertical margin:"), m_marginVertical);
    form->addRow(tr("Horizontal margin:"), m_marginHorizontal);
    form->addRow(QString(), m_narrowColumn);
    form->addRow(tr("Column width:"), m_columnWidth);
    form->addRow(tr("Space around code and quotes:"), m_blockSpacing);
    return page;
}

QWidget *SettingsDialog::createFontsPage()
{
    auto *page = new QWidget;
    auto *form = new QFormLayout(page);

    const auto addChooser = [this, page, form](FontChooser &chooser, const QString &name,
                                               const QString &label, bool monospace) {
        chooser.monospace = monospace;
        chooser.preview = new QLabel(page);
        chooser.preview->setObjectName(name + QStringLiteral("Preview"));
        chooser.preview->setTextFormat(Qt::PlainText);
        chooser.choose = new QPushButton(tr("Choose…"), page);
        chooser.choose->setObjectName(name + QStringLiteral("Choose"));
        chooser.system = new QCheckBox(tr("Use system font"), page);
        chooser.system->setObjectName(name + QStringLiteral("System"));

        connect(chooser.system, &QCheckBox::toggled, this,
                [this, &chooser] { updateFontPreview(chooser); });
        connect(chooser.choose, &QPushButton::clicked, this, [this, &chooser, label] {
            bool ok = false;
            const QFont font =
                    QFontDialog::getFont(&ok, chooser.font, this, label,
                                         chooser.monospace ? QFontDialog::MonospacedFonts
                                                           : QFontDialog::FontDialogOptions());
            if (ok) {
                chooser.font = font;
                updateFontPreview(chooser);
            }
        });

        auto *row = new QHBoxLayout;
        row->addWidget(chooser.preview, 1);
        row->addWidget(chooser.choose);
        form->addRow(label + QLatin1Char(':'), row);
        form->addRow(QString(), chooser.system);
    };
    addChooser(m_bodyFont, QStringLiteral("bodyFont"), tr("Body text"), false);
    addChooser(m_monoFont, QStringLiteral("monoFont"), tr("Code"), true);
    return page;
}

QWidget *SettingsDialog::createColorsPage()
{
    auto *page = new QWidget;
    auto *form = new QFormLayout(page);

    const auto addChooser = [this, page, form](ColorChooser &chooser, const QString &name,
                                               const QString &label, QPalette::ColorRole role) {
        chooser.role = role;
        chooser.choose = new QPushButton(page);
        chooser.choose->setObjectName(name + QStringLiteral("Choose"));
        chooser.system = new QCheckBox(tr("Use system color"), page);
        chooser.system->setObjectName(name + QStringLiteral("System"));

        connect(chooser.system, &QCheckBox::toggled, this, [this, &chooser] {
            updateColorButton(chooser);
            updatePreview();
        });
        connect(chooser.choose, &QPushButton::clicked, this, [this, &chooser, label] {
            const QColor color = QColorDialog::getColor(chooser.color, this, label);
            if (color.isValid()) {
                chooser.color = color;
                updateColorButton(chooser);
                updatePreview();
            }
        });

        auto *row = new QHBoxLayout;
        row->addWidget(chooser.choose);
        row->addWidget(chooser.system);
        row->addStretch();
        form->addRow(label + QLatin1Char(':'), row);
    };
    addChooser(m_textColor, QStringLiteral("textColor"), tr("Text color"), QPalette::Text);
    addChooser(m_backgroundColor, QStringLiteral("backgroundColor"), tr("Background color"),
               QPalette::Base);

#ifdef QMARKVIEW_HAVE_KSYNTAXHIGHLIGHTING
    m_codeTheme = new QComboBox(page);
    m_codeTheme->setObjectName(QStringLiteral("codeTheme"));
    m_codeTheme->setToolTip(tr("Syntax highlighting colors for code blocks. Automatic picks a "
                               "light or dark theme to match the background."));
    m_codeTheme->addItem(tr("Automatic"), QString());
    const KSyntaxHighlighting::Repository repository;
    QList<KSyntaxHighlighting::Theme> themes = repository.themes();
    std::sort(themes.begin(), themes.end(), [](const auto &a, const auto &b) {
        return QString::localeAwareCompare(a.translatedName(), b.translatedName()) < 0;
    });
    for (const KSyntaxHighlighting::Theme &theme : std::as_const(themes))
        m_codeTheme->addItem(theme.translatedName(), theme.name());
    connect(m_codeTheme, &QComboBox::currentIndexChanged, this, &SettingsDialog::updatePreview);
    form->addRow(tr("Code theme:"), m_codeTheme);
#endif

    m_preview = new MarkdownView(page);
    m_preview->setObjectName(QStringLiteral("colorPreview"));
    const QFontMetrics metrics = m_preview->fontMetrics();
    m_preview->setMinimumSize(metrics.averageCharWidth() * 50, metrics.lineSpacing() * 14);
    form->addRow(tr("Preview:"), m_preview);
    return page;
}

QColor SettingsDialog::systemColor(const ColorChooser &chooser)
{
    return QApplication::palette().color(chooser.role);
}

QString SettingsDialog::colorValue(const ColorChooser &chooser)
{
    return chooser.system->isChecked() ? QString() : chooser.color.name();
}

void SettingsDialog::showColor(ColorChooser &chooser, const QString &name)
{
    const std::optional<QColor> custom = Settings::parseColor(name);
    // Start a custom choice from the system color if there is none yet.
    chooser.color = custom.value_or(systemColor(chooser));
    chooser.system->setChecked(!custom);
    updateColorButton(chooser);
}

void SettingsDialog::updateColorButton(ColorChooser &chooser)
{
    const bool system = chooser.system->isChecked();
    const QColor color = system ? systemColor(chooser) : chooser.color;

    const int side = chooser.choose->fontMetrics().height();
    QPixmap swatch(side * 2, side);
    swatch.fill(color);
    QPainter painter(&swatch);
    painter.setPen(palette().color(QPalette::Mid));
    painter.drawRect(swatch.rect().adjusted(0, 0, -1, -1));
    painter.end();

    chooser.choose->setIcon(swatch);
    chooser.choose->setIconSize(swatch.size());
    chooser.choose->setText(color.name());
    chooser.choose->setEnabled(!system);
}

void SettingsDialog::showCodeTheme(const QString &name)
{
    if (!m_codeTheme)
        return;
    // A theme that isn't installed (any more) falls back to Automatic, like
    // in the view.
    m_codeTheme->setCurrentIndex(std::max(0, m_codeTheme->findData(name)));
}

void SettingsDialog::updatePreview()
{
    if (!m_preview || m_showingValues)
        return;
    Settings::Values values = editedValues();
    // Show just the colors and fonts, not the layout.
    const Settings::Values defaults;
    values.marginVertical = 8;
    values.marginHorizontal = 12;
    values.narrowColumn = false;
    values.blockSpacing = defaults.blockSpacing;
    m_preview->setSettings(values);
    if (m_preview->document()->isEmpty())
        m_preview->showMarkdown(QString::fromUtf8(PreviewMarkdown));
}

QFont SettingsDialog::systemFont(const FontChooser &chooser)
{
    return chooser.monospace ? QFontDatabase::systemFont(QFontDatabase::FixedFont)
                             : QApplication::font();
}

void SettingsDialog::showFont(FontChooser &chooser, const QString &description)
{
    const std::optional<QFont> custom = Settings::parseFont(description);
    // Start a custom choice from the system font if there is none yet.
    chooser.font = custom.value_or(systemFont(chooser));
    chooser.system->setChecked(!custom);
    updateFontPreview(chooser);
}

void SettingsDialog::updateFontPreview(FontChooser &chooser)
{
    const bool system = chooser.system->isChecked();
    const QFont font = system ? systemFont(chooser) : chooser.font;
    QString text = font.family();
    if (!font.styleName().isEmpty())
        text += QLatin1Char(' ') + font.styleName();
    if (font.pointSizeF() > 0)
        text += tr(", %1 pt").arg(font.pointSizeF());
    else
        text += tr(", %1 px").arg(font.pixelSize());
    chooser.preview->setText(text);
    chooser.preview->setFont(font);
    chooser.choose->setEnabled(!system);
    updatePreview();
}

QString SettingsDialog::fontValue(const FontChooser &chooser)
{
    return chooser.system->isChecked() ? QString() : chooser.font.toString();
}

void SettingsDialog::showValues(const Settings::Values &values)
{
    m_showingValues = true;
    m_marginVertical->setValue(values.marginVertical);
    m_marginHorizontal->setValue(values.marginHorizontal);
    m_narrowColumn->setChecked(values.narrowColumn);
    m_columnWidth->setValue(values.columnWidth);
    m_columnWidth->setEnabled(values.narrowColumn);
    m_blockSpacing->setValue(values.blockSpacing);
    showFont(m_bodyFont, values.bodyFont);
    showFont(m_monoFont, values.monoFont);
    showColor(m_textColor, values.textColor);
    showColor(m_backgroundColor, values.backgroundColor);
    showCodeTheme(values.codeTheme);
    m_showingValues = false;
    updatePreview();
}

Settings::Values SettingsDialog::editedValues() const
{
    Settings::Values values;
    values.marginVertical = m_marginVertical->value();
    values.marginHorizontal = m_marginHorizontal->value();
    values.narrowColumn = m_narrowColumn->isChecked();
    values.columnWidth = m_columnWidth->value();
    values.blockSpacing = m_blockSpacing->value();
    values.bodyFont = fontValue(m_bodyFont);
    values.monoFont = fontValue(m_monoFont);
    values.textColor = colorValue(m_textColor);
    values.backgroundColor = colorValue(m_backgroundColor);
    values.codeTheme = m_codeTheme ? m_codeTheme->currentData().toString() : QString();
    return values;
}

void SettingsDialog::apply()
{
    m_settings->setValues(editedValues());
}
