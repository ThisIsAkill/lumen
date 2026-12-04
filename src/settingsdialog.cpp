#include "settingsdialog.h"
#include "calendarsource.h"
#include "clipboardhistory.h"
#include "distro.h"
#include "expansion.h"
#include "extensionspage.h"
#include "focusmode.h"
#include "launcher.h"
#include "scriptcommands.h"
#include "scriptsource.h"
#include "settingswidgets.h"
#include "style.h"
#include "theme.h"
#include "wallpapers.h"
#include "weathersource.h"

#include <chrome.h>

#include <KApplicationTrader>
#include <KConfigGroup>
#include <KGlobalAccel>
#include <KIO/OpenUrlJob>
#include <KKeySequenceWidget>
#include <KSharedConfig>

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

using SettingsUi::form;
using SettingsUi::heading;
using SettingsUi::note;
using SettingsUi::scrolling;

namespace
{

KConfigGroup clipboardConfig()
{
    return KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("Clipboard"));
}

} // namespace

SettingsDialog::SettingsDialog(Launcher *launcher)
    : QDialog(nullptr)
    , m_launcher(launcher)
    , m_library(launcher->library())
    , m_tabs(new TabStrip(this))
    , m_pages(new QStackedWidget(this))
    , m_extensions(new ExtensionsPage(launcher, this))
{
    setWindowTitle(tr("Lumen Settings"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("search")));
    setAttribute(Qt::WA_DeleteOnClose);
    resize(1040, 660);
    setMinimumSize(860, 480);

    // In the order of Page.
    m_tabs->setObjectName(QStringLiteral("settingsTabs"));
    m_tabs->addTab(QIcon::fromTheme(QStringLiteral("settings-configure")), tr("General"));
    m_tabs->addTab(QIcon::fromTheme(QStringLiteral("plugins")), tr("Extensions"));
    m_tabs->addTab(QIcon::fromTheme(QStringLiteral("tools-wizard")), tr("AI"));
    m_tabs->addTab(QIcon::fromTheme(QStringLiteral("configure")), tr("Advanced"));
    m_tabs->addTab(QIcon::fromTheme(QStringLiteral("help-about")), tr("About"));
    m_pages->setObjectName(QStringLiteral("settingsPages"));
    m_pages->addWidget(centred(generalPage()));
    m_pages->addWidget(m_extensions);
    m_pages->addWidget(centred(aiPage()));
    m_advanced = centred(advancedPage());
    m_pages->addWidget(m_advanced);
    m_pages->addWidget(aboutPage());
    connect(m_tabs, &TabStrip::currentChanged, m_pages, &QStackedWidget::setCurrentIndex);
    // Ctrl+Tab and Ctrl+Shift+Tab (or Ctrl+Page Down and Up) go through the pages.
    for (const auto &[keys, step] : {std::pair{QKeySequence(Qt::CTRL | Qt::Key_Tab), 1}, std::pair{QKeySequence(Qt::CTRL | Qt::Key_PageDown), 1},
                                     std::pair{QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Backtab), -1}, std::pair{QKeySequence(Qt::CTRL | Qt::Key_PageUp), -1}}) {
        auto *next = new QShortcut(keys, this);
        connect(next, &QShortcut::activated, this, [this, step = step] { setCurrentPage((currentPage() + step + m_tabs->count()) % m_tabs->count()); });
    }

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_tabs);
    layout->addWidget(m_pages, 1);
    restyle();
}

void SettingsDialog::applySavedSettings(ClipboardHistory *history)
{
    const KConfigGroup group = clipboardConfig();
    history->setEnabled(group.readEntry("Enabled", true));
    history->setLimit(group.readEntry("Limit", 200));
}

int SettingsDialog::currentPage() const
{
    return m_pages->currentIndex();
}

void SettingsDialog::setCurrentPage(int page)
{
    m_tabs->setCurrentIndex(page);
}

