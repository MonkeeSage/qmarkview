#include "mainwindow.h"

#include "markdownview.h"
#include "settings.h"
#include "settingsdialog.h"

#ifdef QMARKVIEW_HAVE_KSYNTAXHIGHLIGHTING
#include "codeblockhighlighter.h"
#endif

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QIcon>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QSettings>
#include <QSocketNotifier>
#include <QTextDocument>
#include <QTimer>
#include <QUrl>

#include <cerrno>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

namespace {

constexpr int MaxRecentFiles = 10;
constexpr int StdinRenderDelayMs = 100;
constexpr int WatchDelayMs = 150;

const QString RecentFilesKey = QStringLiteral("recentFiles");
const QString GeometryKey = QStringLiteral("window/geometry");
const QString StateKey = QStringLiteral("window/state");
const QString LastDirKey = QStringLiteral("lastDirectory");

const QStringList &markdownSuffixes()
{
    static const QStringList suffixes = {
            QStringLiteral("md"),  QStringLiteral("markdown"), QStringLiteral("mdown"),
            QStringLiteral("mkd"), QStringLiteral("mkdn"),     QStringLiteral("mdwn"),
    };
    return suffixes;
}

bool isMarkdownFile(const QString &path)
{
    return markdownSuffixes().contains(QFileInfo(path).suffix().toLower());
}

bool readTextFile(const QString &path, QString *text, QString *error)
{
    const QFileInfo info(path);
    if (info.isDir()) {
        *error = QObject::tr("Is a directory");
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = file.errorString();
        return false;
    }
    *text = QString::fromUtf8(file.readAll());
    return true;
}

QString firstLocalFile(const QMimeData *mime)
{
    if (!mime || !mime->hasUrls())
        return {};
    for (const QUrl &url : mime->urls()) {
        if (url.isLocalFile())
            return url.toLocalFile();
    }
    return {};
}

QString displayPath(const QString &path)
{
    const QString home = QDir::homePath();
    if (path.startsWith(home + QLatin1Char('/')))
        return QStringLiteral("~") + QDir::toNativeSeparators(path.mid(home.size()));
    return QDir::toNativeSeparators(path);
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    m_settings = new Settings(this);
    m_viewer = new MarkdownView(this);
    m_viewer->setSettings(m_settings->values());
    // Let drops fall through to the main window, which opens the file.
    m_viewer->setAcceptDrops(false);
    m_viewer->viewport()->setAcceptDrops(false);
    setCentralWidget(m_viewer);
    setAcceptDrops(true);

#ifdef QMARKVIEW_HAVE_KSYNTAXHIGHLIGHTING
    m_highlighter = new CodeBlockHighlighter(m_viewer->document());
#endif

    connect(m_viewer, &QTextBrowser::anchorClicked, this, &MainWindow::onAnchorClicked);

    m_stdinRenderTimer = new QTimer(this);
    m_stdinRenderTimer->setSingleShot(true);
    m_stdinRenderTimer->setInterval(StdinRenderDelayMs);
    connect(m_stdinRenderTimer, &QTimer::timeout, this, &MainWindow::renderStdin);

    m_watcher = new QFileSystemWatcher(this);
    m_watchTimer = new QTimer(this);
    m_watchTimer->setSingleShot(true);
    m_watchTimer->setInterval(WatchDelayMs);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, m_watchTimer, qOverload<>(&QTimer::start));
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, m_watchTimer,
            qOverload<>(&QTimer::start));
    connect(m_watchTimer, &QTimer::timeout, this, &MainWindow::onWatchTimeout);

    createActions();
    createMenus();
    updateRecentMenu();
    updateActions();
    applySettings();
    connect(m_settings, &Settings::changed, this, &MainWindow::applySettings);

    const QSettings settings;
    if (!restoreGeometry(settings.value(GeometryKey).toByteArray()))
        resize(900, 700);
    restoreState(settings.value(StateKey).toByteArray());
}

MainWindow::~MainWindow() = default;

