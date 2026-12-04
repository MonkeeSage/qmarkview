#include "settingsdialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFontDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

SettingsDialog::SettingsDialog(Settings *settings, QWidget *parent)
    : QDialog(parent),
      m_settings(settings)
{
    setWindowTitle(tr("Settings"));

    auto *tabs = new QTabWidget(this);
    tabs->addTab(createLayoutPage(), tr("Layout"));
    tabs->addTab(createFontsPage(), tr("Fonts"));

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
}

QString SettingsDialog::fontValue(const FontChooser &chooser)
{
    return chooser.system->isChecked() ? QString() : chooser.font.toString();
}

void SettingsDialog::showValues(const Settings::Values &values)
{
    m_marginVertical->setValue(values.marginVertical);
    m_marginHorizontal->setValue(values.marginHorizontal);
    m_narrowColumn->setChecked(values.narrowColumn);
    m_columnWidth->setValue(values.columnWidth);
    m_columnWidth->setEnabled(values.narrowColumn);
    m_blockSpacing->setValue(values.blockSpacing);
    showFont(m_bodyFont, values.bodyFont);
    showFont(m_monoFont, values.monoFont);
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
    return values;
}

void SettingsDialog::apply()
{
    m_settings->setValues(editedValues());
}
