#include "extensionspage.h"
#include "apphotkeys.h"
#include "launcher.h"
#include "plural.h"
#include "resultview.h"
#include "scriptcommands.h"
#include "scriptsource.h"
#include "settingswidgets.h"
#include "style.h"

#include <chrome.h>

#include <KApplicationTrader>
#include <KIO/OpenUrlJob>
#include <KKeySequenceWidget>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolTip>
#include <QTreeView>
#include <QVBoxLayout>

namespace
{
constexpr int RowHeight = 32;
constexpr int RowInset = 8;   // the row's band to the table's edge
constexpr int RowRadius = 7;
constexpr int CellPad = 8;    // a cell's text to its column's edge
constexpr int RowIcon = 18;
constexpr int CheckSize = 16;
constexpr int Indent = 24;    // the chevron's slot, and a child row's step
constexpr int PaneWidth = 300;
constexpr int PaneIcon = 40;

const QLatin1String GroupPrefix("group:");

bool isLibraryGroup(ExtensionsModel::Group group)
{
    return group == ExtensionsModel::QuickLinks || group == ExtensionsModel::Snippets || group == ExtensionsModel::Commands;
}

// The id prefix of a library group's entries.
QString prefixOf(ExtensionsModel::Group group)
{
    switch (group) {
    case ExtensionsModel::QuickLinks:
        return QStringLiteral("link:");
    case ExtensionsModel::Snippets:
        return QStringLiteral("snippet:");
    case ExtensionsModel::Commands:
        return QStringLiteral("cmd:");
    default:
        return {};
    }
}

} // namespace

// ------------------------------------------------------------------ model

ExtensionsModel::ExtensionsModel(Launcher *launcher, QObject *parent)
    : QAbstractItemModel(parent)
    , m_launcher(launcher)
    , m_library(launcher->library())
    , m_appHotkeys(launcher->appHotkeys())
{
}

QString ExtensionsModel::groupId(Group group)
{
    return GroupPrefix + QString::number(int(group));
}

QString ExtensionsModel::groupTitle(Group group) const
{
    switch (group) {
    case Lumen:
        return tr("Lumen");
    case WindowManagement:
        return tr("Window Management");
    case Applications:
        return tr("Applications");
    case QuickLinks:
        return tr("Quick Links");
    case Snippets:
        return tr("Snippets");
    case Commands:
        return tr("Commands");
    case ScriptCommands:
        return tr("Script Commands");
    case Extensions:
        return tr("Extensions");
    case GroupCount:
        break;
    }
    return {};
}

QString ExtensionsModel::groupDescription(Group group) const
{
    switch (group) {
    case Lumen:
        return tr("Lumen's own commands: clipboard history, file search, emoji, notes and the rest.");
    case WindowManagement:
        return tr("Layouts for the window in front: halves, thirds, corners, maximize, the next screen.");
    case Applications:
        return tr("The apps installed on this computer. Give one a hotkey to bring it up from anywhere.");
    case QuickLinks:
        return tr("Websites and folders opened by name or keyword. Put {query} in a URL to search with it: "
                  "with keyword “gh”, typing “gh qt layer shell” searches GitHub.");
    case Snippets:
        return tr("Text you type often, pasted by name or keyword, with placeholders for the date, "
                  "the clipboard and values asked for when it is used.");
    case Commands:
        return tr("Your own shell commands. Put {query} in one to give it the text typed after its keyword; "
                  "the output can be shown, copied, pasted or listed as results.");
    case ScriptCommands:
        return tr("Scripts with Raycast's script command comments, found in the folders listed under Advanced.");
    case Extensions:
        return tr("Programs in the extensions folder, each with results of its own. See README.md for the format.");
    case GroupCount:
        break;
    }
    return {};
}

QList<ExtensionsModel::Entry> ExtensionsModel::libraryEntries(Group group) const
{
    QList<Entry> entries;
    if (group == QuickLinks) {
        const QIcon icon = QIcon::fromTheme(QStringLiteral("internet-web-browser"));
        for (const Library::QuickLink &link : m_library->quickLinks())
            entries << Entry{QStringLiteral("link:") + link.name, link.name, link.keyword, link.target, tr("Quick Link"), icon, {}};
    } else if (group == Snippets) {
        const QIcon icon = QIcon::fromTheme(QStringLiteral("insert-text"));
        for (const Library::Snippet &snippet : m_library->snippets())
            entries << Entry{QStringLiteral("snippet:") + snippet.name, snippet.name, snippet.keyword,
                             snippet.text.section(u'\n', 0, 0).left(120), tr("Snippet"), icon, {}};
    } else if (group == Commands) {
        const QIcon icon = QIcon::fromTheme(QStringLiteral("utilities-terminal"));
        for (const Library::Command &command : m_library->commands())
            entries << Entry{QStringLiteral("cmd:") + command.name, command.name, command.keyword, command.command, tr("Command"), icon, {}};
    }
    return entries;
}

void ExtensionsModel::populate()
{
    beginResetModel();
    for (QList<Entry> &group : m_groups)
        group.clear();

    for (const Item &item : m_launcher->commandItems()) {
        const bool layout = item.id.startsWith(QLatin1String("lumen:window-"));
        // A layout's subtitle only repeats its group's name.
        m_groups[layout ? WindowManagement : Lumen] << Entry{item.id, item.title, layout ? QString() : item.subtitle, item.subtitle,
                                                             tr("Command"), item.icon, {}};
    }

    KService::List apps = KApplicationTrader::query([](const KService::Ptr &s) { return !s->noDisplay(); });
    std::sort(apps.begin(), apps.end(), [](const KService::Ptr &a, const KService::Ptr &b) { return a->name().localeAwareCompare(b->name()) < 0; });
    QSet<QString> seen;
    for (const KService::Ptr &app : std::as_const(apps)) {
        if (seen.contains(app->storageId()))
            continue;
        seen.insert(app->storageId());
        m_groups[Applications] << Entry{QStringLiteral("app:") + app->storageId(), app->name(), app->genericName(),
                                        app->comment().isEmpty() ? app->genericName() : app->comment(), tr("Application"),
                                        QIcon::fromTheme(app->icon(), QIcon::fromTheme(QStringLiteral("application-x-executable"))), app};
    }

    const bool dark = Chrome::isDark(QApplication::palette());
    for (const ScriptCommand &c : ScriptCommandSource::listCommands())
        m_groups[ScriptCommands] << Entry{QStringLiteral("script:") + c.path, c.title, c.packageName, c.description, tr("Script"),
                                          ScriptSource::iconFrom(dark && !c.iconDark.isEmpty() ? c.iconDark : c.icon,
                                                                 QStringLiteral("application-x-shellscript"), QFileInfo(c.path).absolutePath()),
                                          {}};
    for (const ScriptSource::Extension &e : ScriptSource::listExtensions())
        m_groups[Extensions] << Entry{QStringLiteral("ext:") + e.name, e.name, e.keyword, e.description, tr("Extension"),
                                      ScriptSource::iconFrom(e.icon, QStringLiteral("plugins"), QFileInfo(e.path).path()), {}};

    for (Group group : {QuickLinks, Snippets, Commands})
        m_groups[group] = libraryEntries(group);
    readState();
    m_populated = true;
    endResetModel();
}

void ExtensionsModel::refresh()
{
    for (Group group : {QuickLinks, Snippets, Commands})
        replaceGroup(group, libraryEntries(group));
    readState();
    announceState();
}

// Rows that are still the same entries stay (with the selection and any
// editor on them); only a group whose entries came, went or were renamed is
// listed anew.
void ExtensionsModel::replaceGroup(Group group, const QList<Entry> &entries)
{
    QList<Entry> &current = m_groups[group];
    const bool same = current.size() == entries.size()
        && std::equal(current.cbegin(), current.cend(), entries.cbegin(), [](const Entry &a, const Entry &b) { return a.id == b.id; });
    if (same) {
        current = entries;
        return;
    }
    const QModelIndex parent = groupIndex(group);
    if (!current.isEmpty()) {
        beginRemoveRows(parent, 0, current.size() - 1);
        current.clear();
        endRemoveRows();
    }
    if (!entries.isEmpty()) {
        beginInsertRows(parent, 0, entries.size() - 1);
        current = entries;
        endInsertRows();
    }
}

void ExtensionsModel::readState()
{
    m_aliases.clear();
    for (const Library::Alias &alias : m_library->aliases())
        m_aliases.insert(alias.id, alias.alias);
    m_hotkeys.clear();
    for (const QString &storageId : m_appHotkeys->apps())
        if (const QKeySequence keys = m_appHotkeys->keysFor(storageId); !keys.isEmpty())
            m_hotkeys.insert(QStringLiteral("app:") + storageId, keys);
    for (const QString &id : m_appHotkeys->commands())
        if (const QKeySequence keys = m_appHotkeys->commandKeys(id); !keys.isEmpty())
            m_hotkeys.insert(id, keys);
}

