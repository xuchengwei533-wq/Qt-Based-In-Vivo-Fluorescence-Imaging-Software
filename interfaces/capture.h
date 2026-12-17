#pragma once

#include <QMetaType>

namespace studio {
enum class Capture : int { None = 0, Infrared = 1, Visible = 2, Both = 3 };

constexpr bool includesChannel(Capture mode, int channel)
{
    return (channel == 0 || channel == 1) && (static_cast<int>(mode) & (1 << channel)) != 0;
}
} // namespace studio

Q_DECLARE_METATYPE(studio::Capture)
