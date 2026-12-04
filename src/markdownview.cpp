#include "markdownview.h"

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QFontDatabase>
#include <QImage>
#include <QImageReader>
#include <QPaintEvent>
#include <QPainter>
#include <QPixmap>
#include <QResizeEvent>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextFrame>
#include <QTextLayout>
#include <QTextList>
#include <QTextTable>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace {

// Sizes, in multiples of the default font's line height.
constexpr qreal ParagraphSpacing = 0.6;
constexpr qreal HeadingSpacingAbove = 1.0;
constexpr qreal HeadingSpacingBelow = 0.35;
constexpr qreal CodeBlockPadding = 0.6; // inside the box
constexpr qreal QuoteIndent = 1.2;      // per nesting level
constexpr qreal QuoteBarWidth = 0.18;

// Heading font sizes relative to the body text, for levels 1-6.
constexpr std::array<qreal, 6> HeadingScale = {2.0, 1.6, 1.3, 1.15, 1.0, 0.9};
// Heavier than the importer's Bold. Fonts without this weight fall back to
// the nearest one they have.
constexpr QFont::Weight HeadingWeight = QFont::Black;

// Zoom limit for the body font size, relative to the unzoomed size.
constexpr qreal MaxZoomFactor = 6.0;
constexpr int WheelStep = 120; // QWheelEvent angle delta of one wheel notch

constexpr qreal CodeBlockRadius = 4.0;
constexpr qreal LanguageLabelScale = 0.8;

// Colors, as a blend from the palette's base color towards its text color.
constexpr qreal CodeBackgroundMix = 0.05;
constexpr qreal CodeBorderMix = 0.15;
constexpr qreal InlineCodeBackgroundMix = 0.13;
constexpr qreal QuoteBarMix = 0.25;
constexpr qreal LanguageLabelMix = 0.5;

QColor mix(const QColor &a, const QColor &b, qreal t)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t,
                            a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

QColor paletteMix(const QPalette &palette, qreal t)
{
    return mix(palette.color(QPalette::Base), palette.color(QPalette::Text), t);
}

QFont scaledFont(QFont font, qreal factor)
{
    if (font.pointSizeF() > 0)
        font.setPointSizeF(font.pointSizeF() * factor);
    else
        font.setPixelSize(qRound(font.pixelSize() * factor));
    return font;
}

bool isInTable(const QTextBlock &block)
{
    return QTextCursor(block).currentTable() != nullptr;
}

bool isFencedCode(const QTextBlockFormat &format)
{
    return format.hasProperty(QTextFormat::BlockCodeFence)
            || format.hasProperty(QTextFormat::BlockCodeLanguage);
}

bool hasNoVerticalMargins(const QTextBlockFormat &format)
{
    return format.topMargin() == 0 && format.bottomMargin() == 0;
}

bool isMonospace(const QTextCharFormat &format, const QStringList &monoFamilies)
{
    if (format.fontFixedPitch())
        return true;
    const QStringList families = format.fontFamilies().toStringList();
    return !families.isEmpty() && monoFamilies.contains(families.first());
}

// The Markdown importer doesn't mark indented code blocks. They are the only
// non-heading blocks it creates without vertical margins whose text is
// entirely in the fixed-pitch font.
bool isIndentedCode(const QTextBlock &block, const QStringList &monoFamilies)
{
    const QTextBlockFormat format = block.blockFormat();
    if (format.headingLevel() != 0 || block.textList() || !hasNoVerticalMargins(format))
        return false;

    bool hasText = false;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid())
            continue;
        if (!isMonospace(fragment.charFormat(), monoFamilies))
            return false;
        hasText = true;
    }
    return hasText;
}

bool isBlankFiller(const QTextBlock &block)
{
    const QTextBlockFormat format = block.blockFormat();
    return block.length() <= 1 && format.headingLevel() == 0 && !block.textList()
            && hasNoVerticalMargins(format);
}

