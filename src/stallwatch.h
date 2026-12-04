#pragma once

// Reports freezes of the GUI thread. While armed (the launcher is on screen),
// a watcher thread checks that the event loop keeps running; when it stops
// for longer than StallThreshold, the GUI thread's backtrace goes to stderr
// (the journal, under the systemd unit) so the cause can be found later.
// Resolve frames with: addr2line -Cfpie ~/.local/bin/lumen <offset>
namespace StallWatch
{
// Call once from the GUI thread, after QApplication exists.
void install();
void setArmed(bool armed);
}
