#pragma once

#include "WebInterfaceComputerCard.h"
#include <atomic>
#include <math.h>
#include "ScierieAdsr.h"
#include "braids/analog_oscillator.h"

class Scierie : public WebInterfaceComputerCard
{
private:
    static constexpr int kNumVoices = 4;

    struct Voice
    {
        bool active = false;
        bool keyHeld = false;
        uint8_t note = 0;
        uint8_t channel = 0;
        uint16_t velocityGainQ15 = 32767;
        uint32_t age = 0;
    };

    // Événements MIDI transmis du cœur USB au cœur audio.
    struct MidiEvent
    {
        uint8_t type; // 1 = Note On, 0 = Note Off, 2 = déconnexion
        uint8_t channel;
        uint8_t note;
        uint8_t velocity;
    };

    static constexpr uint32_t kMidiEventQueueSize = 64;
    MidiEvent midiEvents[kMidiEventQueueSize] = {};

    // Pitch Bend MIDI indépendant pour chacun des 16 canaux.
    // Valeurs en unités Braids : +/- 12 demi-tons.
    std::atomic<int16_t> midiPitchBend[16] = {};
    // Molette de modulation MIDI CC1, commune aux quatre voix.
    std::atomic<uint8_t> midiModWheel{0};
    // Channel Aftertouch MIDI : 0 à 127.
    std::atomic<uint8_t> midiAftertouch{0};
    std::atomic<uint32_t> midiEventWrite{0};
    std::atomic<uint32_t> midiEventRead{0};

    // Nombre de Note On maintenus pour chaque canal et chaque note.
    uint8_t heldMidiNotes[16][128] = {};
    uint32_t heldMidiNoteCount = 0;

    // Ordre et vélocité des dernières notes MIDI reçues.
    uint32_t midiNoteAge[16][128] = {};
    uint8_t midiNoteVelocity[16][128] = {};

    // Mode de jeu : Poly par défaut.
    bool monoMode = false;

    // Portamento Mono : hauteur en unités Braids (128 = 1 demi-ton).
    float monoPitchCurrent = 0.0f;
    float monoPitchTarget = 0.0f;
    float monoPitchStepPerSample = 0.0f;
    uint32_t monoPitchSamplesRemaining = 0;
    bool monoPitchInitialized = false;

    // Détection d'une nouvelle pression sur Z Down.
    bool zDownWasActive = false;

    // Animation de la LED 6, temporisée à 48 kHz.
    static constexpr uint32_t kLed6PhaseDurationSamples = 4800;
    uint32_t led6RemainingSamples = 0;
    uint8_t led6FlashesRemaining = 0;
    bool led6PhaseOn = false;

    // Trigger MIDI sur Pulse OUT 2 : 100 ms à 48 kHz.
    static constexpr uint32_t kPulse2DurationSamples = 4800;
    uint32_t pulse2RemainingSamples = 0;

    Voice voices[kNumVoices];
    ScierieAdsr envelopes[kNumVoices];
    uint32_t nextAge = 0;

    // Bit 31 : voix active.
    // Bits 0-6 : numero de note MIDI.
    volatile uint32_t voiceState[kNumVoices] = {};

    // Deux oscillateurs analogiques Braids par voix.
    braids::AnalogOscillator oscillators[kNumVoices][2];

    // Buffer audio circulaire : 8 blocs de 24 échantillons.
    static constexpr uint32_t kNumBlocks = 32;
    static constexpr uint32_t kBlockSize = 24;
    static constexpr uint32_t kPrefillBlocks = 8;

    int16_t audioBlocks[kNumBlocks][kBlockSize] = {};
    std::atomic<uint32_t> writeBlock{0};
    std::atomic<uint32_t> readBlock{0};

    // Position de lecture, utilisée uniquement par l'interruption audio.
    uint32_t playbackPosition = 0;
    bool playbackStarted = false;

    bool audioInitialized = false;

    // Valeurs mémorisées séparément pour les banques Z Middle et Z Up.
    // Ordre : Main, X, Y.
    int32_t bankValues[2][3] = {};
    int32_t controlValues[3] = {};
    bool pickupActive[3] = {};

    // Atténuateurs CV1 et CV2, initialisés à 100 %.
    int32_t cvAttenuation[2] = {4095, 4095};
    bool cvAttenuatorPickupActive[2] = {true, true};

    bool controlsInitialized = false;
    int previousControlBank = -1;

    // Dernières valeurs ADSR appliquées aux quatre enveloppes.
    int32_t lastAdsrControls[3] = {};
    bool adsrControlsInitialized = false;