// Size of an image as the source specifies it, or else as stored on disk.
QSizeF naturalImageSize(QTextDocument *doc, const QTextImageFormat &format)
{
    QSizeF size;
    const QVariant resource = doc->resource(QTextDocument::ImageResource, QUrl(format.name()));
    switch (resource.typeId()) {
    case QMetaType::QImage:
        size = resource.value<QImage>().size();
        break;
    case QMetaType::QPixmap:
        size = resource.value<QPixmap>().size();
        break;
    case QMetaType::QByteArray: {
        // QTextBrowser loads local files as raw bytes; read just the header.
        QByteArray data = resource.toByteArray();
        QBuffer buffer(&data);
        size = QImageReader(&buffer).size();
        break;
    }
    default:
        break;
    }

    if (format.width() > 0 && format.height() > 0)
        return {format.width(), format.height()};
    if (format.width() > 0 && !size.isEmpty())
        return {format.width(), size.height() * format.width() / size.width()};
    if (format.height() > 0 && !size.isEmpty())
        return {size.width() * format.height() / size.height(), format.height()};
    return size;
}

int quoteLevel(const QTextBlock &block)
{
    return block.blockFormat().intProperty(QTextFormat::BlockQuoteLevel);
}

// Qt's Markdown importer inserts an image once for every piece of its alt
// text, which is split at line breaks and inline formatting, so
// "![two\nlines](a.png)" shows the image three times, each copy carrying part
// of the alt text. Collapse each run of adjacent copies back into one image
// with the full alt text.
//
// Copies are single-character fragments (their formats differ by alt text).
// Intentionally repeated images with identical alt text share one format and
// therefore one longer fragment, which is left alone. Adjacent images with the
// same source but different alt text are indistinguishable from the bug and
// get merged too.
void mergeSplitImages(QTextDocument *doc)
{
    struct Run
    {
        int position;
        int length;
        QTextImageFormat format;
    };
    QList<Run> runs;

    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        Run run {-1, 0, {}};
        QString alt;
        const auto flush = [&] {
            if (run.length > 1) {
                run.format.setProperty(QTextFormat::ImageAltText, alt);
                runs.append(run);
            }
            run = {-1, 0, {}};
        };

        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid())
                continue;
            const QTextCharFormat cf = fragment.charFormat();
            if (!cf.isImageFormat() || fragment.length() != 1) {
                flush();
                continue;
            }
            const QTextImageFormat image = cf.toImageFormat();
            const QString piece = image.stringProperty(QTextFormat::ImageAltText);
            if (run.length > 0 && fragment.position() == run.position + run.length
                && image.name() == run.format.name()
                && image.stringProperty(QTextFormat::ImageTitle)
                        == run.format.stringProperty(QTextFormat::ImageTitle)) {
                ++run.length;
                alt += piece;
                continue;
            }
            flush();
            run = {fragment.position(), 1, image};
            alt = piece;
        }
        flush();
    }

    // Edit from the end so earlier positions stay valid.
    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    for (auto it = runs.crbegin(); it != runs.crend(); ++it) {
        cursor.setPosition(it->position + 1);
        cursor.setPosition(it->position + it->length, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        cursor.setPosition(it->position);
        cursor.setPosition(it->position + 1, QTextCursor::KeepAnchor);
        cursor.setCharFormat(it->format);
    }
    cursor.endEditBlock();
}

} // namespace

MarkdownView::MarkdownView(QWidget *parent)
    : QTextBrowser(parent)
{
    setOpenLinks(false);
    document()->setUndoRedoEnabled(false);

    // The cached block ranges are only valid for the document showMarkdown()
    // built; drop them if anything else changes the text (e.g. clear()).
    // Format-only changes, like the syntax highlighter's, keep the counts equal.
    connect(document(), &QTextDocument::contentsChange, this,
            [this](int, int charsRemoved, int charsAdded) {
                if (!m_updatingDocument && charsRemoved != charsAdded) {
                    clearStyleCache();
                    m_markdown.reset();
                }
            });
}

