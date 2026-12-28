// CurrentSense::getABCurrents() before (dev ae7b3ad) and after (candas-agent/Arduino-FOC 6acc76b, PR 13 of the fork),
// bodies copied unchanged.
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
    if(used == Phases::Unknown){
        // the measured phases are not known, look for the one that reads 0
        // (hybrid stepper: c is not needed when a and b are measured, so a and b are the ones to test)
        if(!current.c && driver_type != DriverType::Hybrid) used = Phases::PhasesAB;
        else if(!current.a) used = Phases::PhasesBC;
        else if(!current.b) used = Phases::PhasesAC;
        else used = Phases::PhasesABC;
    }

    if (driver_type == DriverType::Hybrid){
        ABCurrent_s return_ABcurrent;
        //ia + ib + ic = 0
        if(used == Phases::PhasesBC){
            return_ABcurrent.alpha = -current.c - current.b;
            return_ABcurrent.beta = current.b;
        }else if(used == Phases::PhasesAC){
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
    switch(used){
        case Phases::PhasesAB:
            // if only two measured currents
            i_alpha = current.a;  
            i_beta = _1_SQRT3 * current.a + _2_SQRT3 * current.b;
            break;
        case Phases::PhasesBC: {
            // if only two measured currents
            float a = -current.c - current.b;
            i_alpha = a;  
            i_beta = _1_SQRT3 * a + _2_SQRT3 * current.b;
            break;
        }
        case Phases::PhasesAC: {
            // if only two measured currents
            float b = -current.a - current.c;
            i_alpha = current.a;  
            i_beta = _1_SQRT3 * current.a + _2_SQRT3 * b;
            break;
        }
        default: {
            // signal filtering using identity a + b + c = 0. Assumes measurement error is normally distributed.
            float mid = (1.f/3) * (current.a + current.b + current.c);
            float a = current.a - mid;
            float b = current.b - mid;
            i_alpha = a;
            i_beta = _1_SQRT3 * a + _2_SQRT3 * b;
            break;
        }
    }

    ABCurrent_s return_ABcurrent;
    return_ABcurrent.alpha = i_alpha;
    return_ABcurrent.beta = i_beta;
    return return_ABcurrent;
}
