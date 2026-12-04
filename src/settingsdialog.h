#pragma once

#include "library.h"

#include <QDialog>

class ClipboardHistory;
class ExtensionsPage;
class KKeySequenceWidget;
class Launcher;
class QCheckBox;
class QScrollArea;
class QSpinBox;
class QStackedWidget;
class TabStrip;

// Lumen's settings window: a toolbar of tabs over their pages.
//
//  - General: the launcher's shortcut, the theme, pasting, clipboard history.
//  - Extensions: everything Lumen can bring up, in a table where each gets
//    an alias, a hotkey or is turned off, and where snippets, quick links
//    and shell commands are edited (see ExtensionsPage).
//  - AI: the Ollama server and model.
//  - Advanced: the synced library folder, fallback commands, snippet
//    expansion, script command folders, calendars and weather, focus.
//  - About.
//
// Changes apply immediately. For tests, the toolbar is named
// "settingsTabs" (its buttons "tab-0"…) and the pages "settingsPages".
class SettingsDialog : public QDialog
{
    Q_OBJECT
public:
    // The pages, in the toolbar's order.
    enum Page { GeneralPage, ExtensionsPageIndex, AiPage, AdvancedPage, AboutPage };

    explicit SettingsDialog(Launcher *launcher);

    // tab is a Launcher::SettingsTab, the places the launcher's commands
    // point to: the snippets, quick links and commands are groups of the
    // Extensions table (addNew adds one and puts the cursor in its name),
    // calendars and focus are sections of the Advanced page.
    void showTab(int tab, bool addNew);
    int currentPage() const; // a Page
    void setCurrentPage(int page);
    ExtensionsPage *extensionsPage() const { return m_extensions; }

    // Applies the saved clipboard options at start-up.
    static void applySavedSettings(ClipboardHistory *history);

protected:
    void changeEvent(QEvent *event) override;

private:
    QWidget *generalPage();
    QWidget *aiPage();
    QWidget *advancedPage();
    QWidget *aboutPage();
    static QScrollArea *centred(QWidget *page);
    void restyle(); // the scroll bars' sheets carry the palette's colours
    void scrollAdvancedTo(QWidget *section);

    Launcher *m_launcher;
    Library *m_library;
    TabStrip *m_tabs;
    QStackedWidget *m_pages;
    ExtensionsPage *m_extensions;
    QScrollArea *m_advanced = nullptr;
    QWidget *m_calendarSection = nullptr;
    QWidget *m_focusSection = nullptr;
    KKeySequenceWidget *m_shortcut = nullptr;
    bool m_styling = false;
    QCheckBox *m_clipboardEnabled = nullptr;
    QSpinBox *m_clipboardLimit = nullptr;
};