void ExtensionsModel::announceState()
{
    Q_EMIT dataChanged(index(0, 0), index(GroupCount - 1, ColumnCount - 1));
    for (int group = 0; group < GroupCount; ++group) {
        const QModelIndex parent = groupIndex(Group(group));
        if (const int rows = m_groups[group].size())
            Q_EMIT dataChanged(index(0, 0, parent), index(rows - 1, ColumnCount - 1, parent));
    }
}

QModelIndex ExtensionsModel::groupIndex(Group group) const
{
    return index(int(group), 0);
}

QModelIndex ExtensionsModel::indexForId(const QString &id) const
{
    if (id.isEmpty())
        return {};
    if (id.startsWith(GroupPrefix)) {
        const int group = id.mid(GroupPrefix.size()).toInt();
        return group >= 0 && group < GroupCount ? groupIndex(Group(group)) : QModelIndex();
    }
    for (int group = 0; group < GroupCount; ++group)
        for (int row = 0; row < m_groups[group].size(); ++row)
            if (m_groups[group].at(row).id == id)
                return index(row, 0, groupIndex(Group(group)));
    return {};
}

const ExtensionsModel::Entry *ExtensionsModel::entryFor(const QString &id) const
{
    return id.startsWith(GroupPrefix) ? nullptr : entryAt(indexForId(id));
}

// A group row has no internal id; its children carry the group's number + 1.
const ExtensionsModel::Entry *ExtensionsModel::entryAt(const QModelIndex &index) const
{
    if (!index.isValid() || index.internalId() == 0)
        return nullptr;
    const QList<Entry> &group = m_groups[index.internalId() - 1];
    return index.row() < group.size() ? &group.at(index.row()) : nullptr;
}

QModelIndex ExtensionsModel::index(int row, int column, const QModelIndex &parent) const
{
    if (row < 0 || column < 0 || column >= ColumnCount)
        return {};
    if (!parent.isValid())
        return row < GroupCount ? createIndex(row, column, quintptr(0)) : QModelIndex();
    if (parent.internalId() != 0 || row >= m_groups[parent.row()].size())
        return {};
    return createIndex(row, column, quintptr(parent.row() + 1));
}

QModelIndex ExtensionsModel::parent(const QModelIndex &child) const
{
    if (!child.isValid() || child.internalId() == 0)
        return {};
    return createIndex(int(child.internalId()) - 1, 0, quintptr(0));
}

int ExtensionsModel::rowCount(const QModelIndex &parent) const
{
    if (!parent.isValid())
        return GroupCount;
    if (parent.internalId() != 0 || parent.column() != 0)
        return 0;
    return m_groups[parent.row()].size();
}

int ExtensionsModel::columnCount(const QModelIndex &) const
{
    return ColumnCount;
}

bool ExtensionsModel::isEnabled(const QString &id) const
{
    return !m_library->isDisabled(id);
}

QVariant ExtensionsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};
    const Entry *entry = entryAt(index);
    const Group group = Group(entry ? int(index.internalId()) - 1 : index.row());
    if (role == GroupRole)
        return int(group);
    if (role == IsGroupRole)
        return entry == nullptr;
    if (role == IdRole)
        return entry ? entry->id : groupId(group);

    if (!entry) {
        switch (role) {
        case Qt::DisplayRole:
            if (index.column() == NameColumn)
                return groupTitle(group);
            if (index.column() == TypeColumn)
                return tr("Group");
            if (index.column() == AliasColumn || index.column() == HotkeyColumn)
                return QStringLiteral("--");
            return {};
        case Qt::DecorationRole:
            if (index.column() != NameColumn)
                return {};
            switch (group) {
            case Lumen:
                return QIcon::fromTheme(QStringLiteral("search"));
            case WindowManagement:
                return QIcon::fromTheme(QStringLiteral("window"));
            case Applications:
                return QIcon::fromTheme(QStringLiteral("applications-other"));
            case QuickLinks:
                return QIcon::fromTheme(QStringLiteral("bookmarks"));
            case Snippets:
                return QIcon::fromTheme(QStringLiteral("insert-text"));
            case Commands:
                return QIcon::fromTheme(QStringLiteral("utilities-terminal"));
            case ScriptCommands:
                return QIcon::fromTheme(QStringLiteral("application-x-shellscript"));
            default:
                return QIcon::fromTheme(QStringLiteral("plugins"));
            }
        case DescriptionRole:
            return groupDescription(group);
        case Qt::CheckStateRole: {
            if (index.column() != EnabledColumn)
                return {};
            int off = 0;
            for (const Entry &child : m_groups[group])
                off += m_library->isDisabled(child.id);
            return off == 0 ? Qt::Checked : off == m_groups[group].size() ? Qt::Unchecked : Qt::PartiallyChecked;
        }
        default:
            return {};
        }
    }

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case NameColumn:
            return entry->title;
        case TypeColumn:
            return entry->type;
        case AliasColumn:
            return m_aliases.value(entry->id);
        case HotkeyColumn:
            return m_hotkeys.value(entry->id).toString(QKeySequence::NativeText);
        default:
            return {};
        }
    case Qt::EditRole:
        if (index.column() == AliasColumn)
            return m_aliases.value(entry->id);
        if (index.column() == HotkeyColumn)
            return QVariant::fromValue(m_hotkeys.value(entry->id));
        return {};
    case Qt::DecorationRole:
        return index.column() == NameColumn ? QVariant(entry->icon) : QVariant();
    case Qt::ToolTipRole:
        return index.column() == NameColumn ? entry->description : QString();
    case SubtitleRole:
        return entry->subtitle;
    case DescriptionRole:
        return entry->description;
    case Qt::CheckStateRole:
        if (index.column() == EnabledColumn)
            return m_library->isDisabled(entry->id) ? Qt::Unchecked : Qt::Checked;
        return {};
    default:
        return {};
    }
}

bool ExtensionsModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid())
        return false;
    const Entry *entry = entryAt(index);
    if (index.column() == EnabledColumn && role == Qt::CheckStateRole) {
        const bool on = value.toInt() != Qt::Unchecked;
        if (entry) {
            setEnabled(entry->id, on);
            return true;
        }
        // A group's box turns all of its rows on or off.
        QSet<QString> disabled = m_library->disabled();
        for (const Entry &child : m_groups[index.row()]) {
            if (on)
                disabled.remove(child.id);
            else
                disabled.insert(child.id);
        }
        m_library->setDisabled(disabled);
        announceState();
        return true;
    }
    if (!entry || role != Qt::EditRole)
        return false;
    QString message;
    bool done = false;
    if (index.column() == AliasColumn)
        done = setAlias(entry->id, value.toString(), &message);
    else if (index.column() == HotkeyColumn)
        done = setHotkey(entry->id, value.value<QKeySequence>(), &message);
    else
        return false;
    if (!done)
        Q_EMIT refused(index, message);
    return done;
}

bool ExtensionsModel::setAlias(const QString &id, const QString &text, QString *message)
{
    const Entry *entry = entryFor(id);
    if (!entry)
        return false;
    const QString alias = text.trimmed();
    QList<Library::Alias> aliases = m_library->aliases();
    if (!alias.isEmpty()) {
        for (const Library::Alias &other : std::as_const(aliases)) {
            if (other.id != id && other.alias.compare(alias, Qt::CaseInsensitive) == 0) {
                if (message)
                    *message = tr("“%1” is already the alias of “%2”").arg(other.alias, other.title);
                return false;
            }
        }
    }
    if (alias == m_aliases.value(id))
        return true;
    aliases.removeIf([&](const Library::Alias &a) { return a.id == id; });
    if (!alias.isEmpty())
        aliases << Library::Alias{alias, id, entry->title};
    m_library->setAliases(aliases);
    readState();
    announceState();
    return true;
}

bool ExtensionsModel::setHotkey(const QString &id, const QKeySequence &keys, QString *message)
{
    const Entry *entry = entryFor(id);
    if (!entry)
        return false;
    if (keys == m_hotkeys.value(id))
        return true;
    QString conflict;
    bool done = true;
    if (keys.isEmpty()) {
        if (entry->app)
            m_appHotkeys->remove(entry->app->storageId());
        else
            m_appHotkeys->removeCommand(id);
    } else if (entry->app) {
        done = m_appHotkeys->set(entry->app, keys, &conflict);
    } else {
        done = m_appHotkeys->setCommand(id, entry->title, keys, &conflict);
    }
    if (!done && message)
        *message = tr("Already used by “%1”").arg(conflict);
    readState();
    announceState();
    return done;
}

void ExtensionsModel::setEnabled(const QString &id, bool enabled)
{
    m_library->setDisabled(id, !enabled);
    announceState();
}

