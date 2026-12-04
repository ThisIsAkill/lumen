// The settings window, run headless: the Extensions table lists what the
// launcher has under the ids its results carry, its columns write to the
// library, the chips and the search narrow it, the details pane edits the
// library's entries, and every place the launcher's commands open still
// exists.
//
// With LUMEN_SETTINGS_SHOTS set to a folder, pictures of the pages are saved
// there as well, for looking at a change: in the Light theme, or in
// Midnight with LUMEN_SETTINGS_THEME=dark. Add QT_QPA_PLATFORMTHEME=kde for
// icons in the theme's colours.

#include "apphotkeys.h"
#include "extensionspage.h"
#include "launcher.h"
#include "library.h"
#include "settingsdialog.h"
#include "theme.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTreeView>
#include <QtTest>

class SettingsTest : public QObject
{
    Q_OBJECT

private:
    Launcher *m_launcher = nullptr;
    Library *m_library = nullptr;
    SettingsDialog *m_dialog = nullptr;
    ExtensionsPage *m_page = nullptr;
    ExtensionsModel *m_model = nullptr;

    QStringList idsUnder(ExtensionsModel::Group group) const
    {
        QStringList ids;
        const QModelIndex parent = m_model->groupIndex(group);
        for (int row = 0; row < m_model->rowCount(parent); ++row)
            ids << m_model->index(row, 0, parent).data(ExtensionsModel::IdRole).toString();
        return ids;
    }

    QModelIndex cell(const QString &id, ExtensionsModel::Column column) const
    {
        const QModelIndex index = m_model->indexForId(id);
        return index.sibling(index.row(), column);
    }

    template <typename T> T *part(const char *name) const { return m_page->findChild<T *>(QLatin1String(name)); }

    void grab(const QString &name)
    {
        QCoreApplication::processEvents();
        const QString folder = qEnvironmentVariable("LUMEN_SETTINGS_SHOTS");
        QVERIFY(m_dialog->grab().save(QStringLiteral("%1/settings-%2.png").arg(folder, name)));
    }

private Q_SLOTS:
    void initTestCase()
    {
        m_launcher = new Launcher;
        m_library = m_launcher->library();
        m_library->setQuickLinks({{QStringLiteral("GitHub"), QStringLiteral("gh"), QStringLiteral("https://github.com/search?q={query}"), {}},
                                  {QStringLiteral("Downloads"), {}, QStringLiteral("~/Downloads"), {}}});
        m_library->setSnippets({{QStringLiteral("Address"), QStringLiteral("addr"), QStringLiteral("1 Lamp Street\nSpringfield")},
                                {QStringLiteral("Signature"), {}, QStringLiteral("Kind regards")}});
        m_library->setCommands({{QStringLiteral("Uptime"), QStringLiteral("up"), QStringLiteral("uptime"), Library::Command::Notify}});
        m_launcher->openSettings(Launcher::GeneralTab, false);
        m_dialog = m_launcher->settingsDialog();
        QVERIFY(m_dialog);
        m_page = m_dialog->extensionsPage();
        m_model = m_page->model();
        m_page->populate();
    }

    void init()
    {
        m_library->setDisabled(QSet<QString>());
        m_library->setAliases({});
        m_page->setSearchText({});
        m_page->setFilter(ExtensionsPage::All);
    }

