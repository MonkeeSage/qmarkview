#pragma once

#include "settings.h"

#include <QList>
#include <QTextBrowser>
#include <QTextFormat>

#include <optional>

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

    // Applies layout settings, re-rendering the current document if needed.
    void setSettings(const Settings::Values &settings);

    // Replaces the document with the rendered Markdown text.
    void showMarkdown(const QString &text, bool keepScrollPosition = false);

protected:
    void changeEvent(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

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

    // Images are scaled down to fit the text width; a wider image would widen
    // the whole document and push the right margin off-screen.
    struct Image
    {
        int position;
        int length; // identical adjacent images share one fragment
        QTextImageFormat format;
        QSizeF naturalSize;
        qreal width; // currently applied width, -1 if not yet fitted
    };

    void applyStyles();
    void clearStyleCache();
    void updatePageMargins(int viewportWidth);
    void collectImages();
    void fitImages(int viewportWidth);
    void applyMonoFont(const QList<TextRange> &codeLines);
    void applyInlineCodeBackground();
    void paintQuoteBars(QPainter &painter, const QPointF &offset, const QRectF &exposed);
    void paintCodeBlocks(QPainter &painter, const QPointF &offset, const QRectF &exposed);

    QList<CodeBlockRange> m_codeBlocks;
    QList<QuoteLine> m_quoteLines;
    QList<TextRange> m_inlineCode;
    QList<Image> m_images;
    Settings::Values m_settings;
    std::optional<QString> m_markdown; // source of the current document, if any
    bool m_updatingDocument = false;
    qreal m_codePadding = 0;
    qreal m_quoteIndent = 0;
    qreal m_quoteBarWidth = 0;
};