    void UpdateEnvelopeParameters()
    {
        int32_t decayValue = bankValues[1][0];
        int32_t attackValue = bankValues[1][1];
        int32_t sustainValue = bankValues[1][2];

        if (adsrControlsInitialized &&
            decayValue == lastAdsrControls[0] &&
            attackValue == lastAdsrControls[1] &&
            sustainValue == lastAdsrControls[2])
        {
            return;
        }

        // Attack : 1 ms à 10 s, échelle logarithmique.
        float attackPosition =
            static_cast<float>(attackValue) / 4095.0f;
        float attackSeconds =
            0.001f * powf(10000.0f, attackPosition);

        // Decay et Release : 4 ms à 20 s, courbe de puissance.
        float decayPosition =
            static_cast<float>(decayValue) / 4095.0f;
        float decaySeconds =
            0.004f + 19.996f * powf(decayPosition, 2.7f);

        // Sustain : 0 à 100 %, échelle linéaire.
        float sustain =
            static_cast<float>(sustainValue) / 4095.0f;

        // Calculer les coefficients une seule fois pour les quatre voix.
        const ScierieAdsr::Parameters parameters =
            ScierieAdsr::CalculateParameters(
                attackSeconds,
                decaySeconds,
                sustain);

        for (int voice = 0; voice < kNumVoices; voice++)
        {
            envelopes[voice].UpdateParameters(parameters);
        }

        lastAdsrControls[0] = decayValue;
        lastAdsrControls[1] = attackValue;
        lastAdsrControls[2] = sustainValue;
        adsrControlsInitialized = true;
    }

    uint16_t VelocityGainQ15(uint8_t velocity)
    {
        float velocityPosition = 0.0f;

        if (velocity > 10)
        {
            velocityPosition =
                static_cast<float>(velocity - 10) / 117.0f;
        }

        float velocityGain = 0.2f + 0.8f *
            (logf(1.0f + 9.0f * velocityPosition) / logf(10.0f));

        return static_cast<uint16_t>(
            velocityGain * 32767.0f + 0.5f);
    }

    bool FindMostRecentHeldNote(
        uint8_t& foundChannel,
        uint8_t& foundNote,
        const uint8_t* excludedChannels = nullptr,
        const uint8_t* excludedNotes = nullptr,
        uint8_t excludedCount = 0)
    {
        bool found = false;
        uint32_t latestAge = 0;

        for (int channel = 0; channel < 16; channel++)
        {
            for (int note = 0; note < 128; note++)
            {
                if (heldMidiNotes[channel][note] == 0)
                    continue;

                bool excluded = false;
                for (int i = 0; i < excludedCount; i++)
                {
                    if (excludedChannels[i] == channel &&
                        excludedNotes[i] == note)
                    {
                        excluded = true;
                        break;
                    }
                }

                if (excluded)
                    continue;

                uint32_t age = midiNoteAge[channel][note];

                if (!found ||
                    static_cast<int32_t>(age - latestAge) > 0)
                {
                    found = true;
                    latestAge = age;
                    foundChannel = channel;
                    foundNote = note;
                }
            }
        }

        return found;
    }

    // Définir une nouvelle cible de hauteur pour le portamento Mono.
    void SetMonoPitchTarget(int16_t targetPitch, bool allowGlide)
    {
        monoPitchTarget = static_cast<float>(targetPitch);

        if (!allowGlide || !monoPitchInitialized)
        {
            monoPitchCurrent = monoPitchTarget;
            monoPitchStepPerSample = 0.0f;
            monoPitchSamplesRemaining = 0;
            monoPitchInitialized = true;
            return;
        }

        float distanceSemitones =
            fabsf(monoPitchTarget - monoPitchCurrent) / 128.0f;

        if (distanceSemitones < 0.001f)
        {
            monoPitchCurrent = monoPitchTarget;
            monoPitchStepPerSample = 0.0f;
            monoPitchSamplesRemaining = 0;
            return;
        }

        // X en Z Middle : 0 = instantané, maximum = durée maximale.
        float xAmount = static_cast<float>(bankValues[0][1]) / 4095.0f;

        if (xAmount <= 0.0f)
        {
            monoPitchCurrent = monoPitchTarget;
            monoPitchStepPerSample = 0.0f;
            monoPitchSamplesRemaining = 0;
            return;
        }

        // 1 seconde à 1 demi-ton, 2 secondes à 24 demi-tons ou plus.
        float interval = distanceSemitones;
        if (interval < 1.0f) interval = 1.0f;
        if (interval > 24.0f) interval = 24.0f;

        float maxDurationMs =
            500.0f + (interval - 1.0f) * (500.0f / 23.0f);

        float durationSamples =
            maxDurationMs * 48.0f * xAmount;

        monoPitchSamplesRemaining =
            static_cast<uint32_t>(lroundf(durationSamples));

        if (monoPitchSamplesRemaining == 0)
        {
            monoPitchCurrent = monoPitchTarget;
            monoPitchStepPerSample = 0.0f;
            return;
        }

        monoPitchStepPerSample =
            (monoPitchTarget - monoPitchCurrent) /
            static_cast<float>(monoPitchSamplesRemaining);
    }

