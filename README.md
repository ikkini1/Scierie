# Scierie

**A four-voice polyphonic synthesizer card for the Music Thing Modular Workshop System Computer.**

Scierie is an alternative firmware for the Music Thing Modular Workshop System Computer (Rev 1.1).

It turns the Computer card into a MIDI-controlled synthesizer with up to four voices and two Saw Wave oscillators per voice based on MI Braids.

[![Watch the Scierie demo](https://img.youtube.com/vi/4sPQpiW_2Kc/hqdefault.jpg)](https://youtu.be/4sPQpiW_2Kc)

## Features

- Four-voice polyphony.
- Two Saw Wave oscillators (Braids) per voice with detune parameter for the second oscillator (eight oscillators in total).
- Mono and Poly modes.
- Portamento in Mono Mode.
- USB MIDI Host input.
- MIDI Note On / Note Off and velocity response.
- MIDI Pitch Bend, with a range of ±1 octave.
- MIDI Mod Wheel (CC1) mapped to Timbre (Osc2 tuning).
- MIDI Channel Aftertouch converted to CV OUT 2.
- ADSR envelope.
- CV IN 1 modulation of Timbre with attenuation control.
- CV IN 2 pitch modulation with attenuation control.
- MIDI note-to-CV conversion on CV OUT 1 (1V/oct).

## MIDI

Scierie receives MIDI through the Computer card's USB Host connection.  
It can power the USB keyboard (tested with Arturia Keystep and Torso T1).

Supported MIDI messages include:

- Note On / Note Off
- Velocity
- Pitch Bend
- Mod Wheel (CC1)
- Channel Aftertouch

## CV inputs and outputs

### CV inputs

- **CV IN 1:** controls Timbre modulation (Osc2 Tuning, ±1 octave).
- **CV IN 2:** controls pitch modulation (±1 octave).

Both inputs have independent attenuation controls.

At full attenuation setting:

- CV IN 1: ±5V corresponds to ±50% of the Timbre range.
- CV IN 2: ±5V corresponds to ±1 octave.

CV IN 2 modulation is combined with MIDI Pitch Bend.

### CV outputs

- **CV OUT 1:** MIDI note pitch, calibrated to 1V/oct. C3 = 0V, C4 = +1V, C2 = -1V.
- **CV OUT 2:** MIDI Channel Aftertouch converted to 0–5V.

## Controls

The Z switch selects between three control banks:

- **Z Middle:** Main controls Timbre, X controls portamento in Mono Mode and Y controls Pitch of both oscillators.
- **Z Up:** ADSR controls. Main controls Decay/Release Time, X controls Attack Time, Y controls Sustain Level.
- **Z Down:** Switches between Mono and Poly Mode. If Z is held down: Main controls CV input 1 attenuation, Y controls CV input 2 attenuation.

The firmware remembers the values of the different control banks and uses pickup behaviour when switching between them.

## Hardware

- Music Thing Modular Workshop System Computer
- Hardware revision: Rev 1.1

## Installation

Download the Scierie v1.0 `.uf2` firmware file from the GitHub Releases section.

Connect the Computer card to your computer in bootloader mode and copy the `.uf2` file to the mounted drive.

[Add any hardware-specific flashing instructions here.]

## Building from source

Scierie uses the Raspberry Pi Pico SDK and includes the Braids and STMLib source files required by the firmware.

Build instructions and required toolchain details will be documented here.

## Credits and third-party software

Scierie uses code and libraries from:

- Emilie Gillet — Mutable Instruments Braids and STMLib.
- Chris Johnson — ComputerCard library.
- Ha Thach — TinyUSB.
- rppicomidi — USB MIDI Host implementation.

See `THIRD_PARTY_NOTICES.md` for copyright and licence information.

## License

Scierie is released under the MIT License. See `LICENSE` for details.

Third-party components retain their original copyright notices and licence terms.