void MainWindow::createActions()
{
    m_openAction =
            new QAction(QIcon::fromTheme(QStringLiteral("document-open")), tr("&Open…"), this);
    m_openAction->setShortcut(QKeySequence::Open);
    connect(m_openAction, &QAction::triggered, this, &MainWindow::showOpenDialog);

    m_reloadAction =
            new QAction(QIcon::fromTheme(QStringLiteral("view-refresh")), tr("&Reload"), this);
    m_reloadAction->setShortcuts({QKeySequence(Qt::Key_F5), QKeySequence(Qt::CTRL | Qt::Key_R)});
    connect(m_reloadAction, &QAction::triggered, this, &MainWindow::reload);

    m_watchAction = new QAction(tr("&Watch for Changes"), this);
    m_watchAction->setCheckable(true);
    connect(m_watchAction, &QAction::toggled, this, &MainWindow::updateWatcher);

    m_settingsAction =
            new QAction(QIcon::fromTheme(QStringLiteral("configure")), tr("&Settings…"), this);
    m_settingsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma));
    m_settingsAction->setMenuRole(QAction::PreferencesRole);
    connect(m_settingsAction, &QAction::triggered, this, &MainWindow::showSettings);

    m_quitAction =
            new QAction(QIcon::fromTheme(QStringLiteral("application-exit")), tr("&Quit"), this);
    m_quitAction->setShortcut(QKeySequence::Quit);
    m_quitAction->setMenuRole(QAction::QuitRole);
    connect(m_quitAction, &QAction::triggered, this, &QWidget::close);

    m_copyAction = new QAction(QIcon::fromTheme(QStringLiteral("edit-copy")), tr("&Copy"), this);
    m_copyAction->setShortcut(QKeySequence::Copy);
    m_copyAction->setEnabled(false);
    connect(m_copyAction, &QAction::triggered, m_viewer, &QTextBrowser::copy);
    connect(m_viewer, &QTextBrowser::copyAvailable, m_copyAction, &QAction::setEnabled);

    m_selectAllAction = new QAction(QIcon::fromTheme(QStringLiteral("edit-select-all")),
                                    tr("Select &All"), this);
    m_selectAllAction->setShortcut(QKeySequence::SelectAll);
    connect(m_selectAllAction, &QAction::triggered, m_viewer, &QTextBrowser::selectAll);

    m_narrowColumnAction = new QAction(tr("&Narrow Column"), this);
    m_narrowColumnAction->setCheckable(true);
    m_narrowColumnAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));
    // triggered (unlike toggled) isn't emitted by setChecked(), so syncing the
    // action from the settings doesn't loop back.
    connect(m_narrowColumnAction, &QAction::triggered, m_settings, &Settings::setNarrowColumn);

    // Plain keys work as well, since the view is read-only. Platform zoom keys
    // may repeat the Ctrl ones; a sequence listed twice would be ambiguous.
    const auto zoomShortcuts = [](QList<QKeySequence> keys, QKeySequence::StandardKey standard) {
        for (const QKeySequence &key : QKeySequence::keyBindings(standard)) {
            if (!keys.contains(key))
                keys.append(key);
        }
        return keys;
    };

    m_zoomInAction = new QAction(QIcon::fromTheme(QStringLiteral("zoom-in")), tr("Zoom &In"), this);
    m_zoomInAction->setShortcuts(zoomShortcuts(
            {QKeySequence(Qt::Key_Equal), QKeySequence(Qt::Key_Plus),
             QKeySequence(Qt::CTRL | Qt::Key_Equal), QKeySequence(Qt::CTRL | Qt::Key_Plus)},
            QKeySequence::ZoomIn));
    connect(m_zoomInAction, &QAction::triggered, this, [this] { m_viewer->zoom(1); });

    m_zoomOutAction =
            new QAction(QIcon::fromTheme(QStringLiteral("zoom-out")), tr("Zoom &Out"), this);
    m_zoomOutAction->setShortcuts(
            zoomShortcuts({QKeySequence(Qt::Key_Minus), QKeySequence(Qt::CTRL | Qt::Key_Minus)},
                          QKeySequence::ZoomOut));
    connect(m_zoomOutAction, &QAction::triggered, this, [this] { m_viewer->zoom(-1); });

    m_resetZoomAction =
            new QAction(QIcon::fromTheme(QStringLiteral("zoom-original")), tr("&Reset Zoom"), this);
    m_resetZoomAction->setShortcuts({QKeySequence(Qt::Key_0), QKeySequence(Qt::CTRL | Qt::Key_0)});
    connect(m_resetZoomAction, &QAction::triggered, m_viewer, &MarkdownView::resetZoom);
    connect(m_viewer, &MarkdownView::zoomChanged, this, &MainWindow::updateZoomActions);
    updateZoomActions();

    m_aboutAction = new QAction(QIcon::fromTheme(QStringLiteral("help-about")),
                                tr("&About QMarkView"), this);
    m_aboutAction->setMenuRole(QAction::AboutRole);
    connect(m_aboutAction, &QAction::triggered, this, &MainWindow::showAbout);

    m_aboutQtAction = new QAction(tr("About &Qt"), this);
    m_aboutQtAction->setMenuRole(QAction::AboutQtRole);
    connect(m_aboutQtAction, &QAction::triggered, qApp, &QApplication::aboutQt);
}