    // Faire avancer le portamento d'un bloc audio.
    void AdvanceMonoPitch()
    {
        if (monoPitchSamplesRemaining == 0)
            return;

        if (monoPitchSamplesRemaining <= kBlockSize)
        {
            monoPitchCurrent = monoPitchTarget;
            monoPitchSamplesRemaining = 0;
            monoPitchStepPerSample = 0.0f;
            return;
        }

        monoPitchCurrent +=
            monoPitchStepPerSample * static_cast<float>(kBlockSize);

        monoPitchSamplesRemaining -= kBlockSize;
    }

    void TogglePolyMode()
    {
        monoMode = !monoMode;
        StartLed6Animation(monoMode);

        for (int i = 0; i < kNumVoices; i++)
        {
            voices[i].active = false;
            voices[i].keyHeld = false;
            voiceState[i] = 0;
            LedOff(i);
        }

        uint8_t selectedChannels[kNumVoices] = {};
        uint8_t selectedNotes[kNumVoices] = {};
        int maxVoices = monoMode ? 1 : kNumVoices;

        // Réinitialiser le portamento lors de chaque changement de mode.
        monoPitchInitialized = false;
        monoPitchSamplesRemaining = 0;
        monoPitchStepPerSample = 0.0f;

        for (int voice = 0; voice < maxVoices; voice++)
        {
            uint8_t channel = 0;
            uint8_t note = 0;

            if (!FindMostRecentHeldNote(
                    channel, note,
                    selectedChannels, selectedNotes,
                    static_cast<uint8_t>(voice)))
            {
                break;
            }

            selectedChannels[voice] = channel;
            selectedNotes[voice] = note;

            voices[voice].active = true;
            voices[voice].keyHeld = true;
            voices[voice].note = note;
            voices[voice].channel = channel;
            voices[voice].age = midiNoteAge[channel][note];
            voices[voice].velocityGainQ15 =
                VelocityGainQ15(midiNoteVelocity[channel][note]);

            envelopes[voice].GateOn();
            voiceState[voice] = 0x80000000u | note;

            // En entrant en Mono, prendre la note restaurée immédiatement.
            if (monoMode)
            {
                SetMonoPitchTarget(
                    static_cast<int16_t>(note * 128), false);
            }
            LedOn(voice);
        }
    }

    // Démarrer l'animation de la LED 6.
    void StartLed6Animation(bool enteringMono)
    {
        led6PhaseOn = true;
        led6RemainingSamples = kLed6PhaseDurationSamples;
        led6FlashesRemaining = enteringMono ? 1 : 4;
        LedOn(5);
    }

    // Animation non bloquante, appelée à chaque échantillon audio.
    void ProcessLed6Animation()
    {
        if (led6RemainingSamples == 0)
            return;

        led6RemainingSamples--;

        if (led6RemainingSamples > 0)
            return;

        if (led6PhaseOn)
        {
            LedOff(5);
            led6FlashesRemaining--;

            if (led6FlashesRemaining == 0)
            {
                led6PhaseOn = false;
                return;
            }

            led6PhaseOn = false;
            led6RemainingSamples = kLed6PhaseDurationSamples;
        }
        else
        {
            LedOn(5);
            led6PhaseOn = true;
            led6RemainingSamples = kLed6PhaseDurationSamples;
        }
    }

