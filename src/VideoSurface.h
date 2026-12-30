#pragma once

#include <QImage>
#include <QPoint>
#include <QWidget>
#include <functional>

class QMouseEvent;
class QPaintEvent;
class QVideoFrame;
class QVideoSink;

// Paints video frames into an ordinary widget. QVideoWidget embeds a native
// QWindow with its own QRhi swap chain; that surface makes resizing the player
// window stutter on some desktops, even while the video is paused. Drawing the
// current frame with QPainter keeps the player a plain raster widget.
class VideoSurface : public QWidget
{
    Q_OBJECT
public:
    explicit VideoSurface(QWidget *parent = nullptr);

    QVideoSink *videoSink() const { return m_sink; }

    std::function<void()> onClick;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QVideoSink *m_sink = nullptr;
    QImage m_frame;

    bool m_leftPressed = false;
    QPoint m_pressPosition;
};
