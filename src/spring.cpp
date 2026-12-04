#include "spring.h"

#include <motion.h>

#include <cmath>

namespace
{
constexpr qreal Step = 16; // ms
}

Spring::Spring(qreal spring, qreal damping, qreal epsilon, QObject *parent)
    : QAbstractAnimation(parent)
    , m_spring(spring)
    , m_damping(damping)
    , m_epsilon(epsilon)
{
}

void Spring::jump(qreal value)
{
    stop();
    m_value = m_previous = m_shown = m_target = value;
    m_velocity = 0;
}

void Spring::animateTo(qreal target)
{
    if (!Motion::enabled()) {
        jump(target);
        if (onStep)
            onStep(target);
        if (onDone)
            onDone();
        return;
    }
    m_target = target;
    if (state() != Running) {
        m_previous = m_value = m_shown;
        m_pending = 0;
        m_last = 0;
        start();
    }
}

void Spring::updateCurrentTime(int ms)
{
    const qreal factor = Motion::factor();
    if (factor <= 0) {
        animateTo(m_target); // animations were turned off mid-way
        return;
    }
    m_pending += (ms - m_last) / factor;
    m_last = ms;
    bool settled = false;
    while (m_pending >= Step && !settled) {
        m_pending -= Step;
        m_velocity += m_spring * (m_target - m_value) - m_damping * m_velocity;
        m_previous = m_value;
        m_value += m_velocity * Step / 1000.0;
        settled = std::abs(m_velocity) < m_epsilon && std::abs(m_target - m_value) < m_epsilon;
    }
    if (settled) {
        m_value = m_previous = m_shown = m_target;
        m_velocity = 0;
        stop();
        if (onStep)
            onStep(m_shown);
        if (onDone)
            onDone();
        return;
    }
    // Between two steps, so a display faster than the step still sees motion.
    m_shown = m_previous + (m_value - m_previous) * (m_pending / Step);
    if (onStep)
        onStep(m_shown);
}
