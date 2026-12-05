#pragma once

#include <KSyntaxHighlighting/AbstractHighlighter>
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Repository>

#include <QHash>
#include <QSyntaxHighlighter>

class QPalette;

// Highlights fenced code blocks produced by QTextDocument::setMarkdown().
//
// KSyntaxHighlighting::SyntaxHighlighter applies a single definition to the
// whole document. Here each code block picks its own definition from the
// fence's language (QTextFormat::BlockCodeLanguage), and all other blocks are
// left untouched.
class CodeBlockHighlighter : public QSyntaxHighlighter,
                             public KSyntaxHighlighting::AbstractHighlighter
{
    Q_OBJECT
    Q_INTERFACES(KSyntaxHighlighting::AbstractHighlighter)

public:
    explicit CodeBlockHighlighter(QTextDocument *document);
    ~CodeBlockHighlighter() override;

    // Uses the theme named themeName, or if that is empty or unknown, a light
    // or dark theme to suit palette's base color. Returns whether the named
    // theme is used.
    bool updateTheme(const QString &themeName, const QPalette &palette);

protected:
    void highlightBlock(const QString &text) override;
    void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format) override;

private:
    KSyntaxHighlighting::Definition definitionForLanguage(const QString &language);

    KSyntaxHighlighting::Repository m_repository;
    QHash<QString, KSyntaxHighlighting::Definition> m_definitions;
};
