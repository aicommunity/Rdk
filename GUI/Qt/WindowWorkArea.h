#ifndef WINDOW_WORK_AREA_H
#define WINDOW_WORK_AREA_H

#include <QRect>

namespace NMSDK::Gui
{
// All sizes are in logical pixels. Only enlarge the unsaved initial Designer layout.
inline QSize designerInitialSize(QSize form, QSize available, bool hasSavedGeometry)
{
    if (hasSavedGeometry || available.width() < 1280 || form.isEmpty() || available.isEmpty())
        return form;
    const auto target = QSize(1536, 940).boundedTo(available - QSize(64, 60));
    return target.width() >= form.width() && target.height() >= form.height() ? target : form;
}

inline QRect fitWindowFrameToWorkArea(const QRect& frame, const QRect& workArea)
{
    if (frame.isEmpty() || workArea.isEmpty())
        return frame;
    const QSize size = frame.size().boundedTo(workArea.size());
    return QRect(qBound(workArea.left(), frame.left(), workArea.right() - size.width() + 1),
                 qBound(workArea.top(), frame.top(), workArea.bottom() - size.height() + 1),
                 size.width(), size.height());
}
}

#endif