// The old tabs' places: snippets, quick links and commands are groups of
// the Extensions table; calendars and focus are sections of Advanced.
void SettingsDialog::showTab(int tab, bool addNew)
{
    show();
    raise();
    activateWindow();
    switch (tab) {
    case Launcher::SnippetsTab:
    case Launcher::QuickLinksTab:
    case Launcher::CommandsTab:
        setCurrentPage(ExtensionsPageIndex);
        m_extensions->showGroup(tab == Launcher::SnippetsTab ? ExtensionsModel::Snippets
                                : tab == Launcher::QuickLinksTab ? ExtensionsModel::QuickLinks : ExtensionsModel::Commands,
                                addNew);
        break;
    case Launcher::CalendarTab:
    case Launcher::FocusTab:
        setCurrentPage(AdvancedPage);
        scrollAdvancedTo(tab == Launcher::CalendarTab ? m_calendarSection : m_focusSection);
        break;
    default:
        setCurrentPage(GeneralPage);
        break;
    }
}

// Puts a section's heading at the top of the Advanced page. The page's
// height is only known once it has been laid out, which on first showing is
// after this call: it scrolls again then.
void SettingsDialog::scrollAdvancedTo(QWidget *section)
{
    auto scroll = [this, section] {
        m_advanced->verticalScrollBar()->setValue(qMax(0, section->mapTo(m_advanced->widget(), QPoint(0, 0)).y() - 8));
    };
    scroll();
    QTimer::singleShot(0, this, scroll);
}

// A form page in a column of comfortable width in the middle of the
// window, scrolling when the window is shorter than its sections.
QScrollArea *SettingsDialog::centred(QWidget *page)
{
    page->setMaximumWidth(720);
    auto *holder = new QWidget;
    auto *row = new QHBoxLayout(holder);
    row->setContentsMargins(0, 0, 0, 0);
    row->addStretch();
    row->addWidget(page, 100);
    row->addStretch();
    return scrolling(holder);
}

void SettingsDialog::changeEvent(QEvent *event)
{
    QDialog::changeEvent(event);
    if (event->type() == QEvent::PaletteChange)
        restyle();
}

// Every scrolling page (and the details pane) gets Lumen's thin scroll bar
// in the theme's colours; again when the theme changes.
void SettingsDialog::restyle()
{
    if (m_styling)
        return;
    m_styling = true;
    const QString sheet = Style::scrollBars(QGuiApplication::palette());
    const QList<QScrollArea *> areas = findChildren<QScrollArea *>();
    for (QScrollArea *area : areas)
        area->verticalScrollBar()->setStyleSheet(sheet);
    m_styling = false;
}

// --------------------------------------------------------------- general