void MarkdownView::setSettings(const Settings::Values &settings)
{
    const bool fontsChanged =
            settings.bodyFont != m_settings.bodyFont || settings.monoFont != m_settings.monoFont;
    const bool restyle = fontsChanged || settings.blockSpacing != m_settings.blockSpacing;
    m_settings = settings;
    if (fontsChanged) {
        const bool wasZoomed = isZoomed();
        m_zoomSteps = std::min(m_zoomSteps, maxZoomSteps());
        applyFont();
        if (isZoomed() || wasZoomed)
            emit zoomChanged(); // the limits moved with the font size
    }
    if (restyle && m_markdown)
        showMarkdown(*m_markdown, true);
    else
        updatePageMargins(viewport()->width());
}

QFont MarkdownView::baseFont() const
{
    // An empty QFont resolves nothing, so the system font is inherited.
    return Settings::parseFont(m_settings.bodyFont).value_or(QFont());
}

qreal MarkdownView::fontSize(const QFont &font)
{
    return font.pointSizeF() > 0 ? font.pointSizeF() : font.pixelSize();
}

int MarkdownView::maxZoomSteps() const
{
    return static_cast<int>(std::floor(fontSize(baseFont()) * (MaxZoomFactor - 1)));
}

bool MarkdownView::canZoomIn() const
{
    return m_zoomSteps < maxZoomSteps();
}

bool MarkdownView::canZoomOut() const
{
    return m_zoomSteps > 0;
}

void MarkdownView::zoom(int steps)
{
    setZoomSteps(std::clamp(m_zoomSteps + steps, 0, maxZoomSteps()));
}

void MarkdownView::resetZoom()
{
    setZoomSteps(0);
}

void MarkdownView::setZoomSteps(int steps)
{
    if (steps == m_zoomSteps)
        return;

    // Keep the text at the top of the view in place. Capture it before the
    // font changes, which already relayouts the document. The document is
    // rebuilt from the same source, so character positions stay the same.
    const QTextCursor top = cursorForPosition(QPoint(0, 0));
    const int position = top.position();
    const int offset = cursorRect(top).top();
    const bool atTop = verticalScrollBar()->value() == 0;
    const int hpos = horizontalScrollBar()->value();

    m_zoomSteps = steps;
    applyFont();
    if (m_markdown)
        showMarkdown(*m_markdown);
    else
        updatePageMargins(viewport()->width());

    if (!atTop) {
        QTextCursor cursor(document());
        cursor.setPosition(std::min(position, document()->characterCount() - 1));
        QScrollBar *vbar = verticalScrollBar();
        vbar->setValue(vbar->value() + cursorRect(cursor).top() - offset);
    }
    horizontalScrollBar()->setValue(hpos);
    emit zoomChanged();
}

void MarkdownView::applyFont()
{
    // QTextEdit makes the widget font the document's default font. Unzoomed,
    // set the font as configured so an unset system font stays inherited.
    QFont font = baseFont();
    if (m_zoomSteps != 0) {
        const qreal size = fontSize(font) + m_zoomSteps;
        if (font.pointSizeF() > 0)
            font.setPointSizeF(size);
        else
            font.setPixelSize(qRound(size));
    }
    setFont(font);
}

qreal MarkdownView::zoomFactor() const
{
    const qreal base = fontSize(baseFont());
    return base > 0 ? (base + m_zoomSteps) / base : 1.0;
}

void MarkdownView::wheelEvent(QWheelEvent *event)
{
    if (!(event->modifiers() & Qt::ControlModifier)) {
        m_wheelDelta = 0;
        QTextBrowser::wheelEvent(event);
        return;
    }

    // High-resolution wheels and touchpads send fractions of a notch.
    m_wheelDelta += event->angleDelta().y();
    const int steps = m_wheelDelta / WheelStep;
    m_wheelDelta -= steps * WheelStep;
    if (steps != 0)
        zoom(steps);
    event->accept();
}