void ExtensionsModel::moveIdentity(const QString &oldId, const QString &newId, const QString &newTitle)
{
    if (const QKeySequence keys = m_appHotkeys->commandKeys(oldId); !keys.isEmpty()) {
        m_appHotkeys->removeCommand(oldId);
        m_appHotkeys->setCommand(newId, newTitle, keys, nullptr);
    }
    QList<Library::Alias> aliases = m_library->aliases();
    bool changed = false;
    for (Library::Alias &alias : aliases) {
        if (alias.id == oldId) {
            alias.id = newId;
            alias.title = newTitle;
            changed = true;
        }
    }
    if (changed)
        m_library->setAliases(aliases);
    QStringList fallbacks = m_library->fallbacks();
    if (const int at = fallbacks.indexOf(oldId); at >= 0) {
        fallbacks[at] = newId;
        m_library->setFallbacks(fallbacks);
    }
    QList<Library::Favourite> favourites = m_library->favourites();
    changed = false;
    for (Library::Favourite &favourite : favourites) {
        if (favourite.id == oldId) {
            favourite.id = newId;
            favourite.title = newTitle;
            changed = true;
        }
    }
    if (changed)
        m_library->setFavourites(favourites);
    if (m_library->isDisabled(oldId)) {
        QSet<QString> disabled = m_library->disabled();
        disabled.remove(oldId);
        disabled.insert(newId);
        m_library->setDisabled(disabled);
    }
    readState();
    announceState();
}

void ExtensionsModel::forget(const QString &id)
{
    if (!m_appHotkeys->commandKeys(id).isEmpty())
        m_appHotkeys->removeCommand(id);
    QList<Library::Alias> aliases = m_library->aliases();
    if (aliases.removeIf([&](const Library::Alias &a) { return a.id == id; }))
        m_library->setAliases(aliases);
    QStringList fallbacks = m_library->fallbacks();
    if (fallbacks.removeAll(id))
        m_library->setFallbacks(fallbacks);
    m_library->setDisabled(id, false);
    readState();
    announceState();
}

Qt::ItemFlags ExtensionsModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;
    Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (index.column() == EnabledColumn)
        flags |= Qt::ItemIsUserCheckable;
    if (entryAt(index) && (index.column() == AliasColumn || index.column() == HotkeyColumn))
        flags |= Qt::ItemIsEditable;
    return flags;
}

QVariant ExtensionsModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case NameColumn:
        return tr("Name");
    case TypeColumn:
        return tr("Type");
    case AliasColumn:
        return tr("Alias");
    case HotkeyColumn:
        return tr("Hotkey");
    case EnabledColumn:
        return tr("Enabled");
    default:
        return {};
    }
}

// --------------------------------------------------------------- the table

namespace
{

// The header row: muted labels over their columns and a hairline below, on
// the window's own colour.
class TableHeader : public QHeaderView
{
public:
    explicit TableHeader(QWidget *parent)
        : QHeaderView(Qt::Horizontal, parent)
    {
        setSectionsClickable(false);
        setSectionsMovable(false);
        setHighlightSections(false);
        setStretchLastSection(false);
        setMinimumSectionSize(60);
        setFixedHeight(30);
        viewport()->setAutoFillBackground(false);
    }

protected:
    void paintSection(QPainter *painter, const QRect &rect, int section) const override
    {
        painter->save();
        painter->setFont(Chrome::scaledFont(font(), 0.92, QFont::Medium));
        painter->setPen(Chrome::mutedText(palette()));
        const QString text = model()->headerData(section, Qt::Horizontal, Qt::DisplayRole).toString();
        if (section == ExtensionsModel::EnabledColumn)
            painter->drawText(rect, Qt::AlignCenter, text);
        else
            painter->drawText(rect.adjusted(section == ExtensionsModel::NameColumn ? RowInset + 8 : CellPad, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
        painter->fillRect(QRect(rect.left(), rect.bottom(), rect.width(), 1), SettingsUi::hairline(palette()));
        painter->restore();
    }
};

// Draws a cell: the icon, name and muted subtitle; the type; the alias as a
// chip or a faint "Add Alias"; the hotkey as key caps or a faint "Record
// Hotkey"; the check box. The row's band and the chevron are the table's.
//
// The alias is edited in a field in its cell and the hotkey is recorded in
// a key sequence widget there; a click on the check box toggles it.
class TableDelegate : public QStyledItemDelegate
{
public:
    explicit TableDelegate(QObject *parent)
        : QStyledItemDelegate(parent)
    {
        // A recorder left open would sit in its cell for good: it closes
        // when the focus goes anywhere else in the window.
        connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
            if (m_recorder && now && now != m_recorder && !m_recorder->isAncestorOf(now))
                Q_EMIT closeEditor(m_recorder, QAbstractItemDelegate::NoHint);
        });
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return QSize(60, RowHeight); }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const QPalette &pal = option.palette;
        const bool group = index.data(ExtensionsModel::IsGroupRole).toBool();
        const bool on = index.sibling(index.row(), ExtensionsModel::EnabledColumn).data(Qt::CheckStateRole).toInt() != Qt::Unchecked;
        const QColor text = on ? pal.color(QPalette::WindowText) : Chrome::mutedText(pal);
        const QColor muted = Chrome::mutedText(pal);
        const QColor faint = SettingsUi::faintText(pal);
        const QRect r = option.rect.adjusted(CellPad, 0, -CellPad, 0);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setFont(option.font);
        const QFontMetrics fm(option.font);

        switch (index.column()) {
        case ExtensionsModel::NameColumn: {
            const QRect iconRect(option.rect.left() + 2, option.rect.center().y() - RowIcon / 2 + 1, RowIcon, RowIcon);
            index.data(Qt::DecorationRole).value<QIcon>().paint(p, iconRect, Qt::AlignCenter, on ? QIcon::Normal : QIcon::Disabled);
            const int x = iconRect.right() + 10;
            const int width = qMax(0, r.right() - x);
            const QFont titleFont = Chrome::scaledFont(option.font, 1.0, QFont::Medium);
            const QFontMetrics titleFm(titleFont);
            const QString title = titleFm.elidedText(index.data().toString(), Qt::ElideRight, width);
            p->setFont(titleFont);
            p->setPen(text);
            p->drawText(QRect(x, r.top(), width, r.height()), Qt::AlignVCenter | Qt::AlignLeft, title);
            const int used = titleFm.horizontalAdvance(title) + 9;
            const QString subtitle = index.data(ExtensionsModel::SubtitleRole).toString();
            if (!subtitle.isEmpty() && width - used > 64) {
                p->setFont(option.font);
                p->setPen(muted);
                p->drawText(QRect(x + used, r.top(), width - used, r.height()), Qt::AlignVCenter | Qt::AlignLeft,
                            fm.elidedText(subtitle, Qt::ElideRight, width - used));
            }
            break;
        }
        case ExtensionsModel::TypeColumn:
            p->setPen(muted);
            p->drawText(r, Qt::AlignVCenter | Qt::AlignLeft, fm.elidedText(index.data().toString(), Qt::ElideRight, r.width()));
            break;
        case ExtensionsModel::AliasColumn: {
            const QString alias = index.data().toString();
            if (group || alias.isEmpty()) {
                p->setPen(group ? muted : faint);
                p->drawText(r, Qt::AlignVCenter | Qt::AlignLeft, group ? alias : ExtensionsPage::tr("Add Alias"));
            } else {
                const int chipHeight = Chrome::chipHeight(option.font);
                const QFontMetrics chipFm(Chrome::scaledFont(option.font, 0.86));
                Chrome::drawChips(*p, QRect(r.left(), r.center().y() - chipHeight / 2 + 1, r.width(), chipHeight),
                                  {chipFm.elidedText(alias, Qt::ElideRight, r.width() - 16)}, pal);
            }
            break;
        }
        case ExtensionsModel::HotkeyColumn: {
            const QString keys = index.data().toString();
            if (group || keys.isEmpty()) {
                p->setPen(group ? muted : faint);
                p->drawText(r, Qt::AlignVCenter | Qt::AlignLeft, group ? keys : ExtensionsPage::tr("Record Hotkey"));
            } else {
                KeyCaps::draw(*p, r, keys, pal, Qt::AlignLeft);
            }
            break;
        }
        case ExtensionsModel::EnabledColumn:
            SettingsUi::drawCheck(*p, checkRect(option.rect), Qt::CheckState(index.data(Qt::CheckStateRole).toInt()), pal);
            break;
        }
        p->restore();
    }

    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option, const QModelIndex &index) override
    {
        if (index.column() != ExtensionsModel::EnabledColumn)
            return QStyledItemDelegate::editorEvent(event, model, option, index);
        if (event->type() == QEvent::MouseButtonRelease && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton
            && option.rect.contains(static_cast<QMouseEvent *>(event)->position().toPoint())) {
            // Partly on turns everything on.
            const bool on = index.data(Qt::CheckStateRole).toInt() == Qt::Checked;
            model->setData(index, on ? Qt::Unchecked : Qt::Checked, Qt::CheckStateRole);
            return true;
        }
        return false;
    }

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &, const QModelIndex &index) const override
    {
        auto self = const_cast<TableDelegate *>(this);
        if (index.column() == ExtensionsModel::AliasColumn) {
            auto *field = new QLineEdit(parent);
            field->setPlaceholderText(ExtensionsPage::tr("Alias"));
            return field;
        }
        if (index.column() == ExtensionsModel::HotkeyColumn) {
            auto *recorder = new KKeySequenceWidget(parent);
            // AppHotkeys says what already uses the keys, and refuses them.
            recorder->setCheckForConflictsAgainst(KKeySequenceWidget::None);
            recorder->setAutoFillBackground(true);
            connect(recorder, &KKeySequenceWidget::keySequenceChanged, self, [self, recorder] {
                Q_EMIT self->commitData(recorder);
                Q_EMIT self->closeEditor(recorder, QAbstractItemDelegate::NoHint);
            });
            // Recording starts at once: that is what the click asked for.
            QTimer::singleShot(0, recorder, &KKeySequenceWidget::captureKeySequence);
            self->m_recorder = recorder;
            return recorder;
        }
        return nullptr;
    }

    void setEditorData(QWidget *editor, const QModelIndex &index) const override
    {
        if (auto *field = qobject_cast<QLineEdit *>(editor)) {
            field->setText(index.data(Qt::EditRole).toString());
            field->selectAll();
        } else if (auto *recorder = qobject_cast<KKeySequenceWidget *>(editor)) {
            const QSignalBlocker blocker(recorder);
            recorder->setKeySequence(index.data(Qt::EditRole).value<QKeySequence>(), KKeySequenceWidget::NoValidate);
        }
    }

    void setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const override
    {
        if (auto *field = qobject_cast<QLineEdit *>(editor))
            model->setData(index, field->text(), Qt::EditRole);
        else if (auto *recorder = qobject_cast<KKeySequenceWidget *>(editor))
            model->setData(index, QVariant::fromValue(recorder->keySequence()), Qt::EditRole);
    }

    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QRect r = option.rect.adjusted(2, 2, -2, -2);
        if (index.column() == ExtensionsModel::HotkeyColumn) {
            // The recorder needs more room than its column: it grows to the
            // left of the table's edge.
            const int width = qMax(r.width(), editor->sizeHint().width());
            const int right = editor->parentWidget() ? editor->parentWidget()->width() - 4 : r.right();
            r.setWidth(width);
            if (r.right() > right)
                r.moveRight(right);
        }
        editor->setGeometry(r);
    }

    static QRect checkRect(const QRect &cell)
    {
        return QRect(cell.center().x() - CheckSize / 2, cell.center().y() - CheckSize / 2 + 1, CheckSize, CheckSize);
    }

