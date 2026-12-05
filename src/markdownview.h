#pragma once

#include "settings.h"

#include <QCursor>
#include <QIcon>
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
// labels and copy buttons, inline code backgrounds and block quote bars.
class QTimer;
#ifdef QMARKVIEW_HAVE_KSYNTAXHIGHLIGHTING
class CodeBlockHighlighter;
#endif

class MarkdownView : public QTextBrowser
{
    Q_OBJECT

public:
    explicit MarkdownView(QWidget *parent = nullptr);

    // Applies the settings, re-rendering the current document if needed.
    void setSettings(const Settings::Values &settings);

    // Replaces the document with the rendered Markdown text.
    void showMarkdown(const QString &text, bool keepScrollPosition = false);

    // Zoom in steps of one font size unit (point, or pixel for pixel-sized
    // fonts) relative to the body font, between its unzoomed size and 6 times
    // that. Ctrl+wheel zooms too. The zoom survives font changes in the
    // settings and is clamped to the new font's range.
    void zoom(int steps);
    void resetZoom();
    bool canZoomIn() const;
    bool canZoomOut() const;
    bool isZoomed() const { return m_zoomSteps != 0; }

signals:
    void zoomChanged();

protected:
    void changeEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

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

    // Where a code block is drawn, in document coordinates.
    struct CodeBlockGeometry
    {
        QRectF box;
        QRectF firstLine; // spans the box width
        QRectF copyButton;
    };

    // Code block colors from a code theme, instead of ones blended from the
    // view's palette.
    struct CodeColors
    {
        QColor background;
        QColor text;

        bool operator==(const CodeColors &) const = default;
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
    QFont baseFont() const;
    static qreal fontSize(const QFont &font);
    int maxZoomSteps() const;
    void setZoomSteps(int steps);
    void applyFont();
    qreal zoomFactor() const;
    void updatePageMargins(int viewportWidth);
    void collectImages();
    void fitImages(int viewportWidth);
    void applyMonoFont(const QList<TextRange> &codeLines);
    void applyPaletteColors(); // inline code backgrounds and links
    void applyCodeTextColor(const QList<TextRange> &codeLines);
    void applyColors();
    bool updateCodeTheme(); // returns whether the code colors changed
    QColor codeBackground() const;
    QColor codeColor(qreal mix) const; // from code background towards code text
    void paintQuoteBars(QPainter &painter, const QPointF &offset, const QRectF &exposed);
    void paintCodeBlocks(QPainter &painter, const QPointF &offset, const QRectF &exposed);
    void paintCopyButtons(QPainter &painter, const QPointF &offset, const QRectF &exposed);

    std::optional<CodeBlockGeometry> codeBlockGeometry(const CodeBlockRange &range) const;
    QPointF documentOffset() const;
    int copyButtonAt(const QPoint &viewportPos) const; // code block index or -1
    int codeBlockAt(const QPoint &viewportPos) const;  // code block index or -1
    QString codeBlockText(const CodeBlockRange &range) const;
    void copyCodeBlock(int index);
    void setHoveredCopyButton(int index);
    void updateHoveredCopyButton();
    void updateCopyButton(int index);

    QList<CodeBlockRange> m_codeBlocks;
    QList<QuoteLine> m_quoteLines;
    QList<TextRange> m_inlineCode;
    QList<TextRange> m_links;
    QList<Image> m_images;
    Settings::Values m_settings;
    std::optional<CodeColors> m_codeColors;
#ifdef QMARKVIEW_HAVE_KSYNTAXHIGHLIGHTING
    CodeBlockHighlighter *m_highlighter = nullptr;
#endif
    std::optional<QString> m_markdown; // source of the current document, if any
    bool m_updatingDocument = false;
    // Set while applyColors() calls setPalette().
    bool m_applyingColors = false;
    int m_hoveredCopyButton = -1; // code block indexes
    int m_pressedCopyButton = -1;
    int m_copiedBlock = -1; // first block number of the code block just copied
    QTimer *m_copiedTimer = nullptr;
    std::optional<QCursor> m_savedCursor; // viewport cursor before hovering a button
    QIcon m_copyIcon;
    QIcon m_copiedIcon;
    int m_zoomSteps = 0;
    int m_wheelDelta = 0; // Ctrl+wheel angle not yet turned into zoom steps
    qreal m_codePadding = 0;
    qreal m_quoteIndent = 0;
    qreal m_quoteBarWidth = 0;
};