    void UpdateControls()
    {
        int32_t physical[3] = {
            KnobVal(Main),
            KnobVal(X),
            KnobVal(Y)
        };

        Switch mode = SwitchVal();
        int bank = (mode == Middle) ? 0 :
                   (mode == Up) ? 1 : -1;

        // Valeurs par défaut des deux banques au démarrage.
        if (!controlsInitialized)
        {
            // Z Middle : Main et Y à 50 %, X inutilisé.
            bankValues[0][0] = 2048;
            bankValues[0][1] = physical[1];
            bankValues[0][2] = 2048;

            // Z Up : Decay minimum, Attack minimum, Sustain maximum.
            bankValues[1][0] = 0;
            bankValues[1][1] = 0;
            bankValues[1][2] = 4095;

            for (int knob = 0; knob < 3; knob++)
            {
                controlValues[knob] =
                    (bank >= 0) ? bankValues[bank][knob] : physical[knob];

                // Chaque potentiomètre doit retrouver sa valeur par défaut.
                pickupActive[knob] = true;
            }

            // Les atténuateurs CV démarrent à 100 %.
            // En Z Down, Main et Y doivent retrouver cette valeur
            // avant de pouvoir la modifier.
            cvAttenuatorPickupActive[0] = true;
            cvAttenuatorPickupActive[1] = true;

            controlsInitialized = true;
            previousControlBank = bank;
            zDownWasActive = (mode == Down);
            UpdateEnvelopeParameters();
            return;
        }

        // Détecter uniquement le passage vers la position Z Down.
        bool zDown = (mode == Down);
        if (zDown && !zDownWasActive)
        {
            TogglePolyMode();
        }
        zDownWasActive = zDown;

        // Pickup à chaque changement de position Z.
        if (bank != previousControlBank)
        {
            if (bank >= 0)
            {
                for (int knob = 0; knob < 3; knob++)
                {
                    pickupActive[knob] = true;
                }
            }
            else
            {
                // Z Down : pickup indépendant des deux atténuateurs.
                cvAttenuatorPickupActive[0] = true;
                cvAttenuatorPickupActive[1] = true;
            }
        }

        previousControlBank = bank;

        // Z Down : Main règle CV1 et Y règle CV2.
        if (bank < 0)
        {
            const int attenuatorKnobs[2] = {0, 2};

            for (int cv = 0; cv < 2; cv++)
            {
                int knob = attenuatorKnobs[cv];

                if (cvAttenuatorPickupActive[cv])
                {
                    int32_t difference =
                        physical[knob] - cvAttenuation[cv];

                    if (difference < 0)
                        difference = -difference;

                    if (difference <= 16)
                    {
                        cvAttenuatorPickupActive[cv] = false;
                    }
                }
                else
                {
                    cvAttenuation[cv] = physical[knob];
                }
            }

            return;
        }

        for (int knob = 0; knob < 3; knob++)
        {
            if (pickupActive[knob])
            {
                int32_t difference =
                    physical[knob] - bankValues[bank][knob];

                if (difference < 0)
                    difference = -difference;

                if (difference <= 16)
                {
                    pickupActive[knob] = false;
                }
            }
            else
            {
                bankValues[bank][knob] = physical[knob];
            }

            controlValues[knob] = bankValues[bank][knob];
        }

        UpdateEnvelopeParameters();
    }

    // Table originale de désaccordage Braids.
    static constexpr int16_t intervals[65] = {
        -24 * 128, -24 * 128, -24 * 128 + 4,
        -23 * 128, -22 * 128, -21 * 128, -20 * 128,
        -19 * 128, -18 * 128, -17 * 128 - 4, -17 * 128,
        -16 * 128, -15 * 128, -14 * 128, -13 * 128,
        -12 * 128 - 4, -12 * 128,
        -11 * 128, -10 * 128, -9 * 128, -8 * 128,
        -7 * 128 - 4, -7 * 128,
        -6 * 128, -5 * 128, -4 * 128, -3 * 128,
        -2 * 128, -1 * 128,
        -24, -8, -4, 0, 4, 8, 24,
        1 * 128, 2 * 128, 3 * 128, 4 * 128,
        5 * 128, 6 * 128,
        7 * 128, 7 * 128 + 4,
        8 * 128, 9 * 128, 10 * 128, 11 * 128,
        12 * 128, 12 * 128 + 4,
        13 * 128, 14 * 128, 15 * 128, 16 * 128,
        17 * 128, 17 * 128 + 4,
        18 * 128, 19 * 128, 20 * 128, 21 * 128,
        22 * 128, 23 * 128,
        24 * 128 - 4, 24 * 128, 24 * 128
    };

    void InitAudio()
    {
        MidiGateReset();
        pulse2RemainingSamples = 0;
        PulseOut2(false);

        for (int voice = 0; voice < kNumVoices; voice++)
        {
            for (int osc = 0; osc < 2; osc++)
            {
                oscillators[voice][osc].Init();
                oscillators[voice][osc].set_shape(
                    braids::OSC_SHAPE_SAW);
                oscillators[voice][osc].set_parameter(0);
            }
        }

        for (int voice = 0; voice < kNumVoices; voice++)
        {
            envelopes[voice].Init();
        }

        audioInitialized = true;
    }

