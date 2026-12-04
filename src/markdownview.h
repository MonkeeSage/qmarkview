#pragma once

#include <QList>
#include <QTextBrowser>

// Read-only Markdown view.
//
// QTextDocument::setMarkdown() produces a very plain layout: headings and code
// blocks have no vertical margins, code has no background and block quotes are
// only indented. After loading, this view adjusts spacing and heading sizes
// (relative to the default font) and paints code block boxes with language
// labels, inline code backgrounds and block quote bars.
class MarkdownView : public QTextBrowser
{
    Q_OBJECT

public:
    explicit MarkdownView(QWidget *parent = nullptr);

    // Replaces the document with the rendered Markdown text.
    void showMarkdown(const QString &text);

protected:
    void changeEvent(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    struct CodeBlockRange
    {
        int firstBlock;
        int lastBlock;
        QString language;
    };

    // One block inside a block quote; bars are drawn per block and level, and
    // extended into the margins to join up with neighboring quote blocks.
    struct QuoteLine
    {
        int block;
        int level;
        int previousLevel;
        int nextLevel;
        qreal topMargin;
        qreal bottomMargin;
        qreal topOverhang; // extra extent at a quote edge (code box padding)
        qreal bottomOverhang;
    };

    struct TextRange
    {
        int position;
        int length;
    };

    void applyStyles();
    void clearStyleCache();
    void applyInlineCodeBackground();
    void paintQuoteBars(QPainter &painter, const QPointF &offset, const QRectF &exposed);
    void paintCodeBlocks(QPainter &painter, const QPointF &offset, const QRectF &exposed);

    QList<CodeBlockRange> m_codeBlocks;
    QList<QuoteLine> m_quoteLines;
    QList<TextRange> m_inlineCode;
    bool m_updatingDocument = false;
    qreal m_codePadding = 0;
    qreal m_quoteIndent = 0;
    qreal m_quoteBarWidth = 0;
};
