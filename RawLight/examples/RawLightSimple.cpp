#include <iostream>
#include <RawLight/raw_light.h>
using namespace std;

int main(int argc, const char * argv[])
{

    rl::RawFileLoader raw_data;
    raw_data.parse(argv[1]);
    raw_data.open(nullptr);

    return 0;
}