    void MidiGateNoteOn(uint8_t channel, uint8_t note)
    {
        uint8_t& count = heldMidiNotes[channel][note];

        if (count < 255)
        {
            count++;
            heldMidiNoteCount++;
        }

        PulseOut1(heldMidiNoteCount > 0);
    }

    void MidiGateNoteOff(uint8_t channel, uint8_t note)
    {
        uint8_t& count = heldMidiNotes[channel][note];

        if (count > 0)
        {
            count--;
            heldMidiNoteCount--;
        }

        PulseOut1(heldMidiNoteCount > 0);
    }

    void MidiGateReset()
    {
        for (int channel = 0; channel < 16; channel++)
        {
            for (int note = 0; note < 128; note++)
            {
                heldMidiNotes[channel][note] = 0;
                midiNoteAge[channel][note] = 0;
                midiNoteVelocity[channel][note] = 0;
            }
        }

        heldMidiNoteCount = 0;
        PulseOut1(false);
    }

    void NoteOn(uint8_t channel, uint8_t note, uint8_t velocity)
    {
        // Mémoriser l'ordre et la vélocité de cette note.
        uint32_t noteAge = nextAge++;
        midiNoteAge[channel][note] = noteAge;
        midiNoteVelocity[channel][note] = velocity;

        // CV OUT 1 : conversion MIDI en 1V/oct (C3 = 0V).
        CVOut1Millivolts((static_cast<int32_t>(note) - 48) * 1000 / 12);

        // En Mono, seule la voix 0 est utilisée.
        if (monoMode)
        {
            // Une note déjà active glisse vers la nouvelle hauteur.
            // Après extinction complète, la nouvelle note est immédiate.
            bool allowGlide = voices[0].active;

            SetMonoPitchTarget(
                static_cast<int16_t>(note * 128), allowGlide);

            voices[0].active = true;
            voices[0].keyHeld = true;
            voices[0].note = note;
            voices[0].channel = channel;
            voices[0].age = noteAge;
            voices[0].velocityGainQ15 = VelocityGainQ15(velocity);

            envelopes[0].GateOn();
            voiceState[0] = 0x80000000u | note;
            LedOn(0);
            return;
        }

        int selectedVoice = -1;

        // Priorité 1 : une voix totalement libre.
        for (int i = 0; i < kNumVoices; i++)
        {
            if (!voices[i].active)
            {
                selectedVoice = i;
                break;
            }
        }

        // Priorité 2 : la voix relâchée la plus ancienne.
        if (selectedVoice == -1)
        {
            for (int i = 0; i < kNumVoices; i++)
            {
                if (voices[i].active && !voices[i].keyHeld)
                {
                    if (selectedVoice == -1 ||
                        static_cast<int32_t>(
                            voices[i].age - voices[selectedVoice].age) < 0)
                    {
                        selectedVoice = i;
                    }
                }
            }
        }

        // Priorité 3 : si toutes les voix sont tenues,
        // remplacer la note tenue la plus ancienne.
        if (selectedVoice == -1)
        {
            selectedVoice = 0;

            for (int i = 1; i < kNumVoices; i++)
            {
                if (static_cast<int32_t>(
                        voices[i].age - voices[selectedVoice].age) < 0)
                {
                    selectedVoice = i;
                }
            }
        }

        voices[selectedVoice].active = true;
        voices[selectedVoice].keyHeld = true;
        envelopes[selectedVoice].GateOn();

        voices[selectedVoice].velocityGainQ15 =
            VelocityGainQ15(velocity);

        voices[selectedVoice].note = note;
        voices[selectedVoice].channel = channel;
        voices[selectedVoice].age = noteAge;

        voiceState[selectedVoice] = 0x80000000u | note;

        LedOn(selectedVoice);
    }

