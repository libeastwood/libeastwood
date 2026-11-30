#include <eastwood/adl/emuopl.h>

#include <array>
#include <iostream>
#include <new>

namespace {

std::array<FM_OPL, 2> chips;
int failAt, creates, destroys, resets, invalidOperations;
std::array<bool, 2> live;

void resetCounters(int failure)
{
    failAt = failure;
    creates = destroys = resets = invalidOperations = 0;
    live.fill(false);
}

int chipIndex(const FM_OPL *chip)
{
    for (int i = 0; i < 2; ++i)
        if (chip == &chips[i])
            return i;
    return -1;
}

bool checkFailure(int attempt)
{
    resetCounters(attempt);
    try {
        eastwood::CEmuopl opl(44100, true, false);
    } catch (const std::bad_alloc&) {
        return creates == attempt && destroys == attempt - 1 &&
               resets == 0 && invalidOperations == 0 && !live[0] && !live[1];
    }
    return false;
}

} // namespace

extern "C" FM_OPL *OPLCreate(int, int, int)
{
    ++creates;
    if (creates == failAt || creates > 2)
        return nullptr;
    live[creates - 1] = true;
    return &chips[creates - 1];
}

extern "C" void OPLDestroy(FM_OPL *chip)
{
    const int index = chipIndex(chip);
    if (index < 0 || !live[index]) {
        ++invalidOperations;
        return;
    }
    live[index] = false;
    ++destroys;
}

extern "C" void OPLResetChip(FM_OPL *chip)
{
    const int index = chipIndex(chip);
    if (index < 0 || !live[index])
        ++invalidOperations;
    else
        ++resets;
}

// The ownership test never writes registers or renders audio.
extern "C" int OPLWrite(FM_OPL *, int, int) { return 0; }
extern "C" void YM3812UpdateOne(FM_OPL *, INT16 *, int) {}

int main()
{
    if (!checkFailure(1) || !checkFailure(2)) {
        std::cerr << "OPL wrapper did not clean up failed construction\n";
        return 1;
    }

    resetCounters(0);
    {
        eastwood::CEmuopl opl(44100, true, false);
        if (!live[0] || !live[1] || resets != 2 || opl.getchip() != 0 ||
            opl.gettype() != eastwood::Copl::TYPE_DUAL_OPL2)
            return 1;
    }
    return destroys == 2 && invalidOperations == 0 && !live[0] && !live[1] ? 0 : 1;
}