QWidget *SettingsDialog::generalPage()
{
    auto *page = new QWidget;
    auto *form = ::form(page);

    form->addRow(heading(tr("Shortcut"), true));
    m_shortcut = new KKeySequenceWidget(page);
    m_shortcut->setCheckForConflictsAgainst(KKeySequenceWidget::GlobalShortcuts | KKeySequenceWidget::StandardShortcuts);
    m_shortcut->setKeySequence(KGlobalAccel::self()->shortcut(m_launcher->toggleAction()).value(0));
    connect(m_shortcut, &KKeySequenceWidget::keySequenceChanged, this, [this](const QKeySequence &seq) {
        KGlobalAccel::self()->setShortcut(m_launcher->toggleAction(), {seq}, KGlobalAccel::NoAutoloading);
    });
    form->addRow(tr("Open Lumen with:"), m_shortcut);
    form->addRow(QString(), note(tr("Also under System Settings → Keyboard → Shortcuts → Lumen.")));

    KConfigGroup general = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("General"));
    form->addRow(heading(tr("Appearance")));
    // The same swatches as the Lumen Theme view; they follow the choices.
    auto *theme = new QComboBox(page);
    auto *accent = new QComboBox(page);
    theme->setIconSize(QSize(20, 20));
    accent->setIconSize(QSize(20, 20));
    auto fillSwatches = [theme, accent] {
        for (int i = 0; i < theme->count(); ++i)
            theme->setItemIcon(i, Theme::themeSwatch(theme->itemData(i).toString(), accent->currentData().toString()));
        for (int i = 0; i < accent->count(); ++i)
            accent->setItemIcon(i, Theme::accentSwatch(accent->itemData(i).toString()));
    };
    for (const Theme::Choice &t : Theme::themes())
        theme->addItem(t.name, t.id);
    for (const Theme::Accent &a : Theme::accents())
        accent->addItem(a.name, a.id);
    theme->setCurrentIndex(std::max(0, theme->findData(Theme::currentTheme())));
    accent->setCurrentIndex(std::max(0, accent->findData(Theme::currentAccent())));
    fillSwatches();
    auto applyTheme = [theme, accent, fillSwatches] {
        Theme::apply(theme->currentData().toString(), accent->currentData().toString());
        fillSwatches();
    };
    connect(theme, &QComboBox::currentIndexChanged, this, applyTheme);
    connect(accent, &QComboBox::currentIndexChanged, this, applyTheme);
    form->addRow(tr("Theme:"), theme);
    form->addRow(tr("Accent colour:"), accent);
    form->addRow(QString(), note(tr("Lumen's own look, whatever the system colour scheme; “System” follows it. "
                                    "Type “theme” in Lumen to switch from there.")));

    auto *resume = new QComboBox(page);
    for (const auto &[seconds, label] : QList<std::pair<int, QString>>{{0, tr("Never")}, {30, tr("30 seconds")}, {90, tr("90 seconds")},
                                                                        {300, tr("5 minutes")}, {900, tr("15 minutes")}})
        resume->addItem(label, seconds);
    resume->setCurrentIndex(std::max(0, resume->findData(general.readEntry("ResumeSeconds", 90))));
    connect(resume, &QComboBox::currentIndexChanged, this, [resume] {
        KConfigGroup g = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("General"));
        g.writeEntry("ResumeSeconds", resume->currentData().toInt());
        g.sync();
    });
    form->addRow(tr("Reopen where I was within:"), resume);
    form->addRow(QString(), note(tr("Opened again that soon, Lumen comes back to the view and text you left (selected, so typing "
                                    "starts over). After running something it always starts afresh. Ctrl+[ and Ctrl+] go back and "
                                    "forward between views.")));

    form->addRow(heading(tr("Pasting")));
    auto *paste = new QCheckBox(tr("Enter pastes clipboard items and snippets into the app you were using"), page);
    paste->setChecked(general.readEntry("PasteDirectly", true));
    connect(paste, &QCheckBox::toggled, this, [](bool on) {
        KConfigGroup g = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("General"));
        g.writeEntry("PasteDirectly", on);
        g.sync();
    });
    form->addRow(QString(), paste);
    form->addRow(QString(), note(tr("Ctrl+Enter copies without pasting. Terminals paste with Ctrl+Shift+V, so there use Ctrl+Enter and paste yourself.")));


    form->addRow(heading(tr("Clipboard History")));
    m_clipboardEnabled = new QCheckBox(tr("Keep a history of copied text and images"), page);
    m_clipboardLimit = new QSpinBox(page);
    m_clipboardLimit->setRange(10, 2000);
    m_clipboardLimit->setSuffix(tr(" items"));
    const KConfigGroup group = clipboardConfig();
    m_clipboardEnabled->setChecked(group.readEntry("Enabled", true));
    m_clipboardLimit->setValue(group.readEntry("Limit", 200));
    auto save = [this] {
        KConfigGroup g = clipboardConfig();
        g.writeEntry("Enabled", m_clipboardEnabled->isChecked());
        g.writeEntry("Limit", m_clipboardLimit->value());
        g.sync();
        applySavedSettings(m_launcher->clipboardHistory());
    };
    connect(m_clipboardEnabled, &QCheckBox::toggled, this, save);
    connect(m_clipboardLimit, &QSpinBox::valueChanged, this, save);
    form->addRow(QString(), m_clipboardEnabled);
    form->addRow(tr("Remember up to:"), m_clipboardLimit);
    auto *recognize = new QCheckBox(tr("Find copied images by the text in them"), page);
    recognize->setChecked(group.readEntry("RecognizeText", true));
    connect(recognize, &QCheckBox::toggled, this, [this](bool on) {
        KConfigGroup g = clipboardConfig();
        g.writeEntry("RecognizeText", on);
        g.sync();
        m_launcher->clipboardHistory()->setRecognizer(ClipboardHistory::defaultRecognizer());
    });
    form->addRow(QString(), recognize);
    if (ClipboardHistory::defaultRecognizer().isEmpty() && recognize->isChecked())
        form->addRow(QString(), note(tr("Needs Tesseract with your language: %1")
                                         .arg(Distro::current().installHint(Distro::current().ocrPackages(QStringLiteral("eng"))))));
    form->addRow(QString(), note(tr("Pinned items are always kept. Content that password managers mark as secret is never "
                                    "saved. The history is stored in ~/.local/share/lumen/clipboard.")));
    return page;
}

// -------------------------------------------------------------------- AI