    void NoteOff(uint8_t channel, uint8_t note)
    {
        if (monoMode)
        {
            // Seule la note actuellement jouée peut changer la voix.
            if (voices[0].active &&
                voices[0].keyHeld &&
                voices[0].note == note &&
                voices[0].channel == channel)
            {
                // Une occurrence de cette même note est encore tenue.
                if (heldMidiNotes[channel][note] > 0)
                    return;

                uint8_t previousChannel = 0;
                uint8_t previousNote = 0;

                // Reprendre la note tenue la plus récente.
                if (FindMostRecentHeldNote(
                        previousChannel, previousNote))
                {
                    SetMonoPitchTarget(
                        static_cast<int16_t>(previousNote * 128), true);

                    voices[0].active = true;
                    voices[0].keyHeld = true;
                    voices[0].note = previousNote;
                    voices[0].channel = previousChannel;
                    voices[0].age =
                        midiNoteAge[previousChannel][previousNote];
                    voices[0].velocityGainQ15 =
                        VelocityGainQ15(
                            midiNoteVelocity[previousChannel][previousNote]);

                    envelopes[0].GateOn();
                    voiceState[0] = 0x80000000u | previousNote;
                    LedOn(0);
                }
                else
                {
                    voices[0].keyHeld = false;
                    envelopes[0].GateOff();
                    LedOff(0);
                }
            }

            return;
        }

        // Allocation et relâchement Poly d'origine.
        int selectedVoice = -1;

        for (int i = 0; i < kNumVoices; i++)
        {
            if (voices[i].active &&
                voices[i].keyHeld &&
                voices[i].note == note &&
                voices[i].channel == channel)
            {
                if (selectedVoice == -1 ||
                    static_cast<int32_t>(
                        voices[i].age - voices[selectedVoice].age) < 0)
                {
                    selectedVoice = i;
                }
            }
        }

        if (selectedVoice != -1)
        {
            voices[selectedVoice].keyHeld = false;
            envelopes[selectedVoice].GateOff();
            LedOff(selectedVoice);
        }
    }

    // Producteur : cœur MIDI. Consommateur : cœur audio.
    void QueueMidiEvent(uint8_t type, uint8_t channel, uint8_t note,
                        uint8_t velocity)
    {
        uint32_t write =
            midiEventWrite.load(std::memory_order_relaxed);
        uint32_t read =
            midiEventRead.load(std::memory_order_acquire);

        // Si la file est pleine, ne pas écraser un événement non lu.
        if (write - read >= kMidiEventQueueSize)
        {
            return;
        }

        midiEvents[write % kMidiEventQueueSize] =
            {type, channel, note, velocity};

        midiEventWrite.store(write + 1, std::memory_order_release);
    }

    // Consommateur : cœur audio uniquement.
    void ProcessMidiEvents()
    {
        uint32_t read =
            midiEventRead.load(std::memory_order_relaxed);
        uint32_t write =
            midiEventWrite.load(std::memory_order_acquire);

        while (read != write)
        {
            MidiEvent event =
                midiEvents[read % kMidiEventQueueSize];

            read++;

            if (event.type == 1)
            {
                pulse2RemainingSamples = kPulse2DurationSamples;
                PulseOut2(true);
                MidiGateNoteOn(event.channel, event.note);
                NoteOn(event.channel, event.note, event.velocity);
            }
            else if (event.type == 0)
            {
                MidiGateNoteOff(event.channel, event.note);
                NoteOff(event.channel, event.note);
            }
            else if (event.type == 2)
            {
                // Réinitialiser le Pitch Bend sur tous les canaux.
                for (int channel = 0; channel < 16; channel++)
                {
                    midiPitchBend[channel].store(
                        0, std::memory_order_relaxed);
                }

                MidiGateReset();

                for (int i = 0; i < kNumVoices; i++)
                {
                    if (voices[i].active && voices[i].keyHeld)
                    {
                        voices[i].keyHeld = false;
                        envelopes[i].GateOff();
                    }

                    LedOff(i);
                }
            }
        }

        midiEventRead.store(read, std::memory_order_release);
    }

public:

