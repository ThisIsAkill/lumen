#include "appindex.h"

#include <KApplicationTrader>
#include <KSycoca>

#include <QHash>
#include <QObject>

#include <algorithm>

namespace
{

struct Index {
    QHash<QString, KService::Ptr> byName;
    QHash<QString, KService::Ptr> byDesktopName;
    QHash<QString, KService::Ptr> byProgram;
    QList<KService::Ptr> all;
    int generation = 0;
    bool built = false;
};

Index &index()
{
    static Index i;
    static const bool watching = [] {
        // Installing or removing an app rebuilds the database: start again.
        QObject::connect(KSycoca::self(), &KSycoca::databaseChanged, [] { index().built = false; });
        return true;
    }();
    Q_UNUSED(watching);
    if (!i.built) {
        const int generation = i.generation + 1;
        i = Index{};
        i.generation = generation;
        for (const KService::Ptr &s : KApplicationTrader::query([](const KService::Ptr &s) { return !s->noDisplay(); })) {
            if (!i.byName.contains(s->name())) { // the first wins, as the old lookups did
                i.byName.insert(s->name(), s);
                i.all << s;
            }
            if (!i.byDesktopName.contains(s->desktopEntryName()))
                i.byDesktopName.insert(s->desktopEntryName(), s);
            const QString program = s->exec().section(u' ', 0, 0);
            if (!program.isEmpty() && !i.byProgram.contains(program))
                i.byProgram.insert(program, s);
        }
        std::sort(i.all.begin(), i.all.end(),
                  [](const KService::Ptr &a, const KService::Ptr &b) { return a->name().localeAwareCompare(b->name()) < 0; });
        i.built = true;
    }
    return i;
}

} // namespace

const QList<KService::Ptr> &AppIndex::all()
{
    return index().all;
}

int AppIndex::generation()
{
    return index().generation;
}

KService::Ptr AppIndex::byName(const QString &name)
{
    return index().byName.value(name);
}

KService::Ptr AppIndex::byPackage(const QString &packageName)
{
    const Index &i = index();
    if (const KService::Ptr s = i.byDesktopName.value(packageName.toLower()))
        return s;
    return i.byProgram.value(packageName);
}
