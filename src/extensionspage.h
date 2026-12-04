#pragma once

#include "library.h"

#include <KService>

#include <QAbstractItemModel>
#include <QHash>
#include <QIcon>
#include <QKeySequence>
#include <QWidget>

class AppHotkeys;
class ChipBar;
class ExtensionsTree;
class KKeySequenceWidget;
class Launcher;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QMenu;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QTimer;
class QTreeView;

// Everything Lumen can bring up, as the rows of the Extensions table: its
// own commands, the window layouts, the installed apps, the library's
// quick links, snippets and shell commands, script commands and extensions,
// each under a group row. A row's id is the id its result has in the
// launcher's search, which is how an alias, a hotkey or "disabled" find it.
//
// The Alias, Hotkey and Enabled columns are edited through setData(); what
// cannot be done (an alias another result has, keys something else uses) is
// announced with refused() and leaves the old value.
class ExtensionsModel : public QAbstractItemModel
{
    Q_OBJECT
public:
    enum Column { NameColumn, TypeColumn, AliasColumn, HotkeyColumn, EnabledColumn, ColumnCount };
    enum Group { Lumen, WindowManagement, Applications, QuickLinks, Snippets, Commands, ScriptCommands, Extensions, GroupCount };
    enum Role {
        IdRole = Qt::UserRole + 1, // the result id; "group:<number>" for a group row
        SubtitleRole,              // muted text after the name
        GroupRole,                 // the Group a row is, or belongs to
        IsGroupRole,
        DescriptionRole,           // what it is, for the details pane
    };

    struct Entry {
        QString id;
        QString title;
        QString subtitle;    // after the name in the table
        QString description; // in the details pane
        QString type;
        QIcon icon;
        KService::Ptr app; // set for an installed app
    };

    ExtensionsModel(Launcher *launcher, QObject *parent = nullptr);

    // Lists everything, the installed apps, scripts and extensions included.
    // That takes a moment (every desktop entry; each extension is asked to
    // describe itself), so it is done once, when the page is first shown.
    void populate();
    bool isPopulated() const { return m_populated; }
    // The library's groups again, and every row's alias, hotkey and state.
    void refresh();

    QModelIndex groupIndex(Group group) const;
    QModelIndex indexForId(const QString &id) const; // column 0, invalid when not listed
    const Entry *entryFor(const QString &id) const;
    static QString groupId(Group group);
    QString groupTitle(Group group) const;
    QString groupDescription(Group group) const;

    QString alias(const QString &id) const { return m_aliases.value(id); }
    QKeySequence hotkey(const QString &id) const { return m_hotkeys.value(id); }
    bool isEnabled(const QString &id) const;
    // Empty text or keys remove. On failure *message says why.
    bool setAlias(const QString &id, const QString &alias, QString *message);
    bool setHotkey(const QString &id, const QKeySequence &keys, QString *message);
    void setEnabled(const QString &id, bool enabled);
    // An entry was renamed, which changed its id: its alias, hotkey and
    // disabled state follow it. Or it was removed: they go with it.
    void moveIdentity(const QString &oldId, const QString &newId, const QString &newTitle);
    void forget(const QString &id);

    QModelIndex index(int row, int column, const QModelIndex &parent = {}) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

Q_SIGNALS:
    void refused(const QModelIndex &index, const QString &message);

private:
    const Entry *entryAt(const QModelIndex &index) const;
    QList<Entry> libraryEntries(Group group) const;
    void replaceGroup(Group group, const QList<Entry> &entries);
    void readState();
    void announceState();

    Launcher *m_launcher;
    Library *m_library;
    AppHotkeys *m_appHotkeys;
    QList<Entry> m_groups[GroupCount];
    QHash<QString, QString> m_aliases;      // by id
    QHash<QString, QKeySequence> m_hotkeys; // by id
    bool m_populated = false;
};

