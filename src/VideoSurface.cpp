#include "VideoSurface.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QVideoFrame>
#include <QVideoSink>

VideoSurface::VideoSurface(QWidget *parent) : QWidget(parent), m_sink(new QVideoSink(this))
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAttribute(Qt::WA_OpaquePaintEvent);
    connect(m_sink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &frame) {
        m_frame = frame.isValid() ? frame.toImage() : QImage();
        update();
    });
}

void VideoSurface::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Qt::black);
    if (m_frame.isNull()) return;
    QSize target = m_frame.size();
    target.scale(size(), Qt::KeepAspectRatio);
    QRect dst(QPoint(0, 0), target);
    dst.moveCenter(rect().center());
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.drawImage(dst, m_frame);
}

void VideoSurface::mousePressEvent(QMouseEvent *event)
{
    m_leftPressed = event->button() == Qt::LeftButton;
    if (m_leftPressed) m_pressPosition = event->pos();
    QWidget::mousePressEvent(event);
}

void VideoSurface::mouseReleaseEvent(QMouseEvent *event)
{
    const bool clicked = event->button() == Qt::LeftButton && m_leftPressed &&
                         (event->pos() - m_pressPosition).manhattanLength() <
                             QApplication::startDragDistance();
    m_leftPressed = false;
    if (clicked && onClick) {
        onClick();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}
