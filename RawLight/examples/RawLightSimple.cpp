#include <iostream>
#include <RawLight/raw_light.h>
using namespace std;

int main(int argc, const char * argv[])
{

    rl::RawFileLoader raw_data(argv[1]);

    return 0;
}