#include "ui/widgets/ArrisIcons.hpp"

#include "ui/ThemeManager.hpp"

#include <QConicalGradient>
#include <QPainterPath>

#include <algorithm>
#include <array>

namespace arris {

namespace ArrisIcons {

void draw(QPainter& p,
          ArrisIcon icon,
          const QRectF& rect,
          const QColor& color,
          double strokeWidth) {
    if (icon == ArrisIcon::None || rect.isEmpty()) return;

    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    const double s = std::min(rect.width(), rect.height()) / 24.0;
    const double ox = rect.center().x() - 12.0 * s;
    const double oy = rect.center().y() - 12.0 * s;
    p.translate(ox, oy);
    p.scale(s, s);

    QPen pen(color, strokeWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    switch (icon) {
        case ArrisIcon::None:
            break;

        case ArrisIcon::Home: {
            QPainterPath house;
            house.moveTo(3.5, 10.6);
            house.lineTo(12.0, 3.6);
            house.lineTo(20.5, 10.6);
            p.drawPath(house);
            QPainterPath body;
            body.moveTo(5.6, 9.8);
            body.lineTo(5.6, 18.8);
            body.quadTo(5.6, 20.4, 7.2, 20.4);
            body.lineTo(16.8, 20.4);
            body.quadTo(18.4, 20.4, 18.4, 18.8);
            body.lineTo(18.4, 9.8);
            p.drawPath(body);
            p.drawLine(QPointF(9.8, 20.4), QPointF(9.8, 14.4));
            p.drawLine(QPointF(14.2, 20.4), QPointF(14.2, 14.4));
            p.drawLine(QPointF(9.8, 14.4), QPointF(14.2, 14.4));
            break;
        }

        case ArrisIcon::Library: {
            p.drawRoundedRect(QRectF(4.0, 4.0, 16.0, 16.0), 3.6, 3.6);
            p.drawLine(QPointF(13.2, 8.0), QPointF(13.2, 14.8));
            p.drawLine(QPointF(13.2, 8.0), QPointF(16.4, 9.2));
            p.setBrush(color);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(11.3, 15.1), 2.1, 1.8);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawLine(QPointF(7.6, 9.2), QPointF(10.0, 9.2));
            p.drawLine(QPointF(7.6, 12.6), QPointF(9.6, 12.6));
            break;
        }

        case ArrisIcon::Search: {
            p.drawEllipse(QPointF(10.8, 10.8), 6.2, 6.2);
            p.drawLine(QPointF(15.4, 15.4), QPointF(20.0, 20.0));
            break;
        }

        case ArrisIcon::Stats: {
            p.drawLine(QPointF(4.0, 19.6), QPointF(20.0, 19.6));
            p.drawLine(QPointF(7.0, 19.6), QPointF(7.0, 13.0));
            p.drawLine(QPointF(12.0, 19.6), QPointF(12.0, 6.8));
            p.drawLine(QPointF(17.0, 19.6), QPointF(17.0, 10.4));
            break;
        }

        case ArrisIcon::Together: {
            p.drawEllipse(QPointF(9.2, 12.0), 5.2, 5.2);
            p.drawEllipse(QPointF(14.8, 12.0), 5.2, 5.2);
            p.setBrush(color);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(9.2, 12.0), 1.4, 1.4);
            p.drawEllipse(QPointF(14.8, 12.0), 1.4, 1.4);
            break;
        }

        case ArrisIcon::Settings: {
            p.drawEllipse(QPointF(12.0, 12.0), 3.1, 3.1);
            QPainterPath hex;
            hex.moveTo(12.0, 3.4);
            hex.lineTo(19.4, 7.7);
            hex.lineTo(19.4, 16.3);
            hex.lineTo(12.0, 20.6);
            hex.lineTo(4.6, 16.3);
            hex.lineTo(4.6, 7.7);
            hex.closeSubpath();
            p.drawPath(hex);
            break;
        }

        case ArrisIcon::Play: {
            QPainterPath tri;
            tri.moveTo(7.4, 4.9);
            tri.lineTo(19.0, 12.0);
            tri.lineTo(7.4, 19.1);
            tri.closeSubpath();
            p.setPen(QPen(color, 1.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(color);
            p.drawPath(tri);
            break;
        }

        case ArrisIcon::Pause: {
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRoundedRect(QRectF(6.5, 4.8, 4.0, 14.4), 1.8, 1.8);
            p.drawRoundedRect(QRectF(13.5, 4.8, 4.0, 14.4), 1.8, 1.8);
            break;
        }

        case ArrisIcon::Previous: {
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRoundedRect(QRectF(5.0, 5.6, 2.5, 12.8), 1.2, 1.2);
            QPainterPath tri;
            tri.moveTo(18.6, 5.8);
            tri.lineTo(8.8, 12.0);
            tri.lineTo(18.6, 18.2);
            tri.closeSubpath();
            p.setPen(QPen(color, 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(tri);
            break;
        }

        case ArrisIcon::Next: {
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRoundedRect(QRectF(16.5, 5.6, 2.5, 12.8), 1.2, 1.2);
            QPainterPath tri;
            tri.moveTo(5.4, 5.8);
            tri.lineTo(15.2, 12.0);
            tri.lineTo(5.4, 18.2);
            tri.closeSubpath();
            p.setPen(QPen(color, 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(tri);
            break;
        }

        case ArrisIcon::Shuffle: {
            QPainterPath a;
            a.moveTo(3.5, 7.2);
            a.lineTo(7.4, 7.2);
            a.cubicTo(11.0, 7.2, 12.8, 16.8, 16.6, 16.8);
            a.lineTo(20.2, 16.8);
            p.drawPath(a);
            QPainterPath b;
            b.moveTo(3.5, 16.8);
            b.lineTo(7.4, 16.8);
            b.cubicTo(11.0, 16.8, 12.8, 7.2, 16.6, 7.2);
            b.lineTo(20.2, 7.2);
            p.drawPath(b);
            p.drawLine(QPointF(17.9, 4.8), QPointF(20.4, 7.2));
            p.drawLine(QPointF(17.9, 9.6), QPointF(20.4, 7.2));
            p.drawLine(QPointF(17.9, 14.4), QPointF(20.4, 16.8));
            p.drawLine(QPointF(17.9, 19.2), QPointF(20.4, 16.8));
            break;
        }

        case ArrisIcon::RepeatAll:
        case ArrisIcon::RepeatOne: {
            QPainterPath top;
            top.moveTo(4.5, 11.4);
            top.lineTo(4.5, 9.2);
            top.quadTo(4.5, 6.8, 7.0, 6.8);
            top.lineTo(18.5, 6.8);
            p.drawPath(top);
            p.drawLine(QPointF(16.0, 4.4), QPointF(18.6, 6.8));
            p.drawLine(QPointF(16.0, 9.2), QPointF(18.6, 6.8));

            QPainterPath bot;
            bot.moveTo(19.5, 12.6);
            bot.lineTo(19.5, 14.8);
            bot.quadTo(19.5, 17.2, 17.0, 17.2);
            bot.lineTo(5.5, 17.2);
            p.drawPath(bot);
            p.drawLine(QPointF(8.0, 14.8), QPointF(5.4, 17.2));
            p.drawLine(QPointF(8.0, 19.6), QPointF(5.4, 17.2));

            if (icon == ArrisIcon::RepeatOne) {
                QFont f = p.font();
                f.setPixelSize(9);
                f.setWeight(QFont::Bold);
                p.setFont(f);
                p.drawText(QRectF(8.5, 8.0, 7.0, 8.0), Qt::AlignCenter, QStringLiteral("1"));
            }
            break;
        }

        case ArrisIcon::RepeatLine: {
            p.drawLine(QPointF(4.2, 9.0), QPointF(19.6, 9.0));
            p.drawLine(QPointF(16.6, 6.2), QPointF(19.6, 9.0));
            p.drawLine(QPointF(16.6, 11.8), QPointF(19.6, 9.0));
            p.drawLine(QPointF(4.2, 15.6), QPointF(14.0, 15.6));
            break;
        }

        case ArrisIcon::InfinityFm: {
            QPainterPath inf;
            inf.moveTo(12.0, 12.0);
            inf.cubicTo(9.4, 7.2, 3.6, 7.2, 3.6, 12.0);
            inf.cubicTo(3.6, 16.8, 9.4, 16.8, 12.0, 12.0);
            inf.cubicTo(14.6, 7.2, 20.4, 7.2, 20.4, 12.0);
            inf.cubicTo(20.4, 16.8, 14.6, 16.8, 12.0, 12.0);
            p.drawPath(inf);
            break;
        }

        case ArrisIcon::HeartOutline:
        case ArrisIcon::HeartFilled: {
            QPainterPath h;
            h.moveTo(12.0, 19.6);
            h.cubicTo(4.0, 14.2, 3.2, 6.6, 8.4, 5.4);
            h.cubicTo(10.6, 4.9, 12.0, 6.9, 12.0, 8.2);
            h.cubicTo(12.0, 6.9, 13.4, 4.9, 15.6, 5.4);
            h.cubicTo(20.8, 6.6, 20.0, 14.2, 12.0, 19.6);
            if (icon == ArrisIcon::HeartFilled) {
                p.setBrush(color);
                p.setPen(Qt::NoPen);
            }
            p.drawPath(h);
            break;
        }

        case ArrisIcon::Lyrics: {
            p.drawRoundedRect(QRectF(4.0, 4.5, 16.0, 13.0), 3.4, 3.4);
            p.drawLine(QPointF(8.0, 9.2), QPointF(16.0, 9.2));
            p.drawLine(QPointF(8.0, 13.0), QPointF(13.2, 13.0));
            p.drawLine(QPointF(8.2, 17.5), QPointF(6.2, 20.2));
            break;
        }

        case ArrisIcon::Queue: {
            p.drawLine(QPointF(4.2, 6.8), QPointF(19.8, 6.8));
            p.drawLine(QPointF(4.2, 12.0), QPointF(19.8, 12.0));
            p.drawLine(QPointF(4.2, 17.2), QPointF(13.4, 17.2));
            QPainterPath note;
            note.moveTo(16.2, 15.2);
            note.lineTo(19.8, 17.2);
            note.lineTo(16.2, 19.2);
            note.closeSubpath();
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawPath(note);
            break;
        }

        case ArrisIcon::Equalizer: {
            p.drawLine(QPointF(6.0, 5.0), QPointF(6.0, 19.0));
            p.drawLine(QPointF(12.0, 5.0), QPointF(12.0, 19.0));
            p.drawLine(QPointF(18.0, 5.0), QPointF(18.0, 19.0));
            p.setBrush(color);
            p.drawEllipse(QPointF(6.0, 14.5), 2.1, 2.1);
            p.drawEllipse(QPointF(12.0, 8.8), 2.1, 2.1);
            p.drawEllipse(QPointF(18.0, 13.0), 2.1, 2.1);
            break;
        }

        case ArrisIcon::VolumeHigh:
        case ArrisIcon::VolumeLow:
        case ArrisIcon::VolumeMute: {
            QPainterPath cone;
            cone.moveTo(3.8, 9.4);
            cone.lineTo(7.4, 9.4);
            cone.lineTo(11.6, 5.8);
            cone.lineTo(11.6, 18.2);
            cone.lineTo(7.4, 14.6);
            cone.lineTo(3.8, 14.6);
            cone.closeSubpath();
            p.drawPath(cone);

            if (icon == ArrisIcon::VolumeMute) {
                p.drawLine(QPointF(15.2, 9.2), QPointF(20.0, 14.8));
                p.drawLine(QPointF(20.0, 9.2), QPointF(15.2, 14.8));
            } else {
                p.drawArc(QRectF(10.6, 8.2, 5.6, 7.6), -52 * 16, 104 * 16);
                if (icon == ArrisIcon::VolumeHigh) {
                    p.drawArc(QRectF(11.2, 5.2, 8.8, 13.6), -52 * 16, 104 * 16);
                }
            }
            break;
        }

        case ArrisIcon::Expand: {
            QPainterPath chev;
            chev.moveTo(6.0, 14.6);
            chev.lineTo(12.0, 8.6);
            chev.lineTo(18.0, 14.6);
            p.drawPath(chev);
            break;
        }

        case ArrisIcon::Collapse: {
            QPainterPath chev;
            chev.moveTo(6.0, 9.4);
            chev.lineTo(12.0, 15.4);
            chev.lineTo(18.0, 9.4);
            p.drawPath(chev);
            break;
        }

        case ArrisIcon::BigScreen: {
            p.drawLine(QPointF(4.8, 9.2), QPointF(4.8, 4.8));
            p.drawLine(QPointF(4.8, 4.8), QPointF(9.2, 4.8));
            p.drawLine(QPointF(19.2, 9.2), QPointF(19.2, 4.8));
            p.drawLine(QPointF(19.2, 4.8), QPointF(14.8, 4.8));
            p.drawLine(QPointF(4.8, 14.8), QPointF(4.8, 19.2));
            p.drawLine(QPointF(4.8, 19.2), QPointF(9.2, 19.2));
            p.drawLine(QPointF(19.2, 14.8), QPointF(19.2, 19.2));
            p.drawLine(QPointF(19.2, 19.2), QPointF(14.8, 19.2));
            break;
        }

        case ArrisIcon::Plus: {
            p.drawLine(QPointF(12.0, 5.2), QPointF(12.0, 18.8));
            p.drawLine(QPointF(5.2, 12.0), QPointF(18.8, 12.0));
            break;
        }

        case ArrisIcon::MoreHorizontal: {
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawEllipse(QPointF(5.8, 12.0), 1.65, 1.65);
            p.drawEllipse(QPointF(12.0, 12.0), 1.65, 1.65);
            p.drawEllipse(QPointF(18.2, 12.0), 1.65, 1.65);
            break;
        }

        case ArrisIcon::Trash: {
            p.drawLine(QPointF(4.6, 6.8), QPointF(19.4, 6.8));
            p.drawLine(QPointF(9.2, 6.8), QPointF(9.2, 4.4));
            p.drawLine(QPointF(9.2, 4.4), QPointF(14.8, 4.4));
            p.drawLine(QPointF(14.8, 4.4), QPointF(14.8, 6.8));
            QPainterPath bin;
            bin.moveTo(6.6, 6.8);
            bin.lineTo(7.4, 18.4);
            bin.quadTo(7.6, 19.8, 9.0, 19.8);
            bin.lineTo(15.0, 19.8);
            bin.quadTo(16.4, 19.8, 16.6, 18.4);
            bin.lineTo(17.4, 6.8);
            p.drawPath(bin);
            p.drawLine(QPointF(10.2, 10.6), QPointF(10.4, 16.2));
            p.drawLine(QPointF(13.8, 10.6), QPointF(13.6, 16.2));
            break;
        }

        case ArrisIcon::Close: {
            p.drawLine(QPointF(6.2, 6.2), QPointF(17.8, 17.8));
            p.drawLine(QPointF(17.8, 6.2), QPointF(6.2, 17.8));
            break;
        }

        case ArrisIcon::Check: {
            QPainterPath ck;
            ck.moveTo(5.0, 12.4);
            ck.lineTo(9.8, 17.2);
            ck.lineTo(19.2, 7.2);
            p.drawPath(ck);
            break;
        }

        case ArrisIcon::ChevronRight: {
            QPainterPath c;
            c.moveTo(9.2, 6.0);
            c.lineTo(15.2, 12.0);
            c.lineTo(9.2, 18.0);
            p.drawPath(c);
            break;
        }

        case ArrisIcon::ChevronDown: {
            QPainterPath c;
            c.moveTo(6.0, 9.2);
            c.lineTo(12.0, 15.2);
            c.lineTo(18.0, 9.2);
            p.drawPath(c);
            break;
        }

        case ArrisIcon::ChevronLeft: {
            QPainterPath c;
            c.moveTo(14.8, 6.0);
            c.lineTo(8.8, 12.0);
            c.lineTo(14.8, 18.0);
            p.drawPath(c);
            break;
        }

        case ArrisIcon::FolderMusic: {
            QPainterPath f;
            f.moveTo(3.6, 7.4);
            f.quadTo(3.6, 5.4, 5.6, 5.4);
            f.lineTo(9.6, 5.4);
            f.lineTo(11.6, 7.8);
            f.lineTo(18.4, 7.8);
            f.quadTo(20.4, 7.8, 20.4, 9.8);
            f.lineTo(20.4, 17.0);
            f.quadTo(20.4, 19.0, 18.4, 19.0);
            f.lineTo(5.6, 19.0);
            f.quadTo(3.6, 19.0, 3.6, 17.0);
            f.closeSubpath();
            p.drawPath(f);
            p.drawLine(QPointF(12.8, 10.6), QPointF(12.8, 15.2));
            p.drawLine(QPointF(12.8, 10.6), QPointF(15.2, 11.4));
            p.setBrush(color);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(11.3, 15.4), 1.6, 1.3);
            break;
        }

        case ArrisIcon::Refresh: {
            p.drawArc(QRectF(4.8, 4.8, 14.4, 14.4), 35 * 16, 285 * 16);
            p.drawLine(QPointF(15.8, 5.2), QPointF(19.2, 6.2));
            p.drawLine(QPointF(19.2, 6.2), QPointF(18.0, 9.6));
            break;
        }

        case ArrisIcon::Copy: {
            p.drawRoundedRect(QRectF(8.6, 8.6, 11.0, 11.0), 2.4, 2.4);
            QPainterPath back;
            back.moveTo(15.2, 8.6);
            back.lineTo(15.2, 6.6);
            back.quadTo(15.2, 4.6, 13.2, 4.6);
            back.lineTo(6.6, 4.6);
            back.quadTo(4.6, 4.6, 4.6, 6.6);
            back.lineTo(4.6, 13.2);
            back.quadTo(4.6, 15.2, 6.6, 15.2);
            back.lineTo(8.6, 15.2);
            p.drawPath(back);
            break;
        }

        case ArrisIcon::Download: {
            p.drawLine(QPointF(12.0, 4.4), QPointF(12.0, 15.0));
            p.drawLine(QPointF(7.6, 10.8), QPointF(12.0, 15.2));
            p.drawLine(QPointF(16.4, 10.8), QPointF(12.0, 15.2));
            p.drawLine(QPointF(4.8, 19.2), QPointF(19.2, 19.2));
            break;
        }

        case ArrisIcon::Disc: {
            p.drawEllipse(QPointF(12.0, 12.0), 8.2, 8.2);
            p.drawEllipse(QPointF(12.0, 12.0), 2.4, 2.4);
            break;
        }

        case ArrisIcon::ListView: {
            p.drawLine(QPointF(8.0, 7.0), QPointF(19.5, 7.0));
            p.drawLine(QPointF(8.0, 12.0), QPointF(19.5, 12.0));
            p.drawLine(QPointF(8.0, 17.0), QPointF(19.5, 17.0));
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawEllipse(QPointF(4.8, 7.0), 1.1, 1.1);
            p.drawEllipse(QPointF(4.8, 12.0), 1.1, 1.1);
            p.drawEllipse(QPointF(4.8, 17.0), 1.1, 1.1);
            break;
        }

        case ArrisIcon::GridView: {
            p.drawRoundedRect(QRectF(4.4, 4.4, 6.2, 6.2), 1.6, 1.6);
            p.drawRoundedRect(QRectF(13.4, 4.4, 6.2, 6.2), 1.6, 1.6);
            p.drawRoundedRect(QRectF(4.4, 13.4, 6.2, 6.2), 1.6, 1.6);
            p.drawRoundedRect(QRectF(13.4, 13.4, 6.2, 6.2), 1.6, 1.6);
            break;
        }

        case ArrisIcon::ArrowUp: {
            p.drawLine(QPointF(12.0, 19.0), QPointF(12.0, 5.4));
            p.drawLine(QPointF(6.8, 10.6), QPointF(12.0, 5.4));
            p.drawLine(QPointF(17.2, 10.6), QPointF(12.0, 5.4));
            break;
        }

        case ArrisIcon::ArrowDown: {
            p.drawLine(QPointF(12.0, 5.0), QPointF(12.0, 18.6));
            p.drawLine(QPointF(6.8, 13.4), QPointF(12.0, 18.6));
            p.drawLine(QPointF(17.2, 13.4), QPointF(12.0, 18.6));
            break;
        }

        case ArrisIcon::Sun: {
            p.drawEllipse(QPointF(12.0, 12.0), 4.2, 4.2);
            p.drawLine(QPointF(12.0, 3.0), QPointF(12.0, 5.2));
            p.drawLine(QPointF(12.0, 18.8), QPointF(12.0, 21.0));
            p.drawLine(QPointF(3.0, 12.0), QPointF(5.2, 12.0));
            p.drawLine(QPointF(18.8, 12.0), QPointF(21.0, 12.0));
            p.drawLine(QPointF(5.6, 5.6), QPointF(7.2, 7.2));
            p.drawLine(QPointF(16.8, 16.8), QPointF(18.4, 18.4));
            p.drawLine(QPointF(18.4, 5.6), QPointF(16.8, 7.2));
            p.drawLine(QPointF(7.2, 16.8), QPointF(5.6, 18.4));
            break;
        }

        case ArrisIcon::Moon: {
            QPainterPath m;
            m.moveTo(14.8, 3.8);
            m.arcTo(QRectF(4.0, 4.0, 16.0, 16.0), 74, 212);
            m.cubicTo(11.4, 18.2, 9.6, 10.6, 14.8, 3.8);
            p.drawPath(m);
            break;
        }

        case ArrisIcon::RadioWave: {
            p.drawLine(QPointF(4.5, 13.0), QPointF(4.5, 11.0));
            p.drawLine(QPointF(8.2, 16.5), QPointF(8.2, 7.5));
            p.drawLine(QPointF(12.0, 19.2), QPointF(12.0, 4.8));
            p.drawLine(QPointF(15.8, 15.2), QPointF(15.8, 8.8));
            p.drawLine(QPointF(19.5, 13.2), QPointF(19.5, 10.8));
            break;
        }

        case ArrisIcon::Headphones: {
            p.drawArc(QRectF(4.4, 4.8, 15.2, 15.0), 0, 180 * 16);
            p.drawRoundedRect(QRectF(4.0, 12.2, 3.6, 6.8), 1.6, 1.6);
            p.drawRoundedRect(QRectF(16.4, 12.2, 3.6, 6.8), 1.6, 1.6);
            break;
        }

        case ArrisIcon::Sparkles: {
            QPainterPath sp;
            sp.moveTo(12.0, 3.6);
            sp.quadTo(12.6, 11.4, 20.4, 12.0);
            sp.quadTo(12.6, 12.6, 12.0, 20.4);
            sp.quadTo(11.4, 12.6, 3.6, 12.0);
            sp.quadTo(11.4, 11.4, 12.0, 3.6);
            sp.closeSubpath();
            p.drawPath(sp);
            break;
        }

        case ArrisIcon::DesktopLyrics: {
            p.drawRoundedRect(QRectF(3.2, 4.6, 17.6, 14.8), 2.8, 2.8);
            p.drawLine(QPointF(6.8, 10.2), QPointF(17.2, 10.2));
            p.drawLine(QPointF(8.6, 14.2), QPointF(15.4, 14.2));
            break;
        }

        case ArrisIcon::Lock: {
            p.drawRoundedRect(QRectF(5.2, 11.0, 13.6, 9.2), 2.4, 2.4);
            p.drawArc(QRectF(8.0, 4.4, 8.0, 13.2), 0, 180 * 16);
            p.drawLine(QPointF(12.0, 14.6), QPointF(12.0, 16.8));
            break;
        }

        case ArrisIcon::Unlock: {
            p.drawRoundedRect(QRectF(5.2, 11.0, 13.6, 9.2), 2.4, 2.4);
            p.drawArc(QRectF(8.0, 4.4, 8.0, 13.2), 25 * 16, 155 * 16);
            p.drawLine(QPointF(12.0, 14.6), QPointF(12.0, 16.8));
            break;
        }

        case ArrisIcon::Mic: {
            p.drawRoundedRect(QRectF(8.6, 3.8, 6.8, 10.6), 3.4, 3.4);
            p.drawArc(QRectF(5.6, 6.8, 12.8, 10.8), 180 * 16, 180 * 16);
            p.drawLine(QPointF(12.0, 17.6), QPointF(12.0, 20.6));
            p.drawLine(QPointF(8.6, 20.6), QPointF(15.4, 20.6));
            break;
        }

        case ArrisIcon::AudioWave: {
            p.drawEllipse(QPointF(12.0, 12.0), 2.0, 2.0);
            p.drawArc(QRectF(6.8, 6.8, 10.4, 10.4), -40 * 16, 80 * 16);
            p.drawArc(QRectF(6.8, 6.8, 10.4, 10.4), 140 * 16, 80 * 16);
            p.drawArc(QRectF(3.4, 3.4, 17.2, 17.2), -45 * 16, 90 * 16);
            p.drawArc(QRectF(3.4, 3.4, 17.2, 17.2), 135 * 16, 90 * 16);
            break;
        }

        case ArrisIcon::User: {
            p.drawEllipse(QPointF(12.0, 8.2), 3.6, 3.6);
            QPainterPath shoulder;
            shoulder.moveTo(5.0, 19.6);
            shoulder.cubicTo(5.0, 15.6, 8.1, 13.8, 12.0, 13.8);
            shoulder.cubicTo(15.9, 13.8, 19.0, 15.6, 19.0, 19.6);
            p.drawPath(shoulder);
            break;
        }

        case ArrisIcon::Palette: {
            QPainterPath body;
            body.moveTo(12.0, 3.5);
            body.cubicTo(16.9, 3.5, 20.5, 7.0, 20.5, 11.4);
            body.cubicTo(20.5, 13.8, 18.8, 14.9, 16.9, 14.9);
            body.lineTo(15.0, 14.9);
            body.cubicTo(14.0, 14.9, 13.4, 15.7, 13.8, 16.6);
            body.cubicTo(14.3, 17.9, 13.6, 20.5, 11.6, 20.5);
            body.cubicTo(6.8, 20.5, 3.5, 16.8, 3.5, 12.0);
            body.cubicTo(3.5, 7.2, 7.2, 3.5, 12.0, 3.5);
            p.drawPath(body);
            p.setBrush(color);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(8.0, 11.0), 1.2, 1.2);
            p.drawEllipse(QPointF(10.6, 7.5), 1.2, 1.2);
            p.drawEllipse(QPointF(14.8, 7.8), 1.2, 1.2);
            p.drawEllipse(QPointF(16.9, 11.2), 1.2, 1.2);
            break;
        }

        case ArrisIcon::PlayCircle: {
            p.drawEllipse(QPointF(12.0, 12.0), 8.6, 8.6);
            QPainterPath tri;
            tri.moveTo(10.1, 8.4);
            tri.lineTo(16.1, 12.0);
            tri.lineTo(10.1, 15.6);
            tri.closeSubpath();
            p.setPen(QPen(color, 0.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(color);
            p.drawPath(tri);
            break;
        }

        case ArrisIcon::Storage: {
            p.drawRoundedRect(QRectF(4.0, 4.6, 16.0, 6.2), 2.2, 2.2);
            p.drawRoundedRect(QRectF(4.0, 13.2, 16.0, 6.2), 2.2, 2.2);
            p.setBrush(color);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(7.6, 7.7), 1.0, 1.0);
            p.drawEllipse(QPointF(7.6, 16.3), 1.0, 1.0);
            break;
        }

        case ArrisIcon::Info: {
            p.drawEllipse(QPointF(12.0, 12.0), 8.6, 8.6);
            p.drawLine(QPointF(12.0, 11.0), QPointF(12.0, 16.4));
            p.setBrush(color);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(12.0, 7.8), 1.15, 1.15);
            break;
        }

        case ArrisIcon::Tune: {
            p.drawLine(QPointF(4.2, 7.2), QPointF(9.0, 7.2));
            p.drawLine(QPointF(13.6, 7.2), QPointF(19.8, 7.2));
            p.drawEllipse(QPointF(11.3, 7.2), 2.2, 2.2);
            p.drawLine(QPointF(4.2, 12.0), QPointF(13.0, 12.0));
            p.drawLine(QPointF(17.6, 12.0), QPointF(19.8, 12.0));
            p.drawEllipse(QPointF(15.3, 12.0), 2.2, 2.2);
            p.drawLine(QPointF(4.2, 16.8), QPointF(6.4, 16.8));
            p.drawLine(QPointF(11.0, 16.8), QPointF(19.8, 16.8));
            p.drawEllipse(QPointF(8.7, 16.8), 2.2, 2.2);
            break;
        }

        case ArrisIcon::ArrowRight: {
            p.drawLine(QPointF(4.8, 12.0), QPointF(18.8, 12.0));
            QPainterPath head;
            head.moveTo(13.4, 6.6);
            head.lineTo(18.8, 12.0);
            head.lineTo(13.4, 17.4);
            p.drawPath(head);
            break;
        }

        case ArrisIcon::Edit: {
            QPainterPath pencil;
            pencil.moveTo(4.6, 19.4);
            pencil.lineTo(5.6, 15.2);
            pencil.lineTo(15.8, 5.0);
            pencil.lineTo(19.0, 8.2);
            pencil.lineTo(8.8, 18.4);
            pencil.closeSubpath();
            p.drawPath(pencil);
            p.drawLine(QPointF(13.4, 7.4), QPointF(16.6, 10.6));
            break;
        }

        case ArrisIcon::ClearAll: {
            p.drawLine(QPointF(5.0, 8.0), QPointF(19.0, 8.0));
            p.drawLine(QPointF(3.6, 12.0), QPointF(17.6, 12.0));
            p.drawLine(QPointF(6.4, 16.0), QPointF(20.4, 16.0));
            break;
        }

        case ArrisIcon::MusicNote: {
            p.drawLine(QPointF(10.0, 16.8), QPointF(10.0, 6.0));
            p.drawLine(QPointF(10.0, 6.0), QPointF(18.0, 4.4));
            p.drawLine(QPointF(18.0, 4.4), QPointF(18.0, 15.0));
            p.setBrush(color);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(7.8, 17.2), 2.6, 2.1);
            p.drawEllipse(QPointF(15.8, 15.4), 2.6, 2.1);
            break;
        }
    }

    p.restore();
}

QIcon toQIcon(ArrisIcon icon, const QColor& color, int sizePx, double strokeWidth) {
    if (icon == ArrisIcon::None || sizePx <= 0) return {};
    constexpr double kDpr = 2.0;
    const int px = std::max(1, static_cast<int>(sizePx * kDpr));
    QPixmap pm(px, px);
    pm.setDevicePixelRatio(kDpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    draw(p, icon, QRectF(0.0, 0.0, sizePx, sizePx), color, strokeWidth);
    p.end();
    return QIcon(pm);
}

} // namespace ArrisIcons

// ---------------------------------------------------------------------------
// ArrisVectorIcon
// ---------------------------------------------------------------------------
ArrisVectorIcon::ArrisVectorIcon(ArrisIcon icon,
                                 ThemeManager* theme,
                                 int sizePx,
                                 bool accent,
                                 QWidget* parent)
    : QWidget(parent), m_icon(icon), m_theme(theme), m_sizePx(sizePx), m_useAccent(accent) {
    setFixedSize(sizePx, sizePx);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisVectorIcon::setIcon(ArrisIcon icon) { m_icon = icon; update(); }
void ArrisVectorIcon::setColor(const QColor& color) { m_explicitColor = color; update(); }
void ArrisVectorIcon::setUseAccent(bool accent) { m_useAccent = accent; update(); }
void ArrisVectorIcon::setStrokeWidth(double width) { m_strokeWidth = width; update(); }

void ArrisVectorIcon::paintEvent(QPaintEvent*) {
    QPainter p(this);
    QColor c = m_explicitColor;
    if (!c.isValid() && m_theme) {
        c = m_useAccent ? m_theme->palette().accentInk : m_theme->palette().onSurfaceVariant;
    }
    ArrisIcons::draw(p, m_icon, rect(), c, m_strokeWidth);
}

// ---------------------------------------------------------------------------
// ArrisPairedRecordsWidget
// ---------------------------------------------------------------------------
ArrisPairedRecordsWidget::ArrisPairedRecordsWidget(ThemeManager* theme,
                                                   int widthPx,
                                                   int heightPx,
                                                   QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setFixedSize(widthPx, heightPx);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisPairedRecordsWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double r = height() * 0.44;
    const double cy = height() * 0.5;
    const QPointF c1(width() * 0.36, cy);
    const QPointF c2(width() * 0.64, cy);

    auto drawDisc = [&](const QPointF& c, const QColor& labelCol) {
        QConicalGradient g(c, 32.0);
        g.setColorAt(0.0, QColor(0x18, 0x24, 0x22));
        g.setColorAt(0.25, QColor(0x45, 0x52, 0x4E));
        g.setColorAt(0.5, QColor(0x18, 0x24, 0x22));
        g.setColorAt(0.75, QColor(0x4B, 0x59, 0x54));
        g.setColorAt(1.0, QColor(0x18, 0x24, 0x22));
        p.setBrush(g);
        p.setPen(QPen(ThemeManager::withAlpha(Qt::white, 0.22), 0.9));
        p.drawEllipse(c, r, r);

        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ThemeManager::withAlpha(Qt::white, 0.14), 0.7));
        p.drawEllipse(c, r * 0.72, r * 0.72);

        p.setBrush(labelCol);
        p.setPen(Qt::NoPen);
        p.drawEllipse(c, r * 0.36, r * 0.36);

        p.setBrush(QColor(0x15, 0x1D, 0x1B));
        p.drawEllipse(c, std::max(1.5, r * 0.10), std::max(1.5, r * 0.10));
    };

    const bool dark = !m_theme || m_theme->isDark();
    drawDisc(c2, dark ? QColor(0xFF, 0xC9, 0xA4) : QColor(0xD9, 0x8F, 0x6A));
    drawDisc(c1, dark ? QColor(0xA3, 0xF6, 0xD4) : QColor(0x52, 0xB8, 0x8E));
}

// ---------------------------------------------------------------------------
// ArrisFmWaveBadge
// ---------------------------------------------------------------------------
ArrisFmWaveBadge::ArrisFmWaveBadge(ThemeManager* theme, int sizePx, QWidget* parent)
    : QWidget(parent), m_theme(theme), m_sizePx(sizePx) {
    setFixedSize(sizePx, sizePx);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisFmWaveBadge::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = m_theme->palette();
    const QColor bg = ThemeManager::lerpColor(pal.surfaceVariant, pal.primary, pal.isDark ? 0.22 : 0.16);
    p.setBrush(bg);
    p.setPen(QPen(ThemeManager::withAlpha(pal.accentInk, 0.22), 0.9));
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12.0, 12.0);

    static constexpr std::array<double, 5> kBars = {0.32, 0.72, 1.0, 0.62, 0.38};
    const double penW = std::max(2.2, m_sizePx * 0.068);
    p.setPen(QPen(pal.accentInk, penW, Qt::SolidLine, Qt::RoundCap));
    const double left = m_sizePx * 0.24;
    const double span = m_sizePx * 0.52;
    const double maxH = m_sizePx * 0.48;
    for (size_t i = 0; i < kBars.size(); ++i) {
        const double x = left + span * (static_cast<double>(i) / 4.0);
        const double bh = maxH * kBars[i];
        const double y0 = (m_sizePx - bh) * 0.5;
        p.drawLine(QPointF(x, y0), QPointF(x, y0 + bh));
    }
}

// ---------------------------------------------------------------------------
// PlayingBarsIndicator
// ---------------------------------------------------------------------------
PlayingBarsIndicator::PlayingBarsIndicator(ThemeManager* theme, int sizePx, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setFixedSize(sizePx, sizePx);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void PlayingBarsIndicator::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor c = m_theme ? m_theme->palette().accentInk : QColor(0x8D, 0xE2, 0xBF);
    const double w = width();
    const double h = height();
    const double bw = std::max(2.0, w * 0.16);
    p.setBrush(c);
    p.setPen(Qt::NoPen);
    static constexpr std::array<double, 3> kFrac = {0.58, 0.92, 0.42};
    for (size_t i = 0; i < 3; ++i) {
        const double x = w * (0.18 + i * 0.25);
        const double bh = h * kFrac[i] * 0.72;
        p.drawRoundedRect(QRectF(x, h * 0.86 - bh, bw, bh), bw * 0.5, bw * 0.5);
    }
}

// ---------------------------------------------------------------------------
// ArrisSoundBarsWidget (22 static bars matching mobile RecordArt.kt:SoundBars)
// ---------------------------------------------------------------------------
ArrisSoundBarsWidget::ArrisSoundBarsWidget(ThemeManager* theme,
                                           int widthPx,
                                           int heightPx,
                                           QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setFixedSize(widthPx, heightPx);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisSoundBarsWidget::setColor(const QColor& color) {
    m_explicitColor = color;
    update();
}

void ArrisSoundBarsWidget::paintEvent(QPaintEvent*) {
    static constexpr std::array<int, 22> kLevels = {
        2, 3, 5, 3, 6, 9, 7, 4, 5, 2, 4, 8, 10, 6, 3, 5, 4, 2, 3, 6, 4, 2
    };
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor ink = m_explicitColor.isValid()
        ? m_explicitColor
        : (m_theme ? m_theme->palette().accentInk : QColor(0x8D, 0xE2, 0xBF));
    const double step = static_cast<double>(width()) / static_cast<double>(kLevels.size());
    const double cy = height() * 0.5;
    p.setPen(QPen(ink, std::max(1.2, step * 0.52), Qt::SolidLine, Qt::RoundCap));
    for (size_t i = 0; i < kLevels.size(); ++i) {
        const double x = (static_cast<double>(i) + 0.5) * step;
        const double half = height() * static_cast<double>(kLevels[i]) * 0.045;
        p.drawLine(QPointF(x, cy - half), QPointF(x, cy + half));
    }
}

// ---------------------------------------------------------------------------
// ArrisSoundWavesWidget (8 layered cubic Bézier ribbons matching SoundWaves)
// ---------------------------------------------------------------------------
ArrisSoundWavesWidget::ArrisSoundWavesWidget(ThemeManager* theme,
                                             int widthPx,
                                             int heightPx,
                                             QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setFixedSize(widthPx, heightPx);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisSoundWavesWidget::setColor(const QColor& color) {
    m_explicitColor = color;
    update();
}

void ArrisSoundWavesWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor ink = m_explicitColor.isValid()
        ? m_explicitColor
        : (m_theme ? m_theme->palette().accentInk : QColor(0xA3, 0xF6, 0xD4));
    const double w = width();
    const double h = height();
    p.setBrush(Qt::NoBrush);
    for (int i = 0; i < 8; ++i) {
        const double t = static_cast<double>(i) / 7.0;
        QPainterPath wave;
        wave.moveTo(0.0, h * 0.5);
        wave.cubicTo(w * 0.20, h * (0.50 + t * 0.08),
                     w * 0.25, h * (0.05 + t),
                     w * 0.42, h * 0.50);
        wave.cubicTo(w * 0.56, h * (1.33 - t * 1.20),
                     w * 0.62, h * (-0.35 + t * 1.10),
                     w * 0.77, h * 0.50);
        wave.cubicTo(w * 0.84, h * (0.86 - t * 0.61),
                     w * 0.92, h * 0.50,
                     w, h * 0.50);
        p.setPen(QPen(ThemeManager::withAlpha(ink, 0.95 - i * 0.095), 0.95, Qt::SolidLine, Qt::RoundCap));
        p.drawPath(wave);
    }
}

// ---------------------------------------------------------------------------
// ArrisRecordSleeveWidget (faithful port of mobile RecordArt.kt:RecordSleeve)
// ---------------------------------------------------------------------------
ArrisRecordSleeveWidget::ArrisRecordSleeveWidget(ThemeManager* theme, int widthPx, QWidget* parent)
    : QWidget(parent), m_theme(theme), m_widthPx(std::max(48, widthPx)) {
    const int h = static_cast<int>(m_widthPx * 132.0 / 180.0);
    setFixedSize(m_widthPx, h);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisRecordSleeveWidget::setWidthPx(int widthPx) {
    m_widthPx = std::max(48, widthPx);
    const int h = static_cast<int>(m_widthPx * 132.0 / 180.0);
    setFixedSize(m_widthPx, h);
    update();
}

QSize ArrisRecordSleeveWidget::sizeHint() const {
    return {m_widthPx, static_cast<int>(m_widthPx * 132.0 / 180.0)};
}

void ArrisRecordSleeveWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const bool night = !m_theme || m_theme->isDark();
    const QColor accent = m_theme ? m_theme->palette().primary : QColor(0x8D, 0xE2, 0xBF);
    const QColor dark = night
        ? ThemeManager::lerpColor(QColor(0x0D, 0x25, 0x30), accent, 0.045)
        : ThemeManager::lerpColor(QColor(0x18, 0x3E, 0x32), accent, 0.12);
    const QColor paper = night ? QColor(0xA3, 0xEB, 0xD9) : QColor(0xF6, 0xE9, 0xC4);

    const double factor = static_cast<double>(width()) / 180.0;
    p.scale(factor, factor);

    // Ground soft ellipse shadow
    p.save();
    p.translate(86.0, 122.0);
    p.scale(1.0, 0.085);
    QRadialGradient shadow(QPointF(0.0, 0.0), 82.0);
    shadow.setColorAt(0.0, ThemeManager::withAlpha(Qt::black, 0.18));
    shadow.setColorAt(1.0, Qt::transparent);
    p.setPen(Qt::NoPen);
    p.setBrush(shadow);
    p.drawEllipse(QPointF(0.0, 0.0), 82.0, 82.0);
    p.restore();

    // Protruding vinyl disc
    const QPointF vc(120.0, 65.0);
    constexpr double vr = 51.0;
    QConicalGradient vGrad(vc, 28.0);
    const QColor vInk(0x19, 0x26, 0x22);
    const QColor vHi(0x47, 0x56, 0x50);
    vGrad.setColorAt(0.00, vInk);
    vGrad.setColorAt(0.18, vHi);
    vGrad.setColorAt(0.36, vInk);
    vGrad.setColorAt(0.55, vInk);
    vGrad.setColorAt(0.72, vHi);
    vGrad.setColorAt(0.90, vInk);
    vGrad.setColorAt(1.00, vInk);
    p.setPen(night ? QPen(ThemeManager::withAlpha(paper, 0.35), 0.9) : Qt::NoPen);
    p.setBrush(vGrad);
    p.drawEllipse(vc, vr, vr);
    p.setBrush(Qt::NoBrush);
    for (int i = 1; i <= 7; ++i) {
        p.setPen(QPen(ThemeManager::withAlpha(Qt::white, (i % 3 == 0) ? 0.18 : 0.08), 0.65));
        p.drawEllipse(vc, vr * (0.44 + i * 0.072), vr * (0.44 + i * 0.072));
    }
    const QColor labelCol = night ? paper : QColor(0xED, 0x98, 0x64);
    p.setPen(Qt::NoPen);
    p.setBrush(labelCol);
    p.drawEllipse(vc, vr * 0.35, vr * 0.35);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(ThemeManager::withAlpha(vInk, 0.4), vr * 0.015));
    p.drawEllipse(vc, vr * 0.28, vr * 0.28);
    p.setPen(Qt::NoPen);
    p.setBrush(vInk);
    p.drawEllipse(vc, vr * 0.052, vr * 0.052);

    // Tilted square sleeve
    p.save();
    p.translate(65.0, 66.0);
    p.rotate(-7.0);
    p.translate(-65.0, -66.0);
    p.translate(13.0, 14.0);

    // Sleeve drop shadow
    p.setPen(Qt::NoPen);
    p.setBrush(ThemeManager::withAlpha(Qt::black, 0.14));
    p.drawRect(QRectF(2.0, 3.0, 104.0, 104.0));

    // Sky gradient
    p.setClipRect(QRectF(0.0, 0.0, 104.0, 104.0));
    if (night) {
        QLinearGradient sky(0.0, 0.0, 0.0, 56.0);
        sky.setColorAt(0.0, QColor(0x25, 0x34, 0x5B));
        sky.setColorAt(0.55, QColor(0x63, 0x68, 0x9D));
        sky.setColorAt(1.0, QColor(0xF4, 0xAE, 0x94));
        p.fillRect(QRectF(0.0, 0.0, 104.0, 104.0), sky);

        const QColor moon(0xFF, 0xDE, 0xB6);
        const QPointF mc(69.0, 26.0);
        p.setBrush(ThemeManager::withAlpha(moon, 0.12));
        p.drawEllipse(mc, 18.0, 18.0);
        p.setBrush(ThemeManager::withAlpha(moon, 0.22));
        p.drawEllipse(mc, 14.0, 14.0);
        p.setBrush(moon);
        p.drawEllipse(mc, 11.0, 11.0);

        static constexpr std::array<QPointF, 8> kStars = {{
            {12.0, 18.0}, {21.0, 8.0}, {30.0, 23.0}, {41.0, 14.0},
            {51.0, 29.0}, {59.0, 6.0}, {81.0, 10.0}, {94.0, 24.0},
        }};
        for (size_t i = 0; i < kStars.size(); ++i) {
            const double sr = (i % 3 == 0) ? 1.1 : 0.65;
            p.drawEllipse(kStars[i], sr, sr);
        }
    } else {
        QLinearGradient sky(0.0, 8.0, 0.0, 73.0);
        sky.setColorAt(0.0, QColor(0xF9, 0xD6, 0x98));
        sky.setColorAt(1.0, paper);
        p.fillRect(QRectF(0.0, 0.0, 104.0, 104.0), sky);
        p.setBrush(QColor(0xEC, 0x80, 0x4F));
        p.drawEllipse(QPointF(69.0, 29.0), 14.5, 14.5);
    }

    // Far mountains
    QPainterPath farHill;
    farHill.moveTo(0.0, 50.0);
    farHill.cubicTo(18.0, 44.0, 27.0, 26.0, 42.0, 40.0);
    farHill.cubicTo(62.0, 60.0, 80.0, 28.0, 104.0, 34.0);
    farHill.lineTo(104.0, 104.0);
    farHill.lineTo(0.0, 104.0);
    farHill.closeSubpath();
    p.setBrush(night ? QColor(0x47, 0x65, 0x8A) : QColor(0x9A, 0xB6, 0x95));
    p.drawPath(farHill);

    // Near mountains
    QPainterPath nearHill;
    nearHill.moveTo(0.0, 57.0);
    nearHill.cubicTo(29.0, 36.0, 51.0, 75.0, 104.0, 46.0);
    nearHill.lineTo(104.0, 104.0);
    nearHill.lineTo(0.0, 104.0);
    nearHill.closeSubpath();
    p.setBrush(night ? QColor(0x26, 0x70, 0x70) : QColor(0x56, 0x85, 0x70));
    p.drawPath(nearHill);

    // Shore
    QPainterPath shore;
    shore.moveTo(0.0, 65.0);
    shore.cubicTo(45.0, 54.0, 60.0, 77.0, 104.0, 55.0);
    shore.lineTo(104.0, 104.0);
    shore.lineTo(0.0, 104.0);
    shore.closeSubpath();
    p.setBrush(dark);
    p.drawPath(shore);

    // Winding river
    QPainterPath water;
    water.moveTo(0.0, 64.0);
    water.cubicTo(48.0, 59.0, 91.0, 72.0, 48.0, 76.0);
    water.cubicTo(28.0, 78.0, 26.0, 81.0, 104.0, 87.0);
    water.lineTo(104.0, 98.0);
    water.cubicTo(8.0, 85.0, 8.0, 78.0, 41.0, 74.0);
    water.cubicTo(75.0, 70.0, 47.0, 64.0, 0.0, 67.0);
    water.closeSubpath();
    p.setBrush(paper);
    p.drawPath(water);

    // Pine trees silhouette
    QPainterPath tree;
    tree.moveTo(0.0, -1.0);
    tree.lineTo(0.15, -0.51);
    tree.lineTo(0.07, -0.54);
    tree.lineTo(0.21, -0.22);
    tree.lineTo(0.10, -0.26);
    tree.lineTo(0.23, 0.0);
    tree.lineTo(-0.23, 0.0);
    tree.lineTo(-0.10, -0.26);
    tree.lineTo(-0.21, -0.22);
    tree.lineTo(-0.07, -0.54);
    tree.lineTo(-0.15, -0.51);
    tree.closeSubpath();
    static constexpr std::array<std::pair<double, double>, 5> kTrees = {{
        {8.0, 22.0}, {16.0, 36.0}, {23.0, 27.0}, {87.0, 25.0}, {95.0, 34.0},
    }};
    p.setBrush(dark);
    for (const auto& [tx, th] : kTrees) {
        p.save();
        p.translate(tx, 78.0);
        p.scale(th, th);
        p.drawPath(tree);
        p.restore();
    }

    // Spine crease highlight
    p.setPen(QPen(ThemeManager::withAlpha(paper, 0.55), 0.7));
    p.drawLine(QPointF(4.0, 0.0), QPointF(4.0, 104.0));
    p.setPen(QPen(ThemeManager::withAlpha(dark, 0.16), 0.7));
    p.drawLine(QPointF(5.0, 0.0), QPointF(5.0, 104.0));

    // Day birds
    if (!night) {
        p.setPen(QPen(dark, 0.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        for (int i = 0; i < 3; ++i) {
            const double bx = 18.0 + i * 9.0;
            const double by = 19.0 - (i % 2) * 5.0;
            p.drawLine(QPointF(bx, by), QPointF(bx + 2.8, by + 1.7));
            p.drawLine(QPointF(bx + 2.8, by + 1.7), QPointF(bx + 5.0, by));
        }
    }

    p.restore();
}

} // namespace arris
