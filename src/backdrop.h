#pragma once

#include <QImage>
#include <QObject>

// A picture of the screen as it is just before the launcher shows, for the
// glass to bend at its rim and to frost behind its body. Taken through
// KWin's ScreenShot2 interface (Wayland; Lumen's desktop entry asks for it),
// off the main thread, once per opening: the picture holds no trace of the
// launcher, so it serves wherever the panel moves or grows. Without one
// (X11, no permission, a failed call) the glass is drawn plain. Nothing is
// captured or kept while the launcher is hidden.
class Backdrop : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    // Asks for the active screen; ready() follows when the picture is in.
    void capture();
    // Forgets the picture, and any on its way.
    void clear();

    bool isReady() const { return !m_sharp.isNull(); }
    const QImage &sharp() const { return m_sharp; } // Format_RGB32, as captured
    const QImage &frost() const { return m_frost; } // the same, blurred

Q_SIGNALS:
    void ready();

private:
    struct Pictures {
        QImage sharp;
        QImage frost;
    };
    static Pictures read(int fd, int width, int height, int stride, QImage::Format format);

    QImage m_sharp;
    QImage m_frost;
    int m_generation = 0; // a reply for an older request is dropped
};
