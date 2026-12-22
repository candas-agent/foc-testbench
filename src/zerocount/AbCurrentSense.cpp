// CurrentSense::getABCurrents() before (dev ae7b3ad) and after (candas-agent/Arduino-FOC 49a54a3), bodies copied unchanged.
// File name: *CurrentSense.cpp.o goes in the zero wait state flash area, as the library file (ld/gd32f130_fastloop.ld).
#include "AbCurrentSense.h"

ABCurrent_s ProbeSense::abBefore(PhaseCurrent_s current){

    // check if driver is an instance of StepperDriver
    // if so there is no need to Clarke transform
    if (driver_type == DriverType::Stepper){
        ABCurrent_s return_ABcurrent;
        return_ABcurrent.alpha = current.a;
        return_ABcurrent.beta = current.b;
        return return_ABcurrent;
    }

    if (driver_type == DriverType::Hybrid){
        ABCurrent_s return_ABcurrent;
        //ia + ib + ic = 0
        if(current.a == 0){
            return_ABcurrent.alpha = -current.c - current.b;
            return_ABcurrent.beta = current.b;
        }else if(current.b == 0){
            return_ABcurrent.alpha = current.a;
            return_ABcurrent.beta = -current.c - current.a;
        }else{
            return_ABcurrent.alpha = current.a;
            return_ABcurrent.beta = current.b;
        }
        return return_ABcurrent;
    }

    // otherwise it's a BLDC motor and 
    // calculate clarke transform
    float i_alpha, i_beta;
    if(!current.c){
        // if only two measured currents
        i_alpha = current.a;  
        i_beta = _1_SQRT3 * current.a + _2_SQRT3 * current.b;
    }else if(!current.a){
        // if only two measured currents
        float a = -current.c - current.b;
        i_alpha = a;  
        i_beta = _1_SQRT3 * a + _2_SQRT3 * current.b;
    }else if(!current.b){
        // if only two measured currents
        float b = -current.a - current.c;
        i_alpha = current.a;  
        i_beta = _1_SQRT3 * current.a + _2_SQRT3 * b;
    } else {
        // signal filtering using identity a + b + c = 0. Assumes measurement error is normally distributed.
        float mid = (1.f/3) * (current.a + current.b + current.c);
        float a = current.a - mid;
        float b = current.b - mid;
        i_alpha = a;
        i_beta = _1_SQRT3 * a + _2_SQRT3 * b;
    }

    ABCurrent_s return_ABcurrent;
    return_ABcurrent.alpha = i_alpha;
    return_ABcurrent.beta = i_beta;
    return return_ABcurrent;
}

ABCurrent_s ProbeSense::abAfter(PhaseCurrent_s current){

    // check if driver is an instance of StepperDriver
    // if so there is no need to Clarke transform
    if (driver_type == DriverType::Stepper){
        ABCurrent_s return_ABcurrent;
        return_ABcurrent.alpha = current.a;
        return_ABcurrent.beta = current.b;
        return return_ABcurrent;
    }

    Phases used = phases;
    if(used == Phases::Auto){
        // the measured phases are not known, look for the one that reads 0
        if(!current.c) used = Phases::AB;
        else if(!current.a) used = Phases::BC;
        else if(!current.b) used = Phases::AC;
        else used = Phases::ABC;
    }

    // calculate the current that is not used with ia + ib + ic = 0
    float a = current.a;
    float b = current.b;
    switch(used){
        case Phases::BC:
            a = -current.c - current.b;
            break;
        case Phases::AC:
            b = -current.a - current.c;
            break;
        case Phases::ABC:
            if (driver_type != DriverType::Hybrid){
                // signal filtering using identity a + b + c = 0. Assumes measurement error is normally distributed.
                float mid = (1.f/3) * (current.a + current.b + current.c);
                a -= mid;
                b -= mid;
            }
            break;
        default: // AB
            break;
    }

    ABCurrent_s return_ABcurrent;
    return_ABcurrent.alpha = a;
    // the phases of a hybrid stepper are the alpha and beta axes, otherwise it's a BLDC motor: Clarke transform
    return_ABcurrent.beta = (driver_type == DriverType::Hybrid) ? b : _1_SQRT3 * a + _2_SQRT3 * b;
    return return_ABcurrent;
}
