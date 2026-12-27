#pragma once

// A browser failure is reported once per controller. Only the first live
// callback should schedule a restart. Bound retries even if startup keeps failing.
struct Recovery {
    unsigned attempts=0;
    unsigned long long last=0;
    bool pending=false;
    unsigned nextDelay(unsigned long long now){
        if(now-last>=60000)attempts=0;
        last=now;
        if(attempts>=3)return 0;
        constexpr unsigned delays[]={500,1300,2500};
        return delays[attempts++];
    }
};