private:
    QPointer<KKeySequenceWidget> m_recorder;
};

} // namespace

// The table. It draws its rows itself: every other one on a faint rounded
// band, the selected one on an accent band, a chevron in front of a group.
// The cells are the delegate's. A click on an alias or a hotkey starts
// editing it, F2 edits the selected row's alias and Space turns it on or
// off.
class ExtensionsTree : public QTreeView
{
public:
    explicit ExtensionsTree(QWidget *parent)
        : QTreeView(parent)
    {
        setHeader(new TableHeader(this));
        setItemDelegate(new TableDelegate(this));
        setFrameShape(QFrame::NoFrame);
        setUniformRowHeights(true);
        setIndentation(Indent);
        setRootIsDecorated(true);
        setAllColumnsShowFocus(true);
        setSelectionBehavior(QAbstractItemView::SelectRows);
        setSelectionMode(QAbstractItemView::SingleSelection);
        setEditTriggers(QAbstractItemView::NoEditTriggers);
        setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setExpandsOnDoubleClick(true);
        setAnimated(false);
        viewport()->setAutoFillBackground(false);
        restyle();
    }

    void toggle(const QModelIndex &row)
    {
        const QModelIndex box = row.sibling(row.row(), ExtensionsModel::EnabledColumn);
        if (box.isValid())
            model()->setData(box, box.data(Qt::CheckStateRole).toInt() == Qt::Checked ? Qt::Unchecked : Qt::Checked, Qt::CheckStateRole);
    }

protected:
    void drawRow(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const QPalette pal = palette();
        const QRect row = option.rect;
        const bool selected = selectionModel() && selectionModel()->isSelected(index);
        const QRectF band(RowInset, row.top(), viewport()->width() - 2 * RowInset, row.height());
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        if (selected) {
            p->setBrush(Chrome::withAlpha(pal.color(QPalette::Highlight), Chrome::isDark(pal) ? 84 : 52));
            p->drawRoundedRect(band, RowRadius, RowRadius);
        } else if (((row.top() + verticalOffset()) / RowHeight) % 2) {
            p->setBrush(SettingsUi::rowTint(pal));
            p->drawRoundedRect(band, RowRadius, RowRadius);
        }
        p->restore();

        const bool group = !index.parent().isValid();
        for (int column = 0; column < header()->count(); ++column) {
            if (header()->isSectionHidden(column))
                continue;
            int x = columnViewportPosition(column);
            int width = columnWidth(column);
            if (column == ExtensionsModel::NameColumn) {
                // The same geometry as QTreeView's own, so that its handling
                // of clicks on the chevron and its editors' places still fit.
                const int level = group ? 0 : 1;
                if (group)
                    drawChevron(p, QRect(x + RowInset, row.top(), Indent, row.height()), isExpanded(index));
                x += RowInset + Indent * (level + 1);
                width -= RowInset + Indent * (level + 1);
            }
            QStyleOptionViewItem cell = option;
            cell.palette = pal;
            cell.rect = QRect(x, row.top(), width, row.height());
            cell.state.setFlag(QStyle::State_Selected, selected);
            const QModelIndex sibling = index.sibling(index.row(), column);
            itemDelegateForIndex(sibling)->paint(p, cell, sibling);
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_pressed = indexAt(event->position().toPoint());
        // The chevron sits a little right of where QTreeView expects it.
        if (m_pressed.isValid() && !m_pressed.parent().isValid() && event->button() == Qt::LeftButton
            && event->position().x() >= RowInset && event->position().x() < RowInset + Indent + 4) {
            setExpanded(m_pressed.sibling(m_pressed.row(), 0), !isExpanded(m_pressed.sibling(m_pressed.row(), 0)));
            setCurrentIndex(m_pressed.sibling(m_pressed.row(), 0));
            m_pressed = QModelIndex();
            return;
        }
        QTreeView::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        QTreeView::mouseReleaseEvent(event);
        const QModelIndex index = indexAt(event->position().toPoint());
        const bool editable = index.column() == ExtensionsModel::AliasColumn || index.column() == ExtensionsModel::HotkeyColumn;
        if (event->button() == Qt::LeftButton && index.isValid() && index == m_pressed && editable && (index.flags() & Qt::ItemIsEditable))
            edit(index);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        const QModelIndex current = currentIndex();
        if (current.isValid() && state() != QAbstractItemView::EditingState) {
            if (event->key() == Qt::Key_F2) {
                const QModelIndex alias = current.sibling(current.row(), ExtensionsModel::AliasColumn);
                if (alias.flags() & Qt::ItemIsEditable)
                    edit(alias);
                return;
            }
            if (event->key() == Qt::Key_Space) {
                toggle(current);
                return;
            }
        }
        QTreeView::keyPressEvent(event);
    }

    void changeEvent(QEvent *event) override
    {
        QTreeView::changeEvent(event);
        if (event->type() == QEvent::PaletteChange)
            restyle();
    }

private:
    static void drawChevron(QPainter *p, const QRect &slot, bool open)
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->translate(QRectF(slot).center() + QPointF(-2, 1));
        if (open)
            p->rotate(90);
        QPainterPath chevron;
        chevron.moveTo(-2, -4);
        chevron.lineTo(2, 0);
        chevron.lineTo(-2, 4);
        p->setPen(QPen(Chrome::mutedText(QGuiApplication::palette()), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);
        p->drawPath(chevron);
        p->restore();
    }

    // The scroll bar's sheet carries the palette's colours: made again when
    // the theme changes (which the sheet itself announces once more).
    void restyle()
    {
        if (m_styling)
            return;
        m_styling = true;
        verticalScrollBar()->setStyleSheet(Style::scrollBars(QGuiApplication::palette()));
        m_styling = false;
    }

    QModelIndex m_pressed;
    bool m_styling = false;
};

// ------------------------------------------------------------------- page

namespace
{

// A field's caption in the details pane.
QLabel *caption(const QString &text)
{
    auto *label = new MutedLabel(text);
    label->setFont(Chrome::scaledFont(label->font(), 0.92, QFont::Medium));
    label->setContentsMargins(0, 6, 0, 0);
    return label;
}

QVBoxLayout *column(QWidget *part)
{
    auto *layout = new QVBoxLayout(part);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    return layout;
}

bool allows(int filter, ExtensionsModel::Group group)
{
    switch (filter) {
    case ExtensionsPage::CommandsFilter:
        return group == ExtensionsModel::Lumen || group == ExtensionsModel::WindowManagement || group == ExtensionsModel::Snippets
            || group == ExtensionsModel::Commands;
    case ExtensionsPage::ScriptsFilter:
        return group == ExtensionsModel::ScriptCommands;
    case ExtensionsPage::AppsFilter:
        return group == ExtensionsModel::Applications;
    case ExtensionsPage::QuickLinksFilter:
        return group == ExtensionsModel::QuickLinks;
    case ExtensionsPage::ExtensionsFilter:
        return group == ExtensionsModel::Extensions;
    default:
        return true;
    }
}

} // namespace

ExtensionsPage::ExtensionsPage(Launcher *launcher, QWidget *parent)
    : QWidget(parent)
    , m_launcher(launcher)
    , m_library(launcher->library())
    , m_model(new ExtensionsModel(launcher, this))
    , m_tree(new ExtensionsTree(this))
    , m_search(new QLineEdit(this))
    , m_chips(new ChipBar(this))
    , m_addMenu(new QMenu(this))
    , m_message(new MutedLabel({}, this))
    , m_messageTimer(new QTimer(this))
{
    m_tree->setObjectName(QStringLiteral("extensionsTree"));
    m_tree->setModel(m_model);
    QHeaderView *header = m_tree->header();
    header->setSectionResizeMode(ExtensionsModel::NameColumn, QHeaderView::Stretch);
    for (const auto &[section, width] : {std::pair{ExtensionsModel::TypeColumn, 96}, std::pair{ExtensionsModel::AliasColumn, 96},
                                         std::pair{ExtensionsModel::HotkeyColumn, 128}, std::pair{ExtensionsModel::EnabledColumn, 76}}) {
        header->setSectionResizeMode(section, QHeaderView::Fixed);
        header->resizeSection(section, width);
    }

    m_search->setObjectName(QStringLiteral("extensionsSearch"));
    m_search->setPlaceholderText(tr("Search…"));
    m_search->setClearButtonEnabled(true);
    m_search->addAction(QIcon::fromTheme(QStringLiteral("search")), QLineEdit::LeadingPosition);
    m_search->setFixedWidth(200);
    m_chips->setObjectName(QStringLiteral("extensionsChips"));
    for (const QString &chip : {tr("All"), tr("Commands"), tr("Scripts"), tr("Apps"), tr("Quick Links"), tr("Extensions")})
        m_chips->addChip(chip);

    auto *plus = new PlusButton(this);
    plus->setObjectName(QStringLiteral("extensionsAdd"));
    plus->setToolTip(tr("Add"));
    m_addMenu->addAction(QIcon::fromTheme(QStringLiteral("insert-text")), tr("New Snippet"), this, [this] { showGroup(ExtensionsModel::Snippets, true); });
    m_addMenu->addAction(QIcon::fromTheme(QStringLiteral("bookmark-new")), tr("New Quick Link"), this, [this] { showGroup(ExtensionsModel::QuickLinks, true); });
    m_addMenu->addAction(QIcon::fromTheme(QStringLiteral("utilities-terminal")), tr("New Command"), this, [this] { showGroup(ExtensionsModel::Commands, true); });
    m_addMenu->addSeparator();
    m_addMenu->addAction(QIcon::fromTheme(QStringLiteral("bookmarks")), tr("Add Ready-Made Links"), this, [this] {
        const int added = m_library->addReadyMadeLinks();
        showGroup(ExtensionsModel::QuickLinks, false);
        showMessage(added ? plural(added, tr("Added %1 quick link"), tr("Added %1 quick links")) : tr("You have them all already"));
    });
    m_addMenu->addAction(QIcon::fromTheme(QStringLiteral("folder-open")), tr("Open Extensions Folder"), this, [] {
        (new KIO::OpenUrlJob(QUrl::fromLocalFile(ScriptSource::extensionsFolder())))->start();
    });
    connect(plus, &QAbstractButton::clicked, this, [this, plus] { m_addMenu->popup(plus->mapToGlobal(QPoint(0, plus->height() + 4))); });

    m_message->setObjectName(QStringLiteral("extensionsMessage"));
    m_message->setContentsMargins(18, 6, 18, 8);
    m_message->setWordWrap(true);
    m_message->hide();
    m_messageTimer->setSingleShot(true);
    m_messageTimer->setInterval(6000);
    connect(m_messageTimer, &QTimer::timeout, m_message, &QWidget::hide);

    auto *top = new QHBoxLayout;
    top->setContentsMargins(16, 12, 16, 10);
    top->setSpacing(10);
    top->addWidget(m_search);
    top->addWidget(m_chips);
    top->addStretch();
    top->addWidget(plus);

    auto *table = new QVBoxLayout;
    table->setContentsMargins(0, 0, 0, 0);
    table->setSpacing(0);
    table->addLayout(top);
    table->addWidget(new Hairline(Qt::Horizontal, this));
    table->addWidget(m_tree, 1);
    table->addWidget(m_message);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(table, 1);
    layout->addWidget(new Hairline(Qt::Vertical, this));
    layout->addWidget(buildPane());

    connect(m_search, &QLineEdit::textChanged, this, &ExtensionsPage::applyFilter);
    connect(m_chips, &ChipBar::currentChanged, this, &ExtensionsPage::applyFilter);
    connect(m_tree->selectionModel(), &QItemSelectionModel::currentRowChanged, this, &ExtensionsPage::currentRowChanged);
    connect(m_library, &Library::changed, this, &ExtensionsPage::libraryChanged);
    connect(m_model, &ExtensionsModel::refused, this, [this](const QModelIndex &index, const QString &message) {
        showMessage(message);
        if (isVisible())
            QToolTip::showText(m_tree->viewport()->mapToGlobal(m_tree->visualRect(index).bottomLeft()), message, m_tree);
    });
    showDetails({});
}

QTreeView *ExtensionsPage::tree() const
{
    return m_tree;
}

// The details pane: a header for whatever is selected, then the parts that
// apply to it. They are all built once and shown as needed.
QWidget *ExtensionsPage::buildPane()
{
    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(8);

    m_empty = new MutedLabel(tr("Select a row to see what it is, give it an alias or a hotkey, or edit it."), content);
    m_empty->setWordWrap(true);
    m_empty->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_empty->setContentsMargins(8, 60, 8, 0);
    layout->addWidget(m_empty);

    m_details = new QWidget(content);
    auto *details = column(m_details);
    details->setSpacing(8);
    layout->addWidget(m_details);
    layout->addStretch();

    m_icon = new QLabel(m_details);
    m_icon->setFixedSize(PaneIcon, PaneIcon);
    m_title = new QLabel(m_details);
    m_title->setFont(Chrome::scaledFont(m_title->font(), 1.12, QFont::DemiBold));
    m_title->setWordWrap(true);
    m_type = new MutedLabel({}, m_details);
    m_type->setFont(Chrome::scaledFont(m_type->font(), 0.92));
    auto *names = new QVBoxLayout;
    names->setSpacing(1);
    names->addStretch();
    names->addWidget(m_title);
    names->addWidget(m_type);
    names->addStretch();
    auto *head = new QHBoxLayout;
    head->setSpacing(12);
    head->addWidget(m_icon, 0, Qt::AlignTop);
    head->addLayout(names, 1);
    details->addLayout(head);
    m_description = SettingsUi::note({});
    m_description->setTextInteractionFlags(Qt::TextSelectableByMouse);
    details->addWidget(m_description);

    // A group that the user fills: what it is for, and a way to add to it.
    m_groupPart = new QWidget(m_details);
    auto *group = column(m_groupPart);
    group->setSpacing(8);
    m_add = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), QString(), m_groupPart);
    m_add->setObjectName(QStringLiteral("detailAdd"));
    m_readyMade = new QPushButton(QIcon::fromTheme(QStringLiteral("bookmarks")), tr("Add Ready-Made Links"), m_groupPart);
    m_readyMade->setObjectName(QStringLiteral("detailReadyMade"));
    group->addWidget(m_add);
    group->addWidget(m_readyMade);
    connect(m_add, &QPushButton::clicked, this, [this] { addEntry(groupOfId(m_shownId)); });
    connect(m_readyMade, &QPushButton::clicked, this, [this] {
        const int added = m_library->addReadyMadeLinks();
        showMessage(added ? plural(added, tr("Added %1 quick link"), tr("Added %1 quick links")) : tr("You have them all already"));
        m_tree->expand(m_model->groupIndex(ExtensionsModel::QuickLinks));
    });
    details->addWidget(m_groupPart);

    // A quick link, snippet or shell command: its name and keyword…
    m_namePart = new QWidget(m_details);
    auto *name = column(m_namePart);
    m_name = new QLineEdit(m_namePart);
    m_name->setObjectName(QStringLiteral("detailName"));
    m_keyword = new QLineEdit(m_namePart);
    m_keyword->setObjectName(QStringLiteral("detailKeyword"));
    m_keyword->setPlaceholderText(tr("optional, e.g. gh"));
    name->addWidget(caption(tr("Name")));
    name->addWidget(m_name);
    name->addWidget(caption(tr("Keyword")));
    name->addWidget(m_keyword);
    connect(m_name, &QLineEdit::editingFinished, this, &ExtensionsPage::renameCurrent);
    connect(m_keyword, &QLineEdit::textEdited, this, &ExtensionsPage::saveFields);
    details->addWidget(m_namePart);

    // …and what is its own.
    m_linkPart = new QWidget(m_details);
    auto *link = column(m_linkPart);
    m_url = new QLineEdit(m_linkPart);
    m_url->setObjectName(QStringLiteral("detailUrl"));
    m_url->setPlaceholderText(QStringLiteral("https://example.com/search?q={query}"));
    m_openWith = new QComboBox(m_linkPart);
    m_openWith->setObjectName(QStringLiteral("detailOpenWith"));
    m_openWith->addItem(QIcon::fromTheme(QStringLiteral("internet-web-browser")), tr("Default"), QString());
    for (const KService::Ptr &browser : KApplicationTrader::queryByMimeType(QStringLiteral("x-scheme-handler/https")))
        m_openWith->addItem(QIcon::fromTheme(browser->icon()), browser->name(), browser->storageId());
    link->addWidget(caption(tr("URL or folder")));
    link->addWidget(m_url);
    link->addWidget(SettingsUi::note(tr("Put {query} in a URL to search with it. Links without {query}, and folders like "
                                        "~/Downloads, open directly.")));
    link->addWidget(caption(tr("Open with")));
    link->addWidget(m_openWith);
    connect(m_url, &QLineEdit::textEdited, this, &ExtensionsPage::saveFields);
    connect(m_openWith, &QComboBox::currentIndexChanged, this, &ExtensionsPage::saveFields);
    details->addWidget(m_linkPart);

    m_commandPart = new QWidget(m_details);
    auto *command = column(m_commandPart);
    m_command = new QLineEdit(m_commandPart);
    m_command->setObjectName(QStringLiteral("detailCommand"));
    m_command->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_output = new QComboBox(m_commandPart);
    m_output->setObjectName(QStringLiteral("detailOutput"));
    m_output->addItem(tr("Ignore output"), int(Library::Command::Silent));
    m_output->addItem(tr("Show output"), int(Library::Command::Notify));
    m_output->addItem(tr("Copy output"), int(Library::Command::Copy));
    m_output->addItem(tr("Paste output"), int(Library::Command::Paste));
    m_output->addItem(tr("List lines as results"), int(Library::Command::List));
    command->addWidget(caption(tr("Shell command")));
    command->addWidget(m_command);
    command->addWidget(caption(tr("Output")));
    command->addWidget(m_output);
    command->addWidget(SettingsUi::note(tr("Run with sh. {query} is the text typed after the keyword, quoted for you: keyword “k”, "
                                           "command “pkill -f {query}”, then type “k firefox”. For several values use "
                                           "{argument name=\"to\"} (also default=\"…\", options=\"a,b\"): Lumen asks for them in "
                                           "fields beside the search.")));
    connect(m_command, &QLineEdit::textEdited, this, &ExtensionsPage::saveFields);
    connect(m_output, &QComboBox::currentIndexChanged, this, &ExtensionsPage::saveFields);
    details->addWidget(m_commandPart);

    m_snippetPart = new QWidget(m_details);
    auto *snippet = column(m_snippetPart);
    m_text = new QPlainTextEdit(m_snippetPart);
    m_text->setObjectName(QStringLiteral("detailText"));
    m_text->setPlaceholderText(tr("Text to paste"));
    m_text->setTabChangesFocus(true);
    m_text->setFixedHeight(m_text->fontMetrics().lineSpacing() * 7 + 14);
    snippet->addWidget(caption(tr("Text")));
    snippet->addWidget(m_text);
    snippet->addWidget(SettingsUi::note(tr("Placeholders fill in when the snippet is used: {date}, {time}, {datetime}, {day}, {uuid}, "
                                           "{clipboard} (or {clipboard offset=1}, the item before). Dates move with an offset and take "
                                           "a format: {date +3d}, {time -2h}, {date +1M format=\"yyyy-MM-dd\"}. {cursor} is where the "
                                           "cursor ends up, and {argument name=\"who\"} is asked for when the snippet is used.")));
    connect(m_text, &QPlainTextEdit::textChanged, this, &ExtensionsPage::saveFields);
    details->addWidget(m_snippetPart);

    // Every entry: its alias, hotkey and whether Lumen shows it.
    m_statePart = new QWidget(m_details);
    auto *state = column(m_statePart);
    m_alias = new QLineEdit(m_statePart);
    m_alias->setObjectName(QStringLiteral("detailAlias"));
    m_alias->setPlaceholderText(tr("A short word that brings it up"));
    m_alias->setClearButtonEnabled(true);
    m_hotkey = new KKeySequenceWidget(m_statePart);
    m_hotkey->setObjectName(QStringLiteral("detailHotkey"));
    m_hotkey->setCheckForConflictsAgainst(KKeySequenceWidget::None);
    m_enabled = new QCheckBox(tr("Enabled"), m_statePart);
    m_enabled->setObjectName(QStringLiteral("detailEnabled"));
    m_enabled->setToolTip(tr("Turned off, it is left out of the search results and the start screen."));
    state->addWidget(caption(tr("Alias")));
    state->addWidget(m_alias);
    state->addWidget(caption(tr("Hotkey")));
    state->addWidget(m_hotkey, 0, Qt::AlignLeft);
    state->addSpacing(6);
    state->addWidget(m_enabled);
    connect(m_alias, &QLineEdit::editingFinished, this, [this] {
        if (m_loading || m_shownId.isEmpty())
            return;
        QString message;
        if (!m_model->setAlias(m_shownId, m_alias->text(), &message)) {
            showMessage(message);
            const QSignalBlocker blocker(m_alias);
            m_alias->setText(m_model->alias(m_shownId));
        }
    });
    connect(m_hotkey, &KKeySequenceWidget::keySequenceChanged, this, [this](const QKeySequence &keys) {
        if (m_loading || m_shownId.isEmpty())
            return;
        QString message;
        if (!m_model->setHotkey(m_shownId, keys, &message)) {
            showMessage(message);
            const QSignalBlocker blocker(m_hotkey);
            m_hotkey->setKeySequence(m_model->hotkey(m_shownId), KKeySequenceWidget::NoValidate);
        }
    });
    connect(m_enabled, &QCheckBox::toggled, this, [this](bool on) {
        if (!m_loading && !m_shownId.isEmpty())
            m_model->setEnabled(m_shownId, on);
    });
    details->addWidget(m_statePart);

    m_idLabel = new MutedLabel({}, m_details);
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPointSizeF(font().pointSizeF() * 0.85);
    m_idLabel->setFont(mono);
    m_idLabel->setWordWrap(true);
    m_idLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_idLabel->setContentsMargins(0, 6, 0, 0);
    details->addWidget(m_idLabel);

    m_remove = new QPushButton(QIcon::fromTheme(QStringLiteral("list-remove")), tr("Remove"), m_details);
    m_remove->setObjectName(QStringLiteral("detailRemove"));
    connect(m_remove, &QPushButton::clicked, this, &ExtensionsPage::removeCurrent);
    details->addWidget(m_remove, 0, Qt::AlignLeft);

    m_pane = SettingsUi::scrolling(content);
    m_pane->setFixedWidth(PaneWidth);
    return m_pane;
}

