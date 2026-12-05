#include "codeblockhighlighter.h"

#include <KSyntaxHighlighting/Format>
#include <KSyntaxHighlighting/State>
#include <KSyntaxHighlighting/Theme>

#include <QGuiApplication>
#include <QPalette>
#include <QTextBlock>
#include <QTextCharFormat>

namespace {

// Highlighter state at the end of a line, so multi-line constructs (block
// comments, strings) carry over to the next line of the same code block.
class BlockData : public QTextBlockUserData
{
public:
    KSyntaxHighlighting::State state;
    QString language;
};

QString blockLanguage(const QTextBlock &block)
{
    return block.blockFormat().stringProperty(QTextFormat::BlockCodeLanguage);
}

} // namespace

CodeBlockHighlighter::CodeBlockHighlighter(QTextDocument *document)
    : QSyntaxHighlighter(document)
{
    setTheme(m_repository.themeForPalette(QGuiApplication::palette()));
}

CodeBlockHighlighter::~CodeBlockHighlighter() = default;

bool CodeBlockHighlighter::updateTheme(const QString &themeName, const QPalette &palette)
{
    KSyntaxHighlighting::Theme t;
    if (!themeName.isEmpty())
        t = m_repository.theme(themeName);
    const bool named = t.isValid();
    if (!named)
        t = m_repository.themeForPalette(palette);
    if (t.name() != theme().name()) {
        setTheme(t);
        rehighlight();
    }
    return named;
}

KSyntaxHighlighting::Definition CodeBlockHighlighter::definitionForLanguage(const QString &language)
{
    const QString key = language.trimmed().toLower();
    if (const auto it = m_definitions.constFind(key); it != m_definitions.cend())
        return *it;

    // Try the definition name ("python", "c++"), then treat it as a file
    // extension ("py", "cpp", "js"), then as a file name ("Makefile").
    KSyntaxHighlighting::Definition def = m_repository.definitionForName(language.trimmed());
    if (!def.isValid())
        def = m_repository.definitionForFileName(QStringLiteral("file.") + key);
    if (!def.isValid())
        def = m_repository.definitionForFileName(language.trimmed());

    m_definitions.insert(key, def);
    return def;
}

void CodeBlockHighlighter::highlightBlock(const QString &text)
{
    const QTextBlock block = currentBlock();
    const QString language = blockLanguage(block);
    const KSyntaxHighlighting::Definition def = language.isEmpty()
            ? KSyntaxHighlighting::Definition()
            : definitionForLanguage(language);

    if (!def.isValid()) {
        setCurrentBlockUserData(nullptr);
        setCurrentBlockState(-1);
        return;
    }

    // Continue from the previous line if it belongs to the same code block;
    // otherwise start fresh.
    KSyntaxHighlighting::State state;
    const QTextBlock prev = block.previous();
    if (prev.isValid()) {
        const auto *prevData = static_cast<const BlockData *>(prev.userData());
        if (prevData && prevData->language == language && blockLanguage(prev) == language)
            state = prevData->state;
    }

    if (definition() != def)
        setDefinition(def);
    state = highlightLine(text, state);

    auto *data = static_cast<BlockData *>(currentBlockUserData());
    if (!data) {
        data = new BlockData;
        setCurrentBlockUserData(data);
    }
    const bool changed = data->state != state || data->language != language;
    data->state = state;
    data->language = language;

    // A changed block state makes QSyntaxHighlighter rehighlight the next block.
    if (changed)
        setCurrentBlockState(currentBlockState() == 0 ? 1 : 0);
}

void CodeBlockHighlighter::applyFormat(int offset, int length,
                                       const KSyntaxHighlighting::Format &format)
{
    const KSyntaxHighlighting::Theme t = theme();
    if (length == 0 || format.isDefaultTextStyle(t))
        return;

    QTextCharFormat tf;
    if (format.hasTextColor(t))
        tf.setForeground(format.textColor(t));
    if (format.hasBackgroundColor(t))
        tf.setBackground(format.backgroundColor(t));
    if (format.isBold(t))
        tf.setFontWeight(QFont::Bold);
    if (format.isItalic(t))
        tf.setFontItalic(true);
    if (format.isUnderline(t))
        tf.setFontUnderline(true);
    if (format.isStrikeThrough(t))
        tf.setFontStrikeOut(true);
    setFormat(offset, length, tf);
}