    void listsEverythingUnderItsGroup()
    {
        // Every command of the launcher is a row, under the id it has there.
        QStringList commands = idsUnder(ExtensionsModel::Lumen) + idsUnder(ExtensionsModel::WindowManagement);
        const QList<Item> items = m_launcher->commandItems();
        QVERIFY(!items.isEmpty());
        for (const Item &item : items)
            QVERIFY2(commands.contains(item.id), qPrintable(item.id));
        QCOMPARE(commands.size(), items.size());
        QVERIFY(idsUnder(ExtensionsModel::Lumen).contains(QStringLiteral("lumen:clipboard")));
        for (const QString &id : idsUnder(ExtensionsModel::WindowManagement))
            QVERIFY2(id.startsWith(QLatin1String("lumen:window-")), qPrintable(id));
        QVERIFY(!idsUnder(ExtensionsModel::WindowManagement).isEmpty());

        QCOMPARE(idsUnder(ExtensionsModel::QuickLinks), QStringList({QStringLiteral("link:GitHub"), QStringLiteral("link:Downloads")}));
        QCOMPARE(idsUnder(ExtensionsModel::Snippets), QStringList({QStringLiteral("snippet:Address"), QStringLiteral("snippet:Signature")}));
        QCOMPARE(idsUnder(ExtensionsModel::Commands), QStringList({QStringLiteral("cmd:Uptime")}));
        QCOMPARE(idsUnder(ExtensionsModel::ScriptCommands),
                 QStringList({QStringLiteral("script:") + QDir::homePath() + QStringLiteral("/.config/lumen/script-commands/hello.sh")}));
        QCOMPARE(idsUnder(ExtensionsModel::Extensions), QStringList({QStringLiteral("ext:Test")}));
        for (const QString &id : idsUnder(ExtensionsModel::Applications))
            QVERIFY2(id.startsWith(QLatin1String("app:")), qPrintable(id));

        // A row reads: name, type, no alias, no hotkey, enabled.
        QCOMPARE(cell(QStringLiteral("link:GitHub"), ExtensionsModel::NameColumn).data().toString(), QStringLiteral("GitHub"));
        QCOMPARE(cell(QStringLiteral("link:GitHub"), ExtensionsModel::NameColumn).data(ExtensionsModel::SubtitleRole).toString(), QStringLiteral("gh"));
        QCOMPARE(cell(QStringLiteral("link:GitHub"), ExtensionsModel::TypeColumn).data().toString(), QStringLiteral("Quick Link"));
        QCOMPARE(cell(QStringLiteral("lumen:clipboard"), ExtensionsModel::TypeColumn).data().toString(), QStringLiteral("Command"));
        QCOMPARE(cell(QStringLiteral("link:GitHub"), ExtensionsModel::EnabledColumn).data(Qt::CheckStateRole).toInt(), int(Qt::Checked));
        const QModelIndex group = m_model->groupIndex(ExtensionsModel::QuickLinks);
        QCOMPARE(group.data().toString(), QStringLiteral("Quick Links"));
        QCOMPARE(group.sibling(group.row(), ExtensionsModel::TypeColumn).data().toString(), QStringLiteral("Group"));
        QCOMPARE(group.sibling(group.row(), ExtensionsModel::AliasColumn).data().toString(), QStringLiteral("--"));
        QCOMPARE(group.sibling(group.row(), ExtensionsModel::HotkeyColumn).data().toString(), QStringLiteral("--"));
    }

    void emptyGroupsAreHidden()
    {
        const QList<Library::Command> commands = m_library->commands();
        m_library->setCommands({});
        QVERIFY(!m_page->isGroupVisible(ExtensionsModel::Commands));
        m_library->setCommands(commands);
        QVERIFY(m_page->isGroupVisible(ExtensionsModel::Commands));
        QVERIFY(m_page->isGroupVisible(ExtensionsModel::Lumen));
    }

    void enabledColumnWritesDisabled()
    {
        const QString id = QStringLiteral("lumen:emoji");
        QVERIFY(m_model->setData(cell(id, ExtensionsModel::EnabledColumn), Qt::Unchecked, Qt::CheckStateRole));
        QVERIFY(m_library->disabled().contains(id));
        QVERIFY(m_library->isDisabled(id));
        QCOMPARE(cell(id, ExtensionsModel::EnabledColumn).data(Qt::CheckStateRole).toInt(), int(Qt::Unchecked));
        const QModelIndex lumen = m_model->groupIndex(ExtensionsModel::Lumen);
        const QModelIndex lumenBox = lumen.sibling(lumen.row(), ExtensionsModel::EnabledColumn);
        QCOMPARE(lumenBox.data(Qt::CheckStateRole).toInt(), int(Qt::PartiallyChecked));
        QVERIFY(m_model->setData(cell(id, ExtensionsModel::EnabledColumn), Qt::Checked, Qt::CheckStateRole));
        QVERIFY(m_library->disabled().isEmpty());
        QCOMPARE(lumenBox.data(Qt::CheckStateRole).toInt(), int(Qt::Checked));

        // A group's box turns all of its rows off, and on again.
        const QModelIndex links = m_model->groupIndex(ExtensionsModel::QuickLinks);
        const QModelIndex linksBox = links.sibling(links.row(), ExtensionsModel::EnabledColumn);
        QVERIFY(m_model->setData(linksBox, Qt::Unchecked, Qt::CheckStateRole));
        QCOMPARE(m_library->disabled(), QSet<QString>({QStringLiteral("link:GitHub"), QStringLiteral("link:Downloads")}));
        QCOMPARE(linksBox.data(Qt::CheckStateRole).toInt(), int(Qt::Unchecked));
        QVERIFY(m_model->setData(linksBox, Qt::Checked, Qt::CheckStateRole));
        QVERIFY(m_library->disabled().isEmpty());
    }