void MarkdownView::showMarkdown(const QString &text, bool keepScrollPosition)
{
    QScrollBar *vbar = verticalScrollBar();
    QScrollBar *hbar = horizontalScrollBar();
    const int vpos = vbar->value();
    const int hpos = hbar->value();

    m_updatingDocument = true;
    m_markdown = text;
    // The cached positions belong to the old document. Replacing it can show
    // or hide a scroll bar, and the resulting resize would fit images at them.
    clearStyleCache();
    document()->setMarkdown(text, QTextDocument::MarkdownDialectGitHub);
    applyStyles();
    m_updatingDocument = false;

    if (keepScrollPosition) {
        vbar->setValue(vpos);
        hbar->setValue(hpos);
    }
    viewport()->update();
}

void MarkdownView::updatePageMargins(int viewportWidth)
{
    QTextDocument *doc = document();
    qreal horizontal = m_settings.marginHorizontal;
    if (m_settings.narrowColumn) {
        // Center a column of at most columnWidth characters.
        const qreal charWidth =
                QFontMetricsF(doc->defaultFont()).horizontalAdvance(QLatin1Char('0'));
        const qreal column = m_settings.columnWidth * charWidth;
        horizontal = std::max(horizontal, std::floor((viewportWidth - column) / 2));
    }

    QTextFrameFormat format = doc->rootFrame()->frameFormat();
    if (format.topMargin() != m_settings.marginVertical
        || format.bottomMargin() != m_settings.marginVertical || format.leftMargin() != horizontal
        || format.rightMargin() != horizontal) {
        format.setTopMargin(m_settings.marginVertical);
        format.setBottomMargin(m_settings.marginVertical);
        format.setLeftMargin(horizontal);
        format.setRightMargin(horizontal);
        const bool wasUpdating = std::exchange(m_updatingDocument, true);
        doc->rootFrame()->setFrameFormat(format);
        m_updatingDocument = wasUpdating;
    }

    fitImages(viewportWidth);
}

void MarkdownView::fitImages(int viewportWidth)
{
    if (m_images.isEmpty())
        return;

    QTextDocument *doc = document();
    const QTextFrameFormat root = doc->rootFrame()->frameFormat();
    const qreal textWidth = viewportWidth - root.leftMargin() - root.rightMargin();

    const bool wasUpdating = std::exchange(m_updatingDocument, true);
    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    for (Image &image : m_images) {
        const QTextBlock block = doc->findBlock(image.position);
        const QTextBlockFormat bf = block.blockFormat();
        qreal available =
                textWidth - bf.leftMargin() - bf.rightMargin() - bf.indent() * doc->indentWidth();
        if (const QTextList *list = block.textList())
            available -= list->format().indent() * doc->indentWidth();
        const qreal width =
                std::min(image.naturalSize.width(), std::floor(std::max(available, 16.0)));
        if (width == image.width)
            continue;

        image.width = width;
        QTextImageFormat format = image.format;
        format.setWidth(width);
        format.setHeight(
                std::round(image.naturalSize.height() * width / image.naturalSize.width()));
        cursor.setPosition(image.position);
        cursor.setPosition(image.position + image.length, QTextCursor::KeepAnchor);
        cursor.setCharFormat(format);
    }
    cursor.endEditBlock();
    m_updatingDocument = wasUpdating;
}

void MarkdownView::collectImages()
{
    QTextDocument *doc = document();
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || !fragment.charFormat().isImageFormat())
                continue;
            const QTextImageFormat format = fragment.charFormat().toImageFormat();
            const QSizeF size = naturalImageSize(doc, format);
            if (!size.isEmpty())
                m_images.append({fragment.position(), fragment.length(), format, size, -1});
        }
    }
}

