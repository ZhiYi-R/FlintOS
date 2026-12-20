/**
 * @file Ports/hp39gii/bootloader/drivers/timer/stmp_timer.cpp
 * @brief STMP3770 TIMROT timer driver implementation.
 */



#include "stmp_timer.hpp"

#include "hw_irq.h"
#include <stdint.h>
#include "interrupt_up.h"

#include "reg_model.hpp"
#include "reg_values.hpp"

#include "debug.h"

void Timer::init()
{

    reg::TIMROT_ROTCTRL::clr(reg::TIMROT_ROTCTRL_::SFTRST::mask);
    reg::TIMROT_ROTCTRL::clr(reg::TIMROT_ROTCTRL_::CLKGATE::mask);

    reg::TIMROT_ROTCTRL::set(reg::TIMROT_ROTCTRL_::SFTRST::mask);
    while(reg::TIMROT_ROTCTRL::B().CLKGATE == 0)
        ;

    reg::TIMROT_ROTCTRL::clr(reg::TIMROT_ROTCTRL_::SFTRST::mask);
    reg::TIMROT_ROTCTRL::clr(reg::TIMROT_ROTCTRL_::CLKGATE::mask);


    reg::TIMROT_TIMCTRLn::clr(0, reg::TIMROT_TIMCTRLn_::SELECT::mask);
    reg::TIMROT_TIMCTRLn::set(0, reg::TIMROT_TIMCTRLn_::SELECT::val(reg::TIMROT_TIMCTRLn_sym::SELECT__32KHZ_XTAL));
    reg::TIMROT_TIMCTRLn::clr(1, reg::TIMROT_TIMCTRLn_::SELECT::mask);
    reg::TIMROT_TIMCTRLn::set(1, reg::TIMROT_TIMCTRLn_::SELECT::val(reg::TIMROT_TIMCTRLn_sym::SELECT__32KHZ_XTAL));


}



bool Timer::enableIRQ(int timer, bool enable)
{

        reg::TIMROT_TIMCTRLn::clr(0, reg::TIMROT_TIMCTRLn_::IRQ_EN::mask);
        reg::TIMROT_TIMCTRLn::set(0, reg::TIMROT_TIMCTRLn_::IRQ_EN::val(enable));
        portEnableIRQ(HW_IRQ_TIMER0, (unsigned int)enable);
        return true;
}

bool Timer::enable(int timer, bool enable)
{

        if(enable){
            reg::TIMROT_TIMCOUNTn::B(0).FIXED_COUNT = timer0ReloadVal;
        }else{
            reg::TIMROT_TIMCOUNTn::wr(0, reg::TIMROT_TIMCOUNTn::rd(0) & ~reg::TIMROT_TIMCOUNTn_::FIXED_COUNT::mask);
            reg::TIMROT_TIMCOUNTn::wr(0, reg::TIMROT_TIMCOUNTn::rd(0) | reg::TIMROT_TIMCOUNTn_::FIXED_COUNT::val(0));
        }
        reg::TIMROT_TIMCTRLn::clr(0, reg::TIMROT_TIMCTRLn_::RELOAD::mask);
        reg::TIMROT_TIMCTRLn::set(0, reg::TIMROT_TIMCTRLn_::RELOAD::val(enable));
        reg::TIMROT_TIMCTRLn::clr(0, reg::TIMROT_TIMCTRLn_::UPDATE::mask);
        reg::TIMROT_TIMCTRLn::set(0, reg::TIMROT_TIMCTRLn_::UPDATE::val(enable));
        return true;
}

bool Timer::setPeriod(int timer, unsigned int us)
{


        timer0ReloadVal = us/32;
        return true;


}

int Timer::getTimer(){
    return HW_IRQ_TIMER0;
}