void ExtensionsPage::populate()
{
    if (m_model->isPopulated())
        return;
    m_restoring = true;
    m_model->populate();
    m_tree->expand(m_model->groupIndex(ExtensionsModel::Lumen));
    applyFilter();
    m_restoring = false;
}

void ExtensionsPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    populate();
}

// A hotkey may have been given from the launcher meanwhile (Ctrl+K on a
// result): the table catches up when its window comes back to the front.
bool ExtensionsPage::event(QEvent *event)
{
    if (event->type() == QEvent::WindowActivate && m_model->isPopulated() && isVisible())
        libraryChanged();
    return QWidget::event(event);
}

ExtensionsModel::Group ExtensionsPage::groupOfId(const QString &id)
{
    if (id.startsWith(GroupPrefix))
        return ExtensionsModel::Group(qBound(0, id.mid(GroupPrefix.size()).toInt(), int(ExtensionsModel::GroupCount) - 1));
    if (id.startsWith(QLatin1String("link:")))
        return ExtensionsModel::QuickLinks;
    if (id.startsWith(QLatin1String("snippet:")))
        return ExtensionsModel::Snippets;
    if (id.startsWith(QLatin1String("cmd:")))
        return ExtensionsModel::Commands;
    if (id.startsWith(QLatin1String("app:")))
        return ExtensionsModel::Applications;
    if (id.startsWith(QLatin1String("script:")))
        return ExtensionsModel::ScriptCommands;
    if (id.startsWith(QLatin1String("ext:")))
        return ExtensionsModel::Extensions;
    if (id.startsWith(QLatin1String("lumen:window-")))
        return ExtensionsModel::WindowManagement;
    return ExtensionsModel::Lumen;
}

