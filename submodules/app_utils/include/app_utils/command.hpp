#pragma once
#include <string>
#include <vector>

namespace au
{

class Operand
{

};

class Command
{
public:
    virtual void execute(std::vector<Operand*> operands) = 0;
    virtual void undo() = 0;
    virtual int64_t getId() = 0;
    virtual std::string getIdString() = 0;
private:

};
}