void MainWindow::createMenus()
{
    QMenu *fileMenu = menuBar()->addMenu(tr("&File"));
    fileMenu->addAction(m_openAction);
    m_recentMenu = fileMenu->addMenu(QIcon::fromTheme(QStringLiteral("document-open-recent")),
                                     tr("Open &Recent"));
    fileMenu->addSeparator();
    fileMenu->addAction(m_reloadAction);
    fileMenu->addAction(m_watchAction);
    fileMenu->addSeparator();
    fileMenu->addAction(m_settingsAction);
    fileMenu->addSeparator();
    fileMenu->addAction(m_quitAction);

    QMenu *editMenu = menuBar()->addMenu(tr("&Edit"));
    editMenu->addAction(m_copyAction);
    editMenu->addAction(m_selectAllAction);

    QMenu *viewMenu = menuBar()->addMenu(tr("&View"));
    viewMenu->addAction(m_zoomInAction);
    viewMenu->addAction(m_zoomOutAction);
    viewMenu->addAction(m_resetZoomAction);
    viewMenu->addSeparator();
    viewMenu->addAction(m_narrowColumnAction);

    QMenu *helpMenu = menuBar()->addMenu(tr("&Help"));
    helpMenu->addAction(m_aboutAction);
    helpMenu->addAction(m_aboutQtAction);
}

void MainWindow::updateActions()
{
    m_reloadAction->setEnabled(m_source == Source::File);
}

void MainWindow::updateZoomActions()
{
    m_zoomInAction->setEnabled(m_viewer->canZoomIn());
    m_zoomOutAction->setEnabled(m_viewer->canZoomOut());
    m_resetZoomAction->setEnabled(m_viewer->isZoomed());
}

void MainWindow::applySettings()
{
    const Settings::Values &values = m_settings->values();
    m_viewer->setSettings(values);
    m_narrowColumnAction->setChecked(values.narrowColumn);
}

// --- Loading -----------------------------------------------------------------

bool MainWindow::openFile(const QString &path)
{
    const QString absPath = QFileInfo(path).absoluteFilePath();
    QString text;
    QString error;
    if (!readTextFile(absPath, &text, &error)) {
        QMessageBox::warning(
                this, tr("Open File"),
                tr("Cannot open %1:\n%2").arg(QDir::toNativeSeparators(absPath), error));
        return false;
    }

    stopStdin();
    m_source = Source::File;
    m_filePath = absPath;
    rememberFileStamp();

    const QFileInfo info(absPath);
    m_viewer->document()->setBaseUrl(QUrl::fromLocalFile(info.absolutePath() + QLatin1Char('/')));
    setMarkdown(text, false);
    setWindowTitle(info.fileName());
    setWindowFilePath(absPath);

    QSettings().setValue(LastDirKey, info.absolutePath());
    addRecentFile(absPath);
    updateWatcher();
    updateActions();
    return true;
}

void MainWindow::reload()
{
    reloadFile(true);
}

bool MainWindow::reloadFile(bool interactive)
{
    if (m_source != Source::File)
        return false;

    QString text;
    QString error;
    if (!readTextFile(m_filePath, &text, &error)) {
        if (interactive) {
            QMessageBox::warning(
                    this, tr("Reload"),
                    tr("Cannot reload %1:\n%2").arg(QDir::toNativeSeparators(m_filePath), error));
        }
        return false;
    }
    rememberFileStamp();
    setMarkdown(text, true);
    return true;
}

void MainWindow::setMarkdown(const QString &text, bool keepScrollPosition)
{
    m_viewer->showMarkdown(text, keepScrollPosition);
}

void MainWindow::rememberFileStamp()
{
    const QFileInfo info(m_filePath);
    m_fileModified = info.lastModified();
    m_fileSize = info.size();
}