void ExtensionsPage::setFilter(Filter filter)
{
    m_chips->setCurrentIndex(int(filter));
}

void ExtensionsPage::setSearchText(const QString &text)
{
    m_search->setText(text);
}

// Hides the rows the search and the chip leave out, and the groups left
// empty. A search opens the groups it finds something in; clearing it puts
// them back as they were.
void ExtensionsPage::applyFilter()
{
    const QString text = m_search->text().trimmed();
    const int filter = m_chips->currentIndex();
    if (!text.isEmpty() && !m_searching) {
        m_searching = true;
        m_expandedBeforeSearch.clear();
        for (int group = 0; group < ExtensionsModel::GroupCount; ++group)
            m_expandedBeforeSearch << m_tree->isExpanded(m_model->groupIndex(ExtensionsModel::Group(group)));
    }
    for (int group = 0; group < ExtensionsModel::GroupCount; ++group) {
        const QModelIndex parent = m_model->groupIndex(ExtensionsModel::Group(group));
        const bool allowed = allows(filter, ExtensionsModel::Group(group));
        const bool wholeGroup = text.isEmpty() || m_model->groupTitle(ExtensionsModel::Group(group)).contains(text, Qt::CaseInsensitive);
        int shown = 0;
        bool found = false;
        for (int row = 0; row < m_model->rowCount(parent); ++row) {
            const bool named = !text.isEmpty() && m_model->index(row, 0, parent).data().toString().contains(text, Qt::CaseInsensitive);
            const bool show = allowed && (wholeGroup || named);
            m_tree->setRowHidden(row, parent, !show);
            shown += show;
            found = found || (allowed && named);
        }
        m_tree->setRowHidden(group, QModelIndex(), shown == 0);
        if (found)
            m_tree->expand(parent);
    }
    if (text.isEmpty() && m_searching) {
        m_searching = false;
        for (int group = 0; group < m_expandedBeforeSearch.size(); ++group)
            m_tree->setExpanded(m_model->groupIndex(ExtensionsModel::Group(group)), m_expandedBeforeSearch.at(group));
    }
    // A chip that leaves one group shows what is in it.
    if (text.isEmpty()) {
        for (const auto &[chip, group] : {std::pair{ScriptsFilter, ExtensionsModel::ScriptCommands}, std::pair{AppsFilter, ExtensionsModel::Applications},
                                          std::pair{QuickLinksFilter, ExtensionsModel::QuickLinks}, std::pair{ExtensionsFilter, ExtensionsModel::Extensions}})
            if (filter == chip)
                m_tree->expand(m_model->groupIndex(group));
    }
}

