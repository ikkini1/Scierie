#include "Scierie.h"

#include "hardware/vreg.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

static Scierie *scieriePtr;

static void scierieCore1()
{
    scieriePtr->Run();
}

int main()
{
    vreg_set_voltage(VREG_VOLTAGE_1_15);
    set_sys_clock_khz(192000, true);

    static Scierie scierie;
    scieriePtr = &scierie;

    scierie.EnableNormalisationProbe();

    multicore_launch_core1(scierieCore1);

    // Le cœur 0 gère l'USB MIDI.
    // Le cœur 1 exécute le traitement audio.
    scierie.USBCore();

    return 0;
}
