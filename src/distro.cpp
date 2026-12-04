#include "distro.h"

#include <QFile>
#include <QHash>
#include <QObject>

namespace
{

// "KEY=value" or KEY="value" lines; quotes and comments removed.
QHash<QString, QString> parseOsRelease(const QString &text)
{
    QHash<QString, QString> values;
    for (const QString &raw : text.split(u'\n')) {
        const QString line = raw.trimmed();
        const qsizetype eq = line.indexOf(u'=');
        if (line.startsWith(u'#') || eq <= 0)
            continue;
        QString value = line.mid(eq + 1).trimmed();
        if (value.size() >= 2 && (value.front() == u'"' || value.front() == u'\'') && value.back() == value.front())
            value = value.mid(1, value.size() - 2);
        values.insert(line.left(eq), value);
    }
    return values;
}

} // namespace

Distro Distro::fromOsRelease(const QString &osRelease, bool ostree)
{
    const QHash<QString, QString> values = parseOsRelease(osRelease);
    Distro d;
    d.id = values.value(QStringLiteral("ID")).toLower();
    d.name = values.value(QStringLiteral("NAME"), values.value(QStringLiteral("PRETTY_NAME")));
    const QStringList ids = QStringList{d.id} + values.value(QStringLiteral("ID_LIKE")).toLower().split(u' ', Qt::SkipEmptyParts);
    for (const QString &id : ids) {
        if (id == QLatin1String("arch") || id == QLatin1String("archlinux"))
            d.family = Arch;
        else if (id == QLatin1String("debian") || id == QLatin1String("ubuntu"))
            d.family = Debian;
        else if (id == QLatin1String("fedora") || id == QLatin1String("rhel") || id == QLatin1String("centos"))
            d.family = Fedora;
        else if (id.startsWith(QLatin1String("opensuse")) || id == QLatin1String("suse") || id == QLatin1String("sles"))
            d.family = Suse;
        else
            continue;
        break;
    }
    if (d.name.isEmpty())
        d.name = d.id;
    d.ubuntu = ids.contains(QLatin1String("ubuntu"));
    d.rolling = d.id == QLatin1String("opensuse-tumbleweed") || d.id == QLatin1String("opensuse-slowroll");
    d.immutable = ostree || d.id == QLatin1String("steamos") || d.id == QLatin1String("opensuse-microos")
        || d.id == QLatin1String("opensuse-aeon") || d.id == QLatin1String("opensuse-kalpa");
    return d;
}

const Distro &Distro::current()
{
    static const Distro distro = [] {
        QFile file(QStringLiteral("/etc/os-release"));
        if (!file.open(QIODevice::ReadOnly)) {
            file.setFileName(QStringLiteral("/usr/lib/os-release"));
            (void)file.open(QIODevice::ReadOnly);
        }
        return fromOsRelease(QString::fromUtf8(file.readAll()), QFile::exists(QStringLiteral("/run/ostree-booted")));
    }();
    return distro;
}

QString Distro::packageTool() const
{
    if (immutable)
        return {};
    switch (family) {
    case Arch:
        return QStringLiteral("pacman");
    case Debian:
        return QStringLiteral("apt");
    case Fedora:
        return QStringLiteral("dnf");
    case Suse:
        return QStringLiteral("zypper");
    case Unknown:
        break;
    }
    return {};
}

QString Distro::installHint(const QStringList &packages) const
{
    const QString list = packages.join(u' ');
    if (immutable) {
        if (family == Fedora)
            return QStringLiteral("rpm-ostree install %1").arg(list);
        if (family == Suse)
            return QStringLiteral("sudo transactional-update pkg install %1").arg(list);
        return QObject::tr("install %1 (e.g. in a distrobox)").arg(list);
    }
    switch (family) {
    case Arch:
        return QStringLiteral("sudo pacman -S %1").arg(list);
    case Debian:
        return QStringLiteral("sudo apt install %1").arg(list);
    case Fedora:
        return QStringLiteral("sudo dnf install %1").arg(list);
    case Suse:
        return QStringLiteral("sudo zypper install %1").arg(list);
    case Unknown:
        break;
    }
    return QObject::tr("install %1 with your package manager").arg(list);
}

