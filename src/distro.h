#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

// The Linux distribution Lumen runs on, read from /etc/os-release, and what
// differs between distributions: the package manager, package names in
// hints, package pages and the distribution's own sites.
struct Distro {
    enum Family { Unknown, Arch, Debian, Fedora, Suse };

    Family family = Unknown;
    QString id;           // "cachyos", "ubuntu", "fedora", "opensuse-tumbleweed"
    QString name;         // "CachyOS Linux", "Ubuntu", "Fedora Linux"
    bool ubuntu = false;  // Ubuntu or built on it (KDE neon, Kubuntu, Mint, Pop)
    bool rolling = false; // openSUSE Tumbleweed/Slowroll: upgrades with "zypper dup"
    // An image-based system (Fedora Atomic, openSUSE Aeon/Kalpa/MicroOS,
    // SteamOS): its package manager can't install into the running system,
    // so software comes from Flatpak.
    bool immutable = false;

    static const Distro &current();
    // osRelease: the text of /etc/os-release; ostree: /run/ostree-booted exists.
    static Distro fromOsRelease(const QString &osRelease, bool ostree = false);

    // The package manager Lumen drives: "pacman", "apt", "dnf", "zypper", or
    // "" when there is none it can use (unknown or immutable).
    QString packageTool() const;
    // The command a person types to install packages, for hints:
    // "sudo apt install tesseract-ocr".
    QString installHint(const QStringList &packages) const;
    // Tesseract and the data for one language ("eng", "deu", "chi_sim").
    // Without the engine: only the language data (empty when unknown here).
    QStringList ocrPackages(const QString &language, bool withEngine = true) const;
    // The page of a package of this distribution, for "Open Package Page".
    QUrl packagePage(const QString &package) const;

    struct Link {
        QString name;
        QString keyword;
        QString url; // {query} is replaced by the search
    };
    // The distribution's wiki and package search, for quick links.
    QList<Link> links() const;
};
