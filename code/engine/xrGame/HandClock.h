#pragma once

class CActor;
class CLevel;

// Owned by one level. The shader bus outlives levels, so invalidate the
// display on disconnect and never retain an actor, item or HUD pointer.
class CHandClock {
public:
    CHandClock();
    void Update(CLevel& level);
    void Reset();
    bool Inspect(CActor& actor) const;

private:
    u32 m_lane = 0;
    u32 m_time_digits = 0;
    u32 m_life_digits = 0;
    u32 m_led = 0;
    u32 m_minute = u32(-1);
    float m_health = 0.f;
};
