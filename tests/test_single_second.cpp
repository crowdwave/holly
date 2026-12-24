// A second file of the same program, in C++: the header must declare without defining anything again.
#include "holly.h"
extern "C" unsigned second_file_rate_limit(void);
extern "C" unsigned second_file_rate_limit(void)
{
    static holly_t engine;
    return holly_init(&engine, HOLLY_RATE_MAX) == 0 ? HOLLY_RATE_MAX : 0;
}
