#pragma once

#include <stdint.h>
#include <math.h>

class ScierieAdsr
{
public:
    enum Stage : uint8_t
    {
        IDLE,
        ATTACK,
        DECAY,
        SUSTAIN,
        RELEASE
    };

    struct Parameters
    {
        uint32_t attackSamples;
        uint32_t decaySamples;
        float sustain;
        float attackCoefficient;
        float decayCoefficient;
        float releaseCoefficient;
    };

    static Parameters CalculateParameters(float attackSeconds,
                                          float decaySeconds,
                                          float sustainLevel)
    {
        Parameters p;

        p.attackSamples = SecondsToSamples(attackSeconds);
        p.decaySamples = SecondsToSamples(decaySeconds);
        p.sustain = Clamp(sustainLevel, 0.0f, 1.0f);

        float attackExp = ExpCoefficient(p.attackSamples);
        float decayExp = ExpCoefficient(p.decaySamples);

        p.attackCoefficient = 1.0f - attackExp;
        p.decayCoefficient = 1.0f - decayExp;
        p.releaseCoefficient = decayExp;

        return p;
    }

    void Init()
    {
        value = 0.0f;
        stage = IDLE;
        position = 0;

        UpdateParameters(CalculateParameters(2.0f, 2.0f, 0.1f));
    }

    void UpdateParameters(float attackSeconds,
                          float decaySeconds,
                          float sustainLevel)
    {
        UpdateParameters(
            CalculateParameters(attackSeconds, decaySeconds, sustainLevel));
    }

    void UpdateParameters(const Parameters& p)
    {
        attackSamples = p.attackSamples;
        decaySamples = p.decaySamples;
        sustain = p.sustain;

        attackCoefficient = p.attackCoefficient;
        decayCoefficient = p.decayCoefficient;
        releaseCoefficient = p.releaseCoefficient;
    }

    void GateOn()
    {
        StartStage(ATTACK, attackSamples);
    }

    void GateOff()
    {
        if (stage != IDLE)
        {
            StartStage(RELEASE, decaySamples);
        }
    }

    float Process()
    {
        switch (stage)
        {
            case ATTACK:
                value += (1.0f - value) * attackCoefficient;

                if (++position >= duration)
                {
                    value = 1.0f;
                    StartStage(DECAY, decaySamples);
                }
                break;

            case DECAY:
                value += (sustain - value) * decayCoefficient;

                if (++position >= duration)
                {
                    value = sustain;
                    stage = SUSTAIN;
                }
                break;

            case SUSTAIN:
                value = sustain;
                break;

            case RELEASE:
                value *= releaseCoefficient;

                if (++position >= duration)
                {
                    value = 0.0f;
                    stage = IDLE;
                }
                break;

            case IDLE:
            default:
                value = 0.0f;
                break;
        }

        return value;
    }

    float level() const
    {
        return value;
    }

    Stage currentStage() const
    {
        return stage;
    }

    bool IsActive() const
    {
        return stage != IDLE;
    }

private:
    static constexpr float kSampleRate = 48000.0f;
    static constexpr float kEndThreshold = 6.907755279f;

    float value = 0.0f;
    float sustain = 0.7f;

    float attackCoefficient = 0.0f;
    float decayCoefficient = 0.0f;
    float releaseCoefficient = 0.0f;

    uint32_t attackSamples = 480;
    uint32_t decaySamples = 24000;
    uint32_t duration = 0;
    uint32_t position = 0;

    Stage stage = IDLE;

    static float Clamp(float x, float low, float high)
    {
        if (x < low) return low;
        if (x > high) return high;
        return x;
    }

    static uint32_t SecondsToSamples(float seconds)
    {
        uint32_t samples =
            static_cast<uint32_t>(seconds * kSampleRate);

        return samples < 1 ? 1 : samples;
    }

    static float ExpCoefficient(uint32_t samples)
    {
        return expf(-kEndThreshold / static_cast<float>(samples));
    }

    void StartStage(Stage newStage, uint32_t samples)
    {
        stage = newStage;
        position = 0;
        duration = samples;
    }
};