// Settings → Extensions: a search field, filter chips and a "+" menu over
// the table of everything (see ExtensionsModel), and beside it the details
// of the selected row, where quick links, snippets and shell commands are
// edited. Every change is saved at once.
//
// For tests, the parts are named: "extensionsTree", "extensionsSearch",
// "extensionsChips", "extensionsAdd", "extensionsMessage", and in the
// details pane "detailName", "detailKeyword", "detailUrl", "detailOpenWith",
// "detailCommand", "detailOutput", "detailText", "detailAlias",
// "detailHotkey", "detailEnabled", "detailAdd", "detailReadyMade",
// "detailRemove".
class ExtensionsPage : public QWidget
{
    Q_OBJECT
public:
    // The chips, in their order.
    enum Filter { All, CommandsFilter, ScriptsFilter, AppsFilter, QuickLinksFilter, ExtensionsFilter };

    explicit ExtensionsPage(Launcher *launcher, QWidget *parent = nullptr);

    ExtensionsModel *model() const { return m_model; }
    QTreeView *tree() const;
    // Fills the table the first time (see ExtensionsModel::populate()).
    void populate();
    // Opens a group and selects its row; addNew adds an entry to it (a
    // quick link, snippet or shell command), selects that and puts the
    // cursor in its name.
    void showGroup(ExtensionsModel::Group group, bool addNew);
    void select(const QString &id);
    QString currentId() const { return m_currentId; }
    void setFilter(Filter filter);
    void setSearchText(const QString &text);
    // The rows shown under a group with the search and chip applied.
    int visibleRows(ExtensionsModel::Group group) const;
    bool isGroupVisible(ExtensionsModel::Group group) const;

protected:
    void showEvent(QShowEvent *event) override;
    bool event(QEvent *event) override;

private:
    QWidget *buildPane();
    void applyFilter();
    void libraryChanged();
    void currentRowChanged();
    void showDetails(const QString &id); // loads the pane for a row
    void syncDetails();                  // after a change elsewhere: fields not being typed in
    void loadFields(bool keepTyping);
    void addEntry(ExtensionsModel::Group group);
    void removeCurrent();
    void renameCurrent();
    void saveFields();
    void showMessage(const QString &message);
    QString uniqueName(ExtensionsModel::Group group, const QString &base) const;
    static ExtensionsModel::Group groupOfId(const QString &id);

    Launcher *m_launcher;
    Library *m_library;
    ExtensionsModel *m_model;
    ExtensionsTree *m_tree;
    QLineEdit *m_search;
    ChipBar *m_chips;
    QMenu *m_addMenu;
    QLabel *m_message;
    QTimer *m_messageTimer;

    QString m_currentId;   // the selected row, kept across refreshes and renames
    QString m_shownId;     // what the pane shows
    QString m_selectAfterChange; // the row an edit made here wants selected once the library has changed
    bool m_restoring = false; // the selection is being put back after a refresh
    bool m_loading = false;   // the pane's fields are being filled, not edited
    bool m_searching = false;
    QList<bool> m_expandedBeforeSearch;

    // The details pane.
    QScrollArea *m_pane = nullptr;
    QLabel *m_icon = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_type = nullptr;
    QLabel *m_description = nullptr;
    QWidget *m_groupPart = nullptr;
    QPushButton *m_add = nullptr;
    QPushButton *m_readyMade = nullptr;
    QWidget *m_namePart = nullptr;
    QLineEdit *m_name = nullptr;
    QLineEdit *m_keyword = nullptr;
    QWidget *m_linkPart = nullptr;
    QLineEdit *m_url = nullptr;
    QComboBox *m_openWith = nullptr;
    QWidget *m_commandPart = nullptr;
    QLineEdit *m_command = nullptr;
    QComboBox *m_output = nullptr;
    QWidget *m_snippetPart = nullptr;
    QPlainTextEdit *m_text = nullptr;
    QWidget *m_statePart = nullptr;
    QLineEdit *m_alias = nullptr;
    KKeySequenceWidget *m_hotkey = nullptr;
    QCheckBox *m_enabled = nullptr;
    QLabel *m_idLabel = nullptr;
    QPushButton *m_remove = nullptr;
    QLabel *m_empty = nullptr;
    QWidget *m_details = nullptr;
};