    // Calcul DSP en arrière-plan, hors de l'interruption audio.
    void ProcessBackground() override
    {
        if (!audioInitialized)
        {
            InitAudio();
        }

        ProcessMidiEvents();
        UpdateControls();

        // Channel Aftertouch : CV OUT 2, de 0 à 5 V.
        int32_t aftertouch = midiAftertouch.load(std::memory_order_relaxed);
        CVOut2Millivolts((aftertouch * 5000) / 127);

        uint32_t write = writeBlock.load(std::memory_order_relaxed);
        uint32_t nextWrite = (write + 1) % kNumBlocks;

        // Le buffer est plein : attendre que l'interruption libère un bloc.
        uint32_t read = readBlock.load(std::memory_order_acquire);
        if (nextWrite == read)
        {
            return;
        }

        int32_t mixed[kBlockSize] = {};
        int16_t tempBuffer[kBlockSize];
        uint8_t syncBuffer[kBlockSize] = {};

        // Main contrôle le Timbre ; Y contrôle la hauteur.
        int32_t mainValue = bankValues[0][0];
        int32_t modulationRange = (mainValue < 2048) ? 2048 : (4095 - mainValue);
        int32_t modulation = (
            modulationRange * midiModWheel.load(std::memory_order_relaxed)
        ) / 127;

        // CV1 : -5V à +5V = -/+ 50% de la course du Timbre.
        int32_t cv1Millivolts = CVIn1Millivolts();

        if (cv1Millivolts < -5000) cv1Millivolts = -5000;
        if (cv1Millivolts > 5000) cv1Millivolts = 5000;

        int32_t cv1TimbreOffset =
            (cv1Millivolts * 2048) / 5000;

        // Atténuation CV1 réglée par Main en Z Down.
        cv1TimbreOffset =
            (cv1TimbreOffset * cvAttenuation[0]) / 4095;

        // Addition de Main, CC1 et CV1, avec limitation.
        int32_t timbrePosition =
            mainValue + modulation + cv1TimbreOffset;

        if (timbrePosition < 0) timbrePosition = 0;
        if (timbrePosition > 4095) timbrePosition = 4095;

        int32_t timbre = timbrePosition << 3;
        int32_t parameter = timbre;

        // Zone centrale sans transposition : 45 à 55 %.
        // En dehors : glissement continu sur +/- une octave.
        constexpr int32_t kPitchRange = 12 * 128;
        constexpr int32_t kPitchLowEnd = 1843;
        constexpr int32_t kPitchHighStart = 2252;
        int32_t heightControl = bankValues[0][2];
        int32_t pitchOffset = 0;

        if (heightControl < kPitchLowEnd)
        {
            float position = static_cast<float>(heightControl) /
                static_cast<float>(kPitchLowEnd);
            pitchOffset = static_cast<int32_t>(lroundf(
                -static_cast<float>(kPitchRange) * (1.0f - position)));
        }
        else if (heightControl > kPitchHighStart)
        {
            float position = static_cast<float>(heightControl - kPitchHighStart) /
                static_cast<float>(4095 - kPitchHighStart);
            pitchOffset = static_cast<int32_t>(lroundf(
                static_cast<float>(kPitchRange) * position));
        }

        for (int voice = 0; voice < kNumVoices; voice++)
        {
            uint32_t state = voiceState[voice];

            if (!(state & 0x80000000u))
            {
                continue;
            }

            // Calculer une seule valeur d'enveloppe par échantillon.
            int32_t envelopeLevels[kBlockSize];

            for (uint32_t i = 0; i < kBlockSize; i++)
            {
                int32_t envelopeQ15 = static_cast<int32_t>(
                    envelopes[voice].Process() * 32767.0f + 0.5f);
                envelopeLevels[i] = static_cast<int32_t>(
                    (static_cast<int64_t>(envelopeQ15) *
                     voices[voice].velocityGainQ15) >> 15);
            }

            uint8_t note = static_cast<uint8_t>(state & 0x7Fu);

            // En Mono, faire glisser la hauteur MIDI avant d'ajouter
            // la transposition Y. En Poly, conserver le calcul d'origine.
            int32_t basePitch = static_cast<int32_t>(note) * 128;

            if (monoMode && voice == 0)
            {
                basePitch = static_cast<int32_t>(
                    lroundf(monoPitchCurrent));
            }

            // Pitch Bend MIDI, indépendant par canal.
            int32_t midiBendOffset =
                midiPitchBend[voices[voice].channel].load(
                    std::memory_order_relaxed);

            // CV2 : -5V à +5V = -/+ une octave.
            int32_t cv2Millivolts = CVIn2Millivolts();

            if (cv2Millivolts < -5000) cv2Millivolts = -5000;
            if (cv2Millivolts > 5000) cv2Millivolts = 5000;

            int32_t cv2BendOffset =
                (cv2Millivolts * 1536) / 5000;

            // Atténuation CV2 réglée par Y en Z Down.
            cv2BendOffset =
                (cv2BendOffset * cvAttenuation[1]) / 4095;

            // Addition des deux commandes, limitée à +/- une octave.
            int32_t bendOffset = midiBendOffset + cv2BendOffset;

            if (bendOffset < -1536) bendOffset = -1536;
            if (bendOffset > 1536) bendOffset = 1536;

            int16_t pitch = static_cast<int16_t>(
                basePitch + pitchOffset + bendOffset);

            oscillators[voice][0].set_pitch(pitch);

            for (int osc = 0; osc < 1; osc++)
            {
                int16_t detune1 = intervals[parameter >> 9];
                int16_t detune2 =
                    intervals[((parameter >> 8) + 1) >> 1];

                uint16_t xfade =
                    static_cast<uint16_t>(parameter << 8);

                int32_t detune = detune1 +
                    ((static_cast<int32_t>(detune2 - detune1)
                      * xfade) >> 16);

                oscillators[voice][osc + 1].set_pitch(
                    static_cast<int16_t>(pitch + detune));
            }

            for (int osc = 0; osc < 2; osc++)
            {
                oscillators[voice][osc].Render(
                    syncBuffer,
                    tempBuffer,
                    nullptr,
                    kBlockSize);

                for (uint32_t i = 0; i < kBlockSize; i++)
                {
                    int32_t oscillatorSample =
                        (static_cast<int32_t>(tempBuffer[i]) * 21) >> 6;

                    mixed[i] += static_cast<int32_t>(
                        (oscillatorSample * envelopeLevels[i]) >> 15);
                }
            }

            // Avancer une seule fois par bloc, après le rendu des deux oscillateurs.
            if (monoMode && voice == 0)
            {
                AdvanceMonoPitch();
            }

            // Une voix en Release reste active jusqu'à la fin de l'enveloppe.
            if (!voices[voice].keyHeld && !envelopes[voice].IsActive())
            {
                voices[voice].active = false;
                voiceState[voice] = 0;
            }
        }

        // Atténuation et limitation, comme dans la version précédente.
        for (uint32_t i = 0; i < kBlockSize; i++)
        {
            int32_t sample = mixed[i] >> 6;

            if (sample > 2047) sample = 2047;
            if (sample < -2048) sample = -2048;

            audioBlocks[write][i] = static_cast<int16_t>(sample);
        }

        // Publier le bloc uniquement après avoir écrit ses 24 échantillons.
        writeBlock.store(nextWrite, std::memory_order_release);
    }