void MarkdownView::resizeEvent(QResizeEvent *event)
{
    // Adjust the margins and images before QTextEdit relayouts for the new
    // width.
    updatePageMargins(event->size().width());
    QTextBrowser::resizeEvent(event);
}

void MarkdownView::clearStyleCache()
{
    m_codeBlocks.clear();
    m_quoteLines.clear();
    m_inlineCode.clear();
    m_images.clear();
}

void MarkdownView::applyStyles()
{
    QTextDocument *doc = document();
    const QFont baseFont = doc->defaultFont();
    const qreal line = QFontMetricsF(baseFont).lineSpacing();
    const auto px = [line](qreal factor) { return std::round(line * factor); };

    const qreal paragraphSpacing = px(ParagraphSpacing);
    const qreal headingAbove = px(HeadingSpacingAbove);
    const qreal headingBelow = px(HeadingSpacingBelow);
    // Code blocks and block quotes are set apart by blank space, whether or
    // not the source has a blank line there.
    const qreal blockSpacing = px(m_settings.blockSpacing);
    m_codePadding = px(CodeBlockPadding);
    m_quoteIndent = px(QuoteIndent);
    m_quoteBarWidth = std::max<qreal>(2, px(QuoteBarWidth));

    mergeSplitImages(doc);

    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    QStringList monoFamilies = mono.families();
    monoFamilies << mono.family();

    // Give each code line a key identifying its kind of code block; an empty
    // key means "not code". Consecutive lines with the same key form one box.
    // The importer leaves no boundary between adjacent code blocks, so a change
    // of kind or language is the only way to tell them apart. Blank lines
    // inside an indented code block come through as unmarked empty blocks, so
    // fill those gaps afterwards.
    const QString indentedKey = QStringLiteral("indented");
    const int count = doc->blockCount();
    std::vector<QString> key(count);
    std::vector<int> level(count, 0);
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        level[b.blockNumber()] = quoteLevel(b);
        if (isInTable(b))
            continue;
        const QTextBlockFormat format = b.blockFormat();
        if (isFencedCode(format)) {
            key[b.blockNumber()] = QStringLiteral("fenced:")
                    + format.stringProperty(QTextFormat::BlockCodeFence) + QLatin1Char(':')
                    + format.stringProperty(QTextFormat::BlockCodeLanguage);
        } else if (isIndentedCode(b, monoFamilies)) {
            key[b.blockNumber()] = indentedKey;
        }
    }
    for (int i = 1; i < count - 1; ++i) {
        if (key[i - 1] != indentedKey || !key[i].isEmpty()
            || !isBlankFiller(doc->findBlockByNumber(i)))
            continue;
        int j = i;
        while (j < count && key[j].isEmpty() && isBlankFiller(doc->findBlockByNumber(j)))
            ++j;
        if (j < count && key[j] == indentedKey)
            std::fill(key.begin() + i, key.begin() + j, indentedKey);
        i = j;
    }

    clearStyleCache();
    QList<TextRange> codeLines;

    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        const int n = b.blockNumber();
        const bool inTable = isInTable(b);
        const bool inList = b.textList() != nullptr;
        QTextBlockFormat format = b.blockFormat();
        bool formatChanged = true;
        qreal topOverhang = 0;
        qreal bottomOverhang = 0;

        // The importer indents quotes by a fixed 40px per level on the left and
        // 40px on the right; use a narrower indent, with room for the bars.
        qreal leftMargin = format.leftMargin();
        qreal rightMargin = format.rightMargin();
        if (level[n] > 0 && !inList && !inTable) {
            leftMargin = level[n] * m_quoteIndent;
            rightMargin = 0;
        }

        if (!key[n].isEmpty()) {
            const bool first = n == 0 || key[n - 1] != key[n];
            const bool last = n == count - 1 || key[n + 1] != key[n];
            if (first) {
                m_codeBlocks.append(
                        {n, n, format.stringProperty(QTextFormat::BlockCodeLanguage).trimmed()});
            }
            m_codeBlocks.last().lastBlock = n;

            // Vertical margins collapse (the larger one wins), so when another
            // code block follows directly, leave room for both paddings.
            const bool nextIsCode = n < count - 1 && !key[n + 1].isEmpty();
            // Wrap long lines: a line wider than the window would otherwise
            // widen the whole document, pushing the right margin off-screen.
            format.setNonBreakableLines(false);
            format.setLeftMargin(leftMargin + m_codePadding);
            format.setRightMargin(rightMargin + m_codePadding);
            format.setTopMargin(first ? blockSpacing + m_codePadding : 0);
            format.setBottomMargin(!last ? 0 : blockSpacing + m_codePadding * (nextIsCode ? 2 : 1));
            topOverhang = first ? m_codePadding : 0;
            bottomOverhang = last ? m_codePadding : 0;
        } else if (inTable || inList) {
            formatChanged = false; // Keep tables and list items compact.
        } else if (format.headingLevel() > 0) {
            format.setTopMargin(n == 0 ? 0 : headingAbove);
            format.setBottomMargin(headingBelow);

            const int index = std::clamp(format.headingLevel(), 1, 6) - 1;
            const QFont font = scaledFont(baseFont, HeadingScale[index]);
            // The importer sizes headings with FontSizeAdjustment, which wins
            // over an explicit size, so it has to be removed rather than
            // merged over: replace each fragment's format.
            const auto resize = [&font](QTextCharFormat cf) {
                cf.clearProperty(QTextFormat::FontSizeAdjustment);
                cf.setFontWeight(HeadingWeight);
                if (font.pointSizeF() > 0)
                    cf.setFontPointSize(font.pointSizeF());
                else
                    cf.setProperty(QTextFormat::FontPixelSize, font.pixelSize());
                return cf;
            };
            QList<std::pair<TextRange, QTextCharFormat>> fragments;
            for (auto it = b.begin(); !it.atEnd(); ++it) {
                const QTextFragment fragment = it.fragment();
                if (fragment.isValid()) {
                    fragments.append({{fragment.position(), fragment.length()},
                                      resize(fragment.charFormat())});
                }
            }
            for (const auto &[range, cf] : std::as_const(fragments)) {
                cursor.setPosition(range.position);
                cursor.setPosition(range.position + range.length, QTextCursor::KeepAnchor);
                cursor.setCharFormat(cf);
            }
            cursor.setPosition(b.position());
            cursor.setBlockCharFormat(resize(b.charFormat()));
        } else {
            format.setTopMargin(paragraphSpacing);
            format.setBottomMargin(paragraphSpacing);
        }

        // Set block quotes (including nested ones) apart by a blank line.
        if (level[n] > 0 && !inTable) {
            if (n == 0 || level[n - 1] < level[n]) {
                format.setTopMargin(std::max(format.topMargin(), blockSpacing));
                formatChanged = true;
            }
            if (n == count - 1 || level[n + 1] < level[n]) {
                format.setBottomMargin(std::max(format.bottomMargin(), blockSpacing));
                formatChanged = true;
            }
        }

        if (formatChanged && key[n].isEmpty()) {
            format.setLeftMargin(leftMargin);
            format.setRightMargin(rightMargin);
        }
        if (formatChanged) {
            cursor.setPosition(b.position());
            cursor.setBlockFormat(format);
        }

        if (level[n] > 0) {
            m_quoteLines.append({n, level[n], n > 0 ? level[n - 1] : 0,
                                 n < count - 1 ? level[n + 1] : 0, format.topMargin(),
                                 format.bottomMargin(), topOverhang, bottomOverhang});
        }

        if (key[n].isEmpty()) {
            for (auto it = b.begin(); !it.atEnd(); ++it) {
                const QTextFragment fragment = it.fragment();
                if (fragment.isValid() && isMonospace(fragment.charFormat(), monoFamilies))
                    m_inlineCode.append({fragment.position(), fragment.length()});
            }
        } else {
            codeLines.append({b.position(), b.length() - 1});
        }
    }

    applyMonoFont(codeLines);

    for (QTextFrame *frame : doc->rootFrame()->childFrames()) {
        if (auto *table = qobject_cast<QTextTable *>(frame)) {
            QTextTableFormat format = table->format();
            format.setTopMargin(paragraphSpacing);
            format.setBottomMargin(paragraphSpacing);
            table->setFormat(format);
        }
    }

    applyInlineCodeBackground();
    cursor.endEditBlock();

    collectImages();
    updatePageMargins(viewport()->width());
}