QWidget *SettingsDialog::aiPage()
{
    auto *page = new QWidget;
    auto *form = ::form(page);

    // The local Ollama server and model.
    form->addRow(heading(tr("Ollama"), true));
    KConfigGroup ai = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("AI"));
    auto *server = new QLineEdit(ai.readEntry("Server", QStringLiteral("http://localhost:11434")), page);
    auto *model = new QComboBox(page);
    model->setEditable(true);
    model->addItem(tr("First installed model"), QString());
    const QString chosen = ai.readEntry("Model");
    if (!chosen.isEmpty())
        model->addItem(chosen, chosen);
    model->setCurrentIndex(chosen.isEmpty() ? 0 : 1);
    // The installed models, from Ollama.
    // (The list is the receiver: closing the window while Ollama still
    // answers ends the process, and its last signal must not reach a list
    // that is already gone.)
    auto *probe = new QProcess(page);
    connect(probe, &QProcess::finished, model, [probe, model, chosen] {
        probe->deleteLater();
        for (const QString &line : QString::fromUtf8(probe->readAllStandardOutput()).split(u'\n', Qt::SkipEmptyParts).mid(1)) {
            const QString name = line.section(u' ', 0, 0);
            if (!name.isEmpty() && model->findData(name) < 0)
                model->addItem(name, name);
        }
        model->setCurrentIndex(std::max(0, model->findData(chosen)));
    });
    probe->start(QStringLiteral("ollama"), {QStringLiteral("list")});
    auto saveAi = [server, model] {
        KConfigGroup g = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("AI"));
        g.writeEntry("Server", server->text().trimmed());
        const QString data = model->currentData().toString();
        g.writeEntry("Model", model->currentIndex() > 0 && !data.isEmpty() ? data : model->currentIndex() == 0 ? QString() : model->currentText());
        g.sync();
    };
    connect(server, &QLineEdit::editingFinished, this, saveAi);
    connect(model, &QComboBox::currentIndexChanged, this, saveAi);
    form->addRow(tr("Ollama server:"), server);
    form->addRow(tr("Model:"), model);
    form->addRow(QString(), note(tr("Type “ask …” (or “? …”) for a quick answer, or open AI Chat. Everything stays on this computer: "
                                    "the model runs in Ollama (ollama.com). Chats are kept in ~/.local/share/lumen/ai-chats.json.")));

    return page;
}

// -------------------------------------------------------------- advanced