void MainWindow::showOpenDialog()
{
    QString dir;
    if (m_source == Source::File)
        dir = QFileInfo(m_filePath).absolutePath();
    else
        dir = QSettings().value(LastDirKey, QDir::homePath()).toString();

    QStringList patterns;
    for (const QString &suffix : markdownSuffixes())
        patterns << QStringLiteral("*.") + suffix;
    const QString filter = tr("Markdown files (%1)").arg(patterns.join(QLatin1Char(' ')))
            + QStringLiteral(";;") + tr("All files (*)");

    const QString path = QFileDialog::getOpenFileName(this, tr("Open File"), dir, filter);
    if (!path.isEmpty())
        openFile(path);
}

void MainWindow::onAnchorClicked(const QUrl &link)
{
    // In-document anchor.
    if (link.isRelative() && link.path().isEmpty() && link.hasFragment()) {
        m_viewer->scrollToAnchor(link.fragment());
        return;
    }

    const QUrl url = m_viewer->document()->baseUrl().resolved(link);
    if (url.isLocalFile()) {
        const QString path = QFileInfo(url.toLocalFile()).absoluteFilePath();
        if (m_source == Source::File && path == m_filePath) {
            if (url.hasFragment())
                m_viewer->scrollToAnchor(url.fragment());
            return;
        }
        if (isMarkdownFile(path) && QFileInfo(path).isFile()) {
            if (openFile(path) && url.hasFragment())
                m_viewer->scrollToAnchor(url.fragment());
            return;
        }
    }
    QDesktopServices::openUrl(url);
}

// --- Standard input ----------------------------------------------------------

void MainWindow::openStdin(StdinMode mode)
{
    stopStdin();
    m_stdinBuffer.clear();
    m_stdinMode = mode;
    m_source = Source::Stdin;
    m_filePath.clear();
    m_viewer->document()->setBaseUrl(QUrl::fromLocalFile(QDir::currentPath() + QLatin1Char('/')));
    m_viewer->clear();
    setWindowFilePath(QString());
    setWindowTitle(mode == StdinMode::Explicit ? tr("Standard Input") : QString());
    updateWatcher();
    updateActions();

    struct stat st {};
    if (fstat(STDIN_FILENO, &st) == 0 && S_ISREG(st.st_mode)) {
        // Redirected from a regular file: always readable, just slurp it.
        QFile in;
        if (in.open(STDIN_FILENO, QIODevice::ReadOnly))
            m_stdinBuffer = in.readAll();
        finishStdin();
        return;
    }

    // Pipes, ttys, etc.: read incrementally without blocking the UI.
    m_stdinNotifier = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, this);
    connect(m_stdinNotifier, &QSocketNotifier::activated, this, &MainWindow::readStdin);
}

void MainWindow::readStdin()
{
    char buf[64 * 1024];
    const ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
    if (n > 0) {
        m_stdinBuffer.append(buf, n);
        if (!m_stdinRenderTimer->isActive())
            m_stdinRenderTimer->start();
        return;
    }
    if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
        return;
    if (n < 0)
        qWarning("qmarkview: error reading standard input: %s", std::strerror(errno));
    finishStdin();
}

void MainWindow::renderStdin()
{
    if (m_source != Source::Stdin)
        return;
    if (m_stdinBuffer.isEmpty() && m_stdinMode == StdinMode::Auto)
        return;
    setWindowTitle(tr("Standard Input"));
    setMarkdown(QString::fromUtf8(m_stdinBuffer), true);
}

void MainWindow::finishStdin()
{
    stopStdin();
    if (m_stdinBuffer.isEmpty() && m_stdinMode == StdinMode::Auto) {
        // Nothing was piped in (e.g. stdin is /dev/null when launched from a
        // desktop environment): behave as if no document was given.
        m_source = Source::None;
        updateActions();
        return;
    }
    renderStdin();
}

void MainWindow::stopStdin()
{
    m_stdinRenderTimer->stop();
    delete m_stdinNotifier;
    m_stdinNotifier = nullptr;
}

// --- Watching ----------------------------------------------------------------

void MainWindow::setWatchEnabled(bool enabled)
{
    m_watchAction->setChecked(enabled);
}

void MainWindow::updateWatcher()
{
    m_watchTimer->stop();
    if (!m_watcher->files().isEmpty())
        m_watcher->removePaths(m_watcher->files());
    if (!m_watcher->directories().isEmpty())
        m_watcher->removePaths(m_watcher->directories());

    if (!m_watchAction->isChecked() || m_source != Source::File)
        return;

    // Watch the directory too: editors that save atomically replace the file,
    // which drops it from the watcher.
    m_watcher->addPath(QFileInfo(m_filePath).absolutePath());
    m_watcher->addPath(m_filePath);
}