    // Audio : lecture d'un seul échantillon à 48 kHz dans l'interruption.
    void ProcessSample() override final
    {
        // Décompte indépendant du buffer audio : 100 ms à 48 kHz.
        if (pulse2RemainingSamples > 0)
        {
            pulse2RemainingSamples--;
            if (pulse2RemainingSamples == 0)
            {
                PulseOut2(false);
            }
        }

        ProcessLed6Animation();

        uint32_t read = readBlock.load(std::memory_order_relaxed);
        uint32_t write = writeBlock.load(std::memory_order_acquire);

        // Attendre que le buffer contienne au moins 8 blocs.
        if (!playbackStarted)
        {
            uint32_t available =
                (write + kNumBlocks - read) % kNumBlocks;

            if (available < kPrefillBlocks)
            {
                AudioOut1(0);
                return;
            }

            playbackStarted = true;
        }

        if (read == write)
        {
            playbackStarted = false;
            playbackPosition = 0;
            AudioOut1(0);
            return;
        }

        AudioOut1(audioBlocks[read][playbackPosition]);

        playbackPosition++;

        if (playbackPosition >= kBlockSize)
        {
            playbackPosition = 0;
            uint32_t nextRead = (read + 1) % kNumBlocks;
            readBlock.store(nextRead, std::memory_order_release);
        }
    }

    // MIDI : appelé sur le coeur 0.
    void MIDICore() override
    {
        while (midiQueueRead != midiQueueWrite)
        {
            MIDIMessage msg = midiQueue[midiQueueRead];

            midiQueueRead = (midiQueueRead + 1) % midiQueueSize;

            uint8_t type = msg.status & 0xF0;
            uint8_t channel = msg.status & 0x0F;

            if (type == 0xB0 && msg.data1 == 1)
            {
                // Modulation Wheel CC1 : valeur de 0 à 127.
                midiModWheel.store(msg.data2, std::memory_order_relaxed);
            }
            else if (type == 0xD0)
            {
                // Channel Aftertouch : pression de 0 à 127.
                midiAftertouch.store(msg.data1, std::memory_order_relaxed);
            }
            else if (type == 0xE0)
            {
                // Pitch Bend MIDI sur 14 bits : 0 à 16383, centre 8192.
                int32_t bendValue =
                    (static_cast<int32_t>(msg.data2) << 7) | msg.data1;

                int32_t bendOffset;

                if (bendValue < 8192)
                    bendOffset = ((bendValue - 8192) * 1536) / 8192;
                else
                    bendOffset = ((bendValue - 8192) * 1536) / 8191;

                midiPitchBend[channel].store(
                    static_cast<int16_t>(bendOffset),
                    std::memory_order_relaxed);
            }
            else if (type == 0x90 && msg.data2 > 0)
            {
                QueueMidiEvent(1, channel, msg.data1, msg.data2);
            }
            else if (type == 0x80 ||
                     (type == 0x90 && msg.data2 == 0))
            {
                QueueMidiEvent(0, channel, msg.data1, 0);
            }
        }
    }

    void MIDIDisconnected() override
    {
        midiModWheel.store(0, std::memory_order_relaxed);
        midiAftertouch.store(0, std::memory_order_relaxed);
        QueueMidiEvent(2, 0, 0, 0);
    }
};