bool ExtensionsPage::isGroupVisible(ExtensionsModel::Group group) const
{
    return !m_tree->isRowHidden(int(group), QModelIndex());
}

int ExtensionsPage::visibleRows(ExtensionsModel::Group group) const
{
    if (!isGroupVisible(group))
        return 0;
    const QModelIndex parent = m_model->groupIndex(group);
    int shown = 0;
    for (int row = 0; row < m_model->rowCount(parent); ++row)
        shown += !m_tree->isRowHidden(row, parent);
    return shown;
}

// The library changed, here or elsewhere (another computer's sync, the
// launcher): the table follows without losing the selected row, and the
// pane without touching the field that is being typed in.
void ExtensionsPage::libraryChanged()
{
    if (!m_model->isPopulated() || m_restoring)
        return;
    // The row to end up on: the one an edit here asked for (a new or
    // renamed entry), or else whichever the table is on now. That may
    // already be another than the pane shows, when moving to it is what
    // made a cell's editor save.
    if (!m_selectAfterChange.isEmpty())
        m_currentId = m_selectAfterChange;
    else if (m_tree->currentIndex().isValid())
        m_currentId = m_tree->currentIndex().data(ExtensionsModel::IdRole).toString();
    m_restoring = true;
    m_model->refresh();
    applyFilter();
    const QModelIndex index = m_model->indexForId(m_currentId);
    if (index.isValid()) {
        if (index.parent().isValid())
            m_tree->expand(index.parent());
        if (m_tree->currentIndex().sibling(m_tree->currentIndex().row(), 0) != index)
            m_tree->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    } else {
        m_tree->selectionModel()->clear();
        m_currentId.clear();
    }
    m_restoring = false;
    if (m_shownId != m_currentId)
        showDetails(m_currentId);
    else
        syncDetails();
}

void ExtensionsPage::currentRowChanged()
{
    if (m_restoring)
        return;
    m_currentId = m_tree->currentIndex().data(ExtensionsModel::IdRole).toString();
    showDetails(m_currentId);
}

void ExtensionsPage::select(const QString &id)
{
    populate();
    const QModelIndex index = m_model->indexForId(id);
    m_currentId = index.isValid() ? id : QString();
    m_restoring = true;
    if (index.isValid()) {
        if (index.parent().isValid())
            m_tree->expand(index.parent());
        m_tree->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        m_tree->scrollTo(index);
    } else {
        m_tree->selectionModel()->clear();
    }
    m_restoring = false;
    showDetails(m_currentId);
}

void ExtensionsPage::showGroup(ExtensionsModel::Group group, bool addNew)
{
    populate();
    if (addNew && isLibraryGroup(group)) {
        addEntry(group);
        return;
    }
    if (!allows(m_chips->currentIndex(), group))
        setFilter(All);
    setSearchText({});
    m_tree->expand(m_model->groupIndex(group));
    select(ExtensionsModel::groupId(group));
    m_tree->scrollTo(m_model->groupIndex(group), QAbstractItemView::PositionAtTop);
}

void ExtensionsPage::showDetails(const QString &id)
{
    m_shownId = id;
    loadFields(false);
}

void ExtensionsPage::syncDetails()
{
    loadFields(true);
}

// Fills the pane for m_shownId. When the same entry is shown again after a
// change (keepTyping), the field that has the keyboard focus keeps its
// text: it is being typed in, and what is typed is what was just saved.
void ExtensionsPage::loadFields(bool keepTyping)
{
    const bool isGroup = m_shownId.startsWith(GroupPrefix);
    const ExtensionsModel::Group group = groupOfId(m_shownId);
    const ExtensionsModel::Entry *entry = m_model->entryFor(m_shownId);
    const bool nothing = m_shownId.isEmpty() || (!isGroup && !entry);
    m_empty->setVisible(nothing);
    m_details->setVisible(!nothing);
    if (nothing)
        return;

    m_loading = true;
    auto setText = [keepTyping](QLineEdit *field, const QString &text) {
        if (!(keepTyping && field->hasFocus()) && field->text() != text)
            field->setText(text);
    };
    const QModelIndex index = m_model->indexForId(m_shownId);
    const bool editable = !isGroup && isLibraryGroup(group);
    m_icon->setPixmap(index.data(Qt::DecorationRole).value<QIcon>().pixmap(QSize(PaneIcon, PaneIcon), devicePixelRatioF()));
    m_title->setText(index.data().toString());
    m_type->setText(index.sibling(index.row(), ExtensionsModel::TypeColumn).data().toString());
    // What a link, snippet or command holds is in its fields already.
    const QString description = editable ? QString() : index.data(ExtensionsModel::DescriptionRole).toString();
    m_description->setText(description);
    m_description->setVisible(!description.isEmpty());

    m_groupPart->setVisible(isGroup && isLibraryGroup(group));
    m_add->setText(group == ExtensionsModel::QuickLinks ? tr("Add Quick Link") : group == ExtensionsModel::Snippets ? tr("Add Snippet") : tr("Add Command"));
    m_readyMade->setVisible(group == ExtensionsModel::QuickLinks);
    m_namePart->setVisible(editable);
    m_linkPart->setVisible(editable && group == ExtensionsModel::QuickLinks);
    m_commandPart->setVisible(editable && group == ExtensionsModel::Commands);
    m_snippetPart->setVisible(editable && group == ExtensionsModel::Snippets);
    m_statePart->setVisible(!isGroup);
    m_idLabel->setVisible(!isGroup);
    m_remove->setVisible(editable);

    if (editable) {
        const QString name = entry->title;
        setText(m_name, name);
        if (group == ExtensionsModel::QuickLinks) {
            for (const Library::QuickLink &link : m_library->quickLinks()) {
                if (link.name != name)
                    continue;
                setText(m_keyword, link.keyword);
                setText(m_url, link.target);
                m_openWith->setCurrentIndex(std::max(0, m_openWith->findData(link.app)));
            }
        } else if (group == ExtensionsModel::Commands) {
            for (const Library::Command &command : m_library->commands()) {
                if (command.name != name)
                    continue;
                setText(m_keyword, command.keyword);
                setText(m_command, command.command);
                m_output->setCurrentIndex(std::max(0, m_output->findData(int(command.output))));
            }
        } else {
            for (const Library::Snippet &snippet : m_library->snippets()) {
                if (snippet.name != name)
                    continue;
                setText(m_keyword, snippet.keyword);
                if (!(keepTyping && m_text->hasFocus()) && m_text->toPlainText() != snippet.text)
                    m_text->setPlainText(snippet.text);
            }
        }
    }
    if (!isGroup) {
        setText(m_alias, m_model->alias(m_shownId));
        if (m_hotkey->keySequence() != m_model->hotkey(m_shownId))
            m_hotkey->setKeySequence(m_model->hotkey(m_shownId), KKeySequenceWidget::NoValidate);
        m_enabled->setChecked(m_model->isEnabled(m_shownId));
        m_idLabel->setText(m_shownId);
    }
    m_loading = false;
}