void MainWindow::onWatchTimeout()
{
    if (m_source != Source::File)
        return;

    const QFileInfo info(m_filePath);
    if (!info.exists())
        return; // Possibly mid-save; the directory watch will fire again.

    if (!m_watcher->files().contains(m_filePath))
        m_watcher->addPath(m_filePath);

    if (info.lastModified() == m_fileModified && info.size() == m_fileSize)
        return; // Some other file in the directory changed.

    reloadFile(false);
}

// --- Recent files ------------------------------------------------------------

QStringList MainWindow::recentFiles() const
{
    return QSettings().value(RecentFilesKey).toStringList();
}

void MainWindow::addRecentFile(const QString &path)
{
    QStringList files = recentFiles();
    files.removeAll(path);
    files.prepend(path);
    while (files.size() > MaxRecentFiles)
        files.removeLast();
    QSettings().setValue(RecentFilesKey, files);
    updateRecentMenu();
}

void MainWindow::removeRecentFile(const QString &path)
{
    QStringList files = recentFiles();
    files.removeAll(path);
    QSettings().setValue(RecentFilesKey, files);
    updateRecentMenu();
}

void MainWindow::openRecentFile(const QString &path)
{
    if (!QFileInfo::exists(path)) {
        QMessageBox::warning(
                this, tr("Open Recent"),
                tr("%1 no longer exists and has been removed from the recent files list.")
                        .arg(QDir::toNativeSeparators(path)));
        removeRecentFile(path);
        return;
    }
    openFile(path);
}

void MainWindow::clearRecentFiles()
{
    QSettings().remove(RecentFilesKey);
    updateRecentMenu();
}

void MainWindow::updateRecentMenu()
{
    m_recentMenu->clear();
    const QStringList files = recentFiles();
    for (qsizetype i = 0; i < files.size(); ++i) {
        const QString &path = files.at(i);
        QString label = displayPath(path);
        label.replace(QLatin1Char('&'), QStringLiteral("&&"));
        if (i < 9)
            label = QStringLiteral("&%1  %2").arg(i + 1).arg(label);
        QAction *action = m_recentMenu->addAction(label);
        connect(action, &QAction::triggered, this, [this, path] { openRecentFile(path); });
    }
    if (!files.isEmpty()) {
        m_recentMenu->addSeparator();
        m_recentMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-clear-history")),
                                tr("&Clear Recent Files"), this, &MainWindow::clearRecentFiles);
    }
    m_recentMenu->setEnabled(!files.isEmpty());
}

// --- Dialogs -----------------------------------------------------------------

void MainWindow::showSettings()
{
    SettingsDialog dialog(m_settings, this);
    dialog.exec();
}

void MainWindow::showAbout()
{
#ifdef QMARKVIEW_HAVE_KSYNTAXHIGHLIGHTING
    const QString highlighting = tr("enabled (KSyntaxHighlighting)");
#else
    const QString highlighting = tr("not available in this build");
#endif
    QMessageBox::about(this, tr("About QMarkView"),
                       tr("<h3>QMarkView %1</h3>"
                          "<p>A minimal Markdown viewer.</p>"
                          "<p>Syntax highlighting: %2</p>"
                          "<p>Copyright © 2026 MonkeeSage<br>"
                          "Released under the MIT License.</p>")
                               .arg(QApplication::applicationVersion(), highlighting));
}

// --- Events ------------------------------------------------------------------

void MainWindow::changeEvent(QEvent *event)
{
#ifdef QMARKVIEW_HAVE_KSYNTAXHIGHLIGHTING
    if (event->type() == QEvent::PaletteChange)
        m_highlighter->updateTheme(palette());
#endif
    QMainWindow::changeEvent(event);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    QSettings settings;
    settings.setValue(GeometryKey, saveGeometry());
    settings.setValue(StateKey, saveState());
    QMainWindow::closeEvent(event);
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (!firstLocalFile(event->mimeData()).isEmpty())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    const QString path = firstLocalFile(event->mimeData());
    if (path.isEmpty())
        return;
    event->acceptProposedAction();
    // Defer so the drag source isn't blocked by a possible error dialog.
    QTimer::singleShot(0, this, [this, path] { openFile(path); });
}