    void clickingTheBoxToggles()
    {
        m_dialog->setCurrentPage(SettingsDialog::ExtensionsPageIndex);
        m_page->select(QStringLiteral("lumen:files"));
        QTreeView *tree = m_page->tree();
        QCoreApplication::processEvents();
        const QRect box = tree->visualRect(cell(QStringLiteral("lumen:files"), ExtensionsModel::EnabledColumn));
        QVERIFY(box.isValid());
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, box.center());
        QVERIFY(m_library->isDisabled(QStringLiteral("lumen:files")));
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, box.center());
        QVERIFY(!m_library->isDisabled(QStringLiteral("lumen:files")));
    }

    void aliasColumnWritesAliases()
    {
        const QString id = QStringLiteral("lumen:clipboard");
        QVERIFY(m_model->setData(cell(id, ExtensionsModel::AliasColumn), QStringLiteral(" cb "), Qt::EditRole));
        QCOMPARE(m_library->aliases().size(), 1);
        QCOMPARE(m_library->aliases().first().alias, QStringLiteral("cb"));
        QCOMPARE(m_library->aliases().first().id, id);
        QCOMPARE(m_library->aliases().first().title, QStringLiteral("Clipboard History"));
        QCOMPARE(cell(id, ExtensionsModel::AliasColumn).data().toString(), QStringLiteral("cb"));

        // Another alias for the same row replaces it.
        QVERIFY(m_model->setData(cell(id, ExtensionsModel::AliasColumn), QStringLiteral("clip"), Qt::EditRole));
        QCOMPARE(m_library->aliases().size(), 1);
        QCOMPARE(m_library->aliases().first().alias, QStringLiteral("clip"));

        // One that another row has is refused, with a message.
        QSignalSpy refused(m_model, &ExtensionsModel::refused);
        QVERIFY(!m_model->setData(cell(QStringLiteral("link:GitHub"), ExtensionsModel::AliasColumn), QStringLiteral("CLIP"), Qt::EditRole));
        QCOMPARE(refused.size(), 1);
        QVERIFY(refused.first().at(1).toString().contains(QStringLiteral("Clipboard History")));
        QCOMPARE(m_library->aliases().size(), 1);
        QVERIFY(part<QWidget>("extensionsMessage")->isVisibleTo(m_page));

        // Empty text removes it.
        QVERIFY(m_model->setData(cell(id, ExtensionsModel::AliasColumn), QString(), Qt::EditRole));
        QVERIFY(m_library->aliases().isEmpty());
    }

    void aliasIsEditedInItsCell()
    {
        m_dialog->setCurrentPage(SettingsDialog::ExtensionsPageIndex);
        const QString id = QStringLiteral("lumen:notes");
        m_page->select(id);
        QTreeView *tree = m_page->tree();
        QCoreApplication::processEvents();
        const QRect alias = tree->visualRect(cell(id, ExtensionsModel::AliasColumn));
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, alias.center());
        auto *field = tree->viewport()->findChild<QLineEdit *>();
        QVERIFY(field);
        QTest::keyClicks(field, QStringLiteral("nn"));
        QTest::keyClick(field, Qt::Key_Return);
        QTRY_COMPARE(m_model->alias(id), QStringLiteral("nn")); // the cell commits once the key event is done
        QCOMPARE(m_library->aliases().first().id, id);
        // The details pane shows the same, and edits it too.
        auto *paneAlias = part<QLineEdit>("detailAlias");
        QCOMPARE(paneAlias->text(), QStringLiteral("nn"));
        paneAlias->setFocus();
        paneAlias->selectAll();
        QTest::keyClicks(paneAlias, QStringLiteral("note"));
        QTest::keyClick(paneAlias, Qt::Key_Return);
        QCOMPARE(m_library->aliases().first().alias, QStringLiteral("note"));
        QCOMPARE(cell(id, ExtensionsModel::AliasColumn).data().toString(), QStringLiteral("note"));

        // Moving to another row while a cell is being edited saves it and
        // lands on that row.
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, alias.center());
        field = tree->viewport()->findChild<QLineEdit *>();
        QVERIFY(field);
        field->selectAll();
        QTest::keyClicks(field, QStringLiteral("jot"));
        const QString other = QStringLiteral("lumen:files");
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, tree->visualRect(cell(other, ExtensionsModel::TypeColumn)).center());
        QTRY_COMPARE(m_model->alias(id), QStringLiteral("jot"));
        QCOMPARE(m_page->currentId(), other);
        QCOMPARE(tree->currentIndex().data(ExtensionsModel::IdRole).toString(), other);
        QCOMPARE(part<QLineEdit>("detailAlias")->text(), QString());
    }

    void hotkeyColumnWritesHotkeys()
    {
        const QString id = QStringLiteral("lumen:emoji");
        const QKeySequence keys(Qt::META | Qt::CTRL | Qt::Key_E);
        QVERIFY(m_model->setData(cell(id, ExtensionsModel::HotkeyColumn), QVariant::fromValue(keys), Qt::EditRole));
        QCOMPARE(m_launcher->appHotkeys()->commandKeys(id), keys);
        QCOMPARE(cell(id, ExtensionsModel::HotkeyColumn).data().toString(), keys.toString(QKeySequence::NativeText));
        QCOMPARE(m_model->hotkey(id), keys);
        // Cleared, it is removed.
        QVERIFY(m_model->setData(cell(id, ExtensionsModel::HotkeyColumn), QVariant::fromValue(QKeySequence()), Qt::EditRole));
        QVERIFY(m_launcher->appHotkeys()->commandKeys(id).isEmpty());
        QVERIFY(cell(id, ExtensionsModel::HotkeyColumn).data().toString().isEmpty());
    }

    void chipsAndSearchNarrowTheRows()
    {
        const int commands = m_model->rowCount(m_model->groupIndex(ExtensionsModel::Lumen));
        QCOMPARE(m_page->visibleRows(ExtensionsModel::Lumen), commands);
        QVERIFY(m_page->isGroupVisible(ExtensionsModel::QuickLinks));

        m_page->setFilter(ExtensionsPage::QuickLinksFilter);
        for (int group = 0; group < ExtensionsModel::GroupCount; ++group)
            QCOMPARE(m_page->isGroupVisible(ExtensionsModel::Group(group)), group == ExtensionsModel::QuickLinks);
        QCOMPARE(m_page->visibleRows(ExtensionsModel::QuickLinks), 2);
        QVERIFY(m_page->tree()->isExpanded(m_model->groupIndex(ExtensionsModel::QuickLinks)));

        m_page->setFilter(ExtensionsPage::CommandsFilter);
        QVERIFY(m_page->isGroupVisible(ExtensionsModel::Lumen));
        QVERIFY(m_page->isGroupVisible(ExtensionsModel::Commands));
        QVERIFY(!m_page->isGroupVisible(ExtensionsModel::QuickLinks));
        QVERIFY(!m_page->isGroupVisible(ExtensionsModel::Applications));

        m_page->setFilter(ExtensionsPage::ScriptsFilter);
        QCOMPARE(m_page->visibleRows(ExtensionsModel::ScriptCommands), 1);
        QVERIFY(!m_page->isGroupVisible(ExtensionsModel::Lumen));
        m_page->setFilter(ExtensionsPage::ExtensionsFilter);
        QCOMPARE(m_page->visibleRows(ExtensionsModel::Extensions), 1);
        m_page->setFilter(ExtensionsPage::All);

        // The search keeps the rows whose name has the text, in open groups.
        m_page->tree()->collapse(m_model->groupIndex(ExtensionsModel::Snippets));
        m_page->setSearchText(QStringLiteral("addr"));
        QCOMPARE(m_page->visibleRows(ExtensionsModel::Snippets), 1);
        QVERIFY(m_page->tree()->isExpanded(m_model->groupIndex(ExtensionsModel::Snippets)));
        QVERIFY(!m_page->isGroupVisible(ExtensionsModel::QuickLinks));
        QVERIFY(!m_page->isGroupVisible(ExtensionsModel::Lumen));
        m_page->setSearchText(QStringLiteral("clipboard"));
        QVERIFY(m_page->visibleRows(ExtensionsModel::Lumen) >= 1);
        QVERIFY(m_page->visibleRows(ExtensionsModel::Lumen) < commands);
        // With a chip as well, both apply.
        m_page->setFilter(ExtensionsPage::QuickLinksFilter);
        QVERIFY(!m_page->isGroupVisible(ExtensionsModel::Lumen));
        m_page->setFilter(ExtensionsPage::All);
        // Cleared, everything is back and the groups are as they were.
        m_page->setSearchText({});
        QCOMPARE(m_page->visibleRows(ExtensionsModel::Lumen), commands);
        QVERIFY(!m_page->tree()->isExpanded(m_model->groupIndex(ExtensionsModel::Snippets)));
    }

    void detailsPaneEditsAQuickLink()
    {
        m_dialog->setCurrentPage(SettingsDialog::ExtensionsPageIndex);
        m_page->select(QStringLiteral("link:GitHub"));
        auto *name = part<QLineEdit>("detailName");
        auto *url = part<QLineEdit>("detailUrl");
        auto *keyword = part<QLineEdit>("detailKeyword");
        QVERIFY(name && url && keyword);
        QVERIFY(url->isVisibleTo(m_page));
        QVERIFY(!part<QWidget>("detailText")->isVisibleTo(m_page));
        QCOMPARE(name->text(), QStringLiteral("GitHub"));
        QCOMPARE(keyword->text(), QStringLiteral("gh"));
        QCOMPARE(url->text(), QStringLiteral("https://github.com/search?q={query}"));

        url->setFocus();
        url->selectAll();
        QTest::keyClicks(url, QStringLiteral("https://github.com/issues?q={query}"));
        QCOMPARE(m_library->quickLinks().first().target, QStringLiteral("https://github.com/issues?q={query}"));
        QCOMPARE(m_library->quickLinks().first().name, QStringLiteral("GitHub"));
        QCOMPARE(m_library->quickLinks().size(), 2);
        // The row stays selected and the field keeps what was typed.
        QCOMPARE(m_page->currentId(), QStringLiteral("link:GitHub"));
        QCOMPARE(url->text(), QStringLiteral("https://github.com/issues?q={query}"));
        QCOMPARE(m_page->tree()->currentIndex().data(ExtensionsModel::IdRole).toString(), QStringLiteral("link:GitHub"));
    }

    void detailsPaneEditsASnippetAndACommand()
    {
        m_page->select(QStringLiteral("snippet:Signature"));
        auto *text = part<QPlainTextEdit>("detailText");
        QVERIFY(text->isVisibleTo(m_page));
        QCOMPARE(text->toPlainText(), QStringLiteral("Kind regards"));
        text->setFocus();
        text->selectAll();
        QTest::keyClicks(text, QStringLiteral("All the best"));
        QCOMPARE(m_library->snippets().at(1).text, QStringLiteral("All the best"));

        m_page->select(QStringLiteral("cmd:Uptime"));
        auto *command = part<QLineEdit>("detailCommand");
        QVERIFY(command->isVisibleTo(m_page));
        QCOMPARE(command->text(), QStringLiteral("uptime"));
        command->setFocus();
        command->selectAll();
        QTest::keyClicks(command, QStringLiteral("uptime -p"));
        QCOMPARE(m_library->commands().first().command, QStringLiteral("uptime -p"));
        QCOMPARE(m_library->commands().first().output, Library::Command::Notify);
    }

    void renamingCarriesAliasAndState()
    {
        const QString oldId = QStringLiteral("link:Downloads");
        QVERIFY(m_model->setData(cell(oldId, ExtensionsModel::AliasColumn), QStringLiteral("dl"), Qt::EditRole));
        QVERIFY(m_model->setData(cell(oldId, ExtensionsModel::EnabledColumn), Qt::Unchecked, Qt::CheckStateRole));
        m_page->select(oldId);
        auto *name = part<QLineEdit>("detailName");
        name->setFocus();
        name->selectAll();
        QTest::keyClicks(name, QStringLiteral("My Downloads"));
        // Nothing changes until the name is confirmed.
        QCOMPARE(m_library->quickLinks().at(1).name, QStringLiteral("Downloads"));
        QTest::keyClick(name, Qt::Key_Return);
        const QString newId = QStringLiteral("link:My Downloads");
        QCOMPARE(m_library->quickLinks().at(1).name, QStringLiteral("My Downloads"));
        QCOMPARE(m_library->quickLinks().at(1).target, QStringLiteral("~/Downloads"));
        QCOMPARE(m_library->aliases().size(), 1);
        QCOMPARE(m_library->aliases().first().id, newId);
        QCOMPARE(m_library->aliases().first().title, QStringLiteral("My Downloads"));
        QCOMPARE(m_library->disabled(), QSet<QString>({newId}));
        QCOMPARE(m_page->currentId(), newId);
        QCOMPARE(m_page->tree()->currentIndex().data(ExtensionsModel::IdRole).toString(), newId);

        // A name that is taken is refused.
        name->selectAll();
        QTest::keyClicks(name, QStringLiteral("GitHub"));
        QTest::keyClick(name, Qt::Key_Return);
        QCOMPARE(m_library->quickLinks().at(1).name, QStringLiteral("My Downloads"));
        QCOMPARE(name->text(), QStringLiteral("My Downloads"));

        name->selectAll();
        QTest::keyClicks(name, QStringLiteral("Downloads"));
        QTest::keyClick(name, Qt::Key_Return);
        QCOMPARE(m_library->quickLinks().at(1).name, QStringLiteral("Downloads"));
    }

    void changesFromElsewhereKeepTheSelection()
    {
        m_page->select(QStringLiteral("snippet:Address"));
        QList<Library::Snippet> snippets = m_library->snippets();
        snippets.prepend({QStringLiteral("Zip"), {}, QStringLiteral("T5K")});
        m_library->setSnippets(snippets);
        QCOMPARE(idsUnder(ExtensionsModel::Snippets).first(), QStringLiteral("snippet:Zip"));
        QCOMPARE(m_page->currentId(), QStringLiteral("snippet:Address"));
        QCOMPARE(m_page->tree()->currentIndex().data(ExtensionsModel::IdRole).toString(), QStringLiteral("snippet:Address"));
        QCOMPARE(part<QLineEdit>("detailName")->text(), QStringLiteral("Address"));
        snippets.removeFirst();
        m_library->setSnippets(snippets);
        QCOMPARE(m_page->currentId(), QStringLiteral("snippet:Address"));
    }

    void addingFromTheLauncher()
    {
        const int before = m_library->quickLinks().size();
        m_dialog->showTab(Launcher::QuickLinksTab, true);
        QCOMPARE(m_dialog->currentPage(), int(SettingsDialog::ExtensionsPageIndex));
        QCOMPARE(m_library->quickLinks().size(), before + 1);
        QCOMPARE(m_library->quickLinks().last().name, QStringLiteral("New Link"));
        QCOMPARE(m_page->currentId(), QStringLiteral("link:New Link"));
        QCOMPARE(m_page->tree()->currentIndex().data(ExtensionsModel::IdRole).toString(), QStringLiteral("link:New Link"));
        QVERIFY(m_page->tree()->isExpanded(m_model->groupIndex(ExtensionsModel::QuickLinks)));
        auto *name = part<QLineEdit>("detailName");
        QCOMPARE(name->text(), QStringLiteral("New Link"));
        QVERIFY(name->isVisibleTo(m_page));

        // Removing it again selects its group, which offers to add one.
        QVERIFY(m_model->setData(cell(QStringLiteral("link:New Link"), ExtensionsModel::AliasColumn), QStringLiteral("nl"), Qt::EditRole));
        part<QPushButton>("detailRemove")->click();
        QCOMPARE(m_library->quickLinks().size(), before);
        QVERIFY(m_library->aliases().isEmpty());
        QCOMPARE(m_page->currentId(), ExtensionsModel::groupId(ExtensionsModel::QuickLinks));
        QVERIFY(part<QWidget>("detailAdd")->isVisibleTo(m_page));
        QVERIFY(part<QWidget>("detailReadyMade")->isVisibleTo(m_page));

        m_dialog->showTab(Launcher::SnippetsTab, true);
        QCOMPARE(m_page->currentId(), QStringLiteral("snippet:New Snippet"));
        part<QPushButton>("detailRemove")->click();
        m_dialog->showTab(Launcher::CommandsTab, true);
        QCOMPARE(m_page->currentId(), QStringLiteral("cmd:New Command"));
        QCOMPARE(m_library->commands().last().command, QStringLiteral("echo {query}"));
        part<QPushButton>("detailRemove")->click();
        QCOMPARE(m_library->commands().size(), 1);
    }

    void everyOldTabLandsOnAPage()
    {
        auto *pages = m_dialog->findChild<QStackedWidget *>(QStringLiteral("settingsPages"));
        QVERIFY(pages);
        const QList<std::pair<Launcher::SettingsTab, SettingsDialog::Page>> places{
            {Launcher::GeneralTab, SettingsDialog::GeneralPage},     {Launcher::SnippetsTab, SettingsDialog::ExtensionsPageIndex},
            {Launcher::QuickLinksTab, SettingsDialog::ExtensionsPageIndex}, {Launcher::CommandsTab, SettingsDialog::ExtensionsPageIndex},
            {Launcher::CalendarTab, SettingsDialog::AdvancedPage},   {Launcher::FocusTab, SettingsDialog::AdvancedPage}};
        for (const auto &[tab, page] : places) {
            m_launcher->openSettings(tab, false);
            QVERIFY(m_dialog->isVisible());
            QCOMPARE(m_dialog->currentPage(), int(page));
            QVERIFY(pages->currentWidget()->isVisible());
            QVERIFY(m_dialog->findChild<QAbstractButton *>(QStringLiteral("tab-%1").arg(int(page)))->isChecked());
        }
        m_dialog->showTab(Launcher::SnippetsTab, false);
        QCOMPARE(m_page->currentId(), ExtensionsModel::groupId(ExtensionsModel::Snippets));
        QVERIFY(m_page->tree()->isExpanded(m_model->groupIndex(ExtensionsModel::Snippets)));
        m_dialog->showTab(Launcher::CommandsTab, false);
        QCOMPARE(m_page->currentId(), ExtensionsModel::groupId(ExtensionsModel::Commands));

        // The toolbar reaches all five.
        for (int page = SettingsDialog::GeneralPage; page <= SettingsDialog::AboutPage; ++page) {
            m_dialog->findChild<QAbstractButton *>(QStringLiteral("tab-%1").arg(page))->click();
            QCOMPARE(m_dialog->currentPage(), page);
            QVERIFY(pages->currentWidget()->isVisible());
        }
    }

    void pictures()
    {
        if (!qEnvironmentVariableIsSet("LUMEN_SETTINGS_SHOTS"))
            QSKIP("set LUMEN_SETTINGS_SHOTS to a folder to save pictures of the pages");
        m_launcher->appHotkeys()->setCommand(QStringLiteral("lumen:emoji"), QStringLiteral("Search Emoji"), QKeySequence(Qt::META | Qt::CTRL | Qt::Key_E), nullptr);
        m_library->setAliases({{QStringLiteral("cb"), QStringLiteral("lumen:clipboard"), QStringLiteral("Clipboard History")},
                               {QStringLiteral("gh"), QStringLiteral("link:GitHub"), QStringLiteral("GitHub")}});
        m_library->setDisabled(QSet<QString>({QStringLiteral("lumen:tabs")}));
        part<QWidget>("extensionsMessage")->hide();
        // One theme per run, chosen in main(): icons already loaded keep
        // the colours they were loaded with.
        const QLatin1String suffix(qEnvironmentVariable("LUMEN_SETTINGS_THEME") == QLatin1String("dark") ? "dark" : "light");
        m_dialog->showTab(Launcher::GeneralTab, false);
        grab(QStringLiteral("general-") + suffix);
        m_dialog->setCurrentPage(SettingsDialog::ExtensionsPageIndex);
        m_page->select({});
        m_page->tree()->collapse(m_model->groupIndex(ExtensionsModel::QuickLinks));
        m_page->tree()->collapse(m_model->groupIndex(ExtensionsModel::Snippets));
        m_page->tree()->collapse(m_model->groupIndex(ExtensionsModel::Commands));
        m_page->tree()->expand(m_model->groupIndex(ExtensionsModel::Lumen));
        m_page->tree()->scrollToTop();
        grab(QStringLiteral("extensions-") + suffix);
        m_page->select(QStringLiteral("link:GitHub"));
        m_page->tree()->collapse(m_model->groupIndex(ExtensionsModel::Lumen));
        m_page->tree()->scrollToTop();
        grab(QStringLiteral("extensions-detail-") + suffix);
        m_dialog->setCurrentPage(SettingsDialog::AiPage);
        grab(QStringLiteral("ai-") + suffix);
        m_dialog->setCurrentPage(SettingsDialog::AdvancedPage);
        auto *pages = m_dialog->findChild<QStackedWidget *>(QStringLiteral("settingsPages"));
        qobject_cast<QScrollArea *>(pages->currentWidget())->verticalScrollBar()->setValue(0);
        grab(QStringLiteral("advanced-") + suffix);
        m_dialog->setCurrentPage(SettingsDialog::AboutPage);
        grab(QStringLiteral("about-") + suffix);
    }
};