QWidget *SettingsDialog::advancedPage()
{
    auto *page = new QWidget;
    auto *form = ::form(page);

    // Sync: the library (snippets, links, commands, favourites, aliases, notes)
    // in a folder that Syncthing, Nextcloud and the like keep in step.
    form->addRow(heading(tr("Sync"), true));
    auto *syncPath = new PathLabel(page);
    auto *chooseSync = new QPushButton(QIcon::fromTheme(QStringLiteral("folder-sync")), tr("Choose Folder…"), page);
    auto *stopSync = new QPushButton(tr("Stop Syncing"), page);
    auto showSync = [this, syncPath, stopSync] {
        const bool syncing = m_library->folder() != Library::defaultFolder();
        syncPath->setPath(syncing ? m_library->folder() : tr("Not syncing (kept in %1)").arg(Library::defaultFolder()));
        stopSync->setVisible(syncing);
    };
    connect(chooseSync, &QPushButton::clicked, this, [this, showSync] {
        const QString folder = QFileDialog::getExistingDirectory(this, tr("Folder to keep Lumen's library in"), QDir::homePath());
        if (!folder.isEmpty()) {
            m_library->setFolder(folder);
            showSync();
        }
    });
    connect(stopSync, &QPushButton::clicked, this, [this, showSync] {
        m_library->setFolder({});
        showSync();
    });
    showSync();
    auto *syncRow = new QHBoxLayout;
    syncRow->setSpacing(8);
    syncRow->addWidget(syncPath, 1);
    syncRow->addWidget(chooseSync);
    syncRow->addWidget(stopSync);
    form->addRow(tr("Library folder:"), syncRow);
    form->addRow(QString(), note(tr("Snippets, quick links, commands, favourites, aliases and notes are kept there, so a folder "
                                    "synced by Syncthing, Resilio or Nextcloud shares them between computers. "
                                    "Clipboard history stays on this computer.")));

    // Fallbacks: commands offered for any search, below the other results.
    form->addRow(heading(tr("Fallback Commands")));
    auto *fallbacks = new QListWidget(page);
    fallbacks->setMaximumHeight(130);
    auto *choices = new QComboBox(page);
    auto *addFallback = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), tr("Add"), page);
    auto *removeFallback = new QPushButton(QIcon::fromTheme(QStringLiteral("list-remove")), tr("Remove"), page);
    auto *up = new QPushButton(QIcon::fromTheme(QStringLiteral("go-up")), QString(), page);
    auto *down = new QPushButton(QIcon::fromTheme(QStringLiteral("go-down")), QString(), page);
    up->setToolTip(tr("Move Up"));
    down->setToolTip(tr("Move Down"));
    auto fillFallbacks = [this, fallbacks, choices] {
        QHash<QString, Item> byId;
        for (const Item &item : m_launcher->fallbackChoices())
            byId.insert(item.id, item);
        fallbacks->clear();
        for (const QString &id : m_library->fallbacks()) {
            auto *row = new QListWidgetItem(byId.value(id).icon, byId.contains(id) ? byId.value(id).title : id + tr(" (not available)"));
            row->setData(Qt::UserRole, id);
            fallbacks->addItem(row);
        }
        choices->clear();
        for (const Item &item : m_launcher->fallbackChoices())
            if (!m_library->fallbacks().contains(item.id))
                choices->addItem(item.icon, item.title, item.id);
    };
    auto move = [this, fallbacks, fillFallbacks](int delta) {
        QStringList ids = m_library->fallbacks();
        const int row = fallbacks->currentRow();
        if (row < 0 || row + delta < 0 || row + delta >= ids.size())
            return;
        ids.move(row, row + delta);
        m_library->setFallbacks(ids);
        fillFallbacks();
        fallbacks->setCurrentRow(row + delta);
    };
    connect(addFallback, &QPushButton::clicked, this, [this, choices, fillFallbacks] {
        if (choices->currentIndex() >= 0)
            m_library->setFallbacks(m_library->fallbacks() << choices->currentData().toString());
        fillFallbacks();
    });
    connect(removeFallback, &QPushButton::clicked, this, [this, fallbacks, fillFallbacks] {
        if (const QListWidgetItem *row = fallbacks->currentItem()) {
            QStringList ids = m_library->fallbacks();
            ids.removeAll(row->data(Qt::UserRole).toString());
            m_library->setFallbacks(ids);
            fillFallbacks();
        }
    });
    connect(up, &QPushButton::clicked, this, [move] { move(-1); });
    connect(down, &QPushButton::clicked, this, [move] { move(1); });
    fillFallbacks();
    auto *fallbackButtons = new QHBoxLayout;
    fallbackButtons->setSpacing(8);
    fallbackButtons->addWidget(choices, 1);
    fallbackButtons->addWidget(addFallback);
    fallbackButtons->addWidget(removeFallback);
    fallbackButtons->addWidget(up);
    fallbackButtons->addWidget(down);
    form->addRow(tr("Offer for every search:"), fallbacks);
    form->addRow(QString(), fallbackButtons);
    form->addRow(QString(), note(tr("Shown below the results as “Use … with”. Quick links, commands, script commands and "
                                    "extensions that take text can be added; Ctrl+K on one also offers “Use as Fallback”.")));


    // Expansion in any app (through lumen-expand-helper).
    KConfigGroup expansion = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("Expansion"));
    auto *expand = new QCheckBox(tr("Expand keywords typed in any app, after"), page);
    expand->setChecked(expansion.readEntry("Enabled", true));
    auto *trigger = new QLineEdit(Expansion::trigger(), page);
    trigger->setMaxLength(3);
    trigger->setFixedWidth(trigger->fontMetrics().horizontalAdvance(QStringLiteral("MMMM")) + 16);
    trigger->setAlignment(Qt::AlignCenter);
    QLabel *status = note({});
    Expansion *client = m_launcher->expansion();
    auto showStatus = [client, status, trigger] {
        status->setText(client->isConnected()
                            ? tr("Type %1 and a snippet's keyword anywhere, e.g. %1addr.").arg(trigger->text())
                            : tr("Needs the expansion helper: run sudo helper/install-helper.sh in Lumen's source folder."));
    };
    auto saveExpansion = [client, expand, trigger, showStatus] {
        KConfigGroup g = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("Expansion"));
        g.writeEntry("Enabled", expand->isChecked());
        g.writeEntry("Trigger", trigger->text().isEmpty() ? QStringLiteral(";") : trigger->text());
        g.sync();
        client->sendKeywords();
        showStatus();
    };
    connect(expand, &QCheckBox::toggled, this, saveExpansion);
    connect(trigger, &QLineEdit::editingFinished, this, saveExpansion);
    connect(client, &Expansion::connectionChanged, this, showStatus);
    showStatus();
    auto *expandRow = new QHBoxLayout;
    expandRow->setSpacing(8);
    expandRow->addWidget(expand);
    expandRow->addWidget(trigger);
    expandRow->addStretch();
    form->addRow(heading(tr("Snippet Expansion")));
    form->addRow(QString(), expandRow);
    form->addRow(QString(), status);


    // Raycast script commands: folders of scripts with @raycast metadata.
    form->addRow(heading(tr("Raycast Script Commands")));
    auto *scriptFolders = new QListWidget(page);
    scriptFolders->setMaximumHeight(90);
    scriptFolders->addItems(ScriptCommandSource::folders());
    auto *addFolder = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), tr("Add Folder…"), page);
    auto *removeFolder = new QPushButton(QIcon::fromTheme(QStringLiteral("list-remove")), tr("Remove"), page);
    auto saveFolders = [scriptFolders] {
        QStringList folders;
        for (int i = 0; i < scriptFolders->count(); ++i)
            folders << scriptFolders->item(i)->text();
        ScriptCommandSource::setFolders(folders);
    };
    connect(addFolder, &QPushButton::clicked, this, [this, scriptFolders, saveFolders] {
        const QString folder = QFileDialog::getExistingDirectory(this, tr("Folder with script commands"), QDir::homePath());
        if (!folder.isEmpty() && scriptFolders->findItems(folder, Qt::MatchExactly).isEmpty()) {
            scriptFolders->addItem(folder);
            saveFolders();
        }
    });
    connect(removeFolder, &QPushButton::clicked, this, [scriptFolders, saveFolders] {
        delete scriptFolders->currentItem();
        saveFolders();
    });
    auto *folderButtons = new QHBoxLayout;
    folderButtons->setSpacing(8);
    folderButtons->addWidget(addFolder);
    folderButtons->addWidget(removeFolder);
    folderButtons->addStretch();
    form->addRow(tr("Folders:"), scriptFolders);
    form->addRow(QString(), folderButtons);
    form->addRow(QString(), note(tr("Scripts written for Raycast run as they are: copy them from github.com/raycast/script-commands "
                              "into one of these folders (files named *.template.* are skipped). They are listed under "
                                    "Extensions → Script Commands.")));

    m_calendarSection = heading(tr("Calendars"));
    form->addRow(m_calendarSection);
    auto *feeds = new QPlainTextEdit(page);
    feeds->setPlaceholderText(tr("One per line: https://…/basic.ics, webcal://…, or ~/calendar.ics"));
    feeds->setPlainText(CalendarSource::feeds().join(u'\n'));
    feeds->setFixedHeight(feeds->fontMetrics().lineSpacing() * 4 + 16);
    connect(feeds, &QPlainTextEdit::textChanged, this, [feeds] {
        QStringList list;
        for (const QString &line : feeds->toPlainText().split(u'\n')) {
            QString feed = line.trimmed();
            if (feed.startsWith(u'~'))
                feed = QDir::homePath() + feed.mid(1);
            if (!feed.isEmpty())
                list << feed;
        }
        CalendarSource::setFeeds(list);
    });
    form->addRow(tr("Feeds:"), feeds);
    form->addRow(QString(), note(tr("Google Calendar: Settings → your calendar → “Secret address in iCal format”. "
                                    "Outlook: Settings → Calendar → Shared calendars → Publish a calendar → ICS. "
                                    "Type “agenda” in Lumen to see what is coming up; the next meeting leads the start screen.")));

    form->addRow(heading(tr("Weather")));
    KConfigGroup weather = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("Weather"));
    auto *place = new QLineEdit(weather.readEntry("Location"), page);
    place->setPlaceholderText(WeatherSource::defaultPlace());
    auto *units = new QComboBox(page);
    units->addItem(tr("As the system language suggests"), QStringLiteral("auto"));
    units->addItem(tr("Metric (°C, km/h)"), QStringLiteral("metric"));
    units->addItem(tr("Imperial (°F, mph)"), QStringLiteral("imperial"));
    units->setCurrentIndex(units->findData(weather.readEntry("Units", QStringLiteral("auto"))));
    auto saveWeather = [place, units] {
        KConfigGroup g = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("Weather"));
        g.writeEntry("Location", place->text().trimmed());
        g.writeEntry("Units", units->currentData().toString());
        g.sync();
    };
    connect(place, &QLineEdit::editingFinished, this, saveWeather);
    connect(units, &QComboBox::currentIndexChanged, this, saveWeather);
    form->addRow(tr("Location:"), place);
    form->addRow(tr("Units:"), units);
    form->addRow(QString(), note(tr("Forecasts come from Open-Meteo (open-meteo.com), free and without an account. "
                                    "Type “weather” for the location above, or “weather tokyo” for anywhere else.")));

    auto focusConfig = [] { return KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("Focus")); };

    WallpaperSettings::addTo(form, page);

    m_focusSection = heading(tr("Focus Sessions"));
    form->addRow(m_focusSection);
    auto *minutes = new QSpinBox(page);
    minutes->setRange(5, 240);
    minutes->setSingleStep(5);
    minutes->setSuffix(tr(" minutes"));
    minutes->setValue(FocusMode::defaultMinutes());
    connect(minutes, &QSpinBox::valueChanged, this, [focusConfig](int value) {
        KConfigGroup g = focusConfig();
        g.writeEntry("Minutes", value);
        g.sync();
    });
    form->addRow(tr("Usual length:"), minutes);
    auto *dnd = new QCheckBox(tr("Hold notifications back (Do Not Disturb)"), page);
    dnd->setChecked(FocusMode::doNotDisturb());
    connect(dnd, &QCheckBox::toggled, this, [focusConfig](bool on) {
        KConfigGroup g = focusConfig();
        g.writeEntry("DoNotDisturb", on);
        g.sync();
    });
    form->addRow(QString(), dnd);

    form->addRow(heading(tr("Distractions")));
    auto *apps = new QListWidget(page);
    apps->setMaximumHeight(120);
    auto *appChoice = new QComboBox(page);
    const KService::List installed = KApplicationTrader::query([](const KService::Ptr &s) { return !s->noDisplay(); });
    QHash<QString, KService::Ptr> byId;
    for (const KService::Ptr &s : installed)
        byId.insert(s->desktopEntryName(), s);
    auto row = [byId](const QString &id) {
        const KService::Ptr s = byId.value(id.toLower());
        auto *item = new QListWidgetItem(s ? QIcon::fromTheme(s->icon()) : QIcon::fromTheme(QStringLiteral("application-x-executable")), s ? s->name() : id);
        item->setData(Qt::UserRole, id);
        return item;
    };
    for (const QString &id : FocusMode::blockedApps())
        if (byId.contains(id.toLower()))
            apps->addItem(row(id));
    KService::List sorted = installed;
    std::sort(sorted.begin(), sorted.end(), [](const KService::Ptr &a, const KService::Ptr &b) { return a->name().localeAwareCompare(b->name()) < 0; });
    for (const KService::Ptr &s : sorted)
        appChoice->addItem(QIcon::fromTheme(s->icon()), s->name(), s->desktopEntryName());
    // The list shows installed apps only; saving it drops defaults that are not installed.
    auto saveApps = [apps, focusConfig] {
        QStringList ids;
        for (int i = 0; i < apps->count(); ++i)
            ids << apps->item(i)->data(Qt::UserRole).toString();
        KConfigGroup g = focusConfig();
        g.writeEntry("Apps", ids);
        g.sync();
    };
    auto *addApp = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), tr("Add"), page);
    auto *removeApp = new QPushButton(QIcon::fromTheme(QStringLiteral("list-remove")), tr("Remove"), page);
    connect(addApp, &QPushButton::clicked, this, [apps, appChoice, row, saveApps] {
        const QString id = appChoice->currentData().toString();
        for (int i = 0; i < apps->count(); ++i)
            if (apps->item(i)->data(Qt::UserRole).toString() == id)
                return;
        apps->addItem(row(id));
        saveApps();
    });
    connect(removeApp, &QPushButton::clicked, this, [apps, saveApps] {
        delete apps->currentItem();
        saveApps();
    });
    auto *appButtons = new QHBoxLayout;
    appButtons->setSpacing(8);
    appButtons->addWidget(appChoice, 1);
    appButtons->addWidget(addApp);
    appButtons->addWidget(removeApp);
    form->addRow(tr("Apps:"), apps);
    form->addRow(QString(), appButtons);

    auto *sites = new QPlainTextEdit(page);
    sites->setPlaceholderText(tr("One per line: youtube.com"));
    sites->setPlainText(FocusMode::blockedSites().join(u'\n'));
    sites->setFixedHeight(sites->fontMetrics().lineSpacing() * 5 + 16);
    connect(sites, &QPlainTextEdit::textChanged, this, [sites, focusConfig] {
        QStringList list;
        for (const QString &line : sites->toPlainText().split(u'\n'))
            if (!line.trimmed().isEmpty())
                list << line.trimmed();
        KConfigGroup g = focusConfig();
        g.writeEntry("Sites", list);
        g.sync();
    });
    form->addRow(tr("Websites:"), sites);
    form->addRow(QString(), note(tr("During a session these apps' windows are minimized whenever they come up, and so are "
                                    "browser windows showing these sites (recognized by name in the window title, e.g. "
                                    "“YouTube”). Type “focus” in Lumen to start one; changes apply to the next session.")));
    return page;
}

