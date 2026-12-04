#pragma once

#include <QIcon>
#include <QKeySequence>
#include <QList>
#include <QString>

#include <functional>

// Something the user can do with a result. The first action of an item is
// its primary one (Enter); the rest appear in the actions list (Ctrl+K).
struct Action {
    QString text;
    QString iconName;
    QKeySequence shortcut;
    std::function<void()> run;
    bool keepOpen = false; // the launcher stays open after running it
    bool asksArguments = false; // it opens the argument fields (Tab does too)
};

// A line of the preview pane's "Information" panel: "Application · Kate".
struct Fact {
    QString label;
    QString value;
    QIcon icon; // drawn before the value (an app's icon), or null
};

// One row in the result list.
struct Item {
    QString id;       // stable identifier, used for usage ranking
    QString title;
    QString subtitle;
    QString kind;     // shown on the right: "Application", "Command", ...
    bool keyKind = false; // the kind is a keyboard shortcut, drawn as key caps
    QIcon icon;
    qreal score = 0;  // higher is better; see fuzzy.h for the scale
    qreal fraction = -1; // 0–1 draws a small bar under the text (memory used, a timer's progress); -1 for none
    QString filePath; // set for local files, enables Quick Look
    QString previewText; // shown in the preview pane when there is no file
    bool markdown = false; // previewText is Markdown, shown rendered
    bool monospace = false; // previewText is a program's output, shown in a fixed-pitch font
    QString previewImage; // an image shown in the preview pane instead (window thumbnails)
    QString section; // rows of a view grouped under a label ("Today", "Yesterday"): the first of each run shows it
    QList<Fact> facts; // listed under the preview as "Information"
    bool bareIcon = false; // the icon is a glyph drawn for the row: shown without the tile behind it
    QString expression; // set on the calculation shown as the calculator card: what was typed
    QList<Action> actions;
};