int main(int argc, char **argv)
{
    // A throw-away home folder: the real settings are never touched.
    QTemporaryDir home;
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", (home.path() + QStringLiteral("/.config")).toUtf8());
    qputenv("XDG_DATA_HOME", (home.path() + QStringLiteral("/.local/share")).toUtf8());
    qputenv("XDG_STATE_HOME", (home.path() + QStringLiteral("/.local/state")).toUtf8());
    qputenv("LUMEN_EXPAND_SOCKET", QDir(home.path()).filePath(QStringLiteral("expand.socket")).toUtf8());

    // An extension and a Raycast script command, for their groups.
    QDir(home.path()).mkpath(QStringLiteral(".config/lumen/extensions"));
    QFile ext(QDir(home.path()).filePath(QStringLiteral(".config/lumen/extensions/test-ext")));
    if (!ext.open(QIODevice::WriteOnly))
        return 1;
    ext.write("#!/bin/sh\ncase \"$1\" in\n"
              "info) echo '{\"name\": \"Test\", \"keyword\": \"tx\", \"description\": \"Results for testing\"}' ;;\n"
              "search) printf '[{\"title\": \"Result for %s\", \"copy\": \"%s\"}]' \"$2\" \"$2\" ;;\n"
              "esac\n");
    ext.close();
    ext.setPermissions(ext.permissions() | QFileDevice::ExeOwner);
    QDir(home.path()).mkpath(QStringLiteral(".config/lumen/script-commands"));
    QFile script(QDir(home.path()).filePath(QStringLiteral(".config/lumen/script-commands/hello.sh")));
    if (!script.open(QIODevice::WriteOnly))
        return 1;
    script.write("#!/bin/sh\n"
                 "# @raycast.schemaVersion 1\n# @raycast.title Say Hello\n# @raycast.mode fullOutput\n"
                 "# @raycast.packageName Greetings\n# @raycast.description Greets someone\n"
                 "echo Hello\n");
    script.close();

    // The pictures want real icons in the colours of the theme. Those come
    // from KDE's platform theme (run with QT_QPA_PLATFORMTHEME=kde), which
    // reads the colour scheme and icon theme put here.
    const bool pictures = qEnvironmentVariableIsSet("LUMEN_SETTINGS_SHOTS");
    const bool dark = qEnvironmentVariable("LUMEN_SETTINGS_THEME") == QLatin1String("dark");
    if (pictures) {
        QFile scheme(dark ? QStringLiteral("/usr/share/color-schemes/BreezeDark.colors") : QStringLiteral("/usr/share/color-schemes/BreezeLight.colors"));
        QFile globals(home.path() + QStringLiteral("/.config/kdeglobals"));
        if (!scheme.open(QIODevice::ReadOnly) || !globals.open(QIODevice::WriteOnly))
            return 1;
        globals.write(scheme.readAll());
        globals.write(dark ? "\n[Icons]\nTheme=breeze-dark\n" : "\n[Icons]\nTheme=breeze\n");
    }

    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    if (pictures) {
        Theme::apply(dark ? QStringLiteral("midnight") : QStringLiteral("light"), QStringLiteral("system"));
    }
    SettingsTest test;
    const int failures = QTest::qExec(&test, argc, argv);
    // Skip the teardown, as lumen's main() does: KRunner's plugin threads can
    // outlive the application object.
    home.remove();
    std::_Exit(failures);
}

#include "settingstest.moc"
