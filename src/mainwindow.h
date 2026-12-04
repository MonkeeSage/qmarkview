#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QMainWindow>
#include <QString>

class MarkdownView;
class QAction;
class QFileSystemWatcher;
class QMenu;
class QSocketNotifier;
class QTimer;
class QUrl;
class Settings;

#ifdef QMARKVIEW_HAVE_KSYNTAXHIGHLIGHTING
class CodeBlockHighlighter;
#endif

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    enum class StdinMode {
        Explicit, // "-" was given: always show stdin, even if empty
        Auto,     // no file given and stdin is not a tty: ignore empty input
    };

    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    bool openFile(const QString &path);
    void openStdin(StdinMode mode);
    void setWatchEnabled(bool enabled);

protected:
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    enum class Source { None, File, Stdin };

    void createActions();
    void createMenus();
    void updateActions();
    void updateZoomActions();
    void applySettings();

    void showOpenDialog();
    void reload();
    bool reloadFile(bool interactive);
    void showSettings();
    void showAbout();
    void onAnchorClicked(const QUrl &link);

    void setMarkdown(const QString &text, bool keepScrollPosition);
    void rememberFileStamp();

    void readStdin();
    void renderStdin();
    void finishStdin();
    void stopStdin();

    void updateWatcher();
    void onWatchTimeout();

    QStringList recentFiles() const;
    void addRecentFile(const QString &path);
    void removeRecentFile(const QString &path);
    void openRecentFile(const QString &path);
    void clearRecentFiles();
    void updateRecentMenu();

    Settings *m_settings = nullptr;
    MarkdownView *m_viewer = nullptr;
#ifdef QMARKVIEW_HAVE_KSYNTAXHIGHLIGHTING
    CodeBlockHighlighter *m_highlighter = nullptr;
#endif

    Source m_source = Source::None;
    QString m_filePath;
    QDateTime m_fileModified;
    qint64 m_fileSize = -1;

    QSocketNotifier *m_stdinNotifier = nullptr;
    QTimer *m_stdinRenderTimer = nullptr;
    QByteArray m_stdinBuffer;
    StdinMode m_stdinMode = StdinMode::Auto;

    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_watchTimer = nullptr;

    QMenu *m_recentMenu = nullptr;
    QAction *m_openAction = nullptr;
    QAction *m_reloadAction = nullptr;
    QAction *m_watchAction = nullptr;
    QAction *m_settingsAction = nullptr;
    QAction *m_quitAction = nullptr;
    QAction *m_copyAction = nullptr;
    QAction *m_selectAllAction = nullptr;
    QAction *m_zoomInAction = nullptr;
    QAction *m_zoomOutAction = nullptr;
    QAction *m_resetZoomAction = nullptr;
    QAction *m_narrowColumnAction = nullptr;
    QAction *m_aboutAction = nullptr;
    QAction *m_aboutQtAction = nullptr;
};