void MarkdownView::applyMonoFont(const QList<TextRange> &codeLines)
{
    const std::optional<QFont> font = Settings::parseFont(m_settings.monoFont);
    if (!font)
        return; // The importer already uses the system fixed-pitch font.

    // Only set what the font specifies beyond the defaults, so bold or
    // italic from the Markdown (e.g. **`code`**) survives.
    QTextCharFormat family;
    QStringList families = font->families();
    if (families.isEmpty())
        families << font->family();
    family.setFontFamilies(families);
    family.setFontFixedPitch(true);
    if (font->weight() != QFont::Normal)
        family.setFontWeight(font->weight());
    if (font->italic())
        family.setFontItalic(true);

    // Zoom the monospace font in proportion to the body font.
    QTextCharFormat sized = family;
    const qreal zoom = zoomFactor();
    if (font->pointSizeF() > 0)
        sized.setFontPointSize(std::max(1.0, font->pointSizeF() * zoom));
    else
        sized.setProperty(QTextFormat::FontPixelSize,
                          std::max(1, qRound(font->pixelSize() * zoom)));

    QTextCursor cursor(document());
    for (const TextRange &range : codeLines) {
        cursor.setPosition(range.position);
        cursor.setPosition(range.position + range.length, QTextCursor::KeepAnchor);
        cursor.mergeCharFormat(sized);
        cursor.mergeBlockCharFormat(sized); // line height of empty lines
    }
    for (const TextRange &range : std::as_const(m_inlineCode)) {
        // Inline code in a heading keeps the heading's size.
        const bool inHeading =
                document()->findBlock(range.position).blockFormat().headingLevel() > 0;
        cursor.setPosition(range.position);
        cursor.setPosition(range.position + range.length, QTextCursor::KeepAnchor);
        cursor.mergeCharFormat(inHeading ? family : sized);
    }
}

