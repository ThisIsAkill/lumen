#pragma once

#include <QAbstractAnimation>

#include <functional>

// A value on a spring: pulled towards its target, slowed by damping, so it
// arrives with a little overshoot and settles. Stepped the way Qt Quick's
// SpringAnimation is (a fixed 16 ms step: the velocity gains spring × the
// distance left and loses damping × itself, the value moves by the velocity),
// so `spring` and `damping` mean what they mean there. It follows KDE's
// animation speed (see motion.h): at "instant" the value lands at once.
// Nothing runs while it rests.
class Spring : public QAbstractAnimation
{
public:
    Spring(qreal spring, qreal damping, qreal epsilon, QObject *parent = nullptr);

    // Heads for `target` from wherever the value is, keeping its velocity.
    void animateTo(qreal target);
    // Lands on a value without moving (neither callback is called).
    void jump(qreal value);

    qreal value() const { return m_shown; }
    qreal target() const { return m_target; }
    bool isRunning() const { return state() == Running; }

    std::function<void(qreal)> onStep;
    std::function<void()> onDone;

    int duration() const override { return -1; } // until it has settled

protected:
    void updateCurrentTime(int ms) override;

private:
    qreal m_spring, m_damping, m_epsilon;
    qreal m_value = 0;    // after the last whole step
    qreal m_previous = 0; // after the one before
    qreal m_shown = 0;    // between the two, by the time into the step
    qreal m_velocity = 0;
    qreal m_target = 0;
    qreal m_pending = 0; // ms not yet stepped
    int m_last = 0;
};
