#include <iostream>
#include <RawLight/raw_light.h>
using namespace std;

int main(int argc, const char * argv[])
{

    rl::RawFileLoader raw_data;
    raw_data.open(argv[1], nullptr);

    return 0;
}