void MarkdownView::applyInlineCodeBackground()
{
    if (m_inlineCode.isEmpty())
        return;

    const bool wasUpdating = std::exchange(m_updatingDocument, true);
    QTextCharFormat background;
    background.setBackground(paletteMix(palette(), InlineCodeBackgroundMix));
    QTextCursor cursor(document());
    cursor.beginEditBlock();
    for (const TextRange &range : std::as_const(m_inlineCode)) {
        cursor.setPosition(range.position);
        cursor.setPosition(range.position + range.length, QTextCursor::KeepAnchor);
        cursor.mergeCharFormat(background);
    }
    cursor.endEditBlock();
    m_updatingDocument = wasUpdating;
}

void MarkdownView::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::PaletteChange)
        applyInlineCodeBackground();
    QTextBrowser::changeEvent(event);
}

void MarkdownView::paintEvent(QPaintEvent *event)
{
    if (!m_codeBlocks.isEmpty() || !m_quoteLines.isEmpty()) {
        QPainter painter(viewport());
        const QPointF offset(-horizontalScrollBar()->value(), -verticalScrollBar()->value());
        const QRectF exposed = event->rect();
        paintQuoteBars(painter, offset, exposed);
        paintCodeBlocks(painter, offset, exposed);
    }
    QTextBrowser::paintEvent(event);
}

