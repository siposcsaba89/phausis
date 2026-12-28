#include <string>
#include <measure.h>

int main(int count, char ** arguments)
{
    std::string commands;
    for (int i = 1; i < count; ++i)
        commands += std::string(arguments[i]) + " ";
    measure::run(commands, [](const std::string &) {});
}