// Writes the selected entry's fields (all but its name, see
// renameCurrent()) to the library.
void ExtensionsPage::saveFields()
{
    if (m_loading || m_shownId.isEmpty() || m_shownId.startsWith(GroupPrefix))
        return;
    const ExtensionsModel::Group group = groupOfId(m_shownId);
    const QString name = m_shownId.mid(prefixOf(group).size());
    if (group == ExtensionsModel::QuickLinks) {
        QList<Library::QuickLink> links = m_library->quickLinks();
        for (Library::QuickLink &link : links) {
            if (link.name != name)
                continue;
            link.keyword = m_keyword->text().trimmed();
            link.target = m_url->text().trimmed();
            link.app = m_openWith->currentData().toString();
        }
        m_library->setQuickLinks(links);
    } else if (group == ExtensionsModel::Commands) {
        QList<Library::Command> commands = m_library->commands();
        for (Library::Command &command : commands) {
            if (command.name != name)
                continue;
            command.keyword = m_keyword->text().trimmed();
            command.command = m_command->text().trimmed();
            command.output = Library::Command::Output(m_output->currentData().toInt());
        }
        m_library->setCommands(commands);
    } else if (group == ExtensionsModel::Snippets) {
        QList<Library::Snippet> snippets = m_library->snippets();
        for (Library::Snippet &snippet : snippets) {
            if (snippet.name != name)
                continue;
            snippet.keyword = m_keyword->text().trimmed();
            snippet.text = m_text->toPlainText();
        }
        m_library->setSnippets(snippets);
    }
}

// The name field was left or Enter pressed in it. A name is an entry's
// identity (its id is made of it), so it is changed in one step rather than
// letter by letter, and what hangs on the id (alias, hotkey, disabled)
// moves over to the new one.
void ExtensionsPage::renameCurrent()
{
    if (m_loading || m_shownId.isEmpty() || m_shownId.startsWith(GroupPrefix))
        return;
    const ExtensionsModel::Group group = groupOfId(m_shownId);
    if (!isLibraryGroup(group))
        return;
    const QString prefix = prefixOf(group);
    const QString oldName = m_shownId.mid(prefix.size());
    const QString newName = m_name->text().trimmed();
    auto revert = [this, oldName] {
        const QSignalBlocker blocker(m_name);
        m_name->setText(oldName);
    };
    if (newName == oldName) {
        revert();
        return;
    }
    if (newName.isEmpty()) {
        revert();
        showMessage(tr("It needs a name."));
        return;
    }
    if (m_model->entryFor(prefix + newName)) {
        revert();
        showMessage(tr("There is already one called “%1”.").arg(newName));
        return;
    }
    const QString oldId = m_shownId;
    const QString newId = prefix + newName;
    // The new id first: the table selects it again as soon as the library
    // announces the change.
    m_selectAfterChange = newId;
    m_shownId = newId;
    if (group == ExtensionsModel::QuickLinks) {
        QList<Library::QuickLink> links = m_library->quickLinks();
        for (Library::QuickLink &link : links)
            if (link.name == oldName)
                link.name = newName;
        m_library->setQuickLinks(links);
    } else if (group == ExtensionsModel::Commands) {
        QList<Library::Command> commands = m_library->commands();
        for (Library::Command &command : commands)
            if (command.name == oldName)
                command.name = newName;
        m_library->setCommands(commands);
    } else {
        QList<Library::Snippet> snippets = m_library->snippets();
        for (Library::Snippet &snippet : snippets)
            if (snippet.name == oldName)
                snippet.name = newName;
        m_library->setSnippets(snippets);
    }
    m_model->moveIdentity(oldId, newId, newName);
    m_selectAfterChange.clear();
    loadFields(false);
}

QString ExtensionsPage::uniqueName(ExtensionsModel::Group group, const QString &base) const
{
    QStringList taken;
    if (group == ExtensionsModel::QuickLinks) {
        for (const Library::QuickLink &link : m_library->quickLinks())
            taken << link.name;
    } else if (group == ExtensionsModel::Commands) {
        for (const Library::Command &command : m_library->commands())
            taken << command.name;
    } else {
        for (const Library::Snippet &snippet : m_library->snippets())
            taken << snippet.name;
    }
    QString name = base;
    for (int n = 2; taken.contains(name, Qt::CaseInsensitive); ++n)
        name = QStringLiteral("%1 %2").arg(base).arg(n);
    return name;
}

void ExtensionsPage::addEntry(ExtensionsModel::Group group)
{
    if (!isLibraryGroup(group))
        return;
    populate();
    // Nothing may hide the new row.
    if (!allows(m_chips->currentIndex(), group))
        setFilter(All);
    setSearchText({});
    const QString name = uniqueName(group, group == ExtensionsModel::QuickLinks ? tr("New Link") : group == ExtensionsModel::Commands ? tr("New Command") : tr("New Snippet"));
    m_selectAfterChange = prefixOf(group) + name;
    if (group == ExtensionsModel::QuickLinks)
        m_library->setQuickLinks(m_library->quickLinks() << Library::QuickLink{name, {}, QStringLiteral("https://"), {}});
    else if (group == ExtensionsModel::Commands)
        m_library->setCommands(m_library->commands() << Library::Command{name, {}, QStringLiteral("echo {query}"), Library::Command::Notify});
    else
        m_library->setSnippets(m_library->snippets() << Library::Snippet{name, {}, {}});
    m_selectAfterChange.clear();
    // The library's change has listed and selected the row by now.
    m_tree->scrollTo(m_model->indexForId(m_currentId));
    m_name->setFocus();
    m_name->selectAll();
}

void ExtensionsPage::removeCurrent()
{
    const ExtensionsModel::Group group = groupOfId(m_shownId);
    if (m_shownId.isEmpty() || m_shownId.startsWith(GroupPrefix) || !isLibraryGroup(group))
        return;
    const QString id = m_shownId;
    const QString name = id.mid(prefixOf(group).size());
    // The group's row takes the selection.
    m_selectAfterChange = ExtensionsModel::groupId(group);
    if (group == ExtensionsModel::QuickLinks) {
        QList<Library::QuickLink> links = m_library->quickLinks();
        links.removeIf([&](const Library::QuickLink &link) { return link.name == name; });
        m_library->setQuickLinks(links);
    } else if (group == ExtensionsModel::Commands) {
        QList<Library::Command> commands = m_library->commands();
        commands.removeIf([&](const Library::Command &command) { return command.name == name; });
        m_library->setCommands(commands);
    } else {
        QList<Library::Snippet> snippets = m_library->snippets();
        snippets.removeIf([&](const Library::Snippet &snippet) { return snippet.name == name; });
        m_library->setSnippets(snippets);
    }
    m_model->forget(id);
    m_selectAfterChange.clear();
}

void ExtensionsPage::showMessage(const QString &message)
{
    m_message->setText(message);
    m_message->setVisible(!message.isEmpty());
    if (!message.isEmpty())
        m_messageTimer->start();
}
