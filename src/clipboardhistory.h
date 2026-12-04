#pragma once

#include "source.h"

#include <QDateTime>
#include <QImage>
#include <QProcess>
#include <QTimer>

#include <functional>

// Keeps a history of copied text and images in
// ~/.local/share/lumen/clipboard/. On Wayland it listens through wl-paste
// (wl-clipboard), which can read the clipboard without having focus; on X11
// it uses Qt's clipboard. Content marked secret by password managers
// (x-kde-passwordManagerHint) is never stored.
//
// Text in copied images is recognized in the background (Tesseract, at the
// lowest priority, one image at a time) so the history finds them by it.
class ClipboardHistory : public QObject
{
    Q_OBJECT
public:
    // What a copy is, for the view's glyphs and its type filter.
    enum Type { Text, Link, Image, File, Colour };
    // The app something was copied from.
    struct App {
        QString id;   // its desktop file name ("org.kde.kate"); empty when unknown
        QString name; // "Kate"
        QString icon; // an icon theme name
    };
    struct Entry {
        QString text;      // empty for images
        QString imageFile; // file name inside the history folder
        QSize imageSize;
        QDateTime time;
        bool pinned = false;
        QString imageText;      // text recognized in an image
        bool recognized = false; // recognition has run (it may find nothing)
        Type type = Text;        // worked out once, when copied or loaded
        App app;                 // where it was copied from, when that is known
    };
    // A web or mail address is a link, the path of something that exists
    // a file, "#1e90ff" or "rgb(…)" a colour.
    static Type classify(const QString &text);
    static QString typeName(Type type);

    // Who is asked which app a copy comes from. By default the window in
    // use (see WindowTracker), which is only known on Wayland with
    // Plasma's permission; otherwise entries record no app ("Unknown").
    void setAppProvider(std::function<App()> provider) { m_appProvider = std::move(provider); }
    // The app with this desktop file name, as an entry records it.
    static App appFor(const QString &desktopName);

    explicit ClipboardHistory(QObject *parent = nullptr);
    ~ClipboardHistory() override;

    void setEnabled(bool enabled);
    void setLimit(int limit);

    QList<Entry> entries() const { return m_entries; }
    QString imagePath(const Entry &entry) const;
    void remove(int index);
    void setPinned(int index, bool pinned);
    void clearUnpinned();

    // The program that reads text in an image, "{image}" standing for its
    // path, printing the text; empty turns recognition off. By default
    // Tesseract with lumenrc [OCR] Languages, when installed.
    void setRecognizer(const QStringList &command);
    static QStringList defaultRecognizer();

Q_SIGNALS:
    void changed();
    void added(const ClipboardHistory::Entry &entry); // something new was copied

private:
    void startWatching();
    void stopWatching();
    void fetchWayland();
    void readQtClipboard();
    void addText(const QString &text);
    void addImage(const QImage &image);
    void addEntry(const Entry &entry);
    void trim();
    void load();
    void save() const;
    void recognizeNext();

    QString m_dir;
    QList<Entry> m_entries;
    int m_limit = 200;
    bool m_enabled = true;
    QProcess *m_watcher = nullptr;
    QTimer m_fetchDelay;
    QStringList m_recognizer;
    QStringList m_toRecognize; // image files, next first
    QProcess *m_recognizing = nullptr;
    std::function<App()> m_appProvider;
    bool m_recognizerSet = false; // chosen (by the default, a test or the settings)
};

// The "Clipboard History" view: what was copied, newest first, under the
// day it was copied on ("Today", "Yesterday", "Monday", a date; pinned
// entries lead under "Pinned"), each row with a glyph for what it is. A
// filter beside the search field narrows it to one type. The preview pane
// shows the selected entry with where it was copied from, what it is, how
// long and when.
class ClipboardSource : public Source
{
    Q_OBJECT
public:
    ClipboardSource(Launcher *launcher, ClipboardHistory *history);

    void query(const QString &text) override;
    QString viewTitle() const override { return tr("Clipboard History"); }
    // All Types, Text, Links, Images, Files, Colours.
    QStringList filterNames() const override;
    int filter() const override { return m_filter; }
    void setFilter(int index) override { m_filter = index; }
    QString viewPlaceholder() const override { return tr("Search clipboard history…"); }
    bool hasPreviewPane() const override { return true; }

private:
    ClipboardHistory *m_history;
    QString m_lastQuery;
    int m_filter = 0; // 0: everything; otherwise a ClipboardHistory::Type + 1
};