// ----------------------------------------------------------------- about

QWidget *SettingsDialog::aboutPage()
{
    auto *page = new QWidget;
    auto *icon = new QLabel(page);
    icon->setPixmap(windowIcon().pixmap(QSize(64, 64), devicePixelRatioF()));
    icon->setAlignment(Qt::AlignHCenter);
    auto *name = new QLabel(tr("Lumen"), page);
    name->setObjectName(QStringLiteral("aboutName"));
    name->setFont(Chrome::scaledFont(name->font(), 1.9, QFont::DemiBold));
    name->setAlignment(Qt::AlignHCenter);
    // The version is the CMake project's when the application does not say.
    const QString version = QCoreApplication::applicationVersion().isEmpty() ? QStringLiteral("0.1") : QCoreApplication::applicationVersion();
    auto *versionLabel = new MutedLabel(tr("Version %1").arg(version), page);
    versionLabel->setObjectName(QStringLiteral("aboutVersion"));
    versionLabel->setAlignment(Qt::AlignHCenter);
    auto *what = new QLabel(tr("A fast, keyboard-driven launcher for KDE Plasma."), page);
    what->setAlignment(Qt::AlignHCenter);

    auto hint = [page](const QString &text) {
        QLabel *label = note(text);
        label->setParent(page);
        label->setAlignment(Qt::AlignHCenter);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        return label;
    };
    auto *openExtensions = new QPushButton(QIcon::fromTheme(QStringLiteral("folder-open")), tr("Open Extensions Folder"), page);
    connect(openExtensions, &QPushButton::clicked, this, [] {
        (new KIO::OpenUrlJob(QUrl::fromLocalFile(ScriptSource::extensionsFolder())))->start();
    });
    auto *openLibrary = new QPushButton(QIcon::fromTheme(QStringLiteral("folder-open")), tr("Open Library Folder"), page);
    connect(openLibrary, &QPushButton::clicked, this, [this] { (new KIO::OpenUrlJob(QUrl::fromLocalFile(m_library->folder())))->start(); });
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addStretch();
    buttons->addWidget(openExtensions);
    buttons->addWidget(openLibrary);
    buttons->addStretch();

    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(SettingsUi::PageMargin, 0, SettingsUi::PageMargin, SettingsUi::PageMargin);
    layout->setSpacing(6);
    layout->addStretch(2);
    layout->addWidget(icon);
    layout->addSpacing(6);
    layout->addWidget(name);
    layout->addWidget(versionLabel);
    layout->addSpacing(8);
    layout->addWidget(what);
    layout->addSpacing(14);
    layout->addWidget(hint(tr("Ctrl+, opens these settings from the launcher. Ctrl+K lists what can be done with a result.")));
    layout->addWidget(hint(tr("Lumen's shortcuts are also under System Settings → Keyboard → Shortcuts → Lumen.")));
    layout->addWidget(hint(tr("Everything it does, and how to write an extension, is described in README.md in its source folder.")));
    layout->addSpacing(14);
    layout->addLayout(buttons);
    layout->addStretch(3);
    return page;
}