QStringList Distro::ocrPackages(const QString &language, bool withEngine) const
{
    QString engine = QStringLiteral("tesseract");
    QString data;
    switch (family) {
    case Arch:
        data = QStringLiteral("tesseract-data-") + language;
        break;
    case Debian:
        engine = QStringLiteral("tesseract-ocr");
        data = QStringLiteral("tesseract-ocr-") + QString(language).replace(u'_', u'-').toLower();
        break;
    case Fedora:
        data = QStringLiteral("tesseract-langpack-") + language;
        break;
    case Suse: {
        // openSUSE names the data by the language's English name.
        static const QHash<QString, QString> names{
            {QStringLiteral("eng"), QStringLiteral("english")}, {QStringLiteral("deu"), QStringLiteral("german")},
            {QStringLiteral("fra"), QStringLiteral("french")},  {QStringLiteral("spa"), QStringLiteral("spanish")},
            {QStringLiteral("ita"), QStringLiteral("italian")}, {QStringLiteral("por"), QStringLiteral("portuguese")},
            {QStringLiteral("nld"), QStringLiteral("dutch")},   {QStringLiteral("rus"), QStringLiteral("russian")},
            {QStringLiteral("pol"), QStringLiteral("polish")},
        };
        engine = QStringLiteral("tesseract-ocr");
        if (names.contains(language))
            data = QStringLiteral("tesseract-ocr-traineddata-") + names.value(language);
        break;
    }
    case Unknown:
        break;
    }
    QStringList out;
    if (withEngine)
        out << engine;
    if (!data.isEmpty())
        out << data;
    return out;
}

QUrl Distro::packagePage(const QString &package) const
{
    const QString name = QString::fromUtf8(QUrl::toPercentEncoding(package));
    switch (family) {
    case Arch:
        return QUrl(QStringLiteral("https://archlinux.org/packages/?q=") + name);
    case Debian:
        return QUrl((ubuntu ? QStringLiteral("https://packages.ubuntu.com/search?keywords=") : QStringLiteral("https://packages.debian.org/search?keywords="))
                    + name);
    case Fedora:
        return QUrl(QStringLiteral("https://packages.fedoraproject.org/search?query=") + name);
    case Suse:
        return QUrl(QStringLiteral("https://software.opensuse.org/package/") + name);
    case Unknown:
        break;
    }
    return QUrl(QStringLiteral("https://pkgs.org/search/?q=") + name);
}

QList<Distro::Link> Distro::links() const
{
    switch (family) {
    case Arch:
        return {{QStringLiteral("ArchWiki"), QStringLiteral("aw"), QStringLiteral("https://wiki.archlinux.org/index.php?search={query}")},
                {QStringLiteral("Arch User Repository"), QStringLiteral("aur"), QStringLiteral("https://aur.archlinux.org/packages?K={query}")},
                {QStringLiteral("Arch Packages"), QStringLiteral("ap"), QStringLiteral("https://archlinux.org/packages/?q={query}")}};
    case Debian:
        if (ubuntu)
            return {{QStringLiteral("Ubuntu Packages"), QStringLiteral("up"), QStringLiteral("https://packages.ubuntu.com/search?keywords={query}")},
                    {QStringLiteral("Ask Ubuntu"), QStringLiteral("au"), QStringLiteral("https://askubuntu.com/search?q={query}")}};
        return {{QStringLiteral("Debian Wiki"), QStringLiteral("dw"), QStringLiteral("https://wiki.debian.org/FrontPage?action=fullsearch&value={query}")},
                {QStringLiteral("Debian Packages"), QStringLiteral("dp"), QStringLiteral("https://packages.debian.org/search?keywords={query}")}};
    case Fedora:
        return {{QStringLiteral("Fedora Packages"), QStringLiteral("fp"), QStringLiteral("https://packages.fedoraproject.org/search?query={query}")},
                {QStringLiteral("Fedora Discussion"), QStringLiteral("askf"), QStringLiteral("https://discussion.fedoraproject.org/search?q={query}")}};
    case Suse:
        return {{QStringLiteral("openSUSE Software"), QStringLiteral("os"), QStringLiteral("https://software.opensuse.org/search?q={query}")},
                {QStringLiteral("openSUSE Wiki"), QStringLiteral("ow"), QStringLiteral("https://en.opensuse.org/index.php?search={query}")}};
    case Unknown:
        break;
    }
    return {};
}
