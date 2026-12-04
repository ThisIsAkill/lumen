#include "backdrop.h"

#include <QDBusConnection>
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusUnixFileDescriptor>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QtConcurrentRun>

#include <fcntl.h>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcBackdrop, "lumen.backdrop", QtWarningMsg)

namespace
{

constexpr int FrostShrink = 8; // the blur works on a picture this much smaller
constexpr int FrostRadius = 2; // of each box pass, in its pixels
constexpr int FrostPasses = 3;

// One box blur along rows of an RGB32 picture.
QImage boxBlurRows(const QImage &in, int radius)
{
    QImage out(in.size(), in.format());
    const int w = in.width();
    const int span = 2 * radius + 1;
    for (int y = 0; y < in.height(); ++y) {
        const QRgb *src = reinterpret_cast<const QRgb *>(in.constScanLine(y));
        QRgb *dst = reinterpret_cast<QRgb *>(out.scanLine(y));
        int r = 0, g = 0, b = 0;
        for (int i = -radius; i <= radius; ++i) {
            const QRgb c = src[std::clamp(i, 0, w - 1)];
            r += qRed(c), g += qGreen(c), b += qBlue(c);
        }
        for (int x = 0; x < w; ++x) {
            dst[x] = qRgb(r / span, g / span, b / span);
            const QRgb leave = src[std::max(x - radius, 0)], enter = src[std::min(x + radius + 1, w - 1)];
            r += qRed(enter) - qRed(leave), g += qGreen(enter) - qGreen(leave), b += qBlue(enter) - qBlue(leave);
        }
    }
    return out;
}

// The picture as frosted glass shows it: shrunk, blurred there, and brought
// back to size, which costs a fraction of blurring it whole.
QImage frosted(const QImage &sharp)
{
    QImage small = sharp.scaled(qMax(1, sharp.width() / FrostShrink), qMax(1, sharp.height() / FrostShrink), Qt::IgnoreAspectRatio,
                                Qt::SmoothTransformation);
    for (int pass = 0; pass < FrostPasses; ++pass) {
        small = boxBlurRows(small, FrostRadius);
        small = boxBlurRows(small.transformed(QTransform().rotate(90)), FrostRadius).transformed(QTransform().rotate(-90));
    }
    return small.scaled(sharp.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
}

} // namespace

Backdrop::Pictures Backdrop::read(int fd, int width, int height, int stride, QImage::Format format)
{
    QByteArray pixels(qsizetype(stride) * height, Qt::Uninitialized);
    qsizetype got = 0;
    while (got < pixels.size()) {
        const ssize_t n = ::read(fd, pixels.data() + got, size_t(pixels.size() - got));
        if (n > 0)
            got += n;
        else if (n == 0 || errno != EINTR)
            break;
    }
    ::close(fd);
    if (got < pixels.size())
        return {};
    Pictures out;
    out.sharp = QImage(reinterpret_cast<const uchar *>(pixels.constData()), width, height, stride, format).convertToFormat(QImage::Format_RGB32);
    out.sharp.detach(); // its own pixels, should the conversion have been a no-op
    out.frost = frosted(out.sharp);
    return out;
}

void Backdrop::capture()
{
    const int generation = ++m_generation;
    if (QGuiApplication::platformName() != QLatin1String("wayland"))
        return;
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0)
        return;
    auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/org/kde/KWin/ScreenShot2"),
                                              QStringLiteral("org.kde.KWin.ScreenShot2"), QStringLiteral("CaptureActiveScreen"));
    msg.setArguments({QVariantMap{{QStringLiteral("include-cursor"), false}, {QStringLiteral("native-resolution"), false}},
                      QVariant::fromValue(QDBusUnixFileDescriptor(fds[1]))});
    ::close(fds[1]); // the message holds its own copy
    const int readFd = fds[0];
    auto *reply = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 2000), this);
    connect(reply, &QDBusPendingCallWatcher::finished, this, [this, reply, readFd, generation] {
        reply->deleteLater();
        // D-Bus maps arrive wrapped in a QDBusArgument.
        const QVariantMap info = qdbus_cast<QVariantMap>(reply->reply().arguments().value(0));
        const int width = info.value(QStringLiteral("width")).toInt();
        const int height = info.value(QStringLiteral("height")).toInt();
        const int stride = info.value(QStringLiteral("stride")).toInt();
        const auto format = QImage::Format(info.value(QStringLiteral("format")).toInt());
        if (reply->isError() || generation != m_generation || width <= 0 || height <= 0 || stride < width * 4) {
            // Not allowed (no desktop entry permission), no KWin, or closed again meanwhile.
            qCDebug(lcBackdrop) << "no backdrop" << reply->error().name() << reply->error().message();
            ::close(readFd);
            return;
        }
        auto *pictures = new QFutureWatcher<Pictures>(this);
        connect(pictures, &QFutureWatcher<Pictures>::finished, this, [this, pictures, generation] {
            pictures->deleteLater();
            const Pictures result = pictures->result();
            if (generation != m_generation || result.sharp.isNull())
                return;
            m_sharp = result.sharp;
            m_frost = result.frost;
            Q_EMIT ready();
        });
        pictures->setFuture(QtConcurrent::run(&Backdrop::read, readFd, width, height, stride, format));
    });
}

void Backdrop::clear()
{
    ++m_generation;
    m_sharp = QImage();
    m_frost = QImage();
}