void MarkdownView::paintQuoteBars(QPainter &painter, const QPointF &offset, const QRectF &exposed)
{
    QTextDocument *doc = document();
    QAbstractTextDocumentLayout *layout = doc->documentLayout();
    const QColor color = paletteMix(palette(), QuoteBarMix);

    for (const QuoteLine &quote : std::as_const(m_quoteLines)) {
        const QTextBlock block = doc->findBlockByNumber(quote.block);
        if (!block.isValid())
            break;
        const QRectF rect = layout->blockBoundingRect(block);
        if (rect.top() + offset.y() - quote.topMargin > exposed.bottom())
            break;
        for (int i = 1; i <= quote.level; ++i) {
            // Join with the neighboring block if it is quoted at this level too.
            const qreal top =
                    rect.top() - (quote.previousLevel >= i ? quote.topMargin : quote.topOverhang);
            const qreal bottom = rect.bottom()
                    + (quote.nextLevel >= i ? quote.bottomMargin : quote.bottomOverhang);
            const QRectF bar(rect.left() + (i - 1) * m_quoteIndent, top, m_quoteBarWidth,
                             bottom - top);
            if (bar.translated(offset).intersects(exposed))
                painter.fillRect(bar.translated(offset), color);
        }
    }
}

void MarkdownView::paintCodeBlocks(QPainter &painter, const QPointF &offset, const QRectF &exposed)
{
    QTextDocument *doc = document();
    QAbstractTextDocumentLayout *layout = doc->documentLayout();
    const QPalette pal = palette();
    const QColor background = paletteMix(pal, CodeBackgroundMix);
    const QColor border = paletteMix(pal, CodeBorderMix);
    const QColor labelColor = paletteMix(pal, LanguageLabelMix);
    const QFont labelFont = scaledFont(font(), LanguageLabelScale);
    const qreal right = std::max<qreal>(layout->documentSize().width(), viewport()->width())
            - doc->rootFrame()->frameFormat().rightMargin();

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    for (const CodeBlockRange &range : std::as_const(m_codeBlocks)) {
        const QTextBlock firstBlock = doc->findBlockByNumber(range.firstBlock);
        const QTextBlock lastBlock = doc->findBlockByNumber(range.lastBlock);
        if (!firstBlock.isValid() || !lastBlock.isValid())
            break;
        const QRectF first = layout->blockBoundingRect(firstBlock);
        const QRectF last = layout->blockBoundingRect(lastBlock);
        // The bounding rect starts at the layout position; the block's
        // margins and indent are applied to the lines inside it.
        const QTextBlockFormat format = firstBlock.blockFormat();
        const qreal left = first.left() + format.leftMargin() + format.indent() * doc->indentWidth()
                - m_codePadding;
        const QRectF box = QRectF(QPointF(left, first.top() - m_codePadding),
                                  QPointF(right - format.rightMargin() + m_codePadding,
                                          last.bottom() + m_codePadding))
                                   .translated(offset);
        if (box.top() > exposed.bottom())
            break;
        if (!box.intersects(exposed))
            continue;

        painter.setPen(QPen(border, 1));
        painter.setBrush(background);
        painter.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), CodeBlockRadius,
                                CodeBlockRadius);

        // Language label, right-aligned on the first line. It is painted
        // before the text, so a long first line draws over it.
        if (!range.language.isEmpty()) {
            const QTextLayout *textLayout = firstBlock.layout();
            const qreal lineHeight =
                    textLayout->lineCount() > 0 ? textLayout->lineAt(0).height() : first.height();
            const QRectF labelRect(box.left(), first.top() + offset.y(),
                                   box.width() - m_codePadding, lineHeight);
            painter.setPen(labelColor);
            painter.setFont(labelFont);
            painter.drawText(labelRect, Qt::AlignRight | Qt::AlignVCenter, range.language);
        }
    }
    painter.restore();